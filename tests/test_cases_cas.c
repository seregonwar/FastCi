/* FastCi - Test module: cas. */
#include "test_support.h"

void test_cas_roundtrip_and_gc(void) {
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH], cdir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_cas_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 2U, &err), FCI_OK);

    char f1[FCI_MAX_PATH], f2[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(f1, sizeof(f1), ws, "out/a/hello.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(f2, sizeof(f2), ws, "out/b/hello.txt"), FCI_OK);

    const char *body1 = "artifact-one-payload-repeated-repeated-repeated";
    const char *body2 = "artifact-two-different-subdirectory-same-basename";
    EXPECT_EQ_U64(fci_write_file_atomic(f1, body1, strlen(body1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(f2, body2, strlen(body2), 0644U, &err), FCI_OK);

    fci_digest_t key;
    fci_blake3("action-key-1", 12U, &key);

    const char *outs[2] = {"out/a/hello.txt", "out/b/hello.txt"};
    uint64_t arch_bytes = 0;
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "build-job", ws, outs, 2U, 0, 123456ULL,
                              "stdout-ok", 9U, "", 0U, &arch_bytes, &err), FCI_OK);
    EXPECT_TRUE(arch_bytes > 0);

    /* Wipe workspace outputs completely */
    char out_dir[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(out_dir, sizeof(out_dir), ws, "out"), FCI_OK);
    EXPECT_EQ_U64(fci_remove_tree(out_dir, &err), FCI_OK);
    EXPECT_TRUE(!fci_file_exists(f1));
    EXPECT_TRUE(!fci_file_exists(f2));

    /* Restore from CAS */
    fci_cas_restore_t rest;
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(rest.hit);
    EXPECT_EQ_U64(rest.exit_code, 0);
    EXPECT_EQ_U64(rest.unpacked_files, 2U);
    EXPECT_STREQ(rest.stdout_buf, "stdout-ok");
    fci_cas_restore_free(&rest);

    /* Verify exact restored contents at exact relative paths */
    uint8_t *rd1 = NULL, *rd2 = NULL;
    size_t   rl1 = 0, rl2 = 0;
    EXPECT_EQ_U64(fci_read_file(f1, 1024U, &rd1, &rl1, &err), FCI_OK);
    EXPECT_EQ_U64(fci_read_file(f2, 1024U, &rd2, &rl2, &err), FCI_OK);
    EXPECT_EQ_U64(rl1, strlen(body1));
    EXPECT_EQ_U64(rl2, strlen(body2));
    EXPECT_TRUE(memcmp(rd1, body1, rl1) == 0);
    EXPECT_TRUE(memcmp(rd2, body2, rl2) == 0);
    free(rd1);
    free(rd2);

    /* Tampering with .slz archive must cause BLAKE3 verification to treat entry as miss
     * and quarantine both metadata and archive. */
    char hex[65];
    char obj_path[FCI_MAX_PATH + 128U];
    char meta_path[FCI_MAX_PATH + 128U];
    fci_digest_to_hex(&key, hex);
    (void)snprintf(obj_path, sizeof(obj_path), "%s/objects/%.2s/%s.slz", cdir, hex, hex);
    (void)snprintf(meta_path, sizeof(meta_path), "%s/meta/%.2s/%s.json", cdir, hex, hex);
    EXPECT_EQ_U64(fci_write_file_atomic(obj_path, "CORRUPT", 7U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(!rest.hit);
    fci_cas_restore_free(&rest);
    EXPECT_TRUE(!fci_file_exists(obj_path));
    EXPECT_TRUE(!fci_file_exists(meta_path));
    fci_cas_stats_t qst;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &qst, &err), FCI_OK);
    EXPECT_EQ_U64(qst.quarantined_entries, 1U);
    EXPECT_TRUE(qst.quarantined_bytes > 0U);

    /* LRU GC with 0 byte budget evicts everything. Stale tmp staging files are
     * also reclaimed; fresh in-flight temp files are preserved. */
    char tmp_stale[FCI_MAX_PATH], tmp_fresh[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(tmp_stale, sizeof(tmp_stale), cdir, "tmp/stale.part"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(tmp_fresh, sizeof(tmp_fresh), cdir, "tmp/fresh.part"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(tmp_stale, "XXXX", 4U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(tmp_fresh, "YYYY", 4U, 0644U, &err), FCI_OK);
    int64_t old_mtime_ms = fci_wall_time_ms() - 48LL * 60LL * 60LL * 1000LL;
    EXPECT_TRUE(test_overwrite_preserve_mtime(tmp_stale, 0U, (uint8_t)'X',
                                              old_mtime_ms * 1000000LL));
    fci_cas_stats_t gs;
    EXPECT_EQ_U64(fci_cas_gc(&cas, 0ULL, &gs, &err), FCI_OK);
    EXPECT_EQ_U64(gs.evicted_entries, 0U);
    EXPECT_EQ_U64(gs.entry_count, 0U);
    EXPECT_EQ_U64(gs.quarantined_entries, 1U);
    EXPECT_TRUE(!fci_file_exists(tmp_stale));
    EXPECT_TRUE(fci_file_exists(tmp_fresh));

    /* Orphaned archive staging files under objects/ are also reclaimed, but
     * only when older than a day (an active put must never be touched). */
    char obj_stale[FCI_MAX_PATH], obj_fresh[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(obj_stale, sizeof(obj_stale), cdir,
                                "objects/aa/dead.tmp.1.1"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj_fresh, sizeof(obj_fresh), cdir,
                                "objects/aa/live.tmp.2.2"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(obj_stale, "ZZZZ", 4U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(obj_fresh, "WWWW", 4U, 0644U, &err), FCI_OK);
    EXPECT_TRUE(test_overwrite_preserve_mtime(obj_stale, 0U, (uint8_t)'Z',
                                              old_mtime_ms * 1000000LL));
    EXPECT_EQ_U64(fci_cas_gc(&cas, 0ULL, &gs, &err), FCI_OK);
    EXPECT_TRUE(!fci_file_exists(obj_stale));
    EXPECT_TRUE(fci_file_exists(obj_fresh));

    /* Atomic temp files in meta/ and blobs/ (fci_write_file_atomic /
     * fci_copy_file) can be orphaned by a crash too. They must be reclaimed
     * after a day, while fresh in-flight temps are preserved. */
    char meta_stale[FCI_MAX_PATH], meta_fresh[FCI_MAX_PATH];
    char blob_stale[FCI_MAX_PATH], blob_fresh[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(meta_stale, sizeof(meta_stale), cdir,
                                "meta/bb/dead.tmp.5.5"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(meta_fresh, sizeof(meta_fresh), cdir,
                                "meta/bb/live.tmp.6.6"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(blob_stale, sizeof(blob_stale), cdir,
                                "blobs/bb/dead.tmp.7.7"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(blob_fresh, sizeof(blob_fresh), cdir,
                                "blobs/bb/live.tmp.8.8"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(meta_stale, "MMMM", 4U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(meta_fresh, "NNNN", 4U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(blob_stale, "OOOO", 4U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(blob_fresh, "PPPP", 4U, 0644U, &err), FCI_OK);
    EXPECT_TRUE(test_overwrite_preserve_mtime(meta_stale, 0U, (uint8_t)'M',
                                              old_mtime_ms * 1000000LL));
    EXPECT_TRUE(test_overwrite_preserve_mtime(blob_stale, 0U, (uint8_t)'O',
                                              old_mtime_ms * 1000000LL));
    EXPECT_EQ_U64(fci_cas_gc(&cas, 1ULL << 30, &gs, &err), FCI_OK);
    EXPECT_TRUE(!fci_file_exists(meta_stale));
    EXPECT_TRUE(fci_file_exists(meta_fresh));
    EXPECT_TRUE(!fci_file_exists(blob_stale));
    EXPECT_TRUE(fci_file_exists(blob_fresh));

    /* A crash between publishing objects/<shard>/<hex>.slz and writing
     * meta/<shard>/<hex>.json leaves an orphan archive that the LRU scan
     * never visits. Stale orphans must be reclaimed; a fresh orphan (a put
     * still in its publish window) and an object whose metadata exists must
     * survive even when old. */
    char orphan_stale[FCI_MAX_PATH], orphan_fresh[FCI_MAX_PATH];
    char paired_obj[FCI_MAX_PATH], paired_meta[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(orphan_stale, sizeof(orphan_stale), cdir,
                                "objects/cc/deadbeef.slz"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(orphan_fresh, sizeof(orphan_fresh), cdir,
                                "objects/cc/feedface.slz"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(paired_obj, sizeof(paired_obj), cdir,
                                "objects/cc/cafebabe.slz"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(paired_meta, sizeof(paired_meta), cdir,
                                "meta/cc/cafebabe.json"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(orphan_stale, "ORPHAN", 6U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(orphan_fresh, "FLIGHT", 6U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(paired_obj, "PAIRED", 6U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(paired_meta, "{}", 2U, 0644U, &err), FCI_OK);
    EXPECT_TRUE(test_overwrite_preserve_mtime(orphan_stale, 0U, (uint8_t)'O',
                                              old_mtime_ms * 1000000LL));
    EXPECT_TRUE(test_overwrite_preserve_mtime(paired_obj, 0U, (uint8_t)'P',
                                              old_mtime_ms * 1000000LL));
    EXPECT_EQ_U64(fci_cas_gc(&cas, 1ULL << 30, &gs, &err), FCI_OK);
    EXPECT_TRUE(!fci_file_exists(orphan_stale));
    EXPECT_TRUE(fci_file_exists(orphan_fresh));
    EXPECT_TRUE(fci_file_exists(paired_obj));
    EXPECT_TRUE(fci_file_exists(paired_meta));

    (void)fci_remove_tree(root, NULL);
}
/* Local CAS action metadata schema 1: all 11 fields required with exact JSON
 * types, closed object, valid archive digest/base64 and truncation/size
 * bounds. Any mismatch is a clean miss with no partial restore. */
void test_cas_metadata_schema_contract(void) {
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH], cdir[FCI_MAX_PATH], out[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_casmeta_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out, sizeof(out), ws, "out/artifact.txt"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 1U, &err), FCI_OK);
    const char *body = "schema-contract-artifact\n";
    EXPECT_EQ_U64(fci_write_file_atomic(out, body, strlen(body), 0644U, &err), FCI_OK);

    fci_digest_t key;
    fci_blake3("cas-schema-contract-key", 23U, &key);
    const char *outs[1] = {"out/artifact.txt"};
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "contract-job", ws, outs, 1U, 7, 42ULL,
                              "contract-stdout", 15U, "contract-stderr", 15U,
                              NULL, &err), FCI_OK);

    char hex[65], meta_path[FCI_MAX_PATH], fn[80], shard[3];
    fci_digest_to_hex(&key, hex);
    shard[0] = hex[0];
    shard[1] = hex[1];
    shard[2] = '\0';
    (void)snprintf(fn, sizeof(fn), "%s.json", hex);
    EXPECT_EQ_U64(fci_path_join(meta_path, sizeof(meta_path), cdir, "meta"), FCI_OK);
    {
        char tmp[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(tmp, sizeof(tmp), meta_path, shard), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(meta_path, sizeof(meta_path), tmp, fn), FCI_OK);
    }

    uint8_t *raw = NULL;
    size_t   raw_len = 0U;
    EXPECT_EQ_U64(fci_read_file(meta_path, 4U * 1024U * 1024U, &raw, &raw_len, &err), FCI_OK);
    EXPECT_TRUE(raw != NULL && raw_len > 0U);
    char *orig = test_dup_text((const char *)raw, raw_len);
    free(raw);
    EXPECT_TRUE(orig != NULL);
    if (orig == NULL) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    /* Valid schema 1 restores fully. */
    (void)fci_remove_file(out);
    fci_cas_restore_t rest;
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(rest.hit && rest.exit_code == 7 && rest.original_duration_ns == 42ULL &&
                rest.unpacked_files == 1U && rest.stdout_buf != NULL &&
                rest.stderr_buf != NULL);
    if (rest.stdout_buf != NULL) {
        EXPECT_EQ_U64(strlen(rest.stdout_buf), 15U);
        EXPECT_STREQ(rest.stdout_buf, "contract-stdout");
    }
    if (rest.stderr_buf != NULL) {
        EXPECT_EQ_U64(strlen(rest.stderr_buf), 15U);
        EXPECT_STREQ(rest.stderr_buf, "contract-stderr");
    }
    fci_cas_restore_free(&rest);

    struct {
        const char *needle;
        const char *repl;
        const char *label;
    } replacements[] = {
        {"\"schema\":1", "\"schema\":2", "future schema"},
        {"\"schema\":1", "\"schema\":0", "old schema"},
        {"\"schema\":1", "\"schema\":\"1\"", "schema wrong type"},
        {"\"schema\":1", "\"schema\":1,\"future_field\":true", "unknown future field"},
        {"\"job_id\":\"contract-job\"", "\"renamed_job_id\":\"contract-job\"", "missing job_id"},
        {"\"exit_code\":7", "\"exit_code\":\"7\"", "exit_code wrong type"},
        {"\"duration_ns\":42", "\"duration_ns\":-1", "negative duration"},
        {"\"has_archive\":true", "\"has_archive\":\"true\"", "has_archive wrong type"},
        {"\"archive_blake3\":\"", "\"archive_blake3\":\"ZZ", "archive_blake3 bad length"}
    };
    for (size_t i = 0U; i < sizeof(replacements) / sizeof(replacements[0]); ++i) {
        size_t mlen = 0U;
        char  *mut = test_replace_text(orig, replacements[i].needle,
                                       replacements[i].repl, &mlen);
        EXPECT_TRUE(mut != NULL);
        if (mut != NULL) {
            bool rejected = test_cas_meta_rejected(&cas, &key, meta_path, ws, out,
                                                   mut, mlen);
            if (!rejected) {
                fprintf(stderr, "CAS meta mutation '%s' was not rejected\n",
                        replacements[i].label);
            }
            EXPECT_TRUE(rejected);
            free(mut);
        }
    }

    /* Invalid hex character in archive_blake3 (same length). */
    {
        char *mut = test_dup_text(orig, strlen(orig));
        EXPECT_TRUE(mut != NULL);
        char *p = strstr(mut, "\"archive_blake3\":\"");
        EXPECT_TRUE(p != NULL);
        if (p != NULL) {
            p += strlen("\"archive_blake3\":\"");
            p[0] = 'g'; /* invalid lowercase hex digit */
        }
        EXPECT_TRUE(test_cas_meta_rejected(&cas, &key, meta_path, ws, out,
                                           mut, strlen(mut)));
        free(mut);
    }

    /* Invalid base64 character in stdout_b64 (same length). */
    {
        char *mut = test_dup_text(orig, strlen(orig));
        EXPECT_TRUE(mut != NULL);
        char *p = strstr(mut, "\"stdout_b64\":\"");
        EXPECT_TRUE(p != NULL);
        if (p != NULL) {
            p += strlen("\"stdout_b64\":\"");
            p[0] = '!';
        }
        EXPECT_TRUE(test_cas_meta_rejected(&cas, &key, meta_path, ws, out,
                                           mut, strlen(mut)));
        free(mut);
    }

    /* Truncated JSON document. */
    {
        char *mut = test_dup_text(orig, raw_len / 2U);
        EXPECT_TRUE(mut != NULL);
        EXPECT_TRUE(test_cas_meta_rejected(&cas, &key, meta_path, ws, out,
                                           mut, raw_len / 2U));
        free(mut);
    }

    /* Oversized metadata file (> 4 MiB read cap) is a clean miss. */
    {
        size_t big_len = 4U * 1024U * 1024U + 1U;
        char  *big = (char *)malloc(big_len);
        EXPECT_TRUE(big != NULL);
        if (big != NULL) {
            memset(big, ' ', big_len);
            EXPECT_TRUE(test_cas_meta_rejected(&cas, &key, meta_path, ws, out,
                                               big, big_len));
            free(big);
        }
    }

    /* No-archive metadata contract: has_archive=false requires empty digest. */
    fci_digest_t key2;
    fci_blake3("cas-schema-noarchive-key", 24U, &key2);
    EXPECT_EQ_U64(fci_cas_put(&cas, &key2, "contract-noarch", ws, NULL, 0U, 3, 5ULL,
                              "no-out", 6U, "no-err", 6U, NULL, &err), FCI_OK);
    char hex2[65], meta2[FCI_MAX_PATH], fn2[80], shard2[3];
    fci_digest_to_hex(&key2, hex2);
    shard2[0] = hex2[0];
    shard2[1] = hex2[1];
    shard2[2] = '\0';
    (void)snprintf(fn2, sizeof(fn2), "%s.json", hex2);
    {
        char tmp[FCI_MAX_PATH], tmp2[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(tmp, sizeof(tmp), cdir, "meta"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(tmp2, sizeof(tmp2), tmp, shard2), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(meta2, sizeof(meta2), tmp2, fn2), FCI_OK);
    }
    uint8_t *raw2 = NULL;
    size_t   raw2_len = 0U;
    EXPECT_EQ_U64(fci_read_file(meta2, 4U * 1024U * 1024U, &raw2, &raw2_len, &err), FCI_OK);
    char *orig2 = test_dup_text((const char *)raw2, raw2_len);
    free(raw2);
    EXPECT_TRUE(orig2 != NULL);
    if (orig2 != NULL) {
        fci_cas_restore_t r2;
        memset(&r2, 0, sizeof(r2));
        EXPECT_EQ_U64(fci_cas_get(&cas, &key2, ws, &r2, &err), FCI_OK);
        EXPECT_TRUE(r2.hit && r2.exit_code == 3 && r2.stdout_buf != NULL &&
                    r2.stderr_buf != NULL && r2.unpacked_files == 0U);
        fci_cas_restore_free(&r2);

        size_t mlen = 0U;
        char *mut = test_replace_text(orig2, "\"archive_blake3\":\"\"",
                                      "\"archive_blake3\":\"0000000000000000000000000000000000000000000000000000000000000000\"",
                                      &mlen);
        EXPECT_TRUE(mut != NULL);
        if (mut != NULL) {
            EXPECT_TRUE(test_cas_meta_rejected(&cas, &key2, meta2, ws, NULL, mut, mlen));
            free(mut);
        }
        mut = test_replace_text(orig2, "\"archive_bytes\":0", "\"archive_bytes\":false",
                                &mlen);
        EXPECT_TRUE(mut != NULL);
        if (mut != NULL) {
            EXPECT_TRUE(test_cas_meta_rejected(&cas, &key2, meta2, ws, NULL, mut, mlen));
            free(mut);
        }
        mut = test_replace_text(orig2, "\"archive_bytes\":0", "\"archive_bytes\":5",
                                &mlen);
        EXPECT_TRUE(mut != NULL);
        if (mut != NULL) {
            EXPECT_TRUE(test_cas_meta_rejected(&cas, &key2, meta2, ws, NULL, mut, mlen));
            free(mut);
        }
        mut = test_replace_text(orig2, "\"logical_bytes\":0", "\"logical_bytes\":9",
                                &mlen);
        EXPECT_TRUE(mut != NULL);
        if (mut != NULL) {
            EXPECT_TRUE(test_cas_meta_rejected(&cas, &key2, meta2, ws, NULL, mut, mlen));
            free(mut);
        }
        mut = test_replace_text(orig2, "\"logical_bytes\":0", "\"logical_bytes\":\"0\"",
                                &mlen);
        EXPECT_TRUE(mut != NULL);
        if (mut != NULL) {
            EXPECT_TRUE(test_cas_meta_rejected(&cas, &key2, meta2, ws, NULL, mut, mlen));
            free(mut);
        }
    }
    free(orig2);

    /* Quarantine removed the corrupt entry during mutation checks; recreate
     * the declared output and a fresh valid put self-heals and restores. */
    EXPECT_EQ_U64(fci_mkdir_p(ws, &err), FCI_OK);
    {
        char outdir[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(outdir, sizeof(outdir), ws, "out"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(outdir, &err), FCI_OK);
    }
    EXPECT_EQ_U64(fci_write_file_atomic(out, body, strlen(body), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "contract-job", ws, outs, 1U, 7, 42ULL,
                              "contract-stdout", 15U, "contract-stderr", 15U,
                              NULL, &err), FCI_OK);
    (void)fci_remove_file(out);
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(rest.hit && rest.exit_code == 7);
    fci_cas_restore_free(&rest);
    uint8_t *back = NULL;
    size_t   back_len = 0U;
    EXPECT_EQ_U64(fci_read_file(out, 1024U, &back, &back_len, &err), FCI_OK);
    EXPECT_TRUE(back != NULL && back_len == strlen(body) &&
                memcmp(back, body, back_len) == 0);
    free(back);

    free(orig);
    (void)fci_remove_tree(root, NULL);
}
void test_cas_concurrent_same_key(void) {
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH], cdir[FCI_MAX_PATH], out[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_caskey_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out, sizeof(out), ws, "out/artifact.bin"), FCI_OK);

    enum { PUTS = 8, BODY = 65536 };
    uint8_t *body = (uint8_t *)malloc(BODY);
    EXPECT_TRUE(body != NULL);
    if (body == NULL) return;
    for (size_t i = 0; i < BODY; ++i) {
        body[i] = (uint8_t)((i * 131U + 7U) & 0xFFU);
    }
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(out, body, BODY, 0644U, &err), FCI_OK);

    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 2U, &err), FCI_OK);
    fci_digest_t key;
    fci_blake3("shared-action-key", 17U, &key);

    cas_same_key_worker_t args[PUTS];
    fci_thread_t         *threads[PUTS];
    memset(args, 0, sizeof(args));
    memset(threads, 0, sizeof(threads));
    for (unsigned i = 0U; i < PUTS; ++i) {
        args[i].cas     = &cas;
        args[i].key     = &key;
        args[i].ws      = ws;
        args[i].out_rel = "out/artifact.bin";
        threads[i]      = fci_thread_create(cas_same_key_worker, &args[i]);
        EXPECT_TRUE(threads[i] != NULL);
    }
    for (unsigned i = 0U; i < PUTS; ++i) {
        fci_thread_join(threads[i]);
        EXPECT_TRUE(args[i].ok);
    }

    EXPECT_EQ_U64(fci_remove_tree(ws, &err), FCI_OK);
    fci_cas_restore_t rest;
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(rest.hit);
    EXPECT_EQ_U64(rest.unpacked_files, 1U);
    fci_cas_restore_free(&rest);

    uint8_t *got = NULL;
    size_t   glen = 0U;
    EXPECT_EQ_U64(fci_read_file(out, BODY + 1U, &got, &glen, &err), FCI_OK);
    EXPECT_EQ_U64(glen, BODY);
    EXPECT_TRUE(got != NULL && memcmp(got, body, BODY) == 0);
    free(got);
    free(body);
    (void)fci_remove_tree(root, NULL);
}
/* ---- 21. Phase 5: OS fast-paths, in-memory CAS blobs & dep_scan statcache integration ---- */
void test_os_cas_blob_mem_and_depscan_statcache(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], sc_path[FCI_MAX_PATH];
    char sub[FCI_MAX_PATH], src_f[FCI_MAX_PATH], dst_f[FCI_MAX_PATH], missing_dst[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_p5_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir,        sizeof(cdir),        root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(sc_path,     sizeof(sc_path),     root, "statcache.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(sub,         sizeof(sub),         root, "sub"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src_f,       sizeof(src_f),       root, "sub/exec.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dst_f,       sizeof(dst_f),       root, "restored/exec.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(missing_dst, sizeof(missing_dst), root, "never_created/out.bin"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(sub, &err), FCI_OK);
    /* Second fci_mkdir_p on existing directory exercises fast-path */
    EXPECT_EQ_U64(fci_mkdir_p(sub, &err), FCI_OK);
    EXPECT_TRUE(!fci_is_regular_file(sub));
    EXPECT_TRUE(!fci_is_regular_file(src_f));

    const char *bin_payload = "#!/bin/sh\necho fastci-restore-ok\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src_f, bin_payload, strlen(bin_payload), 0755U, &err), FCI_OK);
    EXPECT_TRUE(fci_is_regular_file(src_f));

    /* fci_restore_file on missing src must return FCI_ERR_NOTFOUND without creating dst parent */
    EXPECT_EQ_U64(fci_restore_file(missing_dst, missing_dst, &err), FCI_ERR_NOTFOUND);
    {
        char never_dir[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(never_dir, sizeof(never_dir), root, "never_created"), FCI_OK);
        EXPECT_TRUE(!fci_is_dir(never_dir));
    }

    /* fci_restore_file copies payload and preserves executable mode bit on POSIX */
    EXPECT_EQ_U64(fci_restore_file(src_f, dst_f, &err), FCI_OK);
    EXPECT_TRUE(fci_is_regular_file(dst_f));
    uint8_t *got = NULL;
    size_t   glen = 0;
    EXPECT_EQ_U64(fci_read_file(dst_f, 4096U, &got, &glen, &err), FCI_OK);
    EXPECT_EQ_U64(glen, strlen(bin_payload));
    EXPECT_TRUE(memcmp(got, bin_payload, glen) == 0);
    free(got);
#if !defined(FCI_OS_WINDOWS)
    {
        fci_stat_t dst_st;
        EXPECT_EQ_U64(fci_stat(dst_f, &dst_st), FCI_OK);
        EXPECT_TRUE((dst_st.mode & 0111U) != 0U);
    }
#endif

    /* In-memory CAS blob put/read (including 0-byte blob) */
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 1U, &err), FCI_OK);
    fci_digest_t bk, bk_empty;
    fci_blake3("blob-mem-key", 12U, &bk);
    fci_blake3("blob-empty-key", 14U, &bk_empty);

    bool hit = true;
    uint8_t *bdata = NULL;
    size_t   blen  = 99U;
    EXPECT_EQ_U64(fci_cas_read_blob(&cas, &bk, 4096U, &bdata, &blen, &hit, &err), FCI_OK);
    EXPECT_TRUE(!hit && bdata == NULL && blen == 0U);

    const char *stdout_msg = "compiler warning: unused variable\n";
    EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas, &bk, stdout_msg, strlen(stdout_msg), &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_read_blob(&cas, &bk, 4096U, &bdata, &blen, &hit, &err), FCI_OK);
    EXPECT_TRUE(hit && bdata != NULL && blen == strlen(stdout_msg));
    EXPECT_TRUE(memcmp(bdata, stdout_msg, blen) == 0);
    free(bdata);
    bdata = NULL;

    EXPECT_EQ_U64(fci_cas_put_blob_mem(&cas, &bk_empty, "", 0U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_read_blob(&cas, &bk_empty, 4096U, &bdata, &blen, &hit, &err), FCI_OK);
    EXPECT_TRUE(hit && blen == 0U);
    free(bdata);
    bdata = NULL;

    /* dep_scan + statcache integration (FAST / SAMPLE / tamper + multi-line block comments) */
    char ws[FCI_MAX_PATH], c_main[FCI_MAX_PATH], c_hdr[FCI_MAX_PATH];
    char rs_main[FCI_MAX_PATH], rs_sub[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(ws,      sizeof(ws),      root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(c_main,  sizeof(c_main),  ws, "src/main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(c_hdr,   sizeof(c_hdr),   ws, "inc/defs.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rs_main, sizeof(rs_main), ws, "rs/lib.rs"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rs_sub,  sizeof(rs_sub),  ws, "rs/util.rs"), FCI_OK);

    const char *c_src =
        "/* multi-line block\n"
        "   #include \"fake1.h\"\n"
        "*/ /* immediate second block\n"
        "#include \"fake2.h\"\n"
        "*/\n"
        "#include \"defs.h\"\n"
        "int f(void) { return DEF_VAL; }\n";
    const char *h_src = "#define DEF_VAL 1001\n";
    const char *r_src =
        "/* block\nmod fake_mod;\n*/\n"
        "pub mod util; // inline comment\n"
        "pub fn clean_line_no_slash() -> i32 { 42 }\n";
    const char *r_sub = "pub fn helper() -> i32 { 7 }\n";

    EXPECT_EQ_U64(fci_write_file_atomic(c_main,  c_src, strlen(c_src), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(c_hdr,   h_src, strlen(h_src), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(rs_main, r_src, strlen(r_src), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(rs_sub,  r_sub, strlen(r_sub), 0644U, &err), FCI_OK);

    fci_stat_t hdr_st_orig;
    EXPECT_EQ_U64(fci_stat(c_hdr, &hdr_st_orig), FCI_OK);

    fci_statcache_t *sc = fci_statcache_open(sc_path);
    EXPECT_TRUE(sc != NULL);
    fci_statcache_set_verify(sc, FCI_STATCACHE_SAMPLE);

    const char *c_entries[1] = {"src/main.c"};
    const char *c_idirs[1]   = {"inc"};
    fci_dep_scan_result_t dr1, dr2, dr3, dr4;

    /* Scan 1: cold misses populate statcache */
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_C, ws, c_entries, 1U, c_idirs, 1U, sc, false, &dr1, &err), FCI_OK);
    EXPECT_EQ_U64(dr1.files_scanned, 2U);
    fci_statcache_stats_t scs;
    fci_statcache_stats(sc, &scs);
    EXPECT_EQ_U64(scs.misses, 2U);
    EXPECT_EQ_U64(scs.hits, 0U);
    EXPECT_EQ_U64(scs.entries, 2U);

    /* Scan 2: warm SAMPLE verified hits without re-hashing BLAKE3 */
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_C, ws, c_entries, 1U, c_idirs, 1U, sc, false, &dr2, &err), FCI_OK);
    EXPECT_TRUE(fci_digest_eq(&dr1.combined_digest, &dr2.combined_digest));
    fci_statcache_stats(sc, &scs);
    EXPECT_EQ_U64(scs.hits, 2U);
    EXPECT_EQ_U64(scs.verified_hits, 2U);

    /* Mutate header in-place preserving exact size & mtime -> SAMPLE MUST detect tamper! */
    uint64_t misses_before = scs.misses;
    EXPECT_TRUE(test_overwrite_preserve_mtime(c_hdr, 19U, '9', hdr_st_orig.mtime_ns));
    fci_stat_t hdr_st_after;
    EXPECT_EQ_U64(fci_stat(c_hdr, &hdr_st_after), FCI_OK);
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_C, ws, c_entries, 1U, c_idirs, 1U, sc, false, &dr3, &err), FCI_OK);
    EXPECT_TRUE(!fci_digest_eq(&dr1.combined_digest, &dr3.combined_digest));
    fci_statcache_stats(sc, &scs);
    if (hdr_st_after.mtime_ns == hdr_st_orig.mtime_ns) {
        EXPECT_TRUE(scs.tamper_detected >= 1U);
    } else {
        /* Some filesystems (e.g. WSL's /mnt drives) cannot restore the exact mtime: the edit
         * is then an ordinary metadata miss, which must still be re-hashed. */
        EXPECT_TRUE(scs.misses > misses_before);
    }

    /* Switch to FAST mode -> immediate hits on both files */
    fci_statcache_set_verify(sc, FCI_STATCACHE_FAST);
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_C, ws, c_entries, 1U, c_idirs, 1U, sc, false, &dr4, &err), FCI_OK);
    EXPECT_TRUE(fci_digest_eq(&dr3.combined_digest, &dr4.combined_digest));
    fci_statcache_stats(sc, &scs);
    EXPECT_EQ_U64(scs.hits, 5U); /* 2 from scan2 + 1 clean file from scan3 + 2 from scan4 */

    /* Rust scanner with block comments + inline // + comment-free lines */
    const char *rs_entries[1] = {"rs/lib.rs"};
    fci_dep_scan_result_t rdr;
    EXPECT_EQ_U64(fci_dep_scan(FCI_LANG_RUST, ws, rs_entries, 1U, NULL, 0U, sc, false, &rdr, &err), FCI_OK);
    EXPECT_EQ_U64(rdr.files_scanned, 2U);

    fci_dep_scan_result_free(&dr1);
    fci_dep_scan_result_free(&dr2);
    fci_dep_scan_result_free(&dr3);
    fci_dep_scan_result_free(&dr4);
    fci_dep_scan_result_free(&rdr);
    fci_statcache_close(sc);
    (void)fci_remove_tree(root, NULL);
}
/* #120 bug #9: CAS GC preserves fresh staging files and accounts reclaimed_bytes accurately */
void test_cas_gc_staging_and_reclaimed_bytes(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], ws[FCI_MAX_PATH], outf[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_gc120_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(outf, sizeof(outf), ws, "a.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(ws, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 1U, &err), FCI_OK);

    uint8_t data[4096];
    for (size_t k = 0U; k < sizeof(data); ++k) {
        data[k] = (uint8_t)(k & 0xFFU);
    }
    EXPECT_EQ_U64(fci_write_file_atomic(outf, data, sizeof(data), 0644U, &err), FCI_OK);

    const char *outs[1] = {"a.bin"};
    fci_digest_t k1, k2;
    fci_blake3("gc120_k1", 8U, &k1);
    fci_blake3("gc120_k2", 8U, &k2);
    EXPECT_EQ_U64(fci_cas_put(&cas, &k1, "j1", ws, outs, 1U, 0, 1ULL, "", 0U, "", 0U, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put(&cas, &k2, "j2", ws, outs, 1U, 0, 1ULL, "", 0U, "", 0U, NULL, &err), FCI_OK);

    /* Fresh staging files (.tmp., .cp., .part) must NOT be evicted or counted as CAS entries */
    char st_tmp[FCI_MAX_PATH], st_cp[FCI_MAX_PATH], st_part[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(st_tmp, sizeof(st_tmp), cdir, "blobs/00/active.tmp.123"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(st_cp, sizeof(st_cp), cdir, "blobs/00/active.cp.123"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(st_part, sizeof(st_part), cdir, "meta/00/active.part"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(st_tmp, "stage1", 6U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(st_cp, "stage2", 6U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(st_part, "stage3", 6U, 0644U, &err), FCI_OK);

    fci_cas_stats_t before, gc1, gc2;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &before, &err), FCI_OK);
    EXPECT_EQ_U64(before.entry_count, 2U);

    EXPECT_EQ_U64(fci_cas_gc(&cas, 1U, &gc1, &err), FCI_OK);
    EXPECT_EQ_U64(gc1.evicted_entries, 2U);
    EXPECT_EQ_U64(gc1.reclaimed_bytes, before.total_meta_bytes + before.total_archive_bytes);
    EXPECT_TRUE(fci_file_exists(st_tmp));
    EXPECT_TRUE(fci_file_exists(st_cp));
    EXPECT_TRUE(fci_file_exists(st_part));

    /* Second GC pass over empty CAS must report 0 evicted and 0 reclaimed */
    EXPECT_EQ_U64(fci_cas_gc(&cas, 1U, &gc2, &err), FCI_OK);
    EXPECT_EQ_U64(gc2.evicted_entries, 0U);
    EXPECT_EQ_U64(gc2.reclaimed_bytes, 0U);

    (void)fci_remove_tree(root, NULL);
}
void test_cas_quarantine_corrupt_archive_and_self_heal(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], ws[FCI_MAX_PATH], out[FCI_MAX_PATH];
    char out_dir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_qarch_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out, sizeof(out), ws, "out/a.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_dir, sizeof(out_dir), ws, "out"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 2U, &err), FCI_OK);

    const char *body_v1 = "quarantine-archive-v1-payload";
    EXPECT_EQ_U64(fci_write_file_atomic(out, body_v1, strlen(body_v1), 0644U, &err), FCI_OK);
    const char *key_text = "quarantine-archive-key";
    fci_digest_t key;
    fci_blake3(key_text, strlen(key_text), &key);
    const char *outs[1] = {"out/a.txt"};
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "job", ws, outs, 1U, 0, 100ULL,
                              "stdout-v1", 9U, "", 0U, NULL, &err), FCI_OK);

    char obj_path[FCI_MAX_PATH + 128U];
    char meta_path[FCI_MAX_PATH + 128U];
    test_cas_active_paths(cdir, &key, obj_path, sizeof(obj_path),
                          meta_path, sizeof(meta_path));
    EXPECT_TRUE(fci_is_regular_file(obj_path));
    EXPECT_TRUE(fci_is_regular_file(meta_path));

    fci_cas_stats_t before;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &before, &err), FCI_OK);
    EXPECT_EQ_U64(before.entry_count, 1U);
    EXPECT_EQ_U64(before.quarantined_entries, 0U);
    EXPECT_EQ_U64(before.quarantined_bytes, 0U);

    /* Corrupt the .slz archive (BLAKE3 mismatch) and remove workspace outputs. */
    EXPECT_EQ_U64(fci_write_file_atomic(obj_path, "CORRUPT", 7U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_tree(out_dir, &err), FCI_OK);
    fci_cas_restore_t rest;
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(!rest.hit);
    fci_cas_restore_free(&rest);
    EXPECT_TRUE(!fci_file_exists(out));
    EXPECT_TRUE(!fci_file_exists(obj_path));
    EXPECT_TRUE(!fci_file_exists(meta_path));

    fci_cas_stats_t after;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &after, &err), FCI_OK);
    EXPECT_EQ_U64(after.entry_count, 0U);
    EXPECT_EQ_U64(after.quarantined_entries, before.quarantined_entries + 1U);
    EXPECT_TRUE(after.quarantined_bytes > before.quarantined_bytes);
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "archive.slz", "CORRUPT"));
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "meta.json", "\"schema\""));
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "reason.txt", "archive_blake3_mismatch"));
    size_t qfiles = test_quarantine_file_count(cdir);
    EXPECT_TRUE(qfiles >= 3U);

    /* Self-heal: a subsequent valid put with the same key must hit cleanly. */
    const char *body_v2 = "quarantine-archive-healed-v2";
    EXPECT_EQ_U64(fci_write_file_atomic(out, body_v2, strlen(body_v2), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "job2", ws, outs, 1U, 0, 200ULL,
                              "stdout-v2", 9U, "err-v2", 6U, NULL, &err), FCI_OK);
    EXPECT_TRUE(fci_is_regular_file(obj_path));
    EXPECT_TRUE(fci_is_regular_file(meta_path));
    EXPECT_EQ_U64(fci_remove_tree(out_dir, &err), FCI_OK);

    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(rest.hit);
    EXPECT_EQ_U64(rest.unpacked_files, 1U);
    EXPECT_STREQ(rest.stdout_buf, "stdout-v2");
    EXPECT_STREQ(rest.stderr_buf, "err-v2");
    fci_cas_restore_free(&rest);

    uint8_t *got = NULL;
    size_t   glen = 0U;
    EXPECT_EQ_U64(fci_read_file(out, 1024U, &got, &glen, &err), FCI_OK);
    EXPECT_EQ_U64(glen, strlen(body_v2));
    EXPECT_TRUE(got != NULL && memcmp(got, body_v2, strlen(body_v2)) == 0);
    free(got);

    fci_cas_stats_t healed;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &healed, &err), FCI_OK);
    EXPECT_EQ_U64(healed.entry_count, 1U);
    EXPECT_EQ_U64(healed.quarantined_entries, after.quarantined_entries);
    (void)fci_remove_tree(root, NULL);
}
void test_cas_quarantine_corrupt_metadata_and_mismatch(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], ws[FCI_MAX_PATH], out[FCI_MAX_PATH];
    char out_dir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_qmeta_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out, sizeof(out), ws, "out/a.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_dir, sizeof(out_dir), ws, "out"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 2U, &err), FCI_OK);

    const char *key_text = "quarantine-metadata-key";
    fci_digest_t key;
    fci_blake3(key_text, strlen(key_text), &key);
    const char *outs[1] = {"out/a.txt"};
    char obj_path[FCI_MAX_PATH + 128U];
    char meta_path[FCI_MAX_PATH + 128U];
    test_cas_active_paths(cdir, &key, obj_path, sizeof(obj_path),
                          meta_path, sizeof(meta_path));

    const char *body = "metadata-body-v1";
    EXPECT_EQ_U64(fci_write_file_atomic(out, body, strlen(body), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "job", ws, outs, 1U, 0, 10ULL,
                              "out-v1", 6U, "", 0U, NULL, &err), FCI_OK);
    fci_cas_stats_t st;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.quarantined_entries, 0U);

    /* 1. Invalid JSON metadata -> quarantine both files, clean miss. */
    const char *bad_json = "{ broken metadata";
    EXPECT_EQ_U64(fci_write_file_atomic(meta_path, bad_json, strlen(bad_json), 0644U, &err),
                  FCI_OK);
    fci_cas_restore_t rest;
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(!rest.hit);
    fci_cas_restore_free(&rest);
    EXPECT_TRUE(!fci_file_exists(meta_path));
    EXPECT_TRUE(!fci_file_exists(obj_path));
    EXPECT_EQ_U64(fci_cas_stats(&cas, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.quarantined_entries, 1U);
    EXPECT_EQ_U64(st.entry_count, 0U);
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "reason.txt", "metadata_json_invalid"));

    /* Heal after corrupt JSON. */
    const char *body2 = "metadata-body-v2";
    EXPECT_EQ_U64(fci_write_file_atomic(out, body2, strlen(body2), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "job2", ws, outs, 1U, 0, 20ULL,
                              "out-v2", 6U, "", 0U, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_tree(out_dir, &err), FCI_OK);
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(rest.hit && rest.unpacked_files == 1U);
    fci_cas_restore_free(&rest);

    /* 2. Valid JSON but unsupported schema -> quarantine. */
    char meta_buf[1024];
    char zero64[65];
    memset(zero64, '0', 64U);
    zero64[64] = '\0';
    size_t mlen = test_cas_make_meta_json(meta_buf, sizeof(meta_buf), 2, true, zero64);
    EXPECT_TRUE(mlen > 0U);
    EXPECT_EQ_U64(fci_write_file_atomic(meta_path, meta_buf, mlen, 0644U, &err), FCI_OK);
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(!rest.hit);
    fci_cas_restore_free(&rest);
    EXPECT_TRUE(!fci_file_exists(meta_path));
    EXPECT_TRUE(!fci_file_exists(obj_path));
    EXPECT_EQ_U64(fci_cas_stats(&cas, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.quarantined_entries, 2U);
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "reason.txt", "metadata_schema_invalid"));

    /* 3. Metadata/object mismatch: metadata expects archive but .slz is missing. */
    const char *body3 = "metadata-body-v3";
    EXPECT_EQ_U64(fci_write_file_atomic(out, body3, strlen(body3), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "job3", ws, outs, 1U, 0, 30ULL,
                              "out-v3", 6U, "", 0U, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(obj_path), FCI_OK);
    EXPECT_TRUE(!fci_file_exists(obj_path));
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(!rest.hit);
    fci_cas_restore_free(&rest);
    EXPECT_TRUE(!fci_file_exists(meta_path));
    EXPECT_EQ_U64(fci_cas_stats(&cas, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.quarantined_entries, 3U);
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "reason.txt", "archive_missing"));

    /* 4. Metadata/object mismatch: metadata says no archive but .slz exists. */
    const char *body4 = "metadata-body-v4";
    EXPECT_EQ_U64(fci_write_file_atomic(out, body4, strlen(body4), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "job4", ws, outs, 1U, 0, 40ULL,
                              "out-v4", 6U, "", 0U, NULL, &err), FCI_OK);
    mlen = test_cas_make_meta_json(meta_buf, sizeof(meta_buf), 1, false, "");
    EXPECT_TRUE(mlen > 0U);
    EXPECT_EQ_U64(fci_write_file_atomic(meta_path, meta_buf, mlen, 0644U, &err), FCI_OK);
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(!rest.hit);
    fci_cas_restore_free(&rest);
    EXPECT_TRUE(!fci_file_exists(meta_path));
    EXPECT_TRUE(!fci_file_exists(obj_path));
    EXPECT_EQ_U64(fci_cas_stats(&cas, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.quarantined_entries, 4U);
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "reason.txt", "archive_unexpected"));

    /* Final heal after all corruption modes. */
    const char *body5 = "metadata-body-healed";
    EXPECT_EQ_U64(fci_write_file_atomic(out, body5, strlen(body5), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "job5", ws, outs, 1U, 0, 50ULL,
                              "out-v5", 6U, "", 0U, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_tree(out_dir, &err), FCI_OK);
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(rest.hit && rest.unpacked_files == 1U);
    fci_cas_restore_free(&rest);
    uint8_t *got = NULL;
    size_t   glen = 0U;
    EXPECT_EQ_U64(fci_read_file(out, 1024U, &got, &glen, &err), FCI_OK);
    EXPECT_EQ_U64(glen, strlen(body5));
    EXPECT_TRUE(got != NULL && memcmp(got, body5, strlen(body5)) == 0);
    free(got);
    (void)fci_remove_tree(root, NULL);
}
void test_cas_quarantine_explicit_and_idempotent(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], ws[FCI_MAX_PATH], out[FCI_MAX_PATH];
    char out_dir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_qkey_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out, sizeof(out), ws, "out/a.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_dir, sizeof(out_dir), ws, "out"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 2U, &err), FCI_OK);
    const char *body = "explicit-quarantine-body";
    EXPECT_EQ_U64(fci_write_file_atomic(out, body, strlen(body), 0644U, &err), FCI_OK);
    const char *key_text = "explicit-quarantine-key";
    fci_digest_t key;
    fci_blake3(key_text, strlen(key_text), &key);
    const char *outs[1] = {"out/a.txt"};
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "job", ws, outs, 1U, 0, 1ULL,
                              "", 0U, "", 0U, NULL, &err), FCI_OK);

    char obj_path[FCI_MAX_PATH + 128U];
    char meta_path[FCI_MAX_PATH + 128U];
    test_cas_active_paths(cdir, &key, obj_path, sizeof(obj_path),
                          meta_path, sizeof(meta_path));
    EXPECT_TRUE(fci_is_regular_file(obj_path));
    EXPECT_TRUE(fci_is_regular_file(meta_path));
    fci_cas_stats_t before;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &before, &err), FCI_OK);
    EXPECT_EQ_U64(before.quarantined_entries, 0U);

    /* Concurrent explicit quarantines must produce one event, not split the pair. */
    const char *reason = "restore-integrity-failed\n../escape";
    enum { QTHREADS = 4 };
    test_cas_q_worker_t args[QTHREADS];
    fci_thread_t       *threads[QTHREADS];
    memset(args, 0, sizeof(args));
    memset(threads, 0, sizeof(threads));
    for (unsigned i = 0U; i < QTHREADS; ++i) {
        args[i].cas    = &cas;
        args[i].key    = &key;
        args[i].reason = reason;
        threads[i]     = fci_thread_create(test_cas_q_worker, &args[i]);
        EXPECT_TRUE(threads[i] != NULL);
    }
    for (unsigned i = 0U; i < QTHREADS; ++i) {
        fci_thread_join(threads[i]);
        EXPECT_TRUE(args[i].ok);
    }
    EXPECT_TRUE(!fci_file_exists(obj_path));
    EXPECT_TRUE(!fci_file_exists(meta_path));
    fci_cas_stats_t once;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &once, &err), FCI_OK);
    EXPECT_EQ_U64(once.entry_count, 0U);
    EXPECT_EQ_U64(once.quarantined_entries, before.quarantined_entries + 1U);
    EXPECT_TRUE(once.quarantined_bytes > before.quarantined_bytes);
    size_t qfiles = test_quarantine_file_count(cdir);
    EXPECT_TRUE(qfiles >= 3U);
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "reason.txt", "restore-integrity-failed"));
    char key_hex[65];
    fci_digest_to_hex(&key, key_hex);
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "reason.txt", key_hex));

    /* Repeated call is idempotent: no new event/bytes/files. */
    EXPECT_EQ_U64(fci_cas_quarantine_key(&cas, &key, "second-call", &err), FCI_OK);
    fci_cas_stats_t twice;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &twice, &err), FCI_OK);
    EXPECT_EQ_U64(twice.quarantined_entries, once.quarantined_entries);
    EXPECT_EQ_U64(twice.quarantined_bytes, once.quarantined_bytes);
    EXPECT_EQ_U64(test_quarantine_file_count(cdir), qfiles);

    /* Unknown key is a safe no-op; NULL arguments are rejected. */
    const char *missing_text = "never-stored-key";
    fci_digest_t missing_key;
    fci_blake3(missing_text, strlen(missing_text), &missing_key);
    EXPECT_EQ_U64(fci_cas_quarantine_key(&cas, &missing_key, "absent", &err), FCI_OK);
    fci_cas_stats_t after_missing;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &after_missing, &err), FCI_OK);
    EXPECT_EQ_U64(after_missing.quarantined_entries, once.quarantined_entries);
    EXPECT_EQ_U64(after_missing.quarantined_bytes, once.quarantined_bytes);
    EXPECT_EQ_U64((uint64_t)fci_cas_quarantine_key(NULL, &key, "x", &err),
                  (uint64_t)FCI_ERR_INVAL);
    EXPECT_EQ_U64((uint64_t)fci_cas_quarantine_key(&cas, NULL, "x", &err),
                  (uint64_t)FCI_ERR_INVAL);

    /* Quarantined key misses; a fresh valid put heals it. */
    fci_cas_restore_t rest;
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(!rest.hit);
    fci_cas_restore_free(&rest);

    const char *body2 = "explicit-quarantine-healed";
    EXPECT_EQ_U64(fci_write_file_atomic(out, body2, strlen(body2), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "job2", ws, outs, 1U, 0, 2ULL,
                              "", 0U, "", 0U, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_tree(out_dir, &err), FCI_OK);
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(rest.hit && rest.unpacked_files == 1U);
    fci_cas_restore_free(&rest);
    uint8_t *got = NULL;
    size_t   glen = 0U;
    EXPECT_EQ_U64(fci_read_file(out, 1024U, &got, &glen, &err), FCI_OK);
    EXPECT_EQ_U64(glen, strlen(body2));
    EXPECT_TRUE(got != NULL && memcmp(got, body2, strlen(body2)) == 0);
    free(got);
    (void)fci_remove_tree(root, NULL);
}
void test_cas_gc_preserves_quarantine(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], ws[FCI_MAX_PATH], out[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_qgc_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out, sizeof(out), ws, "a.bin"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 1U, &err), FCI_OK);
    const char *body = "gc-quarantine-live-body";
    EXPECT_EQ_U64(fci_write_file_atomic(out, body, strlen(body), 0644U, &err), FCI_OK);
    const char *outs[1] = {"a.bin"};
    const char *k1t = "qgc-key-one";
    const char *k2t = "qgc-key-two";
    fci_digest_t k1, k2;
    fci_blake3(k1t, strlen(k1t), &k1);
    fci_blake3(k2t, strlen(k2t), &k2);
    EXPECT_EQ_U64(fci_cas_put(&cas, &k1, "j1", ws, outs, 1U, 0, 1ULL,
                              "", 0U, "", 0U, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_cas_put(&cas, &k2, "j2", ws, outs, 1U, 0, 1ULL,
                              "", 0U, "", 0U, NULL, &err), FCI_OK);

    /* Explicitly quarantine k1 while k2 remains live. */
    EXPECT_EQ_U64(fci_cas_quarantine_key(&cas, &k1, "gc-quarantine-test", &err), FCI_OK);
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "reason.txt", "gc-quarantine-test"));
    fci_cas_stats_t before;
    EXPECT_EQ_U64(fci_cas_stats(&cas, &before, &err), FCI_OK);
    EXPECT_EQ_U64(before.entry_count, 1U);
    EXPECT_EQ_U64(before.quarantined_entries, 1U);
    EXPECT_TRUE(before.quarantined_bytes > 0U);
    size_t qfiles = test_quarantine_file_count(cdir);
    EXPECT_TRUE(qfiles >= 3U);

    /* Delete k2's archive before GC to also cover a missing active object file. */
    char k2_obj[FCI_MAX_PATH + 128U];
    char k2_meta[FCI_MAX_PATH + 128U];
    test_cas_active_paths(cdir, &k2, k2_obj, sizeof(k2_obj), k2_meta, sizeof(k2_meta));
    EXPECT_TRUE(fci_is_regular_file(k2_obj));
    EXPECT_EQ_U64(fci_remove_file(k2_obj), FCI_OK);

    fci_cas_stats_t gs;
    EXPECT_EQ_U64(fci_cas_gc(&cas, 0ULL, &gs, &err), FCI_OK);
    EXPECT_EQ_U64(gs.evicted_entries, 1U);
    EXPECT_EQ_U64(gs.entry_count, 0U);
    EXPECT_EQ_U64(gs.quarantined_entries, before.quarantined_entries);
    EXPECT_EQ_U64(gs.quarantined_bytes, before.quarantined_bytes);
    EXPECT_TRUE(!fci_file_exists(k2_meta));
    EXPECT_EQ_U64(test_quarantine_file_count(cdir), qfiles);
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "meta.json", "\"schema\""));
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "reason.txt", "gc-quarantine-test"));

    /* Second GC over empty active CAS keeps quarantine intact and does not crash. */
    fci_cas_stats_t gs2;
    EXPECT_EQ_U64(fci_cas_gc(&cas, 0ULL, &gs2, &err), FCI_OK);
    EXPECT_EQ_U64(gs2.evicted_entries, 0U);
    EXPECT_EQ_U64(gs2.entry_count, 0U);
    EXPECT_EQ_U64(gs2.quarantined_entries, before.quarantined_entries);
    EXPECT_EQ_U64(gs2.quarantined_bytes, before.quarantined_bytes);
    EXPECT_EQ_U64(test_quarantine_file_count(cdir), qfiles);
    EXPECT_TRUE(test_quarantine_file_contains(cdir, "reason.txt", "gc-quarantine-test"));
    (void)fci_remove_tree(root, NULL);
}
/* Regression: CAS archives store regular files only. An output tree containing
 * a symlink/junction must fail closed instead of silently omitting the link and
 * restoring an incomplete tree on a cache hit. */
