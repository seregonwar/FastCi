/* FastCi - Test module: platform. */
#include "test_support.h"

void test_atomic_write_cross_process(void) {
    if (g_test_self[0] == '\0') {
        return;
    }
    char root[FCI_MAX_PATH], path[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_atomic_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(path, sizeof(path), root, "target.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);

    const size_t len = 8192U;
    char *a_text = (char *)malloc(len + 1U);
    char *b_text = (char *)malloc(len + 1U);
    EXPECT_TRUE(a_text != NULL && b_text != NULL);
    if (a_text == NULL || b_text == NULL) {
        free(a_text);
        free(b_text);
        (void)fci_remove_tree(root, NULL);
        return;
    }
    memset(a_text, 'A', len);
    memset(b_text, 'B', len);
    a_text[len] = '\0';
    b_text[len] = '\0';

    fci_err_t err;
    for (unsigned round = 0U; round < 12U; ++round) {
        atomic_writer_arg_t a1 = {g_test_self, path, a_text, false};
        atomic_writer_arg_t a2 = {g_test_self, path, b_text, false};
        fci_thread_t *t1 = fci_thread_create(atomic_writer_worker, &a1);
        fci_thread_t *t2 = fci_thread_create(atomic_writer_worker, &a2);
        EXPECT_TRUE(t1 != NULL && t2 != NULL);
        if (t1 != NULL) fci_thread_join(t1);
        if (t2 != NULL) fci_thread_join(t2);
        EXPECT_TRUE(a1.ok && a2.ok);

        uint8_t *got_data = NULL;
        size_t   got_len  = 0U;
        fci_err_clear(&err);
        EXPECT_EQ_U64(fci_read_file(path, len + 1U, &got_data, &got_len, &err), FCI_OK);
        EXPECT_EQ_U64(got_len, len);
        bool is_a = (got_data != NULL && memcmp(got_data, a_text, len) == 0);
        bool is_b = (got_data != NULL && memcmp(got_data, b_text, len) == 0);
        EXPECT_TRUE(is_a || is_b);
        free(got_data);
    }
    free(a_text);
    free(b_text);
    (void)fci_remove_tree(root, NULL);
}
/* ---- 9c. Windows cache root longer than MAX_PATH ---- */
void test_windows_long_cache_path(void) {
#if defined(FCI_OS_WINDOWS)
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], cache_prefix[FCI_MAX_PATH];
    char srcroot[FCI_MAX_PATH];
    char src[FCI_MAX_PATH], obj[FCI_MAX_PATH], probe[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[64];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_lp_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(cache_prefix, sizeof(cache_prefix), cwd, rel), FCI_OK);
    (void)snprintf(root, sizeof(root), "%s", cache_prefix);
    size_t off = strlen(root);
    EXPECT_TRUE(off > 0 && off < sizeof(root));
    for (unsigned k = 0U; k < 3U; ++k) {
        char part[81];
        memset(part, (int)('a' + k), 80U);
        part[80] = '\0';
        int n = snprintf(root + off, sizeof(root) - off, "/%s", part);
        EXPECT_TRUE(n > 0 && ((size_t)n + off) < sizeof(root));
        off += (size_t)n;
    }
    EXPECT_TRUE(off > 260U);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(root, &err), FCI_OK);
    EXPECT_TRUE(fci_is_dir(root));

    EXPECT_EQ_U64(fci_path_join(probe, sizeof(probe), root, "probe.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(probe, "hello", 5U, 0644U, &err), FCI_OK);
    uint8_t *rd = NULL;
    size_t   rl = 0U;
    EXPECT_EQ_U64(fci_read_file(probe, 16U, &rd, &rl, &err), FCI_OK);
    EXPECT_EQ_U64(rl, 5U);
    EXPECT_TRUE(rd != NULL && memcmp(rd, "hello", 5U) == 0);
    free(rd);

    (void)snprintf(rel, sizeof(rel), ".fastci_t_lps_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(srcroot, sizeof(srcroot), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(srcroot, &err), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), srcroot, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), srcroot, "unit.obj"), FCI_OK);
    const char *unit = "int main(void) { return 0; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, unit, strlen(unit), 0644U, &err), FCI_OK);

    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = root;
    fci_ccache_stats_t st1, st2;
#if defined(_MSC_VER)
    char fo[FCI_MAX_PATH + 8U];
    (void)snprintf(fo, sizeof(fo), "/Fo%s", obj);
    const char *argv[5] = {FASTCI_TEST_CC, "/nologo", "/c", src, fo};
#else
    const char *argv[5] = {FASTCI_TEST_CC, "-c", src, "-o", obj};
#endif
    fci_status_t ccrc = fci_ccache_exec(&copts, argv, 5U, &st1, &err);
    if (ccrc != FCI_OK) {
        fprintf(stderr, "long cache compile failed: rc=%d msg=%s\n", (int)ccrc, err.msg);
    }
    EXPECT_EQ_U64(ccrc, FCI_OK);
    EXPECT_EQ_U64(st1.exit_code, 0);
    EXPECT_TRUE(st1.cacheable && !st1.cache_hit);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, argv, 5U, &st2, &err), FCI_OK);
    EXPECT_EQ_U64(st2.exit_code, 0);
    EXPECT_TRUE(st2.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));

    /* Action CAS through the same long root: pack/get a nested output. slibz
     * opens archives with CreateFileW + a \\?\ prefix, so no short staging is
     * needed; this covers the long object path end to end. */
    char ws[FCI_MAX_PATH], nested[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(ws, sizeof(ws), srcroot, "ws"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(nested, sizeof(nested), ws, "nested/dir/out.txt"), FCI_OK);
    char nested_parent[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(nested_parent, sizeof(nested_parent), ws, "nested/dir"),
                  FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(nested_parent, &err), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(nested, "nested-payload", 14U, 0644U, &err), FCI_OK);
    fci_cas_t cas;
    EXPECT_EQ_U64(fci_cas_open(&cas, root, 1U, &err), FCI_OK);
    fci_digest_t akey;
    fci_blake3("long-cas-key", 12U, &akey);
    const char *outs[1] = {"nested/dir/out.txt"};
    EXPECT_EQ_U64(fci_cas_put(&cas, &akey, "j", ws, outs, 1U, 0, 1U,
                              "", 0U, "", 0U, NULL, &err), FCI_OK);
    {
        char nested_tree[FCI_MAX_PATH];
        EXPECT_EQ_U64(fci_path_join(nested_tree, sizeof(nested_tree), ws, "nested"), FCI_OK);
        EXPECT_EQ_U64(fci_remove_tree(nested_tree, &err), FCI_OK);
    }
    fci_cas_restore_t rest;
    EXPECT_EQ_U64(fci_cas_get(&cas, &akey, ws, &rest, &err), FCI_OK);
    EXPECT_TRUE(rest.hit && rest.unpacked_files == 1U);
    fci_cas_restore_free(&rest);
    uint8_t *nd = NULL;
    size_t   nl = 0U;
    EXPECT_EQ_U64(fci_read_file(nested, 64U, &nd, &nl, &err), FCI_OK);
    EXPECT_EQ_U64(nl, 14U);
    EXPECT_TRUE(nd != NULL && memcmp(nd, "nested-payload", 14U) == 0);
    free(nd);

    fci_err_t rm_err;
    fci_err_clear(&rm_err);
    EXPECT_EQ_U64(fci_remove_tree(root, &rm_err), FCI_OK);
    /* root is the deepest component; remove the prefix so the empty 'a/b'
     * parents created by the long path do not leak into the repository. */
    EXPECT_EQ_U64(fci_remove_tree(cache_prefix, &rm_err), FCI_OK);
    EXPECT_EQ_U64(fci_remove_tree(srcroot, &rm_err), FCI_OK);
#endif
}
/* A timeout must kill descendants or stop draining inherited capture pipes. */
void test_job_timeout_background_children(void) {
#if defined(FCI_OS_WINDOWS)
    const char *argv[3] = {"cmd", "/c", "start /b ping -n 10 127.0.0.1 & echo done"};
#else
    const char *argv[3] = {"/bin/sh", "-c", "sleep 5 & echo done"};
#endif
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = 3U;
    spec.timeout_ms       = 300U;
    spec.max_output_bytes = 4096U;

    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    fci_err_t err;
    fci_err_clear(&err);
    uint64_t t0 = fci_now_ns();
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    uint64_t elapsed_ns = fci_now_ns() - t0;
    EXPECT_TRUE(res.timed_out);
    EXPECT_TRUE(elapsed_ns < 4000000000ULL);
    fci_proc_result_free(&res);
}
#if (!defined(FCI_OS_WINDOWS))
/* POSIX spawn setup failures (chdir/execve) must surface as FCI_ERR_SPAWN
 * rather than FCI_OK with exit code 126/127; sandbox timeout stays bounded. */
void test_posix_proc_spawn_errors(void) {
    char root[FCI_MAX_PATH], missing_cwd[FCI_MAX_PATH], script[FCI_MAX_PATH];
    char missing_exe[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_posixspawn_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(missing_cwd, sizeof(missing_cwd), root, "no_such_dir"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(script, sizeof(script), root, "bad_interp.sh"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(missing_exe, sizeof(missing_exe), root, "missing_exe"), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);

    /* Executable resolves (/bin/sh), but child chdir fails. */
    const char *argv_sh[3] = {"/bin/sh", "-c", "exit 0"};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv = argv_sh;
    spec.argc = 3U;
    spec.cwd  = missing_cwd;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_ERR_SPAWN);
    fci_proc_result_free(&res);

    /* Same failure with sandbox enabled exercises the sandbox handshake path. */
    memset(&spec, 0, sizeof(spec));
    spec.argv                = argv_sh;
    spec.argc                = 3U;
    spec.cwd                 = missing_cwd;
    spec.sandbox.enable      = true;
    spec.sandbox.disable_core = true;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_ERR_SPAWN);
    fci_proc_result_free(&res);

    /* Nonexistent executable. */
    const char *argv_missing[1] = {missing_exe};
    memset(&spec, 0, sizeof(spec));
    spec.argv = argv_missing;
    spec.argc = 1U;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_ERR_SPAWN);
    fci_proc_result_free(&res);

    /* File exists and is executable at resolve time, but execve fails with
     * ENOENT due to a missing shebang interpreter. Must not become exit 127. */
    const char *bad_script = "#!/nonexistent/fastci-test-interpreter\n";
    EXPECT_EQ_U64(fci_write_file_atomic(script, bad_script, strlen(bad_script), 0755U, &err), FCI_OK);
    const char *argv_script[1] = {"./bad_interp.sh"};
    memset(&spec, 0, sizeof(spec));
    spec.argv = argv_script;
    spec.argc = 1U;
    spec.cwd  = root;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_ERR_SPAWN);
    fci_proc_result_free(&res);

    /* Sandbox status handshake must honor the spawn deadline. */
    const char *argv_sleep[3] = {"/bin/sh", "-c", "exec sleep 5"};
    memset(&spec, 0, sizeof(spec));
    spec.argv                 = argv_sleep;
    spec.argc                 = 3U;
    spec.timeout_ms           = 250U;
    spec.sandbox.enable       = true;
    spec.sandbox.disable_core = true;
    memset(&res, 0, sizeof(res));
    uint64_t t0 = fci_now_ns();
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_TRUE(res.timed_out);
    EXPECT_TRUE(fci_now_ns() - t0 < 3000000000ULL);
    fci_proc_result_free(&res);

    (void)fci_remove_tree(root, NULL);
}
#endif

