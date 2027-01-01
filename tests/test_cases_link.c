/* FastCi - Test module: link. */
#include "test_support.h"

void test_link_cache(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') {
        cc = "cc";
    }
    const char *probe_argv[2] = {cc, "--version"};
    if (!link_test_run(probe_argv, 2U)) {
        return; /* no system compiler in PATH */
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH];
    char src_a[FCI_MAX_PATH], src_b[FCI_MAX_PATH];
    char obj_a[FCI_MAX_PATH], obj_b[FCI_MAX_PATH], app[FCI_MAX_PATH];
    char other[FCI_MAX_PATH], other_a[FCI_MAX_PATH], other_b[FCI_MAX_PATH], other_app[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_link_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src_a, sizeof(src_a), root, "a.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src_b, sizeof(src_b), root, "b.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj_a, sizeof(obj_a), root, "a.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj_b, sizeof(obj_b), root, "b.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(other, sizeof(other), root, "other"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(other_a, sizeof(other_a), root, "other/a.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(other_b, sizeof(other_b), root, "other/b.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(other_app, sizeof(other_app), root, "other/app"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(other, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *a1 = "int a(void) { return 7; }\n";
    const char *b1 = "int a(void); int main(void) { return a() == 7 ? 0 : 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src_a, a1, strlen(a1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src_b, b1, strlen(b1), 0644U, &err), FCI_OK);

    const char *cc_a[6] = {cc, "-O2", "-c", src_a, "-o", obj_a};
    const char *cc_b[6] = {cc, "-O2", "-c", src_b, "-o", obj_b};
    EXPECT_TRUE(link_test_run(cc_a, 6U));
    EXPECT_TRUE(link_test_run(cc_b, 6U));

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;

    const char *link_argv[5] = {cc, obj_a, obj_b, "-o", app};
    fci_ccache_stats_t st1, st2, st3, st4;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(fci_file_exists(app));
    const char *run_app[2] = {app, NULL};
    EXPECT_TRUE(link_test_run(run_app, 1U));

    /* Same object contents from another build directory -> link cache hit. */
    EXPECT_EQ_U64(fci_copy_file(obj_a, other_a, &err), FCI_OK);
    EXPECT_EQ_U64(fci_copy_file(obj_b, other_b, &err), FCI_OK);
    const char *link_other[5] = {cc, other_a, other_b, "-o", other_app};
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_other, 5U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cache_hit);
    EXPECT_TRUE(fci_file_exists(other_app));

    /* Remove the output and link again in place -> HIT restores it. */
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cache_hit && fci_file_exists(app));

    /* Changing one object invalidates the link key. */
    const char *a2 = "int a(void) { return 9; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src_a, a2, strlen(a2), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_a, 6U));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st4, &err), FCI_OK);
    EXPECT_EQ_U64(st4.exit_code, 0);
    EXPECT_TRUE(st4.cacheable && !st4.cache_hit && fci_file_exists(app));

    /* A corrupt cached `-###` expansion must be rejected (re-probed) and the
     * rewritten record must still produce a valid output-cache hit. */
    char ldir[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(ldir, sizeof(ldir), cdir, "linkdirs"), FCI_OK);
    fci_str_list_t lfiles;
    memset(&lfiles, 0, sizeof(lfiles));
    EXPECT_EQ_U64(fci_walk_files_strict(ldir, false, false, &lfiles, &err), FCI_OK);
    size_t lch_count = 0U;
    for (size_t i = 0U; i < lfiles.count; ++i) {
        size_t n = strlen(lfiles.paths[i]);
        if (n >= 4U && strcmp(lfiles.paths[i] + n - 4U, ".lch") == 0) {
            char lp[FCI_MAX_PATH];
            EXPECT_EQ_U64(fci_path_join(lp, sizeof(lp), ldir, lfiles.paths[i]), FCI_OK);
            EXPECT_EQ_U64(fci_write_file_atomic(lp, "garbage", 7U, 0644U, &err), FCI_OK);
            lch_count++;
        }
    }
    fci_str_list_free(&lfiles);
    EXPECT_TRUE(lch_count >= 1U);
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    fci_ccache_stats_t st5;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st5, &err), FCI_OK);
    EXPECT_EQ_U64(st5.exit_code, 0);
    EXPECT_TRUE(st5.cache_hit && fci_file_exists(app));

    (void)fci_remove_tree(root, NULL);
#endif
}
/* CMake 3.31+ passes -Wl,--dependency-file=<path> for Ninja; Apple ld uses
 * -Wl,-search_paths_first/-headerpad_max_install_names. Both must stay
 * cacheable and the linker depfile must be restored byte-for-byte with the
 * executable on a hit. */
void test_link_cache_cmake_link_flags(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) return;

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH], app[FCI_MAX_PATH], deps[FCI_MAX_PATH], dep[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_linkdep_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(deps, sizeof(deps), root, "deps"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep, sizeof(dep), deps, "link.d"), FCI_OK);
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(deps, &err), FCI_OK);
    const char *src_text = "int main(void) { return 0; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_text, strlen(src_text), 0644U, &err), FCI_OK);
    const char *cc_argv[6] = {cc, "-O0", "-c", src, "-o", obj};
    if (!link_test_run(cc_argv, 6U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;

#if defined(__APPLE__)
    const char *apple_argv[8] = {cc, obj, "-o", app,
                                 "-Wl,-search_paths_first",
                                 "-Wl,-headerpad_max_install_names", NULL, NULL};
    fci_ccache_stats_t sa1, sa2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, apple_argv, 6U, &sa1, &err), FCI_OK);
    EXPECT_TRUE(sa1.exit_code == 0 && sa1.cacheable && !sa1.cache_hit);
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, apple_argv, 6U, &sa2, &err), FCI_OK);
    EXPECT_TRUE(sa2.exit_code == 0 && sa2.cacheable && sa2.cache_hit);
    EXPECT_TRUE(fci_file_exists(app));
#else
    char dep_opt[FCI_MAX_PATH + 32U];
    int  dn = snprintf(dep_opt, sizeof(dep_opt), "-Wl,--dependency-file=%s", dep);
    EXPECT_TRUE(dn > 0 && (size_t)dn < sizeof(dep_opt));
    /* Probe whether the real linker supports --dependency-file. */
    char probe_app[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(probe_app, sizeof(probe_app), root, "app-probe"), FCI_OK);
    const char *probe_link[6] = {cc, obj, "-o", probe_app, dep_opt, NULL};
    if (!link_test_run(probe_link, 5U) || !fci_file_exists(dep)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }
    (void)fci_remove_file(probe_app);
    (void)fci_remove_file(dep);
    const char *link_argv[5] = {cc, obj, "-o", app, dep_opt};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st1, &err), FCI_OK);
    EXPECT_TRUE(st1.exit_code == 0 && st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(fci_file_exists(app) && fci_file_exists(dep));
    uint8_t *dep_bytes = NULL;
    size_t   dep_len   = 0U;
    EXPECT_EQ_U64(fci_read_file(dep, 1024U * 1024U, &dep_bytes, &dep_len, NULL), FCI_OK);
    EXPECT_TRUE(dep_bytes != NULL && dep_len > 0U);
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(dep), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st2, &err), FCI_OK);
    EXPECT_TRUE(st2.exit_code == 0 && st2.cacheable && st2.cache_hit);
    EXPECT_TRUE(fci_file_exists(app) && fci_file_exists(dep));
    uint8_t *dep2 = NULL;
    size_t   dep2_len = 0U;
    EXPECT_EQ_U64(fci_read_file(dep, 1024U * 1024U, &dep2, &dep2_len, NULL), FCI_OK);
    EXPECT_TRUE(dep2 != NULL && dep2_len == dep_len &&
                memcmp(dep2, dep_bytes, dep_len) == 0);
    free(dep2);
    free(dep_bytes);
    const char *run_app[1] = {app};
    EXPECT_TRUE(link_test_run(run_app, 1U));
#endif
    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8b2. Linker file inputs in -Wl, segments and -Xlinker values ---- */
void test_link_cache_linker_arg_inputs(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *ar = fci_getenv("AR");
    if (ar == NULL || ar[0] == '\0') ar = "ar";
    const char *probe_cc[2] = {cc, "--version"};
    const char *probe_ar[2] = {ar, "--version"};
    if (!link_test_run(probe_cc, 2U) || !link_test_run(probe_ar, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], dep_src[FCI_MAX_PATH];
    char dep_obj[FCI_MAX_PATH], main_src[FCI_MAX_PATH], main_obj[FCI_MAX_PATH];
    char lib[FCI_MAX_PATH], libimpl[FCI_MAX_PATH], script[FCI_MAX_PATH];
    char app[FCI_MAX_PATH], direct[FCI_MAX_PATH];
    char wl_whole[FCI_MAX_PATH * 2U], wl_plain[FCI_MAX_PATH + 16U];
    char wl_script[FCI_MAX_PATH + 16U];
    (void)snprintf(root, sizeof(root), ".fastci_t_linkargs_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_src, sizeof(dep_src), root, "dep.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_obj, sizeof(dep_obj), root, "dep.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_src, sizeof(main_src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_obj, sizeof(main_obj), root, "main.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(lib, sizeof(lib), root, "libdep.a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(libimpl, sizeof(libimpl), root, "libimpl.a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(script, sizeof(script), root, "dep.ld"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *dep1 = "int fci_dep(void) { return 17; }\n";
    const char *dep2 = "int fci_dep(void) { return 29; }\n";
    const char *main_text = "int fci_dep(void); int main(void) { return fci_dep(); }\n";
    const char *script_text = "GROUP ( \"libimpl.a\" )\n";
    EXPECT_EQ_U64(fci_write_file_atomic(main_src, main_text, strlen(main_text),
                                        0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(script, script_text, strlen(script_text),
                                        0644U, &err), FCI_OK);
    const char *cc_dep[5] = {cc, "-c", dep_src, "-o", dep_obj};
    const char *cc_main[5] = {cc, "-c", main_src, "-o", main_obj};
    EXPECT_TRUE(link_test_run(cc_main, 5U));

    (void)snprintf(wl_whole, sizeof(wl_whole),
                   "-Wl,--whole-archive,%s,--no-whole-archive", lib);
    (void)snprintf(wl_plain, sizeof(wl_plain), "-Wl,%s", lib);
    (void)snprintf(wl_script, sizeof(wl_script), "-Wl,%s", script);

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *run_app[1] = {app};
    int code = -1;

    for (unsigned form = 0U; form < 3U; ++form) {
        const char *extra[2];
        size_t      extra_n = 1U;
        if (form == 0U) {
            extra[0] = wl_whole;
        } else if (form == 1U) {
            extra[0] = wl_plain;
        } else {
            extra[0] = "-Xlinker";
            extra[1] = lib;
            extra_n  = 2U;
        }
        const char *link_argv[8];
        size_t      n = 0U;
        link_argv[n++] = cc;
        link_argv[n++] = main_obj;
        for (size_t i = 0U; i < extra_n; ++i) link_argv[n++] = extra[i];
        link_argv[n++] = "-o";
        link_argv[n++] = app;
        link_argv[n]   = NULL;

        EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep1, strlen(dep1), 0644U, &err),
                      FCI_OK);
        EXPECT_TRUE(link_test_run(cc_dep, 5U));
        const char *ar_argv[5] = {ar, "rcs", lib, dep_obj};
        EXPECT_TRUE(link_test_run(ar_argv, 4U));

        const char *probe_argv[8];
        size_t      pn = 0U;
        probe_argv[pn++] = cc;
        probe_argv[pn++] = main_obj;
        for (size_t i = 0U; i < extra_n; ++i) probe_argv[pn++] = extra[i];
        probe_argv[pn++] = "-o";
        probe_argv[pn++] = direct;
        probe_argv[pn]   = NULL;
        if (!link_test_run(probe_argv, pn)) {
            continue;
        }

        (void)fci_remove_file(app);
        fci_ccache_stats_t st1, st2, st3;
        EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, n, &st1, &err), FCI_OK);
        EXPECT_EQ_U64(st1.exit_code, 0);
        EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
        EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 17);

        EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep2, strlen(dep2), 0644U, &err),
                      FCI_OK);
        EXPECT_TRUE(link_test_run(cc_dep, 5U));
        EXPECT_TRUE(link_test_run(ar_argv, 4U));
        EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, n, &st2, &err), FCI_OK);
        EXPECT_EQ_U64(st2.exit_code, 0);
        EXPECT_TRUE(st2.cacheable && !st2.cache_hit);
        EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 29);

        EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, n, &st3, &err), FCI_OK);
        EXPECT_EQ_U64(st3.exit_code, 0);
        EXPECT_TRUE(st3.cacheable && st3.cache_hit);
        EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 29);
    }

    /* A GNU ld script passed through -Wl, must recurse into its archive. */
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep1, strlen(dep1), 0644U, &err),
                  FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    const char *arl_argv[5] = {ar, "rcs", libimpl, dep_obj};
    EXPECT_TRUE(link_test_run(arl_argv, 4U));
    const char *script_probe[7] = {cc, main_obj, "-L", root, wl_script, "-o", direct};
    if (link_test_run(script_probe, 7U)) {
        const char *script_argv[7] = {cc, main_obj, "-L", root, wl_script, "-o", app};
        (void)fci_remove_file(app);
        fci_ccache_stats_t s1, s2;
        EXPECT_EQ_U64(fci_ccache_exec(&copts, script_argv, 7U, &s1, &err), FCI_OK);
        EXPECT_EQ_U64(s1.exit_code, 0);
        EXPECT_TRUE(s1.cacheable && !s1.cache_hit);
        EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 17);

        EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep2, strlen(dep2), 0644U, &err),
                      FCI_OK);
        EXPECT_TRUE(link_test_run(cc_dep, 5U));
        EXPECT_TRUE(link_test_run(arl_argv, 4U));
        EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, script_argv, 7U, &s2, &err), FCI_OK);
        EXPECT_EQ_U64(s2.exit_code, 0);
        EXPECT_TRUE(s2.cacheable && !s2.cache_hit);
        EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 29);
    }

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8b3. Link key includes LD_RUN_PATH and diagnostic/locale env ---- */
void test_link_cache_env_key(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe_cc[2] = {cc, "--version"};
    if (!link_test_run(probe_cc, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    char app[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_linkenv_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int main(void) { return 0; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    const char *cc_src[5] = {cc, "-c", src, "-o", obj};
    EXPECT_TRUE(link_test_run(cc_src, 5U));

    test_env_slot_t slot[2];
    slot[0].name = "LD_RUN_PATH";
    slot[1].name = "LANG";
    test_env_save_all(slot, 2U);
    test_env_set_var("LD_RUN_PATH", "/opt/fastci_rpath_one");
    test_env_set_var("LANG", "C");

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[4] = {cc, obj, "-o", app};
    fci_ccache_stats_t st1, st2, st3, st4, st5;

    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 4U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit && fci_file_exists(app));

    test_env_set_var("LD_RUN_PATH", "/opt/fastci_rpath_two");
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 4U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cacheable && !st2.cache_hit && fci_file_exists(app));

    test_env_set_var("LD_RUN_PATH", "/opt/fastci_rpath_one");
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 4U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && st3.cache_hit && fci_file_exists(app));

    test_env_set_var("LANG", "it_IT.UTF-8");
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 4U, &st4, &err), FCI_OK);
    EXPECT_EQ_U64(st4.exit_code, 0);
    EXPECT_TRUE(st4.cacheable && !st4.cache_hit && fci_file_exists(app));

    test_env_set_var("LANG", "C");
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 4U, &st5, &err), FCI_OK);
    EXPECT_EQ_U64(st5.exit_code, 0);
    EXPECT_TRUE(st5.cacheable && st5.cache_hit && fci_file_exists(app));

    test_env_restore_all(slot, 2U);
    (void)fci_remove_tree(root, NULL);
#endif
}
#if (defined(FCI_OS_WINDOWS) && !defined(_MSC_VER))
/* MinGW/clang64 shared-library link caching: both the DLL and the
 * --out-implib side output must be restored on a cache hit. */