void test_cas_put_rejects_symlink_outputs(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], ws[FCI_MAX_PATH], out_dir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_symcas_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_dir, sizeof(out_dir), ws, "out"), FCI_OK);
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(out_dir, &err), FCI_OK);

    char real_file[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(real_file, sizeof(real_file), out_dir, "real.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(real_file, "real\n", 5U, 0644U, &err), FCI_OK);

#if defined(FCI_OS_WINDOWS)
    char sub_dir[FCI_MAX_PATH], sub_file[FCI_MAX_PATH], link_rel[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(sub_dir, sizeof(sub_dir), out_dir, "sub"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(sub_dir, &err), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(sub_file, sizeof(sub_file), sub_dir, "item.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(sub_file, "item\n", 5U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(link_rel, sizeof(link_rel), out_dir, "linked"), FCI_OK);
    char cwd[FCI_MAX_PATH], abs_sub[FCI_MAX_PATH], abs_link[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), &err), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(abs_sub, sizeof(abs_sub), cwd, sub_dir), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(abs_link, sizeof(abs_link), cwd, link_rel), FCI_OK);
    for (char *p = abs_sub; *p != '\0'; ++p) if (*p == '/') *p = '\\';
    for (char *p = abs_link; *p != '\0'; ++p) if (*p == '/') *p = '\\';
    {
        const char *a[6] = {"cmd", "/c", "mklink", "/J", abs_link, abs_sub};
        fci_proc_spec_t ps;
        fci_proc_result_t pr;
        memset(&ps, 0, sizeof(ps));
        ps.argv = a;
        ps.argc = 6U;
        EXPECT_EQ_U64(fci_proc_run(&ps, &pr, &err), FCI_OK);
        EXPECT_EQ_U64((uint64_t)pr.exit_code, 0U);
        fci_proc_result_free(&pr);
    }
    const char *single_outs[1] = {"out/linked"};
#else
    char link_path[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(link_path, sizeof(link_path), out_dir, "real-link.txt"), FCI_OK);
    EXPECT_TRUE(symlink("real.txt", link_path) == 0);
    const char *single_outs[1] = {"out/real-link.txt"};
#endif

    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 1U, &err), FCI_OK);
    fci_digest_t key;
    fci_blake3("cas-symlink-output-key", 22U, &key);
    const char *outs[1] = {"out"};
    uint64_t    arch = 0U;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "symlink-job", ws, outs, 1U, 0, 1ULL,
                             "", 0U, "", 0U, &arch, &err),
                  (uint64_t)(int64_t)FCI_ERR_UNSUP);
    EXPECT_TRUE(strstr(err.msg, "symlink") != NULL || strstr(err.msg, "junction") != NULL);
    fci_cas_restore_t rest;
    memset(&rest, 0, sizeof(rest));
    EXPECT_EQ_U64(fci_cas_get(&cas, &key, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(!rest.hit);
    fci_cas_restore_free(&rest);

    fci_digest_t key2;
    fci_blake3("cas-symlink-single-key", 23U, &key2);
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_cas_put(&cas, &key2, "symlink-file-job", ws, single_outs, 1U, 0, 1ULL,
                             "", 0U, "", 0U, &arch, &err),
                  (uint64_t)(int64_t)FCI_ERR_UNSUP);

    /* Without the link the same output stores normally. */
#if defined(FCI_OS_WINDOWS)
    (void)fci_remove_tree(link_rel, NULL);
#else
    (void)unlink(link_path);
#endif
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "symlink-job-fixed", ws, outs, 1U, 0, 1ULL,
                             "", 0U, "", 0U, &arch, &err),
                  FCI_OK);
    (void)fci_remove_tree(root, NULL);
}
/* #120 bug #12: fci_restore_file must atomically replace dst without mutating hardlinks */
void test_restore_file_atomic_preserves_hardlink(void) {
    char root[FCI_MAX_PATH], src1[FCI_MAX_PATH], src2[FCI_MAX_PATH];
    char dst[FCI_MAX_PATH], alias[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rest120_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src1, sizeof(src1), root, "src1.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src2, sizeof(src2), root, "src2.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dst, sizeof(dst), root, "dst.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(alias, sizeof(alias), root, "alias.bin"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(src1, "PAYLOAD_V1", 10U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src2, "PAYLOAD_V2_LONGER", 17U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(dst, "ORIGINAL", 8U, 0644U, &err), FCI_OK);

#if defined(FCI_OS_WINDOWS)
    bool linked = (CreateHardLinkA(alias, dst, NULL) != 0);
#else
    bool linked = (link(dst, alias) == 0);
#endif
    EXPECT_TRUE(linked);

    EXPECT_EQ_U64(fci_restore_file(src1, dst, &err), FCI_OK);
    uint8_t *got_dst = NULL, *got_alias = NULL;
    size_t   len_dst = 0U, len_alias = 0U;
    EXPECT_EQ_U64(fci_read_file(dst, 1024U, &got_dst, &len_dst, &err), FCI_OK);
    EXPECT_EQ_U64(fci_read_file(alias, 1024U, &got_alias, &len_alias, &err), FCI_OK);
    EXPECT_EQ_U64(len_dst, 10U);
    EXPECT_TRUE(memcmp(got_dst, "PAYLOAD_V1", 10U) == 0);
    EXPECT_EQ_U64(len_alias, 8U);
    EXPECT_TRUE(memcmp(got_alias, "ORIGINAL", 8U) == 0);
    free(got_dst);
    free(got_alias);

    EXPECT_EQ_U64(fci_restore_file(src2, dst, &err), FCI_OK);
    got_dst = NULL; got_alias = NULL;
    EXPECT_EQ_U64(fci_read_file(dst, 1024U, &got_dst, &len_dst, &err), FCI_OK);
    EXPECT_EQ_U64(fci_read_file(alias, 1024U, &got_alias, &len_alias, &err), FCI_OK);
    EXPECT_EQ_U64(len_dst, 17U);
    EXPECT_TRUE(memcmp(got_dst, "PAYLOAD_V2_LONGER", 17U) == 0);
    EXPECT_EQ_U64(len_alias, 8U);
    EXPECT_TRUE(memcmp(got_alias, "ORIGINAL", 8U) == 0);
    free(got_dst);
    free(got_alias);

    (void)fci_remove_tree(root, NULL);
}
void test_cas_restore_prunes_stale_outputs(void) {
    char root[FCI_MAX_PATH], ws[FCI_MAX_PATH], cdir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_casprune_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), root, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    fci_err_t err;
    fci_err_clear(&err);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, cdir, 1U, &err), FCI_OK);

    test_dep_write_rel(ws, "out/keep.txt", "keep-v1\n", &err);
    test_dep_write_rel(ws, "out/old.txt", "old-v1\n", &err);
    fci_digest_t key;
    fci_blake3("cas-prune-key", 13U, &key);
    const char *outs[1] = {"out"};
    uint64_t arch_bytes = 0;
    EXPECT_EQ_U64(fci_cas_put(&cas, &key, "job", ws, outs, 1U, 0, 1000ULL,
                              "o", 1U, "", 0U, &arch_bytes, &err), FCI_OK);
    EXPECT_TRUE(arch_bytes > 0U);

    test_dep_write_rel(ws, "out/keep.txt", "keep-modified\n", &err);
    test_dep_write_rel(ws, "out/stale-extra.txt", "stale\n", &err);
    char old_path[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(old_path, sizeof(old_path), ws, "out/old.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(old_path), FCI_OK);

    fci_cas_restore_t rest;
    EXPECT_EQ_U64(fci_cas_get_ex(&cas, &key, ws, outs, 1U, &rest, &err), FCI_OK);
    EXPECT_TRUE(rest.hit);
    EXPECT_EQ_U64(rest.unpacked_files, 2U);
    fci_cas_restore_free(&rest);

    char p[FCI_MAX_PATH];
    uint8_t *data = NULL;
    size_t   len  = 0U;
    EXPECT_EQ_U64(fci_path_join(p, sizeof(p), ws, "out/keep.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_read_file(p, 1024U, &data, &len, &err), FCI_OK);
    EXPECT_EQ_U64(len, 8U);
    EXPECT_TRUE(data != NULL && memcmp(data, "keep-v1\n", 8U) == 0);
    free(data);
    data = NULL;
    EXPECT_EQ_U64(fci_path_join(p, sizeof(p), ws, "out/old.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_read_file(p, 1024U, &data, &len, &err), FCI_OK);
    EXPECT_EQ_U64(len, 7U);
    EXPECT_TRUE(data != NULL && memcmp(data, "old-v1\n", 7U) == 0);
    free(data);
    EXPECT_EQ_U64(fci_path_join(p, sizeof(p), ws, "out/stale-extra.txt"), FCI_OK);
    EXPECT_TRUE(!fci_file_exists(p));

    (void)fci_remove_tree(root, NULL);
}
