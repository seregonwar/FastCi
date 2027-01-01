/* FastCi - Test module: dist. */
#include "test_support.h"

void test_v1_dist_archive_contract(void) {
    const char *data = "int a;\n";
    fci_dist_archive_entry_t entry = {"src/a.c", (const uint8_t *)data, 7U};
    fci_err_t err;
    fci_err_clear(&err);
    uint8_t *buf = NULL;
    size_t   len = 0U;
    EXPECT_EQ_U64(fci_dist_archive_pack(&entry, 1U, 4096U, &buf, &len, &err), FCI_OK);
    EXPECT_TRUE(buf != NULL && len == 16U + 12U + 7U + 7U);
    EXPECT_TRUE(memcmp(buf, "FCIA", 4U) == 0);
    EXPECT_EQ_U64(fci_load_le32(buf + 4U), 1U);
    EXPECT_EQ_U64(fci_load_le32(buf + 8U), 1U);
    EXPECT_EQ_U64(fci_load_le32(buf + 12U), 0U);

    fcia_visit_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    EXPECT_EQ_U64(fci_dist_archive_visit(buf, len, FCI_DIST_ARCHIVE_MAX_BYTES,
                                         test_fcia_visit_cb, &ctx, &err), FCI_OK);
    EXPECT_TRUE(ctx.count == 1U && ctx.bytes == 7U && ctx.saw_a);

    uint8_t *mut = (uint8_t *)malloc(len + 1U);
    EXPECT_TRUE(mut != NULL);
    if (mut == NULL) {
        free(buf);
        return;
    }

    /* Wrong magic. */
    memcpy(mut, buf, len);
    mut[0] = (uint8_t)'X';
    EXPECT_TRUE(test_fcia_visit_rejects(mut, len));

    /* Old/unknown versions. */
    uint32_t versions[3] = {0U, 2U, 0xFFFFFFFFU};
    for (size_t i = 0U; i < 3U; ++i) {
        memcpy(mut, buf, len);
        fci_store_le32(mut + 4U, versions[i]);
        EXPECT_TRUE(test_fcia_visit_rejects(mut, len));
    }

    /* Non-zero flags, zero/oversized counts. */
    memcpy(mut, buf, len);
    fci_store_le32(mut + 12U, 1U);
    EXPECT_TRUE(test_fcia_visit_rejects(mut, len));
    memcpy(mut, buf, len);
    fci_store_le32(mut + 8U, 0U);
    EXPECT_TRUE(test_fcia_visit_rejects(mut, len));
    memcpy(mut, buf, len);
    fci_store_le32(mut + 8U, FCI_DIST_ARCHIVE_MAX_FILES + 1U);
    EXPECT_TRUE(test_fcia_visit_rejects(mut, len));

    /* Entry framing: path_len bounds, entry flags, embedded NUL, data_len overflow. */
    memcpy(mut, buf, len);
    mut[16] = 0U;
    mut[17] = 0U;
    EXPECT_TRUE(test_fcia_visit_rejects(mut, len));
    memcpy(mut, buf, len);
    mut[16] = 0U;
    mut[17] = 1U; /* 256 == FCI_DIST_ARCHIVE_PATH_MAX */
    EXPECT_TRUE(test_fcia_visit_rejects(mut, len));
    memcpy(mut, buf, len);
    mut[18] = 1U;
    EXPECT_TRUE(test_fcia_visit_rejects(mut, len));
    memcpy(mut, buf, len);
    mut[16U + 12U + 1U] = 0U;
    EXPECT_TRUE(test_fcia_visit_rejects(mut, len));
    memcpy(mut, buf, len);
    mut[16U + 4U] = 0xFFU;
    mut[16U + 5U] = 0xFFU;
    EXPECT_TRUE(test_fcia_visit_rejects(mut, len));

    /* Truncated tail and trailing byte. */
    memcpy(mut, buf, len - 1U);
    EXPECT_TRUE(test_fcia_visit_rejects(mut, len - 1U));
    memcpy(mut, buf, len);
    mut[len] = 0xAAU;
    EXPECT_TRUE(test_fcia_visit_rejects(mut, len + 1U));
    free(mut);

    /* Pack-time count/path limits reject malformed inputs. */
    uint8_t *bad_buf = NULL;
    size_t   bad_len = 0U;
    fci_err_clear(&err);
    EXPECT_TRUE(fci_dist_archive_pack(NULL, 0U, 4096U, &bad_buf, &bad_len, &err) != FCI_OK);
    fci_dist_archive_entry_t bad_path = {"../escape.c", (const uint8_t *)data, 7U};
    fci_err_clear(&err);
    EXPECT_TRUE(fci_dist_archive_pack(&bad_path, 1U, 4096U, &bad_buf, &bad_len, &err) != FCI_OK);
    free(bad_buf);

    /* Valid current v1 archive unpacks end-to-end. */
    char root[FCI_MAX_PATH], out_file[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_fcia_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_dist_archive_unpack(buf, len, root, 4096U, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_file, sizeof(out_file), root, "src/a.c"), FCI_OK);
    uint8_t *got = NULL;
    size_t   got_len = 0U;
    EXPECT_EQ_U64(fci_read_file(out_file, 1024U, &got, &got_len, &err), FCI_OK);
    EXPECT_TRUE(got != NULL && got_len == 7U && memcmp(got, data, 7U) == 0);
    free(got);
    (void)fci_remove_tree(root, NULL);
    free(buf);
}
/* Regression coverage for dist archive/worker safety and CAS tmp lock GC. */
void test_dist_safety_audit(void) {
    fci_err_t err;
    fci_err_clear(&err);

    /* A symlink/junction parent inside the archive root must not let pack_files
     * read files outside the root. */
    {
        char root[FCI_MAX_PATH], cwd[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), &err), FCI_OK);
        char rel[64];
        (void)snprintf(rel, sizeof(rel), ".fastci_t_dist_safe_%llu",
                       (unsigned long long)fci_now_ns());
        EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
        char packed_dir[FCI_MAX_PATH], secret_dir[FCI_MAX_PATH], secret_file[FCI_MAX_PATH];
        char link_dir[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(packed_dir, sizeof(packed_dir), root, "pack"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(secret_dir, sizeof(secret_dir), root, "secret"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(secret_file, sizeof(secret_file), secret_dir, "s.h"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(link_dir, sizeof(link_dir), packed_dir, "a"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(packed_dir, &err), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(secret_dir, &err), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(secret_file, "secret\n", 7U, 0644U, &err), FCI_OK);
        bool link_ok = false;
#if defined(FCI_OS_WINDOWS)
        {
            char abs_secret[FCI_MAX_PATH], abs_link[FCI_MAX_PATH];
            EXPECT_EQ_U64(fci_path_join(abs_secret, sizeof(abs_secret), cwd, secret_dir), FCI_OK);
            EXPECT_EQ_U64(fci_path_join(abs_link, sizeof(abs_link), cwd, link_dir), FCI_OK);
            for (char *p = abs_secret; *p != '\0'; ++p) if (*p == '/') *p = '\\';
            for (char *p = abs_link; *p != '\0'; ++p) if (*p == '/') *p = '\\';
            const char *a[6] = {"cmd", "/c", "mklink", "/J", abs_link, abs_secret};
            fci_proc_spec_t ps;
            fci_proc_result_t pr;
            memset(&ps, 0, sizeof(ps));
            ps.argv = a;
            ps.argc = 6U;
            if (fci_proc_run(&ps, &pr, &err) == FCI_OK && pr.exit_code == 0) {
                link_ok = true;
            }
            fci_proc_result_free(&pr);
        }
#else
        link_ok = (symlink("../secret", link_dir) == 0);
#endif
        if (link_ok) {
            const char *paths[1] = {"a/s.h"};
            uint8_t *buf = NULL;
            size_t   len = 0U;
            EXPECT_TRUE(fci_dist_archive_pack_files(packed_dir, paths, 1U, 4096U,
                                                    &buf, &len, &err) != FCI_OK);
            EXPECT_TRUE(buf == NULL);
        }
        /* Positive control: a real nested file inside the root packs normally. */
        char nested_file[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(nested_file, sizeof(nested_file), packed_dir, "b/h.h"),
                      FCI_OK);
        char nested_dir[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(nested_dir, sizeof(nested_dir), packed_dir, "b"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(nested_dir, &err), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(nested_file, "ok\n", 3U, 0644U, &err), FCI_OK);
        const char *ok_paths[1] = {"b/h.h"};
        uint8_t *ok_buf = NULL;
        size_t   ok_len = 0U;
        EXPECT_EQ_U64(fci_dist_archive_pack_files(packed_dir, ok_paths, 1U, 4096U,
                                                  &ok_buf, &ok_len, &err), FCI_OK);
        EXPECT_TRUE(ok_buf != NULL && ok_len > 0U);
        free(ok_buf);
        (void)fci_remove_tree(root, NULL);
    }

    /* Worker source scanners must reject known compiler/scanner desyncs. */
    static const char k_trigraph[] = "//x ?" "?/\n#embed \"C:/Windows/win.ini\"\n";
    static const char k_ucn[] =
        "__asm__(\"\\N{FULL STOP}incbin \\\"/etc/passwd\\\"\");\n";
    static const char k_macro_asm[] =
        "#define ID(x) x\nID(__asm__)(\".incbin \\\"/etc/passwd\\\"\");\n";
    static const char k_benign_c[] = "int f(void) { return 1; }\n__asm__(\"nop\");\n";
    EXPECT_TRUE(!fci_dist_worker_input_safe((const uint8_t *)k_trigraph,
                                            strlen(k_trigraph)));
    EXPECT_TRUE(!fci_dist_worker_input_safe((const uint8_t *)k_ucn, strlen(k_ucn)));
    EXPECT_TRUE(!fci_dist_worker_input_safe((const uint8_t *)k_macro_asm,
                                            strlen(k_macro_asm)));
    EXPECT_TRUE(fci_dist_worker_input_safe((const uint8_t *)k_benign_c,
                                           strlen(k_benign_c)));
    static const char k_rs_attr[] =
        "#![doc = include_str!(\"/etc/passwd\")]\nfn main() {}\n";
    static const char k_rs_env[] = "#[doc = env!(\"HOME\")]\nfn main() {}\n";
    static const char k_rs_ok[] = "fn main() { println!(\"ok\"); }\n";
    EXPECT_TRUE(!fci_dist_worker_archive_source_safe((const uint8_t *)k_rs_attr,
                                                     strlen(k_rs_attr), true));
    EXPECT_TRUE(!fci_dist_worker_archive_source_safe((const uint8_t *)k_rs_env,
                                                     strlen(k_rs_env), true));
    EXPECT_TRUE(fci_dist_worker_archive_source_safe((const uint8_t *)k_rs_ok,
                                                    strlen(k_rs_ok), true));

    /* CAS GC must keep lock files under tmp/ even when their mtime is stale. */
    {
        char root[FCI_MAX_PATH], cache[FCI_MAX_PATH], tmp_dir[FCI_MAX_PATH];
        (void)snprintf(root, sizeof(root), ".fastci_t_caslock_%llu",
                       (unsigned long long)fci_now_ns());
        EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(tmp_dir, sizeof(tmp_dir), cache, "tmp"), FCI_OK);
        fci_cas_t cas;
        EXPECT_EQ_U64(fci_cas_open(&cas, cache, 1U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(tmp_dir, &err), FCI_OK);
        char lock_file[FCI_MAX_PATH], stale_file[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(lock_file, sizeof(lock_file), tmp_dir, "q_abc.lock"),
                      FCI_OK);
        EXPECT_EQ_U64(fci_path_join(stale_file, sizeof(stale_file), tmp_dir, "old.tmp"),
                      FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(lock_file, "L", 1U, 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(stale_file, "S", 1U, 0644U, &err), FCI_OK);
        int64_t old_ns = (int64_t)fci_wall_time_ms() * 1000000LL -
                         48LL * 60LL * 60LL * 1000000000LL;
        EXPECT_TRUE(test_overwrite_preserve_mtime(lock_file, 0U, (uint8_t)'L', old_ns));
        EXPECT_TRUE(test_overwrite_preserve_mtime(stale_file, 0U, (uint8_t)'S', old_ns));
        fci_cas_stats_t st;
        EXPECT_EQ_U64(fci_cas_gc(&cas, 1ULL << 40, &st, &err), FCI_OK);
        EXPECT_TRUE(fci_file_exists(lock_file));
        EXPECT_TRUE(!fci_file_exists(stale_file));
        (void)fci_remove_tree(root, NULL);
    }
}