void test_link_cache_mingw_dll_implib(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    char dll[FCI_MAX_PATH], implib[FCI_MAX_PATH];
    char impl_arg[FCI_MAX_PATH + 32U];
    (void)snprintf(root, sizeof(root), ".fastci_t_mingwlink_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir,   sizeof(cdir),   root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src,    sizeof(src),    root, "foo.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj,    sizeof(obj),    root, "foo.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dll,    sizeof(dll),    root, "foo.dll"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(implib, sizeof(implib), root, "libfoo.dll.a"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "__declspec(dllexport) int fci_link_foo(void) { return 7; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    const char *cc = FASTCI_TEST_CC;
    const char *compile_argv[6] = {cc, "-O2", "-c", src, "-o", obj};
    EXPECT_TRUE(link_test_run(compile_argv, 6U));

    (void)snprintf(impl_arg, sizeof(impl_arg), "-Wl,--out-implib,%s", implib);
    const char *link_argv[6] = {cc, "-shared", obj, "-o", dll, impl_arg};
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 6U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(fci_file_exists(dll) && fci_file_exists(implib));

    EXPECT_EQ_U64(fci_remove_file(dll), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(implib), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 6U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cache_hit);
    EXPECT_TRUE(fci_file_exists(dll) && fci_file_exists(implib));

    (void)fci_remove_tree(root, NULL);
}
#endif

/* ---- 8f. Link cache must hash libraries resolved by -L plus -l (POSIX) ---- */
void test_link_cache_library(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *ar = fci_getenv("AR");
    if (ar == NULL || ar[0] == '\0') ar = "ar";
    const char *probe_cc[2] = {cc, "--version"};
    const char *probe_ar[2] = {ar, "--version"};
    if (!link_test_run(probe_cc, 2U) || !link_test_run(probe_ar, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], dep_src[FCI_MAX_PATH], dep_obj[FCI_MAX_PATH];
    char lib[FCI_MAX_PATH], main_src[FCI_MAX_PATH], main_obj[FCI_MAX_PATH], app[FCI_MAX_PATH];
    char libdir[FCI_MAX_PATH], lib_env[FCI_MAX_PATH], app_env[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_linklib_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_src, sizeof(dep_src), root, "dep.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_obj, sizeof(dep_obj), root, "dep.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(lib, sizeof(lib), root, "libdep.a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_src, sizeof(main_src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_obj, sizeof(main_obj), root, "main.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(libdir, sizeof(libdir), root, "libpath"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(lib_env, sizeof(lib_env), root, "libpath/libdep.a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app_env, sizeof(app_env), root, "app_env"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(libdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *dep1 = "int dep(void) { return 1; }\n";
    const char *main_src_text = "int dep(void); int main(void) { return dep() == 1 ? 0 : 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep1, strlen(dep1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(main_src, main_src_text, strlen(main_src_text), 0644U, &err), FCI_OK);
    const char *cc_dep[5] = {cc, "-c", dep_src, "-o", dep_obj};
    const char *cc_main[5] = {cc, "-c", main_src, "-o", main_obj};
    const char *ar_argv[5] = {ar, "rcs", lib, dep_obj};
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(cc_main, 5U));
    EXPECT_TRUE(link_test_run(ar_argv, 4U));

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[7] = {cc, main_obj, "-L", root, "-ldep", "-o", app};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 7U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    const char *run_app[2] = {app, NULL};
    EXPECT_TRUE(link_test_run(run_app, 1U));

    /* Replace the archive without changing the command line. */
    const char *dep2 = "int dep(void) { return 2; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep2, strlen(dep2), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(ar_argv, 4U));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 7U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit);
    EXPECT_TRUE(fci_file_exists(app));

    /* The same archive found through LIBRARY_PATH (no -L) must be hashed too. */
    EXPECT_EQ_U64(setenv("LIBRARY_PATH", libdir, 1), 0);
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep1, strlen(dep1), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    const char *ar_env_argv[5] = {ar, "rcs", lib_env, dep_obj};
    EXPECT_TRUE(link_test_run(ar_env_argv, 4U));
    const char *link_env_argv[5] = {cc, main_obj, "-ldep", "-o", app_env};
    fci_ccache_stats_t st3, st4;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_env_argv, 5U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && !st3.cache_hit);
    EXPECT_TRUE(fci_file_exists(app_env));
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep2, strlen(dep2), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(ar_env_argv, 4U));
    EXPECT_EQ_U64(fci_remove_file(app_env), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_env_argv, 5U, &st4, &err), FCI_OK);
    EXPECT_EQ_U64(st4.exit_code, 0);
    EXPECT_TRUE(!st4.cache_hit);
    EXPECT_TRUE(fci_file_exists(app_env));
    EXPECT_EQ_U64(unsetenv("LIBRARY_PATH"), 0);

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8g. GNU ld script inputs must hash relatively referenced archives ---- */
void test_link_cache_ld_script(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *ar = fci_getenv("AR");
    if (ar == NULL || ar[0] == '\0') ar = "ar";
    const char *probe_cc[2] = {cc, "--version"};
    const char *probe_ar[2] = {ar, "--version"};
    if (!link_test_run(probe_cc, 2U) || !link_test_run(probe_ar, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], dep_src[FCI_MAX_PATH];
    char dep_obj[FCI_MAX_PATH], libimpl[FCI_MAX_PATH], libdep[FCI_MAX_PATH];
    char main_src[FCI_MAX_PATH], main_obj[FCI_MAX_PATH], app[FCI_MAX_PATH];
    char app2[FCI_MAX_PATH], direct[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_ldscript_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_src, sizeof(dep_src), root, "dep.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_obj, sizeof(dep_obj), root, "dep.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(libimpl, sizeof(libimpl), root, "libimpl.a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(libdep, sizeof(libdep), root, "libdep.a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_src, sizeof(main_src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_obj, sizeof(main_obj), root, "main.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app2, sizeof(app2), root, "app2"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *dep1 = "int dep(void) { return 1; }\n";
    const char *dep2 = "int dep(void) { return 2; }\n";
    const char *main_text = "int dep(void); int main(void) { return dep() == 1 ? 0 : 1; }\n";
    const char *script_text =
        "/* generated */\n"
        "GROUP ( AS_NEEDED ( \"libimpl.a\" ) )\n";
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep1, strlen(dep1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(main_src, main_text, strlen(main_text), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(libdep, script_text, strlen(script_text), 0644U, &err), FCI_OK);
    const char *cc_dep[5] = {cc, "-c", dep_src, "-o", dep_obj};
    const char *cc_main[5] = {cc, "-c", main_src, "-o", main_obj};
    const char *ar_argv[5] = {ar, "rcs", libimpl, dep_obj};
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(cc_main, 5U));
    EXPECT_TRUE(link_test_run(ar_argv, 4U));

    /* Linkers without GNU ld script support (e.g. Apple ld64) skip the test. */
    const char *probe_link[7] = {cc, main_obj, "-L", root, "-ldep", "-o", direct};
    if (!link_test_run(probe_link, 7U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[7] = {cc, main_obj, "-L", root, "-ldep", "-o", app};
    const char *run_app[2] = {app, NULL};
    fci_ccache_stats_t st1, st2, st3, st4, st5;
    int code = -1;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 7U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 0);

    /* Change only the archive named by the linker script, not the script. */
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep2, strlen(dep2), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(ar_argv, 4U));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 7U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cacheable && !st2.cache_hit && fci_file_exists(app));
    EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 1);

    /* Re-linking the same inputs is still a cache hit. */
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 7U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && st3.cache_hit && fci_file_exists(app));

    /* Explicit script paths on the command line are modeled as well. */
    const char *explicit_argv[6] = {cc, main_obj, libdep, "-o", app2, NULL};
    const char *run_app2[2] = {app2, NULL};
    EXPECT_EQ_U64(fci_ccache_exec(&copts, explicit_argv, 5U, &st4, &err), FCI_OK);
    EXPECT_EQ_U64(st4.exit_code, 0);
    EXPECT_TRUE(st4.cacheable && !st4.cache_hit);
    EXPECT_TRUE(link_test_exit(run_app2, 1U, &code) && code == 1);
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep1, strlen(dep1), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(ar_argv, 4U));
    EXPECT_EQ_U64(fci_remove_file(app2), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, explicit_argv, 5U, &st5, &err), FCI_OK);
    EXPECT_EQ_U64(st5.exit_code, 0);
    EXPECT_TRUE(st5.cacheable && !st5.cache_hit && fci_file_exists(app2));
    EXPECT_TRUE(link_test_exit(run_app2, 1U, &code) && code == 0);

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8g2. Thin archives reference external members that must be hashed ---- */
void test_link_cache_thin_archive(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *ar = fci_getenv("AR");
    if (ar == NULL || ar[0] == '\0') ar = "ar";
    const char *probe_cc[2] = {cc, "--version"};
    const char *probe_ar[2] = {ar, "--version"};
    if (!link_test_run(probe_cc, 2U) || !link_test_run(probe_ar, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], dep_src[FCI_MAX_PATH];
    char dep_obj[FCI_MAX_PATH], libthin[FCI_MAX_PATH], main_src[FCI_MAX_PATH];
    char main_obj[FCI_MAX_PATH], app[FCI_MAX_PATH], app2[FCI_MAX_PATH];
    char direct[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_thin_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_src, sizeof(dep_src), root, "dep.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_obj, sizeof(dep_obj), root, "dep.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(libthin, sizeof(libthin), root, "libthin.a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_src, sizeof(main_src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_obj, sizeof(main_obj), root, "main.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app2, sizeof(app2), root, "app2"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *dep1 = "int dep(void) { return 1; }\n";
    const char *dep2 = "int dep(void) { return 2; }\n";
    const char *main_text = "int dep(void); int main(void) { return dep() == 1 ? 0 : 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep1, strlen(dep1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(main_src, main_text, strlen(main_text), 0644U, &err), FCI_OK);
    const char *cc_dep[5] = {cc, "-c", dep_src, "-o", dep_obj};
    const char *cc_main[5] = {cc, "-c", main_src, "-o", main_obj};
    const char *ar_argv[5] = {ar, "rcsT", libthin, dep_obj, NULL};
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(cc_main, 5U));
    if (!link_test_run(ar_argv, 4U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    /* Toolchains without thin-archive support skip the regression. */
    const char *probe_link[7] = {cc, main_obj, "-L", root, "-lthin", "-o", direct};
    if (!link_test_run(probe_link, 7U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[7] = {cc, main_obj, "-L", root, "-lthin", "-o", app};
    const char *run_app[2] = {app, NULL};
    fci_ccache_stats_t st1, st2, st3, st4, st5;
    int code = -1;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 7U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 0);

    /* Overwrite the object referenced by the thin archive without rebuilding
     * the archive: its bytes (and command line) stay unchanged. */
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep2, strlen(dep2), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 7U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cacheable && !st2.cache_hit && fci_file_exists(app));
    EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 1);

    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 7U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && st3.cache_hit && fci_file_exists(app));

    /* Explicit thin archive inputs use the same transitive member hashing. */
    const char *explicit_argv[6] = {cc, main_obj, libthin, "-o", app2, NULL};
    const char *run_app2[2] = {app2, NULL};
    EXPECT_EQ_U64(fci_ccache_exec(&copts, explicit_argv, 5U, &st4, &err), FCI_OK);
    EXPECT_EQ_U64(st4.exit_code, 0);
    EXPECT_TRUE(st4.cacheable && !st4.cache_hit);
    EXPECT_TRUE(link_test_exit(run_app2, 1U, &code) && code == 1);
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep1, strlen(dep1), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_EQ_U64(fci_remove_file(app2), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, explicit_argv, 5U, &st5, &err), FCI_OK);
    EXPECT_EQ_U64(st5.exit_code, 0);
    EXPECT_TRUE(st5.cacheable && !st5.cache_hit && fci_file_exists(app2));
    EXPECT_TRUE(link_test_exit(run_app2, 1U, &code) && code == 0);

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8g3. ar member header metadata (timestamps) must not bust link cache ---- */
void test_link_cache_archive_metadata_ignored(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *ar = fci_getenv("AR");
    if (ar == NULL || ar[0] == '\0') ar = "ar";
    const char *probe_cc[2] = {cc, "--version"};
    const char *probe_ar[2] = {ar, "--version"};
    if (!link_test_run(probe_cc, 2U) || !link_test_run(probe_ar, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], dep_src[FCI_MAX_PATH];
    char dep_obj[FCI_MAX_PATH], libdep[FCI_MAX_PATH], main_src[FCI_MAX_PATH];
    char main_obj[FCI_MAX_PATH], app[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_armeta_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_src, sizeof(dep_src), root, "dep.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_obj, sizeof(dep_obj), root, "dep.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(libdep, sizeof(libdep), root, "libdep.a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_src, sizeof(main_src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_obj, sizeof(main_obj), root, "main.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *dep1 = "int dep(void) { return 1; }\n";
    const char *dep2 = "int dep(void) { return 2; }\n";
    const char *main_text = "int dep(void); int main(void) { return dep() == 1 ? 0 : 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep1, strlen(dep1), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(main_src, main_text, strlen(main_text), 0644U, &err), FCI_OK);
    const char *cc_dep[5] = {cc, "-c", dep_src, "-o", dep_obj};
    const char *cc_main[5] = {cc, "-c", main_src, "-o", main_obj};
    const char *ar_argv[5] = {ar, "rcs", libdep, dep_obj, NULL};
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(cc_main, 5U));
    EXPECT_TRUE(link_test_run(ar_argv, 4U));

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[5] = {cc, main_obj, libdep, "-o", app};
    const char *run_app[2] = {app, NULL};
    fci_ccache_stats_t st1, st2, st3;
    int code = -1;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 0);

    /* Simulate a non-deterministic archiver: same members, different header
     * date field (the linker never uses it). The link must be a cache hit. */
    uint8_t *abuf = NULL;
    size_t   alen = 0U;
    EXPECT_EQ_U64(fci_read_file(libdep, 16U * 1024U * 1024U, &abuf, &alen, NULL), FCI_OK);
    EXPECT_TRUE(abuf != NULL && alen > 40U && memcmp(abuf, "!<arch>\n", 8U) == 0);
    if (abuf != NULL && alen > 40U) {
        memcpy(abuf + 24U, "1700000000  ", 12U); /* date field of first member */
        EXPECT_EQ_U64(fci_write_file_atomic(libdep, abuf, alen, 0644U, &err), FCI_OK);
    }
    free(abuf);
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cacheable && st2.cache_hit && fci_file_exists(app));
    EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 0);

    /* Changing member content must still invalidate the cached link. */
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep2, strlen(dep2), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(ar_argv, 4U));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && !st3.cache_hit && fci_file_exists(app));
    EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 1);

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8g4. Dynamic -l resolution hashes the selected shared object, not an unused archive ---- */
void test_link_cache_shared_preferred_over_static(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *ar = fci_getenv("AR");
    if (ar == NULL || ar[0] == '\0') ar = "ar";
    const char *probe_cc[2] = {cc, "--version"};
    const char *probe_ar[2] = {ar, "--version"};
    if (!link_test_run(probe_cc, 2U) || !link_test_run(probe_ar, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], dep_src[FCI_MAX_PATH];
    char dep_obj[FCI_MAX_PATH], liba[FCI_MAX_PATH], libsh[FCI_MAX_PATH];
    char main_src[FCI_MAX_PATH], main_obj[FCI_MAX_PATH], app[FCI_MAX_PATH];
#if defined(__APPLE__)
    const char *sh_flag = "-dynamiclib";
    const char *sh_leaf = "libdep.dylib";
#else
    const char *sh_flag = "-shared";
    const char *sh_leaf = "libdep.so";
#endif
    (void)snprintf(root, sizeof(root), ".fastci_t_libpick_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_src, sizeof(dep_src), root, "dep.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_obj, sizeof(dep_obj), root, "dep.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(liba, sizeof(liba), root, "libdep.a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(libsh, sizeof(libsh), root, sh_leaf), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_src, sizeof(main_src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_obj, sizeof(main_obj), root, "main.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *dep_sh = "int dep(void) { return 2; }\n";
    const char *dep_static = "int dep(void) { return 9; }\n";
    const char *dep_sh2 = "int dep(void) { return 3; }\n";
    const char *main_text = "int dep(void); int main(void) { return dep() == 2 ? 0 : 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep_sh, strlen(dep_sh), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(main_src, main_text, strlen(main_text), 0644U, &err), FCI_OK);
    const char *cc_main[5] = {cc, "-c", main_src, "-o", main_obj};
    EXPECT_TRUE(link_test_run(cc_main, 5U));
    const char *sh_argv[7] = {cc, "-fPIC", sh_flag, dep_src, "-o", libsh, NULL};
    if (!link_test_run(sh_argv, 6U)) {
        (void)fci_remove_tree(root, NULL);
        return; /* platform cannot build a shared library this way */
    }
    /* Static archive with different behavior: linker must prefer the shared one. */
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep_static, strlen(dep_static), 0644U, &err), FCI_OK);
    const char *cc_dep[5] = {cc, "-c", dep_src, "-o", dep_obj};
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    const char *ar_argv[5] = {ar, "rcs", liba, dep_obj, NULL};
    EXPECT_TRUE(link_test_run(ar_argv, 4U));

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    char rpath_arg[FCI_MAX_PATH + 16U];
    (void)snprintf(rpath_arg, sizeof(rpath_arg), "-Wl,-rpath,%s", root);
    const char *link_argv[9] = {cc, main_obj, "-L", root, "-ldep", "-o", app,
                                rpath_arg, NULL};
    const char *run_app[2] = {app, NULL};
    fci_ccache_stats_t st1, st2, st3;
    int code = -1;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 8U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 0);

    /* Editing the unused static archive must not invalidate the cached link. */
    const char *dep_static2 = "int dep(void) { return 7; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep_static2, strlen(dep_static2), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(ar_argv, 4U));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 8U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cacheable && st2.cache_hit && fci_file_exists(app));
    EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 0);

    /* Editing the selected shared object must invalidate the cached link. */
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep_sh2, strlen(dep_sh2), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(sh_argv, 6U));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 8U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && !st3.cache_hit && fci_file_exists(app));
    EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 1);

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8g5. ld64 -lto_library stops -l parsing and hashes LTO library metadata ---- */
void test_link_cache_lto_library_option(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe_cc[2] = {cc, "--version"};
    if (!link_test_run(probe_cc, 2U)) {
        return;
    }
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH];
    char main_obj[FCI_MAX_PATH], extra_src[FCI_MAX_PATH], extra_obj[FCI_MAX_PATH];
    char app[FCI_MAX_PATH], lto[FCI_MAX_PATH], driver[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_lto_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_obj, sizeof(main_obj), root, "main.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(extra_src, sizeof(extra_src), root, "extra.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(extra_obj, sizeof(extra_obj), root, "extra.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(lto, sizeof(lto), root, "libLTO.dylib"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(driver, sizeof(driver), root, "clang"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *main_text = "int main(void) { return 0; }\n";
    const char *extra_text = "int extra_sym(void) { return 1; }\n";
    const char *script_fmt =
        "#!/bin/sh\n"
        "for a in \"$@\"; do\n"
        "  if [ \"$a\" = \"-###\" ]; then\n"
        "    printf '%%s\\n' \"-lto_library %s %s\" >&2\n"
        "    exit 0\n"
        "  fi\n"
        "done\n"
        "exec \"%s\" \"$@\"\n";
    char script[4U * FCI_MAX_PATH + 1024U];
    (void)snprintf(script, sizeof(script), script_fmt, lto, extra_obj, cc);
    EXPECT_EQ_U64(fci_write_file_atomic(src, main_text, strlen(main_text), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(extra_src, extra_text, strlen(extra_text), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(lto, "lto-v1", 6U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(driver, script, strlen(script), 0755U, &err), FCI_OK);
#if !defined(FCI_OS_WINDOWS)
    EXPECT_EQ_U64((uint64_t)chmod(driver, 0755), 0U);
#endif
    const char *cc_main[5] = {cc, "-c", src, "-o", main_obj};
    const char *cc_extra[5] = {cc, "-c", extra_src, "-o", extra_obj};
    EXPECT_TRUE(link_test_run(cc_main, 5U));
    EXPECT_TRUE(link_test_run(cc_extra, 5U));

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[5] = {driver, main_obj, "-o", app, NULL};
    fci_ccache_stats_t st1, st2, st3;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 4U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit && fci_file_exists(app));

    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 4U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cacheable && st2.cache_hit && fci_file_exists(app));

    /* A changed LTO library metadata must invalidate the cached link. */
    EXPECT_EQ_U64(fci_write_file_atomic(lto, "lto-v2-longer", 13U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 4U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && !st3.cache_hit && fci_file_exists(app));

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8k. Libraries in the driver's default search path are hashed ---- */
void test_link_cache_default_library_dir(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *ar = fci_getenv("AR");
    if (ar == NULL || ar[0] == '\0') ar = "ar";
    const char *probe_cc[2] = {cc, "--version"};
    const char *probe_ar[2] = {ar, "--version"};
    if (!link_test_run(probe_cc, 2U) || !link_test_run(probe_ar, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], libdir[FCI_MAX_PATH];
    char dep_src[FCI_MAX_PATH], dep_obj[FCI_MAX_PATH], lib[FCI_MAX_PATH];
    char main_src[FCI_MAX_PATH], main_obj[FCI_MAX_PATH], app[FCI_MAX_PATH];
    char probe_app[FCI_MAX_PATH], bopt[FCI_MAX_PATH + 8U];
    (void)snprintf(root, sizeof(root), ".fastci_t_deflib_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(libdir, sizeof(libdir), root, "lib"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_src, sizeof(dep_src), root, "dep.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_obj, sizeof(dep_obj), root, "dep.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(lib, sizeof(lib), root, "lib/libfci_dep.a"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_src, sizeof(main_src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_obj, sizeof(main_obj), root, "main.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(probe_app, sizeof(probe_app), root, "probe"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(libdir, NULL), FCI_OK);
    (void)snprintf(bopt, sizeof(bopt), "-B%s/", libdir);

    fci_err_t err;
    fci_err_clear(&err);
    const char *dep_one = "int fci_dep(void) { return 1; }\n";
    const char *dep_two = "int fci_dep(void) { return 2; }\n";
    const char *main_text = "int fci_dep(void); int main(void) { return fci_dep() == 1 ? 0 : 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep_one, strlen(dep_one), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(main_src, main_text, strlen(main_text), 0644U, &err), FCI_OK);
    const char *cc_dep[5] = {cc, "-c", dep_src, "-o", dep_obj};
    const char *cc_main[5] = {cc, "-c", main_src, "-o", main_obj};
    const char *ar_argv[5] = {ar, "rcs", lib, dep_obj};
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(cc_main, 5U));
    EXPECT_TRUE(link_test_run(ar_argv, 4U));

    /* Only drivers that accept -B (GCC/Clang-style) exercise this path. */
    const char *probe_link[7] = {cc, main_obj, bopt, "-lfci_dep", "-o", probe_app};
    if (!link_test_run(probe_link, 6U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }
    EXPECT_EQ_U64(fci_remove_file(probe_app), FCI_OK);

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[7] = {cc, main_obj, bopt, "-lfci_dep", "-o", app};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 6U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit && fci_file_exists(app));

    /* Replace the archive reachable only through the default search path. */
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep_two, strlen(dep_two), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(ar_argv, 4U));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 6U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit && fci_file_exists(app));

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8r. MSVC /analyze and /doc write side outputs a HIT cannot recreate ---- */
void test_msvc_side_output_flags_not_cached(void) {
#if defined(FCI_OS_WINDOWS)
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    char fo_arg[FCI_MAX_PATH + 8U], base[96], leaf[128], xdc[160];
    uint64_t stamp = (uint64_t)fci_now_ns();
    (void)snprintf(base, sizeof(base), "fci_msvc_side_%llu", (unsigned long long)stamp);
    (void)snprintf(leaf, sizeof(leaf), "%s.cpp", base);
    (void)snprintf(xdc, sizeof(xdc), "%s.xdc", base); /* cl writes it in cwd */
    (void)snprintf(root, sizeof(root), ".fastci_t_msvcside_%llu", (unsigned long long)stamp);
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, leaf), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);
    (void)snprintf(fo_arg, sizeof(fo_arg), "/Fo%s", obj);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int f(void) { return 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);

    const char *doc_argv[6] = {"cl", "/nologo", "/doc", "/c", src, fo_arg};
    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv       = doc_argv;
    pspec.argc       = 6U;
    pspec.timeout_ms = 120000U;
    fci_proc_result_t pres;
    memset(&pres, 0, sizeof(pres));
    bool have_cl = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0);
    fci_proc_result_free(&pres);
    if (!have_cl) {
        (void)fci_remove_file(xdc);
        (void)fci_remove_tree(root, NULL);
        return; /* no MSVC toolchain on PATH */
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    fci_ccache_stats_t st;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, doc_argv, 6U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(!st.cacheable && !st.cache_hit);
    EXPECT_TRUE(strstr(st.reason, "/doc") != NULL);

    const char *an_argv[6] = {"cl", "/nologo", "/analyze", "/c", src, fo_arg};
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv       = an_argv;
    pspec.argc       = 6U;
    pspec.timeout_ms = 120000U;
    memset(&pres, 0, sizeof(pres));
    bool have_analyze = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0);
    fci_proc_result_free(&pres);
    if (have_analyze) {
        EXPECT_EQ_U64(fci_ccache_exec(&copts, an_argv, 6U, &st, &err), FCI_OK);
        EXPECT_EQ_U64(st.exit_code, 0);
        EXPECT_TRUE(!st.cacheable && !st.cache_hit);
        EXPECT_TRUE(strstr(st.reason, "/analyze") != NULL);
    }

    (void)fci_remove_file(xdc);
    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8x. macOS linker -filelist embeds objects outside the key ---- */
void test_link_filelist_not_cached(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], dep_src[FCI_MAX_PATH], dep_obj[FCI_MAX_PATH];
    char main_src[FCI_MAX_PATH], main_obj[FCI_MAX_PATH], list[FCI_MAX_PATH];
    char app[FCI_MAX_PATH], direct_app[FCI_MAX_PATH], wl[FCI_MAX_PATH + 24U], text[256];
    (void)snprintf(root, sizeof(root), ".fastci_t_filelist_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_src, sizeof(dep_src), root, "dep.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_obj, sizeof(dep_obj), root, "dep.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_src, sizeof(main_src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_obj, sizeof(main_obj), root, "main.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(list, sizeof(list), root, "objects.list"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct_app, sizeof(direct_app), root, "dapp"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);
    (void)snprintf(wl, sizeof(wl), "-Wl,-filelist,%.4000s", list);

    fci_err_t err;
    fci_err_clear(&err);
    const char *dep_text = "int fci_dep(void) { return 41; }\n";
    const char *main_text = "int fci_dep(void);\nint main(void) { return fci_dep(); }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep_text, strlen(dep_text), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(main_src, main_text, strlen(main_text), 0644U, &err), FCI_OK);
    const char *cc_dep[5] = {cc, "-c", dep_src, "-o", dep_obj};
    const char *cc_main[5] = {cc, "-c", main_src, "-o", main_obj};
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_TRUE(link_test_run(cc_main, 5U));
    int ln = snprintf(text, sizeof(text), "%s\n", dep_obj);
    EXPECT_TRUE(ln > 0 && (size_t)ln < sizeof(text));
    EXPECT_EQ_U64(fci_write_file_atomic(list, text, strlen(text), 0644U, &err), FCI_OK);

    /* GNU ld does not know -filelist; only ld64 (macOS) exercises this. */
    const char *probe_link[5] = {cc, main_obj, wl, "-o", direct_app};
    if (!link_test_run(probe_link, 5U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[5] = {cc, main_obj, wl, "-o", app};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(!st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(fci_file_exists(app));

    const char *dep_two = "int fci_dep(void) { return 51; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep_two, strlen(dep_two), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_test_run(cc_dep, 5U));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cacheable && !st2.cache_hit);
    EXPECT_TRUE(fci_file_exists(app));

    const char *run_argv[1] = {app};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv = run_argv;
    spec.argc = 1U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    EXPECT_TRUE(fci_proc_run(&spec, &res, NULL) == FCI_OK);
    EXPECT_EQ_U64((uint64_t)res.exit_code, 51U);
    fci_proc_result_free(&res);

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8ab. Attached -T<script> is a linker input, not a flag ---- */
void test_link_script_attached_not_cached(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    char script[FCI_MAX_PATH], app[FCI_MAX_PATH], dapp1[FCI_MAX_PATH], dapp2[FCI_MAX_PATH];
    char wl[FCI_MAX_PATH * 2U];
    (void)snprintf(root, sizeof(root), ".fastci_t_lscript_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(script, sizeof(script), root, "layout.ld"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dapp1, sizeof(dapp1), root, "dapp1"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dapp2, sizeof(dapp2), root, "dapp2"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);
    (void)snprintf(wl, sizeof(wl), "-Wl,-T%s", script);

    fci_err_t err;
    fci_err_clear(&err);
    const char *src_text = "void _start(void) { }\n";
    const char *script1 =
        "ENTRY(_start)\n"
        "SECTIONS { . = 0x400000; .text : { *(.text) } .data : { *(.data) } .bss : { *(.bss) } }\n";
    const char *script2 =
        "ENTRY(_start)\n"
        "SECTIONS { . = 0x500000; .text : { *(.text) } .data : { *(.data) } .bss : { *(.bss) } }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_text, strlen(src_text), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(script, script1, strlen(script1), 0644U, &err), FCI_OK);
    const char *cc_src[6] = {cc, "-fno-stack-protector", "-c", src, "-o", obj};
    EXPECT_TRUE(link_test_run(cc_src, 6U));

    const char *probe_link[6] = {cc, "-nostdlib", obj, wl, "-o", dapp1};
    if (!link_test_run(probe_link, 6U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[6] = {cc, "-nostdlib", obj, wl, "-o", app};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 6U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(!st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(fci_file_exists(app));

    EXPECT_EQ_U64(fci_write_file_atomic(script, script2, strlen(script2), 0644U, &err), FCI_OK);
    const char *probe2[6] = {cc, "-nostdlib", obj, wl, "-o", dapp2};
    EXPECT_TRUE(link_test_run(probe2, 6U));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 6U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cacheable && !st2.cache_hit);
    EXPECT_TRUE(fci_file_exists(app));
    fci_digest_t d1, d2;
    EXPECT_EQ_U64(fci_blake3_file(app, &d1, NULL, &err), FCI_OK);
    EXPECT_EQ_U64(fci_blake3_file(dapp2, &d2, NULL, &err), FCI_OK);
    EXPECT_TRUE(fci_digest_eq(&d1, &d2));

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8aa. Sanitizer links pull implicit runtimes and are not cached ---- */
void test_link_sanitizer_not_cached(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    char app[FCI_MAX_PATH], dapp[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_asanlink_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dapp, sizeof(dapp), root, "dapp"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int main(void) { return 0; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    const char *cc_src[5] = {cc, "-c", src, "-o", obj};
    EXPECT_TRUE(link_test_run(cc_src, 5U));

    /* No sanitizer runtime on this toolchain: skip. */
    const char *probe_link[5] = {cc, obj, "-fsanitize=address", "-o", dapp};
    if (!link_test_run(probe_link, 5U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[5] = {cc, obj, "-fsanitize=address", "-o", app};
    fci_ccache_stats_t st;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(!st.cacheable && !st.cache_hit);
    EXPECT_TRUE(fci_file_exists(app));

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8ac. Implicit startup files (crt1/Scrt1) are part of the link key ---- */
void test_link_implicit_startfile_not_stale(void) {
#if !defined(FCI_OS_WINDOWS) && (defined(__x86_64__) || defined(__amd64__))
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], bdir[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], start[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    char scrt1[FCI_MAX_PATH], crt1[FCI_MAX_PATH];
    char app[FCI_MAX_PATH], d42[FCI_MAX_PATH], d43[FCI_MAX_PATH];
    char bopt[FCI_MAX_PATH + 4U];
    (void)snprintf(root, sizeof(root), ".fastci_t_implsf_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(bdir, sizeof(bdir), root, "b"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(start, sizeof(start), root, "start.s"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(scrt1, sizeof(scrt1), root, "b/Scrt1.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(crt1, sizeof(crt1), root, "b/crt1.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(d42, sizeof(d42), root, "direct42"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(d43, sizeof(d43), root, "direct43"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(bdir, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *unit = "int main(void) { return 0; }\n";
    const char *start42 =
        ".text\n.globl _start\n_start:\n mov $60, %eax\n mov $42, %edi\n syscall\n";
    const char *start43 =
        ".text\n.globl _start\n_start:\n mov $60, %eax\n mov $43, %edi\n syscall\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, unit, strlen(unit), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(start, start42, strlen(start42), 0644U, &err),
                  FCI_OK);

    const char *cc_unit[5] = {cc, "-c", src, "-o", obj};
    EXPECT_TRUE(link_test_run(cc_unit, 5U));
    const char *cc_start[5] = {cc, "-c", start, "-o", scrt1};
    EXPECT_TRUE(link_test_run(cc_start, 5U));
    EXPECT_EQ_U64(fci_copy_file(scrt1, crt1, &err), FCI_OK);
    int bwn = snprintf(bopt, sizeof(bopt), "-B%s/", bdir);
    EXPECT_TRUE(bwn > 0 && (size_t)bwn < sizeof(bopt));

    const char *direct42[5] = {cc, bopt, obj, "-o", d42};
    EXPECT_TRUE(link_test_run(direct42, 5U));
    int dcode = 0;
    const char *run_direct[1] = {d42};
    if (!link_test_exit(run_direct, 1U, &dcode) || dcode != 42) {
        (void)fci_remove_tree(root, NULL); /* toolchain ignores -B startfiles */
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[5] = {cc, bopt, obj, "-o", app};
    fci_ccache_stats_t st1, st2, st3;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    const char *run_app[1] = {app};
    EXPECT_TRUE(link_test_exit(run_app, 1U, &dcode) && dcode == 42);

    EXPECT_EQ_U64(fci_write_file_atomic(start, start43, strlen(start43), 0644U, &err),
                  FCI_OK);
    EXPECT_TRUE(link_test_run(cc_start, 5U));
    EXPECT_EQ_U64(fci_copy_file(scrt1, crt1, &err), FCI_OK);
    const char *direct43[5] = {cc, bopt, obj, "-o", d43};
    EXPECT_TRUE(link_test_run(direct43, 5U));
    const char *run_d43[1] = {d43};
    EXPECT_TRUE(link_test_exit(run_d43, 1U, &dcode) && dcode == 43);

    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit);
    EXPECT_TRUE(link_test_exit(run_app, 1U, &dcode) && dcode == 43);

    /* Identical relink is still a hit: the implicit hash is stable. */
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cache_hit);
    EXPECT_TRUE(link_test_exit(run_app, 1U, &dcode) && dcode == 43);

    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 8ae. -fuse-ld= linker identity is part of the link key ---- */
void test_link_fuse_ld_not_stale(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], bdir[FCI_MAX_PATH], fake[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], app[FCI_MAX_PATH], direct[FCI_MAX_PATH];
    char marker[FCI_MAX_PATH], script[1024], script2[1200];
    (void)snprintf(root, sizeof(root), ".fastci_t_fuseld_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(bdir, sizeof(bdir), root, "bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fake, sizeof(fake), root, "bin/ld.lld"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "main.o"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(direct, sizeof(direct), root, "direct"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(marker, sizeof(marker), root, "marker"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(bdir, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *src_text = "int main(void) { return 0; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, src_text, strlen(src_text), 0644U, &err),
                  FCI_OK);
    const char *cc_obj[5] = {cc, "-c", src, "-o", obj};
    if (!link_test_run(cc_obj, 5U)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    const char *old_path = fci_getenv("PATH");
    if (old_path == NULL) old_path = "";
    char old_copy[FCI_MAX_PATH];
    (void)snprintf(old_copy, sizeof(old_copy), "%s", old_path);
    char new_path[FCI_MAX_PATH * 2U];
    int  npn = snprintf(new_path, sizeof(new_path), "%s:%s", bdir, old_copy);
    if (npn <= 0 || (size_t)npn >= sizeof(new_path)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    int sn = snprintf(script, sizeof(script),
                      "#!/bin/sh\necho used >> \"%s\"\nexec ld \"$@\"\n", marker);
    int sn2 = snprintf(script2, sizeof(script2),
                       "#!/bin/sh\necho used >> \"%s\"\nexec ld \"$@\"\n# v2\n", marker);
    if (sn <= 0 || (size_t)sn >= sizeof(script) ||
        sn2 <= 0 || (size_t)sn2 >= sizeof(script2)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }
    EXPECT_EQ_U64(fci_write_file_atomic(fake, script, (size_t)sn, 0755U, &err), FCI_OK);
    EXPECT_EQ_U64(setenv("PATH", new_path, 1), 0);

    const char *direct_argv[5] = {cc, "-fuse-ld=lld", obj, "-o", direct};
    int dcode = 0;
    const char *run_direct[1] = {direct};
    if (!link_test_run(direct_argv, 5U) || !fci_file_exists(marker) ||
        !link_test_exit(run_direct, 1U, &dcode) || dcode != 0) {
        EXPECT_EQ_U64(setenv("PATH", old_copy, 1), 0);
        (void)fci_remove_tree(root, NULL);
        return; /* compiler ignores -fuse-ld or has no lld */
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *link_argv[5] = {cc, "-fuse-ld=lld", obj, "-o", app};
    const char *run_app[1]   = {app};
    fci_ccache_stats_t st1, st2, st3;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(link_test_exit(run_app, 1U, &dcode) && dcode == 0);

    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cache_hit);

    /* Same flag and objects, different linker binary -> must miss. */
    EXPECT_EQ_U64(fci_write_file_atomic(fake, script2, (size_t)sn2, 0755U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, link_argv, 5U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(!st3.cache_hit);
    EXPECT_TRUE(link_test_exit(run_app, 1U, &dcode) && dcode == 0);

    EXPECT_EQ_U64(setenv("PATH", old_copy, 1), 0);
    (void)fci_remove_tree(root, NULL);
#endif
}
void test_msvc_import_not_cached(void) {
#if defined(FCI_OS_WINDOWS)
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], idl[FCI_MAX_PATH], tlb[FCI_MAX_PATH];
    char hdr[FCI_MAX_PATH], src[FCI_MAX_PATH], outdir[FCI_MAX_PATH];
    char directdir[FCI_MAX_PATH], obj[FCI_MAX_PATH], dobj[FCI_MAX_PATH];
    char fo[FCI_MAX_PATH + 8U], dfo[FCI_MAX_PATH + 8U], inc[FCI_MAX_PATH + 8U];
    char tlh[FCI_MAX_PATH], tli[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_import_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(idl, sizeof(idl), root, "demo.idl"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(tlb, sizeof(tlb), root, "demo.tlb"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(hdr, sizeof(hdr), root, "demo.h"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "test.cpp"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(outdir, sizeof(outdir), root, "out"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(directdir, sizeof(directdir), root, "direct"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "out/test.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dobj, sizeof(dobj), root, "direct/test.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(tlh, sizeof(tlh), root, "out/demo.tlh"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(tli, sizeof(tli), root, "out/demo.tli"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(outdir, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(directdir, NULL), FCI_OK);

    static const char k_idl[] =
        "import \"oaidl.idl\";\n"
        "[ uuid(12345678-1234-1234-1234-1234567890ab), version(1.0) ]\n"
        "library DemoLib\n"
        "{\n"
        "    [ uuid(12345678-1234-1234-1234-1234567890ac) ]\n"
        "    interface IDemo : IUnknown\n"
        "    {\n"
        "        HRESULT Ping(void);\n"
        "    };\n"
        "};\n";
    static const char k_src[] = "#import \"demo.tlb\"\nint main(void) { return 0; }\n";
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(idl, k_idl, sizeof(k_idl) - 1U, 0644U, &err),
                  FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(src, k_src, sizeof(k_src) - 1U, 0644U, &err),
                  FCI_OK);
    (void)snprintf(fo, sizeof(fo), "/Fo%s", obj);
    (void)snprintf(dfo, sizeof(dfo), "/Fo%s", dobj);
    (void)snprintf(inc, sizeof(inc), "/I%s", root);

    const char *midl_argv[7] = {"midl", "/nologo", "/tlb", tlb, "/h", hdr, idl};
    int code = 0;
    if (!test_win_proc_at(root, midl_argv, 7U, &code) || code != 0 ||
        !fci_file_exists(tlb)) {
        (void)fci_remove_tree(root, NULL); /* no midl/SDK on this runner */
        return;
    }

    const char *direct_argv[6] = {"cl", "/nologo", "/c", src, inc, dfo};
    if (!test_win_proc(direct_argv, 6U, &code) || code != 0) {
        fprintf(stderr, "DBG direct cl code=%d\n", code);
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    const char *cl_argv[6] = {"cl", "/nologo", "/c", src, inc, fo};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, cl_argv, 6U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(!st1.cacheable);
    EXPECT_TRUE(strstr(st1.reason, "#import") != NULL);
    EXPECT_TRUE(fci_file_exists(tlh) && fci_file_exists(tli));

    EXPECT_EQ_U64(fci_remove_file(tlh), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(tli), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, cl_argv, 6U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(!st2.cache_hit);
    EXPECT_TRUE(fci_file_exists(tlh) && fci_file_exists(tli));

    (void)fci_remove_tree(root, NULL);
#endif
}
void test_link_cache_cross_process_gc(void) {
#if !defined(_MSC_VER) && defined(FASTCI_TEST_BIN)
    int  failed_before = g_failed;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_lkc_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

#if defined(FCI_OS_WINDOWS)
    char cache_prefix[FCI_MAX_PATH];
    char long_rel[96];
    (void)snprintf(long_rel, sizeof(long_rel), ".fastci_t_lkc_cache_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cache_prefix, sizeof(cache_prefix), cwd, long_rel), FCI_OK);
    (void)snprintf(cache, sizeof(cache), "%s", cache_prefix);
    size_t off = strlen(cache);
    for (unsigned k = 0U; k < 3U; ++k) {
        char part[81];
        memset(part, (int)('n' + k), 80U);
        part[80] = '\0';
        int n = snprintf(cache + off, sizeof(cache) - off, "/%s", part);
        EXPECT_TRUE(n > 0 && off + (size_t)n < sizeof(cache));
        off += (size_t)n;
    }
    EXPECT_TRUE(off > 260U);
    EXPECT_EQ_U64(fci_mkdir_p(cache, NULL), FCI_OK);
#else
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cache, NULL), FCI_OK);
#endif

    enum { WORKERS = 4 };
    static char s_wdir[WORKERS][FCI_MAX_PATH];
    static char s_src[WORKERS][FCI_MAX_PATH];
    static char s_obj[WORKERS][FCI_MAX_PATH];
    static char s_exe[WORKERS][FCI_MAX_PATH];
    link_stress_worker_t args[WORKERS];
    memset(args, 0, sizeof(args));

    fci_err_t err;
    fci_err_clear(&err);
    for (unsigned i = 0U; i < WORKERS; ++i) {
        char wrel[32];
        (void)snprintf(wrel, sizeof(wrel), "w%u", i);
        EXPECT_EQ_U64(fci_path_join(s_wdir[i], FCI_MAX_PATH, root, wrel), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(s_wdir[i], NULL), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(s_src[i], FCI_MAX_PATH, s_wdir[i], "unit.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(s_obj[i], FCI_MAX_PATH, s_wdir[i], "unit.o"), FCI_OK);
#if defined(FCI_OS_WINDOWS)
        EXPECT_EQ_U64(fci_path_join(s_exe[i], FCI_MAX_PATH, s_wdir[i], "unit.exe"), FCI_OK);
#else
        EXPECT_EQ_U64(fci_path_join(s_exe[i], FCI_MAX_PATH, s_wdir[i], "unit.bin"), FCI_OK);
#endif
        char text[128];
        int  n = snprintf(text, sizeof(text), "int main(void) { return %d; }\n", 40 + (int)i);
        EXPECT_TRUE(n > 0 && (size_t)n < sizeof(text));
        EXPECT_EQ_U64(fci_write_file_atomic(s_src[i], text, (size_t)n, 0644U, &err), FCI_OK);
        EXPECT_TRUE(link_stress_compile(s_src[i], s_obj[i], &err));

        args[i].cache_dir = cache;
        args[i].obj       = s_obj[i];
        args[i].exe       = s_exe[i];
        args[i].expect    = 40 + (int)i;
    }

    /* Phase 1 seeds the cache; phase 2 deletes the executables and must hit. */
    EXPECT_TRUE(link_stress_batch(cache, args, WORKERS, "4096", 1U));
    EXPECT_TRUE(link_stress_batch(cache, args, WORKERS, "4096", 1U));

    fci_ccache_summary_t sum;
    memset(&sum, 0, sizeof(sum));
    EXPECT_EQ_U64(fci_ccache_summary(cache, &sum, &err), FCI_OK);
    EXPECT_TRUE(sum.hits >= WORKERS);
    EXPECT_EQ_U64(sum.failed, 0U);

    /* Phase 3: new object content -> the link key must change. A stale hit would
     * run the old executable (40+i instead of 50+i). */
    for (unsigned i = 0U; i < WORKERS; ++i) {
        char text[128];
        int  n = snprintf(text, sizeof(text), "int main(void) { return %d; }\n", 50 + (int)i);
        EXPECT_TRUE(n > 0 && (size_t)n < sizeof(text));
        EXPECT_EQ_U64(fci_write_file_atomic(s_src[i], text, (size_t)n, 0644U, &err), FCI_OK);
        EXPECT_TRUE(link_stress_compile(s_src[i], s_obj[i], &err));
        args[i].expect = 50 + (int)i;
    }

    /* Aggressive GC: hits and misses must both return the new executable. */
    EXPECT_TRUE(link_stress_batch(cache, args, WORKERS, "0", 1U));
    EXPECT_TRUE(link_stress_batch(cache, args, WORKERS, "0", 2U));

    if (g_failed != failed_before) {
        const char *keep = getenv("FASTCI_TEST_KEEP");
        if (keep != NULL && keep[0] != '\0') {
            fprintf(stderr, "KEEP link-cache stress workspace: %s (cache %s)\n", root, cache);
            return;
        }
    }
    (void)fci_remove_tree(root, NULL);
#if defined(FCI_OS_WINDOWS)
    (void)fci_remove_tree(cache_prefix, NULL);
#endif
#endif /* !_MSC_VER */
}
/* A link hit must never be reported when the executable blob is missing:
 * deleting it must force a relink, never leave the output absent. */
void test_link_cache_missing_blob(void) {
#if !defined(_MSC_VER) && defined(FASTCI_TEST_BIN)
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], exe[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_lkblob_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.o"), FCI_OK);
#if defined(FCI_OS_WINDOWS)
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "unit.exe"), FCI_OK);
#else
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "unit.bin"), FCI_OK);
#endif

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int main(void) { return 60; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    EXPECT_TRUE(link_stress_compile(src, obj, &err));

    link_stress_worker_t w;
    memset(&w, 0, sizeof(w));
    w.cache_dir = cache;
    w.obj       = obj;
    w.exe       = exe;
    w.expect    = 60;
    link_stress_worker(&w);
    EXPECT_TRUE(w.ok);

    char blobs[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(blobs, sizeof(blobs), cache, "blobs"), FCI_OK);
    fci_str_list_t files;
    memset(&files, 0, sizeof(files));
    EXPECT_EQ_U64(fci_walk_files(blobs, true, &files, &err), FCI_OK);
    unsigned removed = 0U;
    for (size_t i = 0U; i < files.count; ++i) {
        char full[FCI_MAX_PATH];
        if (fci_path_join(full, sizeof(full), blobs, files.paths[i]) != FCI_OK) {
            continue;
        }
        fci_stat_t st;
        if (fci_stat(full, &st) == FCI_OK && st.exists && !st.is_dir && st.size > 0U &&
            fci_remove_file(full) == FCI_OK) {
            removed++;
        }
    }
    fci_str_list_free(&files);
    EXPECT_TRUE(removed >= 1U);

    /* Metadata blob remains; the executable blob does not. Must relink. */
    link_stress_worker(&w);
    EXPECT_TRUE(w.ok);
    EXPECT_TRUE(fci_file_exists(exe));

    (void)fci_remove_tree(root, NULL);
#endif /* !_MSC_VER */
}
#if (defined(_MSC_VER))
#if (defined(FCI_OS_WINDOWS))
/* /Zi + /Fd emit a sidecar PDB whose path is build-directory specific. The
 * wrapper intentionally bails (no cache): each invocation must run cl, and the
 * PDB must be recreated even after deleting it. */
void test_msvc_pdb_side_output_passthrough(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH], pdb[FCI_MAX_PATH];
    uint64_t stamp = (uint64_t)fci_now_ns();
    (void)snprintf(root, sizeof(root), ".fastci_t_msvcpdb_%llu", (unsigned long long)stamp);
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(pdb, sizeof(pdb), root, "unit.pdb"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    const char *cl_bin = FASTCI_TEST_CC;
    bool have_cl = fci_file_exists(cl_bin);
    if (!have_cl) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int f(void) { return 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    char fo[FCI_MAX_PATH + 8U];
    char fd[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s", obj);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fo));
    fn = snprintf(fd, sizeof(fd), "/Fd%s", pdb);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fd));
    const char *argv[7] = {cl_bin, "/nologo", "/Zi", fd, "/c", src, fo};

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    fci_ccache_stats_t st;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(!st.cacheable);
    EXPECT_TRUE(!st.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));
    EXPECT_TRUE(fci_file_exists(pdb));
    fci_stat_t pst;
    EXPECT_EQ_U64(fci_stat(pdb, &pst), FCI_OK);
    EXPECT_TRUE(pst.size > 0U);

    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(pdb), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(!st.cacheable);
    EXPECT_TRUE(!st.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));
    EXPECT_TRUE(fci_file_exists(pdb));

    (void)fci_remove_tree(root, NULL);
}
#endif

#endif

#if (defined(_MSC_VER))
#if (defined(FCI_OS_WINDOWS))
/* CMake's Ninja generator passes /Fd<target>.pdb to every cl compile, even in
 * Release where /Zi is absent and cl produces no PDB. /Fd alone must not
 * disable caching (it made every CMake+MSVC build a pass-through). */
void test_msvc_fd_without_zi_cached(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH];
    char obj[FCI_MAX_PATH], pdb[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_msvcfd_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(pdb, sizeof(pdb), root, "unit.pdb"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    const char *cl_bin = FASTCI_TEST_CC;
    bool have_cl = fci_file_exists(cl_bin);
    if (!have_cl) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int fci_fd_only(int x) { return x + 3; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    char fo[FCI_MAX_PATH + 8U];
    char fd[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s", obj);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fo));
    fn = snprintf(fd, sizeof(fd), "/Fd%s", pdb);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fd));
    const char *argv[7] = {cl_bin, "/nologo", "/O2", fd, "/c", src, fo};

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    fci_ccache_stats_t st;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(st.cacheable);
    EXPECT_TRUE(!st.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));
    EXPECT_TRUE(!fci_file_exists(pdb));

    uint8_t *obj1 = NULL;
    size_t   obj1_len = 0U;
    EXPECT_EQ_U64(fci_read_file(obj, 16U * 1024U * 1024U, &obj1, &obj1_len, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 7U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(st.cacheable && st.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));
    uint8_t *obj2 = NULL;
    size_t   obj2_len = 0U;
    EXPECT_EQ_U64(fci_read_file(obj, 16U * 1024U * 1024U, &obj2, &obj2_len, &err), FCI_OK);
    EXPECT_EQ_U64(obj2_len, obj1_len);
    EXPECT_TRUE(obj1 != NULL && obj2 != NULL && memcmp(obj1, obj2, obj1_len) == 0);
    free(obj1);
    free(obj2);

    (void)fci_remove_tree(root, NULL);
}
#endif

#endif

#if (defined(_MSC_VER))
#if (defined(FCI_OS_WINDOWS))
/* MSBuild/Visual Studio commonly pass /Fo$(IntDir)\ (a directory with a
 * trailing backslash). cl writes <dir>\<source>.obj; derive that output so
 * such projects are cacheable instead of treating the directory as a blob. */
void test_msvc_fo_directory_cached(void) {
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH];
    char out_dir[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_msvcfo_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_dir, sizeof(out_dir), root, "obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), out_dir, "unit.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(out_dir, NULL), FCI_OK);

    const char *cl_bin = FASTCI_TEST_CC;
    if (!fci_file_exists(cl_bin)) {
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int fci_fo_dir(int x) { return x + 5; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    char fo[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s\\", out_dir);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fo));
    const char *argv[6] = {cl_bin, "/nologo", "/O2", "/c", src, fo};

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    fci_ccache_stats_t st;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 6U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(st.cacheable);
    EXPECT_TRUE(!st.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));

    uint8_t *obj1 = NULL;
    size_t   obj1_len = 0U;
    EXPECT_EQ_U64(fci_read_file(obj, 16U * 1024U * 1024U, &obj1, &obj1_len, &err), FCI_OK);
    EXPECT_TRUE(obj1 != NULL && obj1_len > 0U);
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 6U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(st.cacheable && st.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));
    uint8_t *obj2 = NULL;
    size_t   obj2_len = 0U;
    EXPECT_EQ_U64(fci_read_file(obj, 16U * 1024U * 1024U, &obj2, &obj2_len, &err), FCI_OK);
    EXPECT_EQ_U64(obj2_len, obj1_len);
    EXPECT_TRUE(obj1 != NULL && obj2 != NULL && memcmp(obj1, obj2, obj1_len) == 0);
    free(obj1);
    free(obj2);

    (void)fci_remove_tree(root, NULL);
}
#endif

#endif

#if (defined(_MSC_VER))
/* Direct link.exe / lld-link link steps are cached: miss -> hit restores the
 * executable byte-for-byte, object changes invalidate, and `fastci link.exe`
 * works as a direct launcher too. */
void test_msvc_link_cache_direct(void) {
#if defined(FASTCI_TEST_BIN)
    if (!msvc_link_test_tool_available("link")) return;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH], cache2[FCI_MAX_PATH];
    char cache3[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], exe[FCI_MAX_PATH], exe2[FCI_MAX_PATH];
    char exe3[FCI_MAX_PATH];
    char outarg[FCI_MAX_PATH + 16U], outarg2[FCI_MAX_PATH + 16U], outarg3[FCI_MAX_PATH + 16U];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_msvcl_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache2, sizeof(cache2), root, "cache2"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache3, sizeof(cache3), root, "cache3"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "unit.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exe2, sizeof(exe2), root, "unit2.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exe3, sizeof(exe3), root, "unit3.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text1 = "int main(void) { return 7; }\n";
    const char *text2 = "int main(void) { return 9; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text1, strlen(text1), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(src, obj));
    EXPECT_TRUE(msvc_link_test_filename(outarg, sizeof(outarg), "/OUT:%s", exe));
    EXPECT_TRUE(msvc_link_test_filename(outarg2, sizeof(outarg2), "/OUT:%s", exe2));

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    const char *largv[5] = {"link", "/nologo", "/INCREMENTAL:NO", outarg, obj};
    fci_ccache_stats_t st1, st2, st3, st4;

    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 5U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit && fci_file_exists(exe));
    EXPECT_TRUE(msvc_link_test_exit(exe, 7));
    char eq_copy[FCI_MAX_PATH], eq_orig[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(eq_orig, sizeof(eq_orig), root, "unit.orig.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(eq_copy, sizeof(eq_copy), root, "unit.hit.exe"), FCI_OK);
    EXPECT_TRUE(msvc_link_test_copy(exe, eq_orig));

    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 5U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cacheable && st2.cache_hit && fci_file_exists(exe));
    EXPECT_TRUE(msvc_link_test_exit(exe, 7));
    EXPECT_TRUE(msvc_link_test_same_file(eq_orig, exe));

    /* Recompiling the object changes its bytes -> link miss and new behavior. */
    EXPECT_EQ_U64(fci_write_file_atomic(src, text2, strlen(text2), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(src, obj));
    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 5U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && !st3.cache_hit && fci_file_exists(exe));
    EXPECT_TRUE(msvc_link_test_exit(exe, 9));
    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 5U, &st4, &err), FCI_OK);
    EXPECT_TRUE(st4.cacheable && st4.cache_hit && fci_file_exists(exe));
    EXPECT_TRUE(msvc_link_test_exit(exe, 9));

    /* Direct `fastci link.exe ...` launcher path, using FASTCI_CACHE_DIR. */
    fci_env_kv_t env[1] = {{"FASTCI_CACHE_DIR", cache2}};
    const char *dargv[6] = {FASTCI_TEST_BIN, "link.exe", "/nologo", "/INCREMENTAL:NO",
                            outarg2, obj};
    fci_proc_spec_t spec;
    fci_proc_result_t res;
    for (unsigned i = 0U; i < 2U; ++i) {
        (void)fci_remove_file(exe2);
        memset(&spec, 0, sizeof(spec));
        spec.argv             = dargv;
        spec.argc             = 6U;
        spec.cwd              = root;
        spec.env              = env;
        spec.env_count        = 1U;
        spec.timeout_ms       = 180000U;
        spec.max_output_bytes = 1024U * 1024U;
        memset(&res, 0, sizeof(res));
        bool ran = (fci_proc_run(&spec, &res, &err) == FCI_OK && res.exit_code == 0);
        if (!ran) cc_stress_dump_failure("fastci link.exe", &res);
        fci_proc_result_free(&res);
        EXPECT_TRUE(ran);
        EXPECT_TRUE(fci_file_exists(exe2));
        EXPECT_TRUE(msvc_link_test_exit(exe2, 9));
    }
    fci_ccache_summary_t sum;
    memset(&sum, 0, sizeof(sum));
    EXPECT_EQ_U64(fci_ccache_summary(cache2, &sum, &err), FCI_OK);
    EXPECT_TRUE(sum.hits >= 1U && sum.misses >= 1U);

    /* `fastci wrap --cache-dir ... -- link ...` child invocation. */
    EXPECT_TRUE(msvc_link_test_filename(outarg3, sizeof(outarg3), "/OUT:%s", exe3));
    const char *wargv[10] = {FASTCI_TEST_BIN, "wrap", "--cache-dir", cache3, "--",
                             "link", "/nologo", "/INCREMENTAL:NO", outarg3, obj};
    for (unsigned i = 0U; i < 2U; ++i) {
        (void)fci_remove_file(exe3);
        memset(&spec, 0, sizeof(spec));
        spec.argv             = wargv;
        spec.argc             = 10U;
        spec.cwd              = root;
        spec.timeout_ms       = 180000U;
        spec.max_output_bytes = 1024U * 1024U;
        memset(&res, 0, sizeof(res));
        bool ran = (fci_proc_run(&spec, &res, &err) == FCI_OK && res.exit_code == 0);
        if (!ran) cc_stress_dump_failure("fastci wrap link", &res);
        fci_proc_result_free(&res);
        EXPECT_TRUE(ran);
        EXPECT_TRUE(fci_file_exists(exe3));
        EXPECT_TRUE(msvc_link_test_exit(exe3, 9));
    }
    memset(&sum, 0, sizeof(sum));
    EXPECT_EQ_U64(fci_ccache_summary(cache3, &sum, &err), FCI_OK);
    EXPECT_TRUE(sum.hits >= 1U && sum.misses >= 1U);

    (void)fci_remove_tree(root, NULL);
#endif
}
#endif

#if (defined(_MSC_VER))
/* cl.exe link mode (`cl obj /Fe:out [/link ...]`) is cached through the same key. */
void test_msvc_cl_link_mode_cached(void) {
#if defined(FASTCI_TEST_BIN)
    if (!msvc_link_test_tool_available("cl")) return;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], exe[FCI_MAX_PATH], exe2[FCI_MAX_PATH];
    char fe[FCI_MAX_PATH + 16U], fe2[FCI_MAX_PATH + 16U];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_msvccllink_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "unit.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exe2, sizeof(exe2), root, "unit2.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text1 = "int main(void) { return 5; }\n";
    const char *text2 = "int main(void) { return 8; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text1, strlen(text1), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(src, obj));
    EXPECT_TRUE(msvc_link_test_filename(fe, sizeof(fe), "/Fe:%s", exe));
    EXPECT_TRUE(msvc_link_test_filename(fe2, sizeof(fe2), "/Fe:%s", exe2));

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    const char *largv[6] = {"cl", "/nologo", obj, fe, "/link", "/INCREMENTAL:NO"};
    fci_ccache_stats_t st1, st2, st3;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 6U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit && fci_file_exists(exe));
    EXPECT_TRUE(msvc_link_test_exit(exe, 5));

    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 6U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cacheable && st2.cache_hit && fci_file_exists(exe));
    EXPECT_TRUE(msvc_link_test_exit(exe, 5));

    /* Plain /Fe form without /link is cached as well. */
    const char *plain[4] = {"cl", "/nologo", obj, fe2};
    fci_ccache_stats_t sp1, sp2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, plain, 4U, &sp1, &err), FCI_OK);
    EXPECT_EQ_U64(sp1.exit_code, 0);
    EXPECT_TRUE(sp1.cacheable && !sp1.cache_hit && fci_file_exists(exe2));
    EXPECT_TRUE(msvc_link_test_exit(exe2, 5));
    EXPECT_EQ_U64(fci_remove_file(exe2), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, plain, 4U, &sp2, &err), FCI_OK);
    EXPECT_TRUE(sp2.cacheable && sp2.cache_hit && fci_file_exists(exe2));

    EXPECT_EQ_U64(fci_write_file_atomic(src, text2, strlen(text2), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(src, obj));
    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 6U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && !st3.cache_hit && fci_file_exists(exe));
    EXPECT_TRUE(msvc_link_test_exit(exe, 8));

    (void)fci_remove_tree(root, NULL);
#endif
}
#endif

#if (defined(_MSC_VER))
/* DLL links cache optional import library/export outputs; a no-export DLL
 * (no .lib/.exp created) still hits and restores the DLL. */
void test_msvc_link_cache_dll_implib(void) {
#if defined(FASTCI_TEST_BIN)
    if (!msvc_link_test_tool_available("link")) return;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char foo_src[FCI_MAX_PATH], foo_obj[FCI_MAX_PATH], dll[FCI_MAX_PATH];
    char lib[FCI_MAX_PATH], exp[FCI_MAX_PATH], dll_orig[FCI_MAX_PATH];
    char lib_orig[FCI_MAX_PATH], exp_orig[FCI_MAX_PATH];
    char noexp_src[FCI_MAX_PATH], noexp_obj[FCI_MAX_PATH], noexp_dll[FCI_MAX_PATH];
    char noexp_lib[FCI_MAX_PATH], noexp_exp[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_msvcdll_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(foo_src, sizeof(foo_src), root, "foo.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(foo_obj, sizeof(foo_obj), root, "foo.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dll, sizeof(dll), root, "foo.dll"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(lib, sizeof(lib), root, "foo_custom.lib"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exp, sizeof(exp), root, "foo_custom.exp"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dll_orig, sizeof(dll_orig), root, "foo.orig.dll"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(lib_orig, sizeof(lib_orig), root, "foo.orig.lib"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exp_orig, sizeof(exp_orig), root, "foo.orig.exp"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(noexp_src, sizeof(noexp_src), root, "noexp.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(noexp_obj, sizeof(noexp_obj), root, "noexp.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(noexp_dll, sizeof(noexp_dll), root, "noexp.dll"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(noexp_lib, sizeof(noexp_lib), root, "noexp.lib"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(noexp_exp, sizeof(noexp_exp), root, "noexp.exp"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *ft = "__declspec(dllexport) int fci_dll_fn(void) { return 3; }\n";
    const char *nt = "int fci_noexp_fn(void) { return 1; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(foo_src, ft, strlen(ft), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(noexp_src, nt, strlen(nt), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(foo_src, foo_obj));
    EXPECT_TRUE(msvc_link_test_compile(noexp_src, noexp_obj));

    char outarg[FCI_MAX_PATH + 16U], impurg[FCI_MAX_PATH + 16U];
    EXPECT_TRUE(msvc_link_test_filename(outarg, sizeof(outarg), "/OUT:%s", dll));
    EXPECT_TRUE(msvc_link_test_filename(impurg, sizeof(impurg), "/IMPLIB:%s", lib));
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    const char *dll_argv[8] = {"link", "/nologo", "/DLL", "/INCREMENTAL:NO",
                               outarg, impurg, "/NOENTRY", foo_obj};
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, dll_argv, 8U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(fci_file_exists(dll) && fci_file_exists(lib) && fci_file_exists(exp));
    EXPECT_TRUE(msvc_link_test_copy(dll, dll_orig));
    EXPECT_TRUE(msvc_link_test_copy(lib, lib_orig));
    EXPECT_TRUE(msvc_link_test_copy(exp, exp_orig));

    (void)fci_remove_file(dll);
    (void)fci_remove_file(lib);
    (void)fci_remove_file(exp);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, dll_argv, 8U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cacheable && st2.cache_hit);
    EXPECT_TRUE(fci_file_exists(dll) && fci_file_exists(lib) && fci_file_exists(exp));
    EXPECT_TRUE(msvc_link_test_same_file(dll_orig, dll));
    EXPECT_TRUE(msvc_link_test_same_file(lib_orig, lib));
    EXPECT_TRUE(msvc_link_test_same_file(exp_orig, exp));

    EXPECT_TRUE(msvc_link_test_filename(outarg, sizeof(outarg), "/OUT:%s", noexp_dll));
    const char *noexp_argv[7] = {"link", "/nologo", "/DLL", "/NOENTRY",
                                 "/INCREMENTAL:NO", outarg, noexp_obj};
    fci_ccache_stats_t sn1, sn2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, noexp_argv, 7U, &sn1, &err), FCI_OK);
    EXPECT_EQ_U64(sn1.exit_code, 0);
    EXPECT_TRUE(sn1.cacheable && !sn1.cache_hit && fci_file_exists(noexp_dll));
    EXPECT_TRUE(!fci_file_exists(noexp_lib) && !fci_file_exists(noexp_exp));
    EXPECT_EQ_U64(fci_remove_file(noexp_dll), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, noexp_argv, 7U, &sn2, &err), FCI_OK);
    EXPECT_EQ_U64(sn2.exit_code, 0);
    EXPECT_TRUE(sn2.cacheable && sn2.cache_hit && fci_file_exists(noexp_dll));
    EXPECT_TRUE(!fci_file_exists(noexp_lib) && !fci_file_exists(noexp_exp));

    (void)fci_remove_tree(root, NULL);
#endif
}
#endif

#if (defined(_MSC_VER))
/* .drectve /DEFAULTLIB from an object is followed into the fixture library;
 * mutating that library in place invalidates the cached link. */
void test_msvc_link_cache_drectve_defaultlib(void) {
#if defined(FASTCI_TEST_BIN)
    if (!msvc_link_test_tool_available("link") || !msvc_link_test_tool_available("lib")) return;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH], libdir[FCI_MAX_PATH];
    char main_src[FCI_MAX_PATH], main_obj[FCI_MAX_PATH];
    char dep_src[FCI_MAX_PATH], dep_obj[FCI_MAX_PATH];
    char dep2_src[FCI_MAX_PATH], dep2_obj[FCI_MAX_PATH];
    char libpath[FCI_MAX_PATH], app[FCI_MAX_PATH], outarg[FCI_MAX_PATH + 16U];
    char libarg[FCI_MAX_PATH + 16U];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_msvcdir_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(libdir, sizeof(libdir), root, "lib"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_src, sizeof(main_src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_obj, sizeof(main_obj), root, "main.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_src, sizeof(dep_src), root, "dep.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_obj, sizeof(dep_obj), root, "dep.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep2_src, sizeof(dep2_src), root, "dep2.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep2_obj, sizeof(dep2_obj), root, "dep2.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(libpath, sizeof(libpath), libdir, "fcimutlib.lib"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(libdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *main_text =
        "#pragma comment(lib, \"fcimutlib\")\n"
        "int fci_dep(void);\n"
        "int main(void) { return fci_dep(); }\n";
    const char *dep_a = "int fci_dep(void) { return 5; }\n";
    const char *dep_b = "int fci_dep(void) { return 6; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(main_src, main_text, strlen(main_text), 0644U, &err),
                  FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep_a, strlen(dep_a), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(dep2_src, dep_b, strlen(dep_b), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(main_src, main_obj));
    EXPECT_TRUE(msvc_link_test_compile(dep_src, dep_obj));
    EXPECT_TRUE(msvc_link_test_compile(dep2_src, dep2_obj));
    EXPECT_TRUE(msvc_link_test_lib(libpath, dep_obj));

    EXPECT_TRUE(msvc_link_test_filename(outarg, sizeof(outarg), "/OUT:%s", app));
    EXPECT_TRUE(msvc_link_test_filename(libarg, sizeof(libarg), "/LIBPATH:%s", libdir));
    const char *largv[6] = {"link", "/nologo", "/INCREMENTAL:NO", outarg, libarg, main_obj};
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    fci_ccache_stats_t st1, st2, st3, st4;

    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 6U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit && fci_file_exists(app));
    EXPECT_TRUE(msvc_link_test_exit(app, 5));

    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 6U, &st2, &err), FCI_OK);
    EXPECT_TRUE(st2.cacheable && st2.cache_hit && msvc_link_test_exit(app, 5));

    /* Replace the library blob in place (same path, same command line). */
    EXPECT_TRUE(msvc_link_test_lib(libpath, dep2_obj));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 6U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && !st3.cache_hit && fci_file_exists(app));
    EXPECT_TRUE(msvc_link_test_exit(app, 6));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, largv, 6U, &st4, &err), FCI_OK);
    EXPECT_TRUE(st4.cacheable && st4.cache_hit && msvc_link_test_exit(app, 6));

    (void)fci_remove_tree(root, NULL);
#endif
}
#endif

#if (defined(_MSC_VER))
/* /LIBPATH and LIB environment changes invalidate the link key, and restoring
 * the earlier search path hits the original entry. */
void test_msvc_link_cache_libpath_and_lib_env(void) {
#if defined(FASTCI_TEST_BIN)
    if (!msvc_link_test_tool_available("link") || !msvc_link_test_tool_available("lib")) return;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char lib1[FCI_MAX_PATH], lib2[FCI_MAX_PATH];
    char main_src[FCI_MAX_PATH], main_obj[FCI_MAX_PATH];
    char dep_src[FCI_MAX_PATH], dep_obj[FCI_MAX_PATH];
    char l1[FCI_MAX_PATH], l2[FCI_MAX_PATH], app[FCI_MAX_PATH], app_env[FCI_MAX_PATH];
    char outarg[FCI_MAX_PATH + 16U], outenv[FCI_MAX_PATH + 16U];
    char lparg1[FCI_MAX_PATH + 16U], lparg2[FCI_MAX_PATH + 16U];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_msvclibpath_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(lib1, sizeof(lib1), root, "lib1"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(lib2, sizeof(lib2), root, "lib2"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_src, sizeof(main_src), root, "main.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(main_obj, sizeof(main_obj), root, "main.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_src, sizeof(dep_src), root, "dep.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(dep_obj, sizeof(dep_obj), root, "dep.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(l1, sizeof(l1), lib1, "fci_lp.lib"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(l2, sizeof(l2), lib2, "fci_lp.lib"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(app_env, sizeof(app_env), root, "app_env.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(lib1, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(lib2, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *main_text =
        "#pragma comment(lib, \"fci_lp\")\n"
        "int fci_lp_dep(void);\n"
        "int main(void) { return fci_lp_dep(); }\n";
    const char *dep_1 = "int fci_lp_dep(void) { return 11; }\n";
    const char *dep_2 = "int fci_lp_dep(void) { return 22; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(main_src, main_text, strlen(main_text), 0644U, &err),
                  FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(main_src, main_obj));
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep_1, strlen(dep_1), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(dep_src, dep_obj));
    EXPECT_TRUE(msvc_link_test_lib(l1, dep_obj));
    EXPECT_EQ_U64(fci_write_file_atomic(dep_src, dep_2, strlen(dep_2), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(dep_src, dep_obj));
    EXPECT_TRUE(msvc_link_test_lib(l2, dep_obj));

    EXPECT_TRUE(msvc_link_test_filename(outarg, sizeof(outarg), "/OUT:%s", app));
    EXPECT_TRUE(msvc_link_test_filename(lparg1, sizeof(lparg1), "/LIBPATH:%s", lib1));
    EXPECT_TRUE(msvc_link_test_filename(lparg2, sizeof(lparg2), "/LIBPATH:%s", lib2));
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;

    const char *lp1[6] = {"link", "/nologo", "/INCREMENTAL:NO", outarg, lparg1, main_obj};
    const char *lp2[6] = {"link", "/nologo", "/INCREMENTAL:NO", outarg, lparg2, main_obj};
    fci_ccache_stats_t st1, st2, st3;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, lp1, 6U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit && msvc_link_test_exit(app, 11));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, lp1, 6U, &st2, &err), FCI_OK);
    EXPECT_TRUE(st2.cacheable && st2.cache_hit && msvc_link_test_exit(app, 11));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, lp2, 6U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && !st3.cache_hit && msvc_link_test_exit(app, 22));
    EXPECT_EQ_U64(fci_remove_file(app), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, lp1, 6U, &st3, &err), FCI_OK);
    EXPECT_TRUE(st3.cacheable && st3.cache_hit && msvc_link_test_exit(app, 11));

    /* LIB env path change (no /LIBPATH on the command line). */
    test_env_slot_t slot[1];
    slot[0].name = "LIB";
    test_env_save_all(slot, 1U);
    const char *orig = (slot[0].was_set && slot[0].orig_val != NULL) ? slot[0].orig_val : "";
    char env_a[16384], env_b[16384];
    int  na = snprintf(env_a, sizeof(env_a), "%s%s%s", orig, orig[0] != '\0' ? ";" : "", lib1);
    int  nb = snprintf(env_b, sizeof(env_b), "%s%s%s", orig, orig[0] != '\0' ? ";" : "", lib2);
    EXPECT_TRUE(na > 0 && (size_t)na < sizeof(env_a));
    EXPECT_TRUE(nb > 0 && (size_t)nb < sizeof(env_b));
    EXPECT_TRUE(msvc_link_test_filename(outenv, sizeof(outenv), "/OUT:%s", app_env));
    const char *env_argv[5] = {"link", "/nologo", "/INCREMENTAL:NO", outenv, main_obj};
    fci_ccache_stats_t se1, se2, se3;
    test_env_set_var("LIB", env_a);
    EXPECT_EQ_U64(fci_remove_file(app_env), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, env_argv, 5U, &se1, &err), FCI_OK);
    EXPECT_EQ_U64(se1.exit_code, 0);
    EXPECT_TRUE(se1.cacheable && !se1.cache_hit && msvc_link_test_exit(app_env, 11));
    EXPECT_EQ_U64(fci_remove_file(app_env), FCI_OK);
    test_env_set_var("LIB", env_b);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, env_argv, 5U, &se2, &err), FCI_OK);
    EXPECT_EQ_U64(se2.exit_code, 0);
    EXPECT_TRUE(se2.cacheable && !se2.cache_hit && msvc_link_test_exit(app_env, 22));
    EXPECT_EQ_U64(fci_remove_file(app_env), FCI_OK);
    test_env_set_var("LIB", env_a);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, env_argv, 5U, &se3, &err), FCI_OK);
    EXPECT_TRUE(se3.cacheable && se3.cache_hit && msvc_link_test_exit(app_env, 11));
    test_env_restore_all(slot, 1U);

    (void)fci_remove_tree(root, NULL);
#endif
}
#endif

#if (defined(_MSC_VER))
/* @response files are expanded for the key but executed verbatim; editing the
 * response file changes the key. */
void test_msvc_link_cache_response_file(void) {
#if defined(FASTCI_TEST_BIN)
    if (!msvc_link_test_tool_available("link")) return;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], exe[FCI_MAX_PATH], rsp[FCI_MAX_PATH];
    char rsp_arg[FCI_MAX_PATH + 4U];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_msvcrsp_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "unit.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(rsp, sizeof(rsp), root, "link.rsp"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int main(void) { return 13; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(src, obj));
    char body[FCI_MAX_PATH * 3U];
    int  b1 = snprintf(body, sizeof(body),
                       "/nologo /INCREMENTAL:NO /OUT:\"%s\" \"%s\"\n", exe, obj);
    EXPECT_TRUE(b1 > 0 && (size_t)b1 < sizeof(body));
    EXPECT_EQ_U64(fci_write_file_atomic(rsp, body, (size_t)b1, 0644U, &err), FCI_OK);
    int ra = snprintf(rsp_arg, sizeof(rsp_arg), "@%s", rsp);
    EXPECT_TRUE(ra > 0 && (size_t)ra < sizeof(rsp_arg));

    const char *argv[2] = {"link", rsp_arg};
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    fci_ccache_stats_t st1, st2, st3;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 2U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit && msvc_link_test_exit(exe, 13));
    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 2U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cacheable && st2.cache_hit && msvc_link_test_exit(exe, 13));

    int b2 = snprintf(body, sizeof(body),
                      "/nologo /INCREMENTAL:NO /OPT:REF /OUT:\"%s\" \"%s\"\n", exe, obj);
    EXPECT_TRUE(b2 > 0 && (size_t)b2 < sizeof(body));
    EXPECT_EQ_U64(fci_write_file_atomic(rsp, body, (size_t)b2, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 2U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && !st3.cache_hit && msvc_link_test_exit(exe, 13));

    (void)fci_remove_tree(root, NULL);
#endif
}
#endif

#if (defined(_MSC_VER))
/* PDB and manifest side outputs are cached and restored; the debug PDB path is
 * part of the key so changing it cannot serve a stale debug binary. */
void test_msvc_link_cache_side_outputs(void) {
#if defined(FASTCI_TEST_BIN)
    if (!msvc_link_test_tool_available("link")) return;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], exe[FCI_MAX_PATH], pdb[FCI_MAX_PATH];
    char pdb2[FCI_MAX_PATH], man_exe[FCI_MAX_PATH], man[FCI_MAX_PATH];
    char exe_orig[FCI_MAX_PATH], pdb_orig[FCI_MAX_PATH], man_orig[FCI_MAX_PATH], man_exe_orig[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_msvcside_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "app.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(pdb, sizeof(pdb), root, "app.pdb"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(pdb2, sizeof(pdb2), root, "other.pdb"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(man_exe, sizeof(man_exe), root, "man.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(man, sizeof(man), root, "man.exe.manifest"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exe_orig, sizeof(exe_orig), root, "app.orig.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(pdb_orig, sizeof(pdb_orig), root, "app.orig.pdb"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(man_orig, sizeof(man_orig), root, "man.orig.manifest"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(man_exe_orig, sizeof(man_exe_orig), root, "man.orig.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int main(void) { return 0; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(src, obj));

    char outarg[FCI_MAX_PATH + 16U], pdbarg[FCI_MAX_PATH + 16U], pdbarg2[FCI_MAX_PATH + 16U];
    EXPECT_TRUE(msvc_link_test_filename(outarg, sizeof(outarg), "/OUT:%s", exe));
    EXPECT_TRUE(msvc_link_test_filename(pdbarg, sizeof(pdbarg), "/PDB:%s", pdb));
    EXPECT_TRUE(msvc_link_test_filename(pdbarg2, sizeof(pdbarg2), "/PDB:%s", pdb2));
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    const char *dargv[7] = {"link", "/nologo", "/DEBUG", "/INCREMENTAL:NO",
                            outarg, pdbarg, obj};
    fci_ccache_stats_t st1, st2, st3;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, dargv, 7U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    EXPECT_TRUE(fci_file_exists(exe) && fci_file_exists(pdb));
    EXPECT_TRUE(msvc_link_test_copy(exe, exe_orig));
    EXPECT_TRUE(msvc_link_test_copy(pdb, pdb_orig));

    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(pdb), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, dargv, 7U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cacheable && st2.cache_hit);
    EXPECT_TRUE(fci_file_exists(exe) && fci_file_exists(pdb));
    EXPECT_TRUE(msvc_link_test_same_file(exe_orig, exe));
    EXPECT_TRUE(msvc_link_test_same_file(pdb_orig, pdb));

    /* Same executable path with a different PDB path embeds a different path. */
    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(pdb), FCI_OK);
    const char *dargv2[7] = {"link", "/nologo", "/DEBUG", "/INCREMENTAL:NO",
                             outarg, pdbarg2, obj};
    EXPECT_EQ_U64(fci_ccache_exec(&copts, dargv2, 7U, &st3, &err), FCI_OK);
    EXPECT_EQ_U64(st3.exit_code, 0);
    EXPECT_TRUE(st3.cacheable && !st3.cache_hit && fci_file_exists(pdb2));

    EXPECT_TRUE(msvc_link_test_filename(outarg, sizeof(outarg), "/OUT:%s", man_exe));
    const char *margv[6] = {"link", "/nologo", "/MANIFEST", "/INCREMENTAL:NO",
                            outarg, obj};
    fci_ccache_stats_t sm1, sm2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, margv, 6U, &sm1, &err), FCI_OK);
    EXPECT_EQ_U64(sm1.exit_code, 0);
    EXPECT_TRUE(sm1.cacheable && !sm1.cache_hit);
    EXPECT_TRUE(fci_file_exists(man_exe) && fci_file_exists(man));
    EXPECT_TRUE(msvc_link_test_copy(man_exe, man_exe_orig));
    EXPECT_TRUE(msvc_link_test_copy(man, man_orig));
    EXPECT_EQ_U64(fci_remove_file(man_exe), FCI_OK);
    EXPECT_EQ_U64(fci_remove_file(man), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, margv, 6U, &sm2, &err), FCI_OK);
    EXPECT_EQ_U64(sm2.exit_code, 0);
    EXPECT_TRUE(sm2.cacheable && sm2.cache_hit);
    EXPECT_TRUE(fci_file_exists(man_exe) && fci_file_exists(man));
    EXPECT_TRUE(msvc_link_test_same_file(man_exe_orig, man_exe));
    EXPECT_TRUE(msvc_link_test_same_file(man_orig, man));

    (void)fci_remove_tree(root, NULL);
#endif
}
#endif

#if (defined(_MSC_VER))
/* Unsupported options, incremental links and unresolved default libraries are
 * transparent pass-throughs: no stale hit is served on a repeat run. */
void test_msvc_link_cache_fallback_not_stale(void) {
#if defined(FASTCI_TEST_BIN)
    if (!msvc_link_test_tool_available("link")) return;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], missing_src[FCI_MAX_PATH], missing_obj[FCI_MAX_PATH];
    char map_exe[FCI_MAX_PATH], map_file[FCI_MAX_PATH];
    char inc_exe[FCI_MAX_PATH], inc_ilk[FCI_MAX_PATH];
    char fast_exe[FCI_MAX_PATH], fast_pdb[FCI_MAX_PATH];
    char unk_exe[FCI_MAX_PATH], missing_exe[FCI_MAX_PATH];
    char out[FCI_MAX_PATH + 16U];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_msvcfallback_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(missing_src, sizeof(missing_src), root, "missing.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(missing_obj, sizeof(missing_obj), root, "missing.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(map_exe, sizeof(map_exe), root, "map.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(map_file, sizeof(map_file), root, "map.map"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(inc_exe, sizeof(inc_exe), root, "inc.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(inc_ilk, sizeof(inc_ilk), root, "inc.ilk"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fast_exe, sizeof(fast_exe), root, "fast.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(fast_pdb, sizeof(fast_pdb), root, "fast.pdb"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(unk_exe, sizeof(unk_exe), root, "unk.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(missing_exe, sizeof(missing_exe), root, "missing.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int main(void) { return 0; }\n";
    const char *missing_text =
        "#pragma comment(lib, \"fci_missing_lib\")\n"
        "int fci_missing_fn(void);\n"
        "int main(void) { return fci_missing_fn(); }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(missing_src, missing_text, strlen(missing_text), 0644U,
                                        &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile(src, obj));
    EXPECT_TRUE(msvc_link_test_compile(missing_src, missing_obj));

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;

    /* /MAP creates a side output not modeled -> direct both times. */
    EXPECT_TRUE(msvc_link_test_filename(out, sizeof(out), "/OUT:%s", map_exe));
    const char *map_argv[6] = {"link", "/nologo", "/MAP", "/INCREMENTAL:NO", out, obj};
    fci_ccache_stats_t st;
    for (unsigned i = 0U; i < 2U; ++i) {
        (void)fci_remove_file(map_exe);
        (void)fci_remove_file(map_file);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, map_argv, 6U, &st, &err), FCI_OK);
        EXPECT_EQ_U64(st.exit_code, 0);
        EXPECT_TRUE(!st.cacheable && !st.cache_hit);
        EXPECT_TRUE(fci_file_exists(map_exe) && fci_file_exists(map_file));
    }

    /* Bare /INCREMENTAL produces an .ilk and is never cached. */
    EXPECT_TRUE(msvc_link_test_filename(out, sizeof(out), "/OUT:%s", inc_exe));
    const char *inc_argv[5] = {"link", "/nologo", "/INCREMENTAL", out, obj};
    for (unsigned i = 0U; i < 2U; ++i) {
        (void)fci_remove_file(inc_exe);
        (void)fci_remove_file(inc_ilk);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, inc_argv, 5U, &st, &err), FCI_OK);
        EXPECT_EQ_U64(st.exit_code, 0);
        EXPECT_TRUE(!st.cacheable && !st.cache_hit);
        EXPECT_TRUE(fci_file_exists(inc_exe) && fci_file_exists(inc_ilk));
    }

    /* /DEBUG:FASTLINK side outputs are not modeled. */
    EXPECT_TRUE(msvc_link_test_filename(out, sizeof(out), "/OUT:%s", fast_exe));
    const char *fast_argv[6] = {"link", "/nologo", "/DEBUG:FASTLINK", "/INCREMENTAL:NO",
                                out, obj};
    for (unsigned i = 0U; i < 2U; ++i) {
        (void)fci_remove_file(fast_exe);
        (void)fci_remove_file(fast_pdb);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, fast_argv, 6U, &st, &err), FCI_OK);
        EXPECT_EQ_U64(st.exit_code, 0);
        EXPECT_TRUE(!st.cacheable && !st.cache_hit);
        EXPECT_TRUE(fci_file_exists(fast_exe) && fci_file_exists(fast_pdb));
    }

    /* Unknown option: link succeeds with a warning, but is run every time. */
    EXPECT_TRUE(msvc_link_test_filename(out, sizeof(out), "/OUT:%s", unk_exe));
    const char *unk_argv[6] = {"link", "/nologo", "/INCREMENTAL:NO", out, "/FOOFLAG", obj};
    for (unsigned i = 0U; i < 2U; ++i) {
        (void)fci_remove_file(unk_exe);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, unk_argv, 6U, &st, &err), FCI_OK);
        EXPECT_EQ_U64(st.exit_code, 0);
        EXPECT_TRUE(!st.cacheable && !st.cache_hit);
        EXPECT_TRUE(fci_file_exists(unk_exe));
    }

    /* Unresolved .drectve default library falls back; link fails cleanly. */
    EXPECT_TRUE(msvc_link_test_filename(out, sizeof(out), "/OUT:%s", missing_exe));
    const char *miss_argv[5] = {"link", "/nologo", "/INCREMENTAL:NO", out, missing_obj};
    for (unsigned i = 0U; i < 2U; ++i) {
        EXPECT_EQ_U64(fci_ccache_exec(&copts, miss_argv, 5U, &st, &err), FCI_OK);
        EXPECT_TRUE(st.exit_code != 0);
        EXPECT_TRUE(!st.cacheable && !st.cache_hit);
    }

    (void)fci_remove_tree(root, NULL);