#if (!defined(FCI_OS_WINDOWS))
/* With SIGCHLD ignored (or SA_NOCLDWAIT) the child is auto-reaped and its
 * status cannot be collected; fci_proc_run must never silently report 0. */
void test_posix_proc_sigchld_ignored(void) {
    for (int mode = 0; mode < 2; ++mode) {
#if !defined(SA_NOCLDWAIT)
        if (mode == 1) break;
#endif
        pid_t child = fork();
        EXPECT_TRUE(child >= 0);
        if (child == 0) {
            struct sigaction sa;
            memset(&sa, 0, sizeof(sa));
            if (sigemptyset(&sa.sa_mask) != 0) _exit(2);
            if (mode == 0) {
                sa.sa_handler = SIG_IGN;
            } else {
                sa.sa_handler = SIG_DFL;
#if defined(SA_NOCLDWAIT)
                sa.sa_flags = SA_NOCLDWAIT;
#endif
            }
            if (sigaction(SIGCHLD, &sa, NULL) != 0) _exit(3);

            const char *argv[3] = {"/bin/sh", "-c", "exit 7"};
            fci_proc_spec_t spec;
            memset(&spec, 0, sizeof(spec));
            spec.argv       = argv;
            spec.argc       = 3U;
            spec.timeout_ms = 5000U;
            fci_proc_result_t res;
            memset(&res, 0, sizeof(res));
            fci_err_t err;
            fci_err_clear(&err);
            fci_status_t st = fci_proc_run(&spec, &res, &err);
            bool ok = (st == FCI_ERR_SPAWN);
            if (!ok && st == FCI_OK && res.exit_code == 7) {
                ok = true; /* acceptable if waitability was safely preserved */
            }
            if (st == FCI_OK && res.exit_code == 0) {
                ok = false;
            }
            fci_proc_result_free(&res);
            _exit(ok ? 0 : 1);
        }
        int wst = 0;
        pid_t w = -1;
        do {
            w = waitpid(child, &wst, 0);
        } while (w < 0 && errno == EINTR);
        EXPECT_TRUE(w == child);
        EXPECT_TRUE(WIFEXITED(wst) && WEXITSTATUS(wst) == 0);
    }
}
#endif