#endif
}
#endif

#if (defined(_MSC_VER))
/* /bigobj objects are parsed for .drectve and link cache normally. */
void test_msvc_link_cache_bigobj(void) {
#if defined(FASTCI_TEST_BIN)
    if (!msvc_link_test_tool_available("link")) return;
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], exe[FCI_MAX_PATH];
    char outarg[FCI_MAX_PATH + 16U];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[96];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_msvcbig_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "big.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "big.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(exe, sizeof(exe), root, "big.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int main(void) { return 17; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    EXPECT_TRUE(msvc_link_test_compile_bigobj(src, obj));
    EXPECT_TRUE(msvc_link_test_filename(outarg, sizeof(outarg), "/OUT:%s", exe));
    const char *argv[5] = {"link", "/nologo", "/INCREMENTAL:NO", outarg, obj};
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    fci_ccache_stats_t st1, st2;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st1, &err), FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit && msvc_link_test_exit(exe, 17));
    EXPECT_EQ_U64(fci_remove_file(exe), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st2, &err), FCI_OK);
    EXPECT_TRUE(st2.exit_code == 0 && st2.cacheable && st2.cache_hit &&
                msvc_link_test_exit(exe, 17));

    (void)fci_remove_tree(root, NULL);
#endif
}
#endif

/* `CMAKE_<LANG>_LINKER_LAUNCHER=fastci` with MSVC or clang-cl runs `fastci link.exe ...` /
 * `fastci lld-link.exe ...`: the launcher must run the linker, not reject it as an unknown
 * command (which failed CMake's compiler check). Other names are still rejected. */
void test_launcher_runs_msvc_linkers(void) {
#if defined(FASTCI_FAKE_CC) && defined(FASTCI_TEST_BIN)
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache[FCI_MAX_PATH], tool[FCI_MAX_PATH];
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[64];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_linkers_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), root, "cache"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);

    static const struct { const char *name; int exit_code; } k_tools[] = {
#if defined(FCI_OS_WINDOWS)
        {"link.exe", 0}, {"LLD-LINK.EXE", 0}, {"notatool.exe", 2},
#else
        {"link", 0}, {"lld-link", 0}, {"notatool", 2},
#endif
    };
    fci_env_kv_t env[1] = {{"FASTCI_CACHE_DIR", cache}};
    for (size_t i = 0; i < sizeof(k_tools) / sizeof(k_tools[0]); ++i) {
        EXPECT_EQ_U64(fci_path_join(tool, sizeof(tool), root, k_tools[i].name), FCI_OK);
        EXPECT_EQ_U64(fci_copy_file(FASTCI_FAKE_CC, tool, &err), FCI_OK);
        const char *argv[3] = {FASTCI_TEST_BIN, tool, "--version"};
        fci_proc_spec_t spec;
        memset(&spec, 0, sizeof(spec));
        spec.argv             = argv;
        spec.argc             = 3U;
        spec.cwd              = root;
        spec.env              = env;
        spec.env_count        = 1U;
        spec.timeout_ms       = 60000U;
        spec.max_output_bytes = 64U * 1024U;
        fci_proc_result_t res;
        memset(&res, 0, sizeof(res));
        EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
        EXPECT_EQ_U64((uint64_t)res.exit_code, (uint64_t)k_tools[i].exit_code);
        if (k_tools[i].exit_code == 0) {
            EXPECT_TRUE(res.stdout_buf != NULL && strstr(res.stdout_buf, "fastci-fake-cc 1.0") != NULL);
        }
        fci_proc_result_free(&res);
    }
    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 22c. cl.exe reads CL/_CL_ environment options ---- */