#if (!defined(FCI_OS_WINDOWS))
/* inherit_stdio children must stay in the caller's process group; capture
 * children stay in their own group so timeouts can kill descendants. */
void test_posix_proc_inherit_stdio_pgrp(void) {
    if (g_test_self[0] == '\0') return;
    char root[FCI_MAX_PATH], out_inh[FCI_MAX_PATH], out_cap[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_posixpgrp_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_inh, sizeof(out_inh), root, "pgrp_inherit.txt"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_cap, sizeof(out_cap), root, "pgrp_capture.txt"), FCI_OK);

    const char *argv_inh[3] = {g_test_self, "--proc-pgrp-file", out_inh};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv          = argv_inh;
    spec.argc          = 3U;
    spec.inherit_stdio = true;
    spec.timeout_ms    = 10000U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, NULL), FCI_OK);
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    fci_proc_result_free(&res);

    long pid_inh = 0, pgrp_inh = 0;
    EXPECT_TRUE(posix_read_pid_pgrp(out_inh, &pid_inh, &pgrp_inh));
    EXPECT_EQ_U64((uint64_t)pgrp_inh, (uint64_t)getpgrp());
    EXPECT_TRUE(pid_inh != (long)getpid());

    const char *argv_cap[3] = {g_test_self, "--proc-pgrp-file", out_cap};
    memset(&spec, 0, sizeof(spec));
    spec.argv          = argv_cap;
    spec.argc          = 3U;
    spec.inherit_stdio = false;
    spec.timeout_ms    = 10000U;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, NULL), FCI_OK);
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    fci_proc_result_free(&res);

    long pid_cap = 0, pgrp_cap = 0;
    EXPECT_TRUE(posix_read_pid_pgrp(out_cap, &pid_cap, &pgrp_cap));
    EXPECT_EQ_U64((uint64_t)pid_cap, (uint64_t)pgrp_cap);
    EXPECT_TRUE(pid_cap != (long)getpid());

    /* inherit_stdio timeout kills the child directly without group signals. */
    const char *argv_to[3] = {"/bin/sh", "-c", "exec sleep 5"};
    memset(&spec, 0, sizeof(spec));
    spec.argv          = argv_to;
    spec.argc          = 3U;
    spec.inherit_stdio = true;
    spec.timeout_ms    = 250U;
    memset(&res, 0, sizeof(res));
    uint64_t t0 = fci_now_ns();
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, NULL), FCI_OK);
    EXPECT_TRUE(res.timed_out);
    EXPECT_TRUE(fci_now_ns() - t0 < 3000000000ULL);
    fci_proc_result_free(&res);

    (void)fci_remove_tree(root, NULL);
}
#endif