void test_msvc_cl_env_not_cached(void) {
#if defined(FCI_OS_WINDOWS)
    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH], src[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    char fo_arg[FCI_MAX_PATH + 8U];
    (void)snprintf(root, sizeof(root), ".fastci_t_clenv_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), root, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), root, "unit.obj"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);
    (void)snprintf(fo_arg, sizeof(fo_arg), "/Fo%s", obj);

    fci_err_t err;
    fci_err_clear(&err);
    const char *text = "int f(void) { return VAL; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);

    test_env_slot_t saved[2] = {{"CL", false, NULL}, {"_CL_", false, NULL}};
    test_env_save_all(saved, 2U);
    test_env_set_var("CL", "/DVAL=9");

    const char *argv[5] = {"cl", "/nologo", "/c", src, fo_arg};
    fci_proc_spec_t pspec;
    memset(&pspec, 0, sizeof(pspec));
    pspec.argv = argv;
    pspec.argc = 5U;
    fci_proc_result_t pres;
    memset(&pres, 0, sizeof(pres));
    bool probe_ok = (fci_proc_run(&pspec, &pres, NULL) == FCI_OK && pres.exit_code == 0);
    fci_proc_result_free(&pres);
    if (!probe_ok) {
        test_env_restore_all(saved, 2U);
        (void)fci_remove_tree(root, NULL);
        return;
    }

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;
    fci_ccache_stats_t st;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(!st.cacheable && !st.cache_hit);
    EXPECT_TRUE(strstr(st.reason, "CL") != NULL);

    test_env_restore_all(saved, 2U);
    (void)fci_remove_tree(root, NULL);
#endif
}
/* ---- 29. Input directory/glob hashing follows symlinks & Windows junctions (#9) ---- */
void test_symlink_and_junction_input_hashing(void) {
    char root[FCI_MAX_PATH], src_dir[FCI_MAX_PATH], real_dir[FCI_MAX_PATH], real_item[FCI_MAX_PATH];
    char cyc_dir[FCI_MAX_PATH], cyc_file[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_links_%llu", (unsigned long long)fci_now_ns());

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_path_join(src_dir,   sizeof(src_dir),   root, "src"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(real_dir,  sizeof(real_dir),  root, "real_dir"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(real_item, sizeof(real_item), real_dir, "item.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cyc_dir,   sizeof(cyc_dir),   root, "cyc"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cyc_file,  sizeof(cyc_file),  cyc_dir, "seed.txt"), FCI_OK);

    EXPECT_EQ_U64(fci_mkdir_p(src_dir, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(real_item, "dir-v1\n", 7U, 0644U, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(cyc_file,  "seed\n",   5U, 0644U, &err), FCI_OK);

#if !defined(FCI_OS_WINDOWS)
    char real_file[FCI_MAX_PATH], link_file[FCI_MAX_PATH], link_dir[FCI_MAX_PATH], cyc_link[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(real_file, sizeof(real_file), root, "real_file.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(link_file, sizeof(link_file), src_dir, "alias.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(link_dir,  sizeof(link_dir),  src_dir, "linked_dir"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(cyc_link,  sizeof(cyc_link),  cyc_dir, "loop"), FCI_OK);

    EXPECT_EQ_U64(fci_write_file_atomic(real_file, "file-v1\n", 8U, 0644U, &err), FCI_OK);
    EXPECT_TRUE(symlink("../real_file.txt", link_file) == 0);
    EXPECT_TRUE(symlink("../real_dir",      link_dir)  == 0);
    EXPECT_TRUE(symlink("..",               cyc_link)  == 0);

    static const char k_dir_json[] =
        "{"
        "  \"name\": \"symlink-dir-test\","
        "  \"cache_dir\": \".cache_dir\","
        "  \"jobs\": [{"
        "    \"id\": \"bundle\","
        "    \"shell\": \"cat src/alias.txt src/linked_dir/item.txt > out_dir.txt\","
        "    \"inputs\": [\"src\"],"
        "    \"outputs\": [\"out_dir.txt\"]"
        "  }]"
        "}";
    static const char k_glob_json[] =
        "{"
        "  \"name\": \"symlink-glob-test\","
        "  \"cache_dir\": \".cache_glob\","
        "  \"jobs\": [{"
        "    \"id\": \"bundle\","
        "    \"shell\": \"cat src/alias.txt src/linked_dir/item.txt > out_glob.txt\","
        "    \"inputs\": [\"src/**/*.txt\"],"
        "    \"outputs\": [\"out_glob.txt\"]"
        "  }]"
        "}";
    static const char k_cyc_json[] =
        "{"
        "  \"name\": \"symlink-cyc-test\","
        "  \"cache_dir\": \".cache_cyc\","
        "  \"jobs\": [{"
        "    \"id\": \"cycjob\","
        "    \"shell\": \"cp cyc/seed.txt out_cyc.txt\","
        "    \"inputs\": [\"cyc\"],"
        "    \"outputs\": [\"out_cyc.txt\"]"
        "  }]"
        "}";
#else
    char cwd[FCI_MAX_PATH], abs_real_dir[FCI_MAX_PATH], abs_link_dir[FCI_MAX_PATH];
    char abs_cyc_dir[FCI_MAX_PATH], abs_cyc_link[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), &err), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(abs_real_dir, sizeof(abs_real_dir), cwd, real_dir), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(abs_link_dir, sizeof(abs_link_dir), cwd, src_dir), FCI_OK);
    char abs_link_sub[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(abs_link_sub, sizeof(abs_link_sub), abs_link_dir, "linked_dir"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(abs_cyc_dir,  sizeof(abs_cyc_dir),  cwd, cyc_dir), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(abs_cyc_link, sizeof(abs_cyc_link), abs_cyc_dir, "loop"), FCI_OK);

    /* Create NTFS directory junctions (no admin elevation required on Windows) */
    {
        for (char *p = abs_link_sub; *p != '\0'; ++p) if (*p == '/') *p = '\\';
        for (char *p = abs_real_dir; *p != '\0'; ++p) if (*p == '/') *p = '\\';
        for (char *p = abs_cyc_link; *p != '\0'; ++p) if (*p == '/') *p = '\\';
        for (char *p = abs_cyc_dir;  *p != '\0'; ++p) if (*p == '/') *p = '\\';
        const char *a1[6] = {"cmd", "/c", "mklink", "/J", abs_link_sub, abs_real_dir};
        const char *a2[6] = {"cmd", "/c", "mklink", "/J", abs_cyc_link, abs_cyc_dir};
        fci_proc_spec_t ps; fci_proc_result_t pr;
        memset(&ps, 0, sizeof(ps)); ps.argv = a1; ps.argc = 6U;
        EXPECT_EQ_U64(fci_proc_run(&ps, &pr, &err), FCI_OK);
        EXPECT_EQ_U64((uint64_t)pr.exit_code, 0U);
        fci_proc_result_free(&pr);
        memset(&ps, 0, sizeof(ps)); ps.argv = a2; ps.argc = 6U;
        EXPECT_EQ_U64(fci_proc_run(&ps, &pr, &err), FCI_OK);
        EXPECT_EQ_U64((uint64_t)pr.exit_code, 0U);
        fci_proc_result_free(&pr);
    }

    static const char k_dir_json[] =
        "{"
        "  \"name\": \"junction-dir-test\","
        "  \"cache_dir\": \".cache_dir\","
        "  \"jobs\": [{"
        "    \"id\": \"bundle\","
        "    \"shell\": \"copy /y src\\\\linked_dir\\\\item.txt out_dir.txt >nul\","
        "    \"inputs\": [\"src\"],"
        "    \"outputs\": [\"out_dir.txt\"]"
        "  }]"
        "}";
    static const char k_glob_json[] =
        "{"
        "  \"name\": \"junction-glob-test\","
        "  \"cache_dir\": \".cache_glob\","
        "  \"jobs\": [{"
        "    \"id\": \"bundle\","
        "    \"shell\": \"copy /y src\\\\linked_dir\\\\item.txt out_glob.txt >nul\","
        "    \"inputs\": [\"src/**/*.txt\"],"
        "    \"outputs\": [\"out_glob.txt\"]"
        "  }]"
        "}";
    static const char k_cyc_json[] =
        "{"
        "  \"name\": \"junction-cyc-test\","
        "  \"cache_dir\": \".cache_cyc\","
        "  \"jobs\": [{"
        "    \"id\": \"cycjob\","
        "    \"shell\": \"copy /y cyc\\\\seed.txt out_cyc.txt >nul\","
        "    \"inputs\": [\"cyc\"],"
        "    \"outputs\": [\"out_cyc.txt\"]"
        "  }]"
        "}";
#endif

    /* Verify fci_walk_files_ex follows links and detects cycles */
    fci_str_list_t wlist;
    memset(&wlist, 0, sizeof(wlist));
    EXPECT_EQ_U64(fci_walk_files_ex(src_dir, true, true, &wlist, &err), FCI_OK);
    EXPECT_TRUE(wlist.count >= 1U);
    fci_str_list_free(&wlist);

    fci_str_list_t cyc_list;
    memset(&cyc_list, 0, sizeof(cyc_list));
    EXPECT_EQ_U64(fci_walk_files_ex(cyc_dir, true, true, &cyc_list, &err), FCI_ERR_LIMIT);
    fci_str_list_free(&cyc_list);

    fci_sched_opts_t sopts;
    memset(&sopts, 0, sizeof(sopts));
    sopts.max_workers = 1U;
    sopts.use_cache   = true;
    sopts.fail_fast   = true;

    /* Test directory input AND glob input cache invalidation through symlinks/junctions */
    const char *manifests[2] = {k_dir_json, k_glob_json};
    for (size_t m = 0; m < 2U; ++m) {
        EXPECT_EQ_U64(fci_write_file_atomic(real_item, "dir-v1\n", 7U, 0644U, &err), FCI_OK);
#if !defined(FCI_OS_WINDOWS)
        EXPECT_EQ_U64(fci_write_file_atomic(real_file, "file-v1\n", 8U, 0644U, &err), FCI_OK);
#endif
        fci_pipeline_t p;
        EXPECT_EQ_U64(fci_manifest_parse_mem(manifests[m], strlen(manifests[m]), root, &p, &err), FCI_OK);

        fci_run_summary_t s1, s2, s3;
        EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s1, &err), FCI_OK);
        EXPECT_TRUE(s1.success && s1.jobs_passed == 1U && s1.jobs_cached == 0U);
        fci_run_summary_free(&s1);

        /* Warm hit */
        EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s2, &err), FCI_OK);
        EXPECT_TRUE(s2.success && s2.jobs_cached == 1U && s2.jobs_passed == 0U);
        fci_run_summary_free(&s2);

        /* Mutate target behind directory symlink / Windows junction -> MUST MISS! */
        EXPECT_EQ_U64(fci_write_file_atomic(real_item, "dir-v2-modified\n", 16U, 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s3, &err), FCI_OK);
        EXPECT_TRUE(s3.success && s3.jobs_passed == 1U && s3.jobs_cached == 0U);
        fci_run_summary_free(&s3);

#if !defined(FCI_OS_WINDOWS)
        /* Mutate target behind file symlink -> MUST MISS! */
        fci_run_summary_t s4;
        EXPECT_EQ_U64(fci_write_file_atomic(real_file, "file-v2-modified\n", 17U, 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_sched_run(&p, &sopts, &s4, &err), FCI_OK);
        EXPECT_TRUE(s4.success && s4.jobs_passed == 1U && s4.jobs_cached == 0U);
        fci_run_summary_free(&s4);
#endif
        fci_pipeline_destroy(&p);
    }

    /* Cyclic symlink/junction tree: must NOT hang or serve stale cache (executes uncached) */
    {
        fci_pipeline_t p_cyc;
        EXPECT_EQ_U64(fci_manifest_parse_mem(k_cyc_json, sizeof(k_cyc_json) - 1U, root, &p_cyc, &err), FCI_OK);
        fci_run_summary_t c1, c2;
        EXPECT_EQ_U64(fci_sched_run(&p_cyc, &sopts, &c1, &err), FCI_OK);
        EXPECT_TRUE(c1.success && c1.jobs_passed == 1U && c1.jobs_cached == 0U);
        fci_run_summary_free(&c1);
        EXPECT_EQ_U64(fci_sched_run(&p_cyc, &sopts, &c2, &err), FCI_OK);
        EXPECT_TRUE(c2.success && c2.jobs_passed == 1U && c2.jobs_cached == 0U);
        fci_run_summary_free(&c2);
        fci_pipeline_destroy(&p_cyc);
    }

    (void)fci_remove_tree(root, NULL);
}
/* #120 bugs #4, #6, #7, #8: compile+link bypass, PP cache linemarkers/obj_file,
 * standalone -T / -Xlinker -T / -fuse-ld last-wins, and "--" with FASTCI_COLORS */
void test_ccache_compile_link_linker_flags_and_pp_cache(void) {
#if !defined(FCI_OS_WINDOWS)
    const char *cc = fci_getenv("CC");
    if (cc == NULL || cc[0] == '\0') cc = "cc";
    const char *probe[2] = {cc, "--version"};
    if (!link_test_run(probe, 2U)) {
        return;
    }

    char root[FCI_MAX_PATH], cdir[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_cc120_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cdir, sizeof(cdir), root, "cas"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(cdir, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cdir;

    /* (A) Bug #4: mixed compile+link ("cc main.c helper.o -o app") MUST NOT hit link cache */
    {
        char vh[FCI_MAX_PATH], mc[FCI_MAX_PATH], hc[FCI_MAX_PATH], ho[FCI_MAX_PATH], app[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(vh, sizeof(vh), root, "val.h"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(mc, sizeof(mc), root, "main.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(hc, sizeof(hc), root, "helper.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(ho, sizeof(ho), root, "helper.o"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(app, sizeof(app), root, "app"), FCI_OK);

        const char *vh1 = "#define VAL 11\n";
        const char *vh2 = "#define VAL 22\n";
        const char *mtxt = "#include \"val.h\"\nint helper(void);\nint main(void){return VAL + helper();}\n";
        const char *htxt = "int helper(void){return 1;}\n";
        EXPECT_EQ_U64(fci_write_file_atomic(vh, vh1, strlen(vh1), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(mc, mtxt, strlen(mtxt), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(hc, htxt, strlen(htxt), 0644U, &err), FCI_OK);

        const char *cc_h[5] = {cc, "-c", hc, "-o", ho};
        EXPECT_TRUE(link_test_run(cc_h, 5U));

        const char *cl_argv[7] = {cc, "-I", root, mc, ho, "-o", app};
        const char *run_app[1] = {app};
        fci_ccache_stats_t s1, s2;
        int code = 0;
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cl_argv, 7U, &s1, &err), FCI_OK);
        EXPECT_TRUE(!s1.cacheable && !s1.cache_hit && s1.exit_code == 0);
        EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 12);

        EXPECT_EQ_U64(fci_write_file_atomic(vh, vh2, strlen(vh2), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, cl_argv, 7U, &s2, &err), FCI_OK);
        EXPECT_TRUE(!s2.cacheable && !s2.cache_hit && s2.exit_code == 0);
        EXPECT_TRUE(link_test_exit(run_app, 1U, &code) && code == 23);
    }

    /* (B) Bug #7: standalone -T and -Xlinker -T must NOT be cached by link cache */
    {
        char sc[FCI_MAX_PATH], so[FCI_MAX_PATH], lds[FCI_MAX_PATH], dapp[FCI_MAX_PATH], lapp[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(sc, sizeof(sc), root, "ns.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(so, sizeof(so), root, "ns.o"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(lds, sizeof(lds), root, "t.ld"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(dapp, sizeof(dapp), root, "dapp"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(lapp, sizeof(lapp), root, "lapp"), FCI_OK);

        const char *ntxt = "void _start(void) { }\n";
        const char *ld1  = "ENTRY(_start)\nSECTIONS { . = 0x400000; .text : { *(.text) } .data : { *(.data) } .bss : { *(.bss) } }\n";
        EXPECT_EQ_U64(fci_write_file_atomic(sc, ntxt, strlen(ntxt), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(lds, ld1, strlen(ld1), 0644U, &err), FCI_OK);
        const char *cc_ns[6] = {cc, "-fno-stack-protector", "-c", sc, "-o", so};
        if (link_test_run(cc_ns, 6U)) {
            const char *probe_t[7] = {cc, "-nostdlib", so, "-T", lds, "-o", dapp};
            if (link_test_run(probe_t, 7U)) {
                const char *argv_t[7] = {cc, "-nostdlib", so, "-T", lds, "-o", lapp};
                fci_ccache_stats_t st;
                EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_t, 7U, &st, &err), FCI_OK);
                EXPECT_TRUE(!st.cacheable && !st.cache_hit && st.exit_code == 0);

                const char *argv_xl[9] = {cc, "-nostdlib", so, "-Xlinker", "-T", "-Xlinker", lds, "-o", lapp};
                EXPECT_EQ_U64(fci_ccache_exec(&copts, argv_xl, 9U, &st, &err), FCI_OK);
                EXPECT_TRUE(!st.cacheable && !st.cache_hit && st.exit_code == 0);
            }
        }
    }

    /* (B2) Bug #7: last -fuse-ld wins when multiple -fuse-ld flags are passed */
    {
        char bdir[FCI_MAX_PATH], fake[FCI_MAX_PATH], marker[FCI_MAX_PATH];
        char lc[FCI_MAX_PATH], lo[FCI_MAX_PATH], ldirect[FCI_MAX_PATH], lapp[FCI_MAX_PATH];
        char scr1[1024], scr2[1024];
        EXPECT_EQ_U64(fci_path_join(bdir, sizeof(bdir), root, "ldbin"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(fake, sizeof(fake), root, "ldbin/ld.lld"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(marker, sizeof(marker), root, "ldmarker"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(lc, sizeof(lc), root, "ldm.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(lo, sizeof(lo), root, "ldm.o"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(ldirect, sizeof(ldirect), root, "lddirect"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(lapp, sizeof(lapp), root, "ldapp"), FCI_OK);
        EXPECT_EQ_U64(fci_mkdir_p(bdir, NULL), FCI_OK);

        const char *lsrc = "int main(void) { return 0; }\n";
        EXPECT_EQ_U64(fci_write_file_atomic(lc, lsrc, strlen(lsrc), 0644U, &err), FCI_OK);
        const char *cc_lo[5] = {cc, "-c", lc, "-o", lo};
        if (link_test_run(cc_lo, 5U)) {
            int n1 = snprintf(scr1, sizeof(scr1), "#!/bin/sh\necho x >> \"%s\"\nexec ld \"$@\"\n", marker);
            int n2 = snprintf(scr2, sizeof(scr2), "#!/bin/sh\necho x >> \"%s\"\nexec ld \"$@\"\n# v2\n", marker);
            if (n1 > 0 && (size_t)n1 < sizeof(scr1) && n2 > 0 && (size_t)n2 < sizeof(scr2)) {
                EXPECT_EQ_U64(fci_write_file_atomic(fake, scr1, (size_t)n1, 0755U, &err), FCI_OK);
                test_env_slot_t pslot[1] = {{"PATH", false, NULL}};
                test_env_save_all(pslot, 1U);
                const char *old_p = fci_getenv("PATH");
                char new_p[FCI_MAX_PATH * 2U];
                int npn = snprintf(new_p, sizeof(new_p), "%s:%s", bdir, old_p != NULL ? old_p : "");
                if (npn > 0 && (size_t)npn < sizeof(new_p)) {
                    test_env_set_var("PATH", new_p);
                    const char *probe_ld[6] = {cc, "-fuse-ld=bfd", "-fuse-ld=lld", lo, "-o", ldirect};
                    if (link_test_run(probe_ld, 6U) && fci_file_exists(marker)) {
                        const char *ld_argv[6] = {cc, "-fuse-ld=bfd", "-fuse-ld=lld", lo, "-o", lapp};
                        fci_ccache_stats_t s1, s2;
                        EXPECT_EQ_U64(fci_ccache_exec(&copts, ld_argv, 6U, &s1, &err), FCI_OK);
                        EXPECT_TRUE(s1.cacheable && !s1.cache_hit && s1.exit_code == 0);
                        /* Updating ld.lld (the LAST -fuse-ld) must invalidate the link cache */
                        EXPECT_EQ_U64(fci_write_file_atomic(fake, scr2, (size_t)n2, 0755U, &err), FCI_OK);
                        EXPECT_EQ_U64(fci_remove_file(lapp), FCI_OK);
                        EXPECT_EQ_U64(fci_ccache_exec(&copts, ld_argv, 6U, &s2, &err), FCI_OK);
                        EXPECT_TRUE(!s2.cache_hit && s2.exit_code == 0);
                    }
                }
                test_env_restore_all(pslot, 1U);
            }
        }
    }

    /* (C) Bug #6: FASTCI_PP_CACHE=1 preserves linemarkers and keys obj_file for depfiles */
    {
        char eh[FCI_MAX_PATH], xh[FCI_MAX_PATH], uc[FCI_MAX_PATH];
        char o1[FCI_MAX_PATH], o2[FCI_MAX_PATH], d1[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(eh, sizeof(eh), root, "empty.h"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(xh, sizeof(xh), root, "extra.h"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(uc, sizeof(uc), root, "ppu.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(o1, sizeof(o1), root, "o1.o"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(o2, sizeof(o2), root, "o2.o"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(d1, sizeof(d1), root, "dep.d"), FCI_OK);

        const char *eh1 = "/* empty */\n";
        const char *xh1 = "/* extra */\n";
        const char *utxt = "#define H \"empty.h\"\n#include H\nint ppu_fn(void) { return 42; }\n";
        EXPECT_EQ_U64(fci_write_file_atomic(eh, eh1, strlen(eh1), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(xh, xh1, strlen(xh1), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_write_file_atomic(uc, utxt, strlen(utxt), 0644U, &err), FCI_OK);

        test_env_slot_t env_slots[1] = {{"FASTCI_PP_CACHE", false, NULL}};
        test_env_save_all(env_slots, 1U);
        test_env_set_var("FASTCI_PP_CACHE", "1");

        const char *a1[10] = {cc, "-I", root, "-MD", "-MF", d1, "-c", uc, "-o", o1};
        const char *a2[10] = {cc, "-I", root, "-MD", "-MF", d1, "-c", uc, "-o", o2};
        fci_ccache_stats_t p1, p2, p3;
        EXPECT_EQ_U64(fci_ccache_exec(&copts, a1, 10U, &p1, &err), FCI_OK);
        EXPECT_TRUE(p1.cacheable && !p1.cache_hit && p1.exit_code == 0);

        /* Different -o with identical -MF MUST miss so depfile target names o2.o */
        EXPECT_EQ_U64(fci_ccache_exec(&copts, a2, 10U, &p2, &err), FCI_OK);
        EXPECT_TRUE(p2.cacheable && !p2.cache_hit && p2.exit_code == 0);
        uint8_t *dbuf = NULL;
        size_t   dlen = 0U;
        EXPECT_EQ_U64(fci_read_file(d1, 65536U, &dbuf, &dlen, &err), FCI_OK);
        EXPECT_TRUE(dbuf != NULL && strstr((const char *)dbuf, "o2.o") != NULL);
        free(dbuf);

        /* Empty header now includes extra.h (zero token change, linemarker change only) -> MUST miss */
        const char *eh2 = "#include \"extra.h\"\n";
        EXPECT_EQ_U64(fci_write_file_atomic(eh, eh2, strlen(eh2), 0644U, &err), FCI_OK);
        EXPECT_EQ_U64(fci_ccache_exec(&copts, a1, 10U, &p3, &err), FCI_OK);
        EXPECT_TRUE(!p3.cache_hit && p3.exit_code == 0);
        dbuf = NULL;
        EXPECT_EQ_U64(fci_read_file(d1, 65536U, &dbuf, &dlen, &err), FCI_OK);
        EXPECT_TRUE(dbuf != NULL && strstr((const char *)dbuf, "extra.h") != NULL);
        free(dbuf);

        test_env_restore_all(env_slots, 1U);
    }

    /* (D) Bug #8: FASTCI_COLORS=1 must insert color flag before "--" */
    {
        char ps[FCI_MAX_PATH], po_probe[FCI_MAX_PATH], po[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(ps, sizeof(ps), root, "plain.c"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(po_probe, sizeof(po_probe), root, "plain_p.o"), FCI_OK);
        EXPECT_EQ_U64(fci_path_join(po, sizeof(po), root, "plain.o"), FCI_OK);
        const char *ptxt = "int fci_dd(void) { return 7; }\n";
        EXPECT_EQ_U64(fci_write_file_atomic(ps, ptxt, strlen(ptxt), 0644U, &err), FCI_OK);

        const char *probe_dd[6] = {cc, "-c", "-o", po_probe, "--", ps};
        if (link_test_run(probe_dd, 6U)) {
            test_env_slot_t env_slots[1] = {{"FASTCI_COLORS", false, NULL}};
            test_env_save_all(env_slots, 1U);
            test_env_set_var("FASTCI_COLORS", "1");

            const char *dd_argv[6] = {cc, "-c", "-o", po, "--", ps};
            fci_ccache_stats_t d1, d2;
            EXPECT_EQ_U64(fci_ccache_exec(&copts, dd_argv, 6U, &d1, &err), FCI_OK);
            EXPECT_TRUE(d1.cacheable && !d1.cache_hit && d1.exit_code == 0 && fci_file_exists(po));
            EXPECT_EQ_U64(fci_remove_file(po), FCI_OK);
            EXPECT_EQ_U64(fci_ccache_exec(&copts, dd_argv, 6U, &d2, &err), FCI_OK);
            EXPECT_TRUE(d2.cache_hit && d2.exit_code == 0 && fci_file_exists(po));

            test_env_restore_all(env_slots, 1U);
        }
    }

    (void)fci_remove_tree(root, NULL);
#endif
}
#if (!defined(FCI_OS_WINDOWS))
/* Issue #228 (CodeQL alert 879): remove_tree must operate relative to opened
 * directory descriptors and never follow symlinks or escape the tree. */
void test_posix_remove_tree_symlink_safety(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], ext[FCI_MAX_PATH];
    char ext_sub[FCI_MAX_PATH], ext_file[FCI_MAX_PATH], ext_link_target[FCI_MAX_PATH];
    char child_dir[FCI_MAX_PATH], child_sub[FCI_MAX_PATH], child_file[FCI_MAX_PATH];
    char link_dir[FCI_MAX_PATH], link_file[FCI_MAX_PATH], root_link[FCI_MAX_PATH];
    char missing[FCI_MAX_PATH];
    char abs_ext[FCI_MAX_PATH];
    bool have_cwd = getcwd(cwd, sizeof(cwd)) != NULL;
    EXPECT_TRUE(have_cwd);

    uint64_t stamp = (uint64_t)fci_now_ns();
    (void)snprintf(root, sizeof(root), ".fastci_t_rmtree_%llu", (unsigned long long)stamp);
    (void)snprintf(ext, sizeof(ext), ".fastci_t_rmtree_ext_%llu", (unsigned long long)stamp);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(ext, NULL), FCI_OK);

    EXPECT_EQ_U64(fci_path_join(ext_file, sizeof(ext_file), ext, "sentinel"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(ext_file, "keep-me", 7U, 0644U, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ext_sub, sizeof(ext_sub), ext, "sub"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(ext_sub, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(ext_link_target, sizeof(ext_link_target), ext_sub, "keep"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(ext_link_target, "still-here", 10U, 0644U, NULL), FCI_OK);

    /* Nested real directory to remove, plus symlinks to external directory/file
     * stored inside it (targets are absolute so a following bug would escape). */
    EXPECT_EQ_U64(fci_path_join(child_dir, sizeof(child_dir), root, "dir"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(child_sub, sizeof(child_sub), child_dir, "nested"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(child_sub, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(child_file, sizeof(child_file), child_sub, "data.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(child_file, "payload", 7U, 0644U, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(abs_ext, sizeof(abs_ext), cwd, ext), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(link_dir, sizeof(link_dir), child_dir, "outlink"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(link_file, sizeof(link_file), child_dir, "filelink"), FCI_OK);
    EXPECT_TRUE(symlink(abs_ext, link_dir) == 0);
    EXPECT_TRUE(symlink(ext_file, link_file) == 0);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_remove_tree(root, &err), FCI_OK);
    EXPECT_TRUE(!fci_file_exists(root));
    EXPECT_TRUE(fci_is_dir(ext));
    EXPECT_TRUE(fci_file_exists(ext_file));
    EXPECT_TRUE(fci_is_dir(ext_sub));
    EXPECT_TRUE(fci_file_exists(ext_link_target));
    uint8_t *buf = NULL;
    size_t blen = 0U;
    EXPECT_EQ_U64(fci_read_file(ext_file, 64U, &buf, &blen, NULL), FCI_OK);
    EXPECT_EQ_U64(blen, 7U);
    EXPECT_TRUE(buf != NULL && memcmp(buf, "keep-me", 7U) == 0);
    free(buf);

    /* A root argument that is itself a symlink to a directory must remove only
     * the link, never the target directory or its contents. */
    (void)snprintf(root_link, sizeof(root_link), ".fastci_t_rmtree_link_%llu",
                   (unsigned long long)stamp);
    EXPECT_TRUE(symlink(abs_ext, root_link) == 0);
    EXPECT_EQ_U64(fci_remove_tree(root_link, &err), FCI_OK);
    struct stat lst;
    EXPECT_TRUE(lstat(root_link, &lst) != 0 && errno == ENOENT);
    EXPECT_TRUE(fci_file_exists(ext_file));
    EXPECT_TRUE(fci_file_exists(ext_link_target));

    /* Missing paths are a successful no-op. */
    EXPECT_EQ_U64(fci_path_join(missing, sizeof(missing), root, "never-existed"), FCI_OK);
    EXPECT_EQ_U64(fci_remove_tree(missing, &err), FCI_OK);

    (void)fci_remove_tree(ext, NULL);
}
#endif