#if (defined(FCI_OS_WINDOWS))
/* A bare command must be resolved against the manifest env.PATH, not the parent PATH. */
void test_windows_child_path_resolution(void) {
    char root[FCI_MAX_PATH];
    char bin[FCI_MAX_PATH];
    char probe[FCI_MAX_PATH];
    char system_dir[FCI_MAX_PATH];
    char system_cmd[FCI_MAX_PATH];

    (void)snprintf(root, sizeof(root), ".fastci_t_winpath_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(bin, sizeof(bin), root, "bin"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(probe, sizeof(probe), bin, "fastci_path_probe.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(bin, NULL), FCI_OK);

    UINT sd = GetSystemDirectoryA(system_dir, (UINT)sizeof(system_dir));
    EXPECT_TRUE(sd > 0U && (size_t)sd < sizeof(system_dir));
    EXPECT_EQ_U64(fci_path_join(system_cmd, sizeof(system_cmd), system_dir, "cmd.exe"), FCI_OK);
    EXPECT_TRUE(CopyFileA(system_cmd, probe, FALSE) != 0);

    fci_env_kv_t env[1];
    env[0].key = "PATH";
    env[0].val = bin;

    const char *argv[4] = {"fastci_path_probe", "/c", "exit", "0"};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = 4U;
    spec.env              = env;
    spec.env_count        = 1U;
    spec.max_output_bytes = 4096U;

    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64(res.exit_code, 0);
    fci_proc_result_free(&res);

    /* Also verify quoted PATH entries with spaces and dotted executable basenames. */
    char qbin[FCI_MAX_PATH], qprobe[FCI_MAX_PATH], qpath[FCI_MAX_PATH + 8U];
    EXPECT_EQ_U64(fci_path_join(qbin, sizeof(qbin), root, "bin dir"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(qprobe, sizeof(qprobe), qbin, "fastci.probe.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(qbin, NULL), FCI_OK);
    EXPECT_TRUE(CopyFileA(system_cmd, qprobe, FALSE) != 0);
    (void)snprintf(qpath, sizeof(qpath), "\"%s\"", qbin);

    fci_env_kv_t qenv[2];
    qenv[0].key = "PATH";
    qenv[0].val = bin;
    qenv[1].key = "PATH";
    qenv[1].val = qpath; /* last override must win */

    const char *qargv[4] = {"fastci.probe", "/c", "exit", "0"};
    memset(&spec, 0, sizeof(spec));
    spec.argv             = qargv;
    spec.argc             = 4U;
    spec.env              = qenv;
    spec.env_count        = 2U;
    spec.max_output_bytes = 4096U;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64(res.exit_code, 0);
    fci_proc_result_free(&res);

    (void)fci_remove_tree(root, NULL);
}
#endif

#if (defined(FCI_OS_WINDOWS))
/* A file held without FILE_SHARE_DELETE makes DeleteFile fail with a sharing
 * violation. Cache clears can race with an antivirus scan or a just-closed
 * mapping, so removal retries briefly instead of leaving the tree behind. */
void test_windows_remove_tree_retries_transient_locks(void) {
    char root[FCI_MAX_PATH], dir[FCI_MAX_PATH], file[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_rmlock_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(dir, sizeof(dir), root, "sub"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(file, sizeof(file), dir, "held.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(dir, NULL), FCI_OK);
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_write_file_atomic(file, "LOCK", 4U, 0644U, &err), FCI_OK);

    HANDLE h = CreateFileA(file, GENERIC_READ, 0, NULL, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    EXPECT_TRUE(h != INVALID_HANDLE_VALUE);

    remove_tree_locked_arg_t arg;
    arg.path    = root;
    arg.status  = FCI_ERR_IO;
    arg.started = 0;
    fci_thread_t *t = fci_thread_create(remove_tree_locked_thread, &arg);
    EXPECT_TRUE(t != NULL);
    for (unsigned w = 0U; w < 2000U && !arg.started; ++w) {
        test_sleep_ms(1U);
    }
    EXPECT_TRUE(arg.started != 0);
    test_sleep_ms(60U);
    EXPECT_TRUE(h != INVALID_HANDLE_VALUE && CloseHandle(h) != 0);
    fci_thread_join(t);

    EXPECT_EQ_U64(arg.status, FCI_OK);
    EXPECT_TRUE(GetFileAttributesA(root) == INVALID_FILE_ATTRIBUTES);
}
#endif

#if (defined(FCI_OS_WINDOWS))
/* Non-ACP paths must survive argv/env and file APIs once the UTF-8 manifest
 * sets the Windows active code page. Includes a child CLI and an MSVC compile
 * through the wrapper; MinGW GCC's assembler still rejects Unicode output
 * paths, so the compile part is MSVC-only. */
void test_windows_utf8_paths(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], uni[FCI_MAX_PATH], file[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    char rel[64];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_utf8_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    const char *uni_name = "\xE6\xB8\xAC\xE8\xA9\xA6" "-" "\xF0\x9F\x98\x80";
    EXPECT_EQ_U64(fci_path_join(uni, sizeof(uni), root, uni_name), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(uni, NULL), FCI_OK);
    EXPECT_TRUE(fci_is_dir(uni));
    /* The same bytes interpreted as UTF-8 must be the real directory name;
     * a mojibake ANSI directory would fail this wide-path check. */
    wchar_t wuni[FCI_MAX_PATH];
    int     wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, uni, -1,
                                       wuni, (int)(sizeof(wuni) / sizeof(wuni[0])));
    EXPECT_TRUE(wlen > 0);
    EXPECT_TRUE(wlen > 0 && GetFileAttributesW(wuni) != INVALID_FILE_ATTRIBUTES);

    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_path_join(file, sizeof(file), uni, "data.bin"), FCI_OK);
    EXPECT_EQ_U64(fci_write_file_atomic(file, "unicode", 7U, 0644U, &err), FCI_OK);
    uint8_t *data = NULL;
    size_t   len  = 0U;
    EXPECT_EQ_U64(fci_read_file(file, 32U, &data, &len, &err), FCI_OK);
    EXPECT_EQ_U64(len, 7U);
    EXPECT_TRUE(data != NULL && memcmp(data, "unicode", 7U) == 0);
    free(data);

    char cache[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(cache, sizeof(cache), uni, "cache"), FCI_OK);
    fci_cas_t cas;
    EXPECT_EQ_U64((uint64_t)fci_cas_open(&cas, cache, 1U, &err), (uint64_t)FCI_OK);
    fci_cas_stats_t cst;
    EXPECT_EQ_U64((uint64_t)fci_cas_stats(&cas, &cst, &err), (uint64_t)FCI_OK);

    char child_cache[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(child_cache, sizeof(child_cache), uni, "childcache"), FCI_OK);
    fci_env_kv_t env[1];
    env[0].key = "FASTCI_CACHE_DIR";
    env[0].val = child_cache;
    const char *argv[3] = {FASTCI_TEST_BIN, "cache", "stats"};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = 3U;
    spec.env              = env;
    spec.env_count        = 1U;
    spec.timeout_ms       = 120000U;
    spec.max_output_bytes = 256U * 1024U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64(res.exit_code, 0);
    fci_proc_result_free(&res);
    EXPECT_TRUE(fci_is_dir(child_cache));
    wchar_t wchild[FCI_MAX_PATH];
    int     wclen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, child_cache, -1,
                                        wchild, (int)(sizeof(wchild) / sizeof(wchild[0])));
    EXPECT_TRUE(wclen > 0);
    EXPECT_TRUE(wclen > 0 && GetFileAttributesW(wchild) != INVALID_FILE_ATTRIBUTES);

#if defined(_MSC_VER)
    char src_dir[FCI_MAX_PATH], src[FCI_MAX_PATH], out_dir[FCI_MAX_PATH], obj[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(src_dir, sizeof(src_dir), uni, "src"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(out_dir, sizeof(out_dir), uni, "out"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(src_dir, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(out_dir, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(src, sizeof(src), src_dir, "unit.c"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(obj, sizeof(obj), out_dir, "unit.obj"), FCI_OK);
    const char *text = "int fci_utf8_path(void) { return 4; }\n";
    EXPECT_EQ_U64(fci_write_file_atomic(src, text, strlen(text), 0644U, &err), FCI_OK);
    char fo[FCI_MAX_PATH + 8U];
    int  fn = snprintf(fo, sizeof(fo), "/Fo%s", obj);
    EXPECT_TRUE(fn > 0 && (size_t)fn < sizeof(fo));
    const char *cargv[6] = {FASTCI_TEST_CC, "/nologo", "/O2", "/c", src, fo};
    fci_ccache_opts_t copts;
    memset(&copts, 0, sizeof(copts));
    copts.cache_dir = cache;
    fci_ccache_stats_t st;
    EXPECT_EQ_U64(fci_ccache_exec(&copts, cargv, 6U, &st, &err), FCI_OK);
    EXPECT_EQ_U64(st.exit_code, 0);
    EXPECT_TRUE(st.cacheable && !st.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));
    EXPECT_EQ_U64(fci_remove_file(obj), FCI_OK);
    EXPECT_EQ_U64(fci_ccache_exec(&copts, cargv, 6U, &st, &err), FCI_OK);
    EXPECT_TRUE(st.cache_hit);
    EXPECT_TRUE(fci_file_exists(obj));
#endif

    (void)fci_remove_tree(root, NULL);
}
#endif

#if (defined(FCI_OS_WINDOWS))
/* A non-ACP Unicode cache path reaches the ANSI layer as '?'. Reject it
 * before a literal "??" directory is created. */
void test_windows_non_ansi_cache_path_rejected(void) {
    char root[FCI_MAX_PATH], bad[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_badpath_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(bad, sizeof(bad), root, "bad?dir"), FCI_OK);
    fci_cas_t cas;
    fci_err_t err;
    fci_err_clear(&err);
    fci_status_t rc = fci_cas_open(&cas, bad, 1U, &err);
    EXPECT_EQ_U64((uint64_t)rc, (uint64_t)FCI_ERR_INVAL);
    EXPECT_TRUE(!fci_is_dir(bad));
    EXPECT_TRUE(strstr(err.msg, "non-ACP") != NULL);
    (void)fci_remove_tree(root, NULL);
}
#endif

#if (defined(FCI_OS_WINDOWS))
/* A short relative path can still exceed MAX_PATH once the (legal, <260)
 * current directory is prepended. The long-path helper must resolve relative
 * paths before deciding whether the \\?\ prefix is needed. */
void test_windows_relative_path_with_long_cwd(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], dir[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), NULL), FCI_OK);
    (void)snprintf(root, sizeof(root), ".fastci_t_longcwd_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(dir, sizeof(dir), cwd, root), FCI_OK);
    if (strlen(dir) < 240U) {
        size_t need = 244U - strlen(dir) - 1U;
        if (need < 200U) {
            char pad[201];
            memset(pad, 'w', need);
            pad[need] = '\0';
            size_t off = strlen(dir);
            (void)snprintf(dir + off, sizeof(dir) - off, "/%s", pad);
        }
    }
    EXPECT_TRUE(strlen(dir) >= 240U && strlen(dir) < 251U);
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_mkdir_p(dir, &err), FCI_OK);

    /* Do not use EXPECT before restoring the cwd: a failed assertion aborts
     * the test and would leave every later relative-path test in this long
     * directory. */
    const char *rel = "relative_probe_unit.bin";
    bool chdir_ok = SetCurrentDirectoryA(dir) != 0;
    bool write_ok = false;
    bool exists_ok = false;
    bool read_ok = false;
    uint8_t *data = NULL;
    size_t   len  = 0U;
    if (chdir_ok) {
        write_ok  = fci_write_file_atomic(rel, "longcwd", 7U, 0644U, &err) == FCI_OK;
        exists_ok = fci_file_exists(rel);
        read_ok   = fci_read_file(rel, 32U, &data, &len, &err) == FCI_OK &&
                    data != NULL && len == 7U && memcmp(data, "longcwd", 7U) == 0;
    }
    free(data);
    bool restore_ok = SetCurrentDirectoryA(cwd) != 0;
    EXPECT_TRUE(strlen(dir) + 1U + strlen(rel) > 260U);
    EXPECT_TRUE(restore_ok);
    EXPECT_TRUE(chdir_ok);
    EXPECT_TRUE(write_ok);
    EXPECT_TRUE(exists_ok);
    EXPECT_TRUE(read_ok);

    (void)fci_remove_tree(dir, NULL);
}
#endif

#if (defined(FCI_OS_WINDOWS))
/* #120 bug #2: Windows extended path normalization, fci_mkdir_p, and fci_cas_open */
void test_windows_path_long_normalize_and_cas_open(void) {
    char buf[FCI_MAX_PATH + 16U];
    const char *r = NULL;

    r = fci_path_long("C:\\a\\b\\..\\c\\.\\d//e", buf, sizeof(buf));
    EXPECT_STREQ(r, "\\\\?\\C:\\a\\c\\d\\e");

    r = fci_path_long("\\\\?\\C:\\a\\b\\..\\c", buf, sizeof(buf));
    EXPECT_STREQ(r, "\\\\?\\C:\\a\\c");

    r = fci_path_long("\\\\server\\share\\a\\..\\b", buf, sizeof(buf));
    EXPECT_STREQ(r, "\\\\?\\UNC\\server\\share\\b");

    r = fci_path_long("\\\\server\\share\\..\\..\\x", buf, sizeof(buf));
    EXPECT_STREQ(r, "\\\\?\\UNC\\server\\share\\x");

    r = fci_path_long("C:\\..\\..\\foo", buf, sizeof(buf));
    EXPECT_STREQ(r, "\\\\?\\C:\\foo");

    /* fci_cas_open must accept leading \\?\ prefix while still rejecting '?' elsewhere */
    char root[FCI_MAX_PATH], long_root[FCI_MAX_PATH + 16U], nested[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_winlong120_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    const char *lp = fci_path_long(root, long_root, sizeof(long_root));
    EXPECT_TRUE(strncmp(lp, "\\\\?\\", 4U) == 0);

    fci_cas_t cas;
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_cas_open(&cas, lp, 1U, &err), FCI_OK);

    EXPECT_EQ_U64(fci_cas_open(&cas, "C:\\bad?dir", 1U, &err), FCI_ERR_INVAL);
    EXPECT_EQ_U64(fci_cas_open(&cas, "\\\\?\\C:\\bad?dir", 1U, &err), FCI_ERR_INVAL);

    /* fci_mkdir_p with unnormalized ".." segments must normalize and succeed */
    EXPECT_EQ_U64(fci_path_join(nested, sizeof(nested), root, "sub1\\..\\sub2/leaf"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(nested, &err), FCI_OK);
    char expect_leaf[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(expect_leaf, sizeof(expect_leaf), root, "sub2\\leaf"), FCI_OK);
    EXPECT_TRUE(fci_is_dir(expect_leaf));

    (void)fci_remove_tree(root, NULL);
}
#endif

/* #120 bug #14: Windows child PATH override isolation; POSIX cwd-relative exec & env dedup */
void test_proc_run_env_path_and_cwd_resolution(void) {
    char root[FCI_MAX_PATH], sub[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_proc120_%llu", (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(sub, sizeof(sub), root, "sub"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(sub, NULL), FCI_OK);

    fci_err_t err;
    fci_err_clear(&err);

#if defined(FCI_OS_WINDOWS)
    /* Overriding PATH to an empty directory or "" must NOT fall back to parent PATH */
    const char *argv[4] = {"cmd", "/c", "exit", "0"};
    fci_env_kv_t env1[1] = {{"PATH", sub}};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv      = argv;
    spec.argc      = 4U;
    spec.env       = env1;
    spec.env_count = 1U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_ERR_SPAWN);
    fci_proc_result_free(&res);

    fci_env_kv_t env2[1] = {{"PATH", ""}};
    spec.env = env2;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_ERR_SPAWN);
    fci_proc_result_free(&res);
#else
    /* POSIX: ./mytool resolved against spec->cwd, and duplicate env keys keep last value */
    char tool[FCI_MAX_PATH];
    EXPECT_EQ_U64(fci_path_join(tool, sizeof(tool), sub, "mytool"), FCI_OK);
    const char *script = "#!/bin/sh\nprintf '%s' \"$DUP_KEY\"\n";
    EXPECT_EQ_U64(fci_write_file_atomic(tool, script, strlen(script), 0755U, &err), FCI_OK);

    const char *argv_rel[1] = {"./mytool"};
    fci_env_kv_t env_dup[2] = {
        {"DUP_KEY", "first"},
        {"DUP_KEY", "second"}
    };
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv      = argv_rel;
    spec.argc      = 1U;
    spec.cwd       = sub;
    spec.env       = env_dup;
    spec.env_count = 2U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    EXPECT_TRUE(res.stdout_buf != NULL && res.stdout_len == 6U &&
                memcmp(res.stdout_buf, "second", 6U) == 0);
    fci_proc_result_free(&res);

    /* Relative PATH="." entry must also resolve relative to spec->cwd */
    const char *argv_bare[1] = {"mytool"};
    fci_env_kv_t env_path[2] = {
        {"PATH", "."},
        {"DUP_KEY", "via_cwd_path"}
    };
    memset(&spec, 0, sizeof(spec));
    spec.argv      = argv_bare;
    spec.argc      = 1U;
    spec.cwd       = sub;
    spec.env       = env_path;
    spec.env_count = 2U;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    EXPECT_TRUE(res.stdout_buf != NULL && res.stdout_len == 12U &&
                memcmp(res.stdout_buf, "via_cwd_path", 12U) == 0);
    fci_proc_result_free(&res);
#endif

    (void)fci_remove_tree(root, NULL);
}
/* ---- Regression (#127): fci_proc_spec_t.clear_env scrubs parent secrets ---- */
void test_proc_clear_env(void) {
#if defined(FCI_OS_WINDOWS)
    EXPECT_EQ_U64((uint64_t)_putenv_s("FCI_CLEAR_ENV_SECRET", "top-secret-42"), 0U);
#else
    EXPECT_EQ_U64((uint64_t)setenv("FCI_CLEAR_ENV_SECRET", "top-secret-42", 1), 0U);
#endif
    fci_err_t err;
    fci_err_clear(&err);

    fci_env_kv_t kvs[6];
    size_t nkv = 0U;
    const char *path_v = fci_getenv("PATH");
    if (path_v != NULL) { kvs[nkv].key = "PATH"; kvs[nkv].val = path_v; nkv++; }
#if defined(FCI_OS_WINDOWS)
    const char *sr = fci_getenv("SYSTEMROOT");
    if (sr != NULL) { kvs[nkv].key = "SYSTEMROOT"; kvs[nkv].val = sr; nkv++; }
    const char *cs = fci_getenv("COMSPEC");
    if (cs != NULL) { kvs[nkv].key = "COMSPEC"; kvs[nkv].val = cs; nkv++; }
#endif
    kvs[nkv].key = "FCI_CLEAR_ENV_KEEP";
    kvs[nkv].val = "yes";
    nkv++;

    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.env        = kvs;
    spec.env_count  = nkv;
    spec.clear_env  = true;
    spec.timeout_ms = 10000U;
#if defined(FCI_OS_WINDOWS)
    const char *argv_clear[3] = {
        "cmd.exe", "/c",
        "if defined FCI_CLEAR_ENV_SECRET (exit /b 11) else if [%FCI_CLEAR_ENV_KEEP%]==[yes] (exit /b 0) else (exit /b 12)"
    };
#else
    const char *argv_clear[3] = {
        "/bin/sh", "-c",
        "test -z \"$FCI_CLEAR_ENV_SECRET\" && test \"$FCI_CLEAR_ENV_KEEP\" = \"yes\""
    };
#endif
    spec.argv = argv_clear;
    spec.argc = 3U;

    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    fci_proc_result_free(&res);

    /* Control check: clear_env == false still inherits parent env. */
    spec.clear_env = false;
#if defined(FCI_OS_WINDOWS)
    const char *argv_keep[3] = {
        "cmd.exe", "/c",
        "if [%FCI_CLEAR_ENV_SECRET%]==[top-secret-42] (exit /b 0) else (exit /b 13)"
    };
#else
    const char *argv_keep[3] = {
        "/bin/sh", "-c",
        "test \"$FCI_CLEAR_ENV_SECRET\" = \"top-secret-42\""
    };
#endif
    spec.argv = argv_keep;
    spec.argc = 3U;
    memset(&res, 0, sizeof(res));
    EXPECT_EQ_U64(fci_proc_run(&spec, &res, &err), FCI_OK);
    EXPECT_EQ_U64((uint64_t)res.exit_code, 0U);
    fci_proc_result_free(&res);

#if defined(FCI_OS_WINDOWS)
    (void)_putenv_s("FCI_CLEAR_ENV_SECRET", "");
#else
    (void)unsetenv("FCI_CLEAR_ENV_SECRET");
#endif
}
void test_proc_run_concurrent_no_pipe_leak(void) {
    if (g_test_self[0] == '\0') return;
    char root[FCI_MAX_PATH], stop_path[FCI_MAX_PATH];
    char ready_paths[3][FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_procleak_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(stop_path, sizeof(stop_path), root, "stop.flag"), FCI_OK);

    proc_leak_slow_t slow_args[3];
    fci_thread_t    *slow_th[3];
    for (unsigned i = 0U; i < 3U; ++i) {
        char rname[32];
        (void)snprintf(rname, sizeof(rname), "ready_%u.flag", i);
        EXPECT_EQ_U64(fci_path_join(ready_paths[i], sizeof(ready_paths[i]), root, rname), FCI_OK);
        slow_args[i].self_exe   = g_test_self;
        slow_args[i].ready_path = ready_paths[i];
        slow_args[i].stop_path  = stop_path;
        slow_args[i].delay_ms   = i * 15U;
        slow_args[i].ok         = false;
        slow_th[i] = fci_thread_create(proc_leak_slow_worker, &slow_args[i]);
        EXPECT_TRUE(slow_th[i] != NULL);
    }

    proc_leak_fast_t fast_args[4];
    fci_thread_t    *fast_th[4];
    for (unsigned i = 0U; i < 4U; ++i) {
        fast_args[i].self_exe          = g_test_self;
        fast_args[i].tid               = i;
        fast_args[i].iters             = 10U;
        fast_args[i].ok_count          = 0U;
        fast_args[i].last_status       = 0;
        fast_args[i].last_exit         = 0;
        fast_args[i].last_timeout      = false;
        fast_args[i].last_stdout_match = false;
        fast_th[i] = fci_thread_create(proc_leak_fast_worker, &fast_args[i]);
        EXPECT_TRUE(fast_th[i] != NULL);
    }

    /* All fast children MUST finish BEFORE we release the long-lived slow children. */
    for (unsigned i = 0U; i < 4U; ++i) {
        if (fast_th[i] != NULL) fci_thread_join(fast_th[i]);
    }
    (void)fci_write_file_atomic(stop_path, "1", 1U, 0644U, NULL);
    for (unsigned i = 0U; i < 3U; ++i) {
        if (slow_th[i] != NULL) fci_thread_join(slow_th[i]);
    }

    for (unsigned i = 0U; i < 4U; ++i) {
        if (fast_args[i].ok_count != fast_args[i].iters) {
            (void)fprintf(stderr,
                          "  [INFO] fast worker %u: %u/%u ok; last status=%d exit=%d "
                          "timeout=%d stdout_match=%d\n",
                          i, fast_args[i].ok_count, fast_args[i].iters,
                          fast_args[i].last_status, fast_args[i].last_exit,
                          fast_args[i].last_timeout ? 1 : 0,
                          fast_args[i].last_stdout_match ? 1 : 0);
        }
        EXPECT_EQ_U64((uint64_t)fast_args[i].ok_count, (uint64_t)fast_args[i].iters);
    }
    for (unsigned i = 0U; i < 3U; ++i) {
        EXPECT_TRUE(slow_args[i].ok);
    }
    (void)fci_remove_tree(root, NULL);
}
#if (!defined(FCI_OS_WINDOWS))
/* Issue #216: FIFOs/sockets/devices must be rejected promptly by hashing and
 * copy instead of blocking on open or streaming forever. */
void test_posix_nonregular_file_guard(void) {
    char root[FCI_MAX_PATH], fifo[FCI_MAX_PATH], dst[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_nonreg_%llu",
                   (unsigned long long)fci_now_ns());
    if (fci_mkdir_p(root, NULL) != FCI_OK) {
        return;
    }
    if (fci_path_join(fifo, sizeof(fifo), root, "pipe") != FCI_OK ||
        fci_path_join(dst, sizeof(dst), root, "copy.out") != FCI_OK) {
        (void)fci_remove_tree(root, NULL);
        return;
    }
    if (mkfifo(fifo, 0600) != 0) {
        (void)fci_remove_tree(root, NULL);
        return; /* mkfifo unavailable on this filesystem/platform */
    }

    fci_err_t err;
    fci_err_clear(&err);
    fci_digest_t dig;
    memset(&dig, 0, sizeof(dig));
    uint64_t t0 = fci_now_ns();
    fci_status_t hst = fci_blake3_file(fifo, &dig, NULL, &err);
    uint64_t hel = fci_now_ns() - t0;

    fci_err_clear(&err);
    t0 = fci_now_ns();
    fci_status_t cst = fci_copy_file(fifo, dst, &err);
    uint64_t cel = fci_now_ns() - t0;
    bool dst_exists = fci_file_exists(dst);

    /* read_file_meta already rejected non-regular files; keep that behavior. */
    uint8_t *buf = NULL;
    size_t   blen = 0U;
    fci_err_clear(&err);
    fci_status_t rst = fci_read_file_meta(fifo, 4096U, &buf, &blen, NULL, &err);
    free(buf);

    (void)unlink(fifo);
    (void)fci_remove_tree(root, NULL);

    EXPECT_TRUE(hst == FCI_ERR_INVAL || hst == FCI_ERR_NOTFOUND);
    EXPECT_TRUE(hel < 2000000000ULL);
    EXPECT_TRUE(cst == FCI_ERR_INVAL || cst == FCI_ERR_NOTFOUND);
    EXPECT_TRUE(cel < 2000000000ULL);
    EXPECT_TRUE(!dst_exists);
    EXPECT_TRUE(rst == FCI_ERR_INVAL || rst == FCI_ERR_NOTFOUND || rst == FCI_ERR_IO);
}
#endif

#if (!defined(FCI_OS_WINDOWS))
/* Issue #216: flock-based locks serialize threads in the same process and
 * survive closing an unrelated descriptor to the same lock path. */
void test_posix_file_lock_serializes_threads(void) {
    char root[FCI_MAX_PATH], lock_path[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_flock_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(lock_path, sizeof(lock_path), root, "probe.lock"), FCI_OK);

    fci_file_lock_t first;
    memset(&first, 0, sizeof(first));
    bool got_first = fci_file_lock_acquire(lock_path, &first);
    bool unrelated_ok = false;
    if (got_first) {
        int other = open(lock_path, O_RDONLY | O_CLOEXEC);
        if (other >= 0) {
            (void)close(other);
            unrelated_ok = true;
        }
    }

    fci_mutex_t *mu = fci_mutex_create();
    test_file_lock_arg_t arg;
    memset(&arg, 0, sizeof(arg));
    arg.path = lock_path;
    arg.mu   = mu;
    fci_thread_t *th = NULL;
    if (got_first && mu != NULL) {
        th = fci_thread_create(test_file_lock_worker, &arg);
    }

    bool early_acquired = false;
    if (th != NULL) {
        test_sleep_ms(150U);
        fci_mutex_lock(mu);
        early_acquired = arg.acquired != 0;
        fci_mutex_unlock(mu);
    }
    if (got_first) {
        fci_file_lock_release(&first);
    }
    bool worker_acquired = false;
    if (th != NULL) {
        fci_thread_join(th);
        fci_mutex_lock(mu);
        worker_acquired = arg.acquired != 0;
        fci_mutex_unlock(mu);
    }
    if (mu != NULL) {
        fci_mutex_destroy(mu);
    }
    (void)fci_remove_file(lock_path);
    (void)fci_remove_tree(root, NULL);

    EXPECT_TRUE(got_first);
    EXPECT_TRUE(unrelated_ok);
    EXPECT_TRUE(th != NULL);
    EXPECT_TRUE(!early_acquired);
    EXPECT_TRUE(worker_acquired);
}
#endif

#if (!defined(FCI_OS_WINDOWS))
/* Issue #216: if fdopen fails after O_CREAT|O_EXCL, do not leak the file. */
void test_posix_fopen_exclusive_fdopen_failure_cleanup(void) {
    char root[FCI_MAX_PATH], path[FCI_MAX_PATH];
    (void)snprintf(root, sizeof(root), ".fastci_t_excl_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_mkdir_p(root, NULL), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(path, sizeof(path), root, "exclusive.tmp"), FCI_OK);

    FILE *fp = fci_fopen_exclusive(path, "invalid-mode", 0644U, false);
    bool exists = fci_file_exists(path);
    if (fp != NULL) {
        (void)fclose(fp);
    }
    (void)fci_remove_file(path);
    (void)fci_remove_tree(root, NULL);

    EXPECT_TRUE(fp == NULL);
    EXPECT_TRUE(!exists);
}
#endif

#if (defined(FCI_OS_WINDOWS))
/* Windows fci_getenv caches UTF-8 copies per thread; the old 64-slot ring
 * freed the oldest buffer, invalidating pointers callers still held. */
void test_win_getenv_cache_stability(void) {
    enum { PROBE_N = 160 };
    static test_env_slot_t slots[PROBE_N];
    static char names[PROBE_N][40];
    static char vals[PROBE_N][40];
    for (size_t i = 0; i < PROBE_N; ++i) {
        (void)snprintf(names[i], sizeof(names[i]), "FASTCI_ENV_CACHE_PROBE_%zu", i);
        slots[i].name = names[i];
    }
    test_env_save_all(slots, PROBE_N);
    for (size_t i = 0; i < PROBE_N; ++i) {
        (void)snprintf(vals[i], sizeof(vals[i]), "probe-value-%03zu", i);
        test_env_set_var(names[i], vals[i]);
    }
    const char *first = fci_getenv(names[0]);
    EXPECT_TRUE(first != NULL && strcmp(first, vals[0]) == 0);
    for (size_t i = 1; i < PROBE_N; ++i) {
        const char *v = fci_getenv(names[i]);
        EXPECT_TRUE(v != NULL && strcmp(v, vals[i]) == 0);
    }
    EXPECT_TRUE(strcmp(first, vals[0]) == 0);
    EXPECT_TRUE(fci_getenv(names[0]) == first);
    test_env_restore_all(slots, PROBE_N);
}
#endif

#if (!defined(FCI_OS_WINDOWS))
/* Captured POSIX children must get /dev/null stdin instead of inheriting the
 * parent's stdin (or blocking on an interactive terminal). */
void test_posix_child_stdin_devnull(void) {
    int p[2];
    if (pipe(p) != 0) return;
    const char *junk = "PARENT-STDIN-DATA\n";
    ssize_t wn = write(p[1], junk, strlen(junk));
    (void)close(p[1]);
    if (wn != (ssize_t)strlen(junk)) {
        (void)close(p[0]);
        return;
    }
    int saved = dup(STDIN_FILENO);
    if (saved < 0) {
        (void)close(p[0]);
        return;
    }
    if (dup2(p[0], STDIN_FILENO) < 0) {
        (void)close(p[0]);
        (void)close(saved);
        return;
    }
    (void)close(p[0]);
    const char *argv[3] = {"sh", "-c", "cat; echo CHILD-STDIN-EOF"};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = 3U;
    spec.timeout_ms       = 4000U;
    spec.max_output_bytes = 64U * 1024U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    fci_err_t err;
    fci_err_clear(&err);
    fci_status_t st = fci_proc_run(&spec, &res, &err);
    bool ok = (st == FCI_OK && !res.timed_out && res.exit_code == 0);
    bool saw_eof = (res.stdout_buf != NULL &&
                    strstr(res.stdout_buf, "CHILD-STDIN-EOF") != NULL);
    bool saw_parent = (res.stdout_buf != NULL &&
                       strstr(res.stdout_buf, "PARENT-STDIN-DATA") != NULL);
    fci_proc_result_free(&res);
    (void)dup2(saved, STDIN_FILENO);
    (void)close(saved);
    EXPECT_TRUE(ok);
    EXPECT_TRUE(saw_eof);
    EXPECT_TRUE(!saw_parent);
}
#endif

#if (!defined(FCI_OS_WINDOWS))
/* fci_sock_send_all_deadline must not block in send() past its absolute
 * deadline when the peer stops reading and the socket buffer fills. */
void test_net_send_deadline_nonblocking(void) {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) return;
    int small = 4096;
    (void)setsockopt(sv[0], SOL_SOCKET, SO_SNDBUF, (const char *)&small, sizeof(small));
    (void)setsockopt(sv[1], SOL_SOCKET, SO_RCVBUF, (const char *)&small, sizeof(small));
    fci_sock_set_timeouts(sv[0], 5000U);
    (void)fci_sock_set_nonblock(sv[0], false);
    size_t   len = 8U * 1024U * 1024U;
    uint8_t *buf = (uint8_t *)malloc(len);
    if (buf == NULL) {
        (void)close(sv[0]); (void)close(sv[1]);
        return;
    }
    memset(buf, 0x5A, len);
    uint64_t deadline = fci_now_ns() + 150ULL * 1000000ULL;
    uint64_t t0 = fci_now_ns();
    fci_net_io_result_t rc = fci_sock_send_all_deadline(sv[0], buf, len, deadline);
    uint64_t elapsed_ms = (fci_now_ns() - t0) / 1000000ULL;
    (void)close(sv[0]);
    (void)close(sv[1]);
    free(buf);
    EXPECT_EQ_U64((uint64_t)rc, (uint64_t)FCI_NET_IO_TIMEOUT);
    EXPECT_TRUE(elapsed_ms < 2500ULL);
}
#endif

#if (defined(FCI_OS_WINDOWS))
/* Windows must resolve a relative executable containing a separator against
 * the child cwd (CreateProcess resolves it against the parent cwd otherwise). */
void test_win_relative_exe_resolved_against_cwd(void) {
    char cwd[FCI_MAX_PATH], root[FCI_MAX_PATH], work[FCI_MAX_PATH], tool[FCI_MAX_PATH];
    fci_err_t err;
    fci_err_clear(&err);
    EXPECT_EQ_U64(fci_getcwd(cwd, sizeof(cwd), &err), FCI_OK);
    char rel[64];
    (void)snprintf(rel, sizeof(rel), ".fastci_t_relexe_%llu",
                   (unsigned long long)fci_now_ns());
    EXPECT_EQ_U64(fci_path_join(root, sizeof(root), cwd, rel), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(work, sizeof(work), root, "work"), FCI_OK);
    EXPECT_EQ_U64(fci_path_join(tool, sizeof(tool), work, "tool.exe"), FCI_OK);
    EXPECT_EQ_U64(fci_mkdir_p(work, &err), FCI_OK);
    EXPECT_EQ_U64(fci_copy_file(FASTCI_TEST_BIN, tool, &err), FCI_OK);
    const char *argv[3] = {"./tool.exe", "version"};
    fci_proc_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.argv             = argv;
    spec.argc             = 2U;
    spec.cwd              = work;
    spec.timeout_ms       = 30000U;
    spec.max_output_bytes = 64U * 1024U;
    fci_proc_result_t res;
    memset(&res, 0, sizeof(res));
    fci_status_t st = fci_proc_run(&spec, &res, &err);
    bool ok = (st == FCI_OK && res.exit_code == 0 && res.stdout_buf != NULL &&
               strstr(res.stdout_buf, "FastCi") != NULL);
    fci_proc_result_free(&res);
    (void)fci_remove_tree(root, NULL);
    EXPECT_TRUE(ok);
}
#endif

