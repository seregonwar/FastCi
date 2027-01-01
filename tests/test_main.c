/* FastCi - Test runner entry point and subprocess worker modes. */
#include "test_support.h"
#include "test_cases.h"

int main(int argc, char **argv) {
    if (argc == 3 && strcmp(argv[1], "--proc-echo-tag") == 0) {
        (void)printf("%s\n", argv[2]);
        (void)fflush(stdout);
        return 0;
    }
    if (argc == 4 && strcmp(argv[1], "--proc-wait-file") == 0) {
        (void)fci_write_file_atomic(argv[2], "1", 1U, 0644U, NULL);
        for (unsigned i = 0U; i < 12000U && !fci_file_exists(argv[3]); ++i) {
            test_sleep_ms(5U);
        }
        (void)printf("slow\n");
        (void)fflush(stdout);
        return 0;
    }
#if !defined(FCI_OS_WINDOWS)
    if (argc == 3 && strcmp(argv[1], "--proc-pgrp-file") == 0) {
        char buf[128];
        int  n = snprintf(buf, sizeof(buf), "%ld %ld\n",
                          (long)getpid(), (long)getpgrp());
        if (n <= 0 || (size_t)n >= sizeof(buf)) return 1;
        if (fci_write_file_atomic(argv[2], buf, (size_t)n, 0644U, NULL) != FCI_OK) return 1;
        return 0;
    }
#endif
    if (argc == 4 && strcmp(argv[1], "--atomic-writer") == 0) {
        size_t len = strlen(argv[3]);
        for (unsigned i = 0U; i < 200U; ++i) {
            if (fci_write_file_atomic(argv[2], argv[3], len, 0644U, NULL) != FCI_OK) {
                return 1;
            }
        }
        return 0;
    }
    if (argc == 6 && strcmp(argv[1], "--statcache-flush") == 0) {
        fci_statcache_t *sc = fci_statcache_open(argv[2]);
        if (sc == NULL) {
            return 1;
        }
        fci_digest_t dig;
        bool hit = false;
        if (fci_statcache_hash_file(sc, argv[3], &dig, NULL, &hit, NULL) != FCI_OK) {
            fci_statcache_close(sc);
            return 1;
        }
        if (fci_write_file_atomic(argv[5], "1", 1U, 0644U, NULL) != FCI_OK) {
            fci_statcache_close(sc);
            return 1;
        }
        for (unsigned i = 0U; i < 2000U && !fci_file_exists(argv[4]); ++i) {
            test_sleep_ms(5U);
        }
        int rc = (fci_statcache_flush(sc, NULL) == FCI_OK) ? 0 : 1;
        fci_statcache_close(sc);
        return rc;
    }
    if (argc == 6 && strcmp(argv[1], "--remote-action-worker") == 0) {
        const char *url  = argv[2];
        const char *root = argv[3];
        unsigned    id   = (unsigned)strtoul(argv[4], NULL, 10);
        unsigned    iters = (unsigned)strtoul(argv[5], NULL, 10);
        fci_err_t   err;
        fci_err_clear(&err);
        fci_remote_cas_opts_t ropts;
        memset(&ropts, 0, sizeof(ropts));
        ropts.url        = url;
        ropts.timeout_ms = 10000U;
        fci_remote_cas_t *rc = fci_remote_cas_open(&ropts, &err);
        if (rc == NULL) {
            return 1;
        }
        const size_t bsz = 150U * 1024U;
        uint8_t *buf = (uint8_t *)malloc(bsz);
        if (buf == NULL) {
            fci_remote_cas_close(rc);
            return 1;
        }
        unsigned hits = 0U, misses = 0U;
        bool     ok   = true;
        for (unsigned i = 0U; i < iters && ok; ++i) {
            char ws[FCI_MAX_PATH], ws2[FCI_MAX_PATH], src[FCI_MAX_PATH], dst[FCI_MAX_PATH];
            char out1[FCI_MAX_PATH], out2[FCI_MAX_PATH], nm[64], ktxt[64];
            (void)snprintf(nm, sizeof(nm), "aws_%u_%u", id, i);
            if (fci_path_join(ws, sizeof(ws), root, nm) != FCI_OK) { ok = false; break; }
            (void)snprintf(nm, sizeof(nm), "aws2_%u_%u", id, i);
            if (fci_path_join(ws2, sizeof(ws2), root, nm) != FCI_OK) { ok = false; break; }
            (void)snprintf(nm, sizeof(nm), "asrc_%u_%u", id, i);
            if (fci_path_join(src, sizeof(src), root, nm) != FCI_OK) { ok = false; break; }
            (void)snprintf(nm, sizeof(nm), "adst_%u_%u", id, i);
            if (fci_path_join(dst, sizeof(dst), root, nm) != FCI_OK) { ok = false; break; }
            if (fci_path_join(out1, sizeof(out1), ws, "out.bin") != FCI_OK) { ok = false; break; }
            if (fci_path_join(out2, sizeof(out2), ws2, "out.bin") != FCI_OK) { ok = false; break; }
            if (fci_mkdir_p(ws, &err) != FCI_OK) { ok = false; break; }
            if (fci_mkdir_p(ws2, &err) != FCI_OK) { ok = false; break; }

            uint32_t state = id * 2654435761U + i * 40503U + 1U;
            for (size_t j = 0U; j < bsz; ++j) {
                state ^= state << 13U;
                state ^= state >> 17U;
                state ^= state << 5U;
                buf[j] = (uint8_t)(state & 0xFFU);
            }
            if (fci_write_file_atomic(out1, buf, bsz, 0644U, &err) != FCI_OK) { ok = false; break; }

            (void)snprintf(ktxt, sizeof(ktxt), "remote-action-%u-%u", id, i);
            fci_digest_t key;
            fci_blake3(ktxt, strlen(ktxt), &key);
            fci_cas_t cas_src, cas_dst;
            if (fci_cas_open(&cas_src, src, 1U, &err) != FCI_OK ||
                fci_cas_open(&cas_dst, dst, 1U, &err) != FCI_OK) {
                ok = false;
                break;
            }
            const char *outs[1] = {"out.bin"};
            if (fci_cas_put(&cas_src, &key, "job", ws, outs, 1U, 0, 1ULL,
                            "", 0U, "", 0U, NULL, &err) != FCI_OK) {
                ok = false;
                break;
            }
            fci_remote_cas_push_action(rc, &cas_src, &key);
            bool hit = false;
            if (fci_remote_cas_fetch_action(rc, &cas_dst, &key, &hit) != FCI_OK) {
                ok = false;
                break;
            }
            if (hit) {
                fci_cas_restore_t rest;
                if (fci_cas_get(&cas_dst, &key, ws2, &rest, &err) != FCI_OK || !rest.hit) {
                    fci_cas_restore_free(&rest);
                    ok = false;
                    break;
                }
                fci_cas_restore_free(&rest);
                uint8_t *got = NULL;
                size_t   glen = 0U;
                if (fci_read_file(out2, bsz + 1U, &got, &glen, &err) != FCI_OK ||
                    got == NULL || glen != bsz || memcmp(got, buf, bsz) != 0) {
                    free(got);
                    ok = false;
                    break;
                }
                free(got);
                hits++;
            } else {
                misses++;
            }
        }
        free(buf);
        fci_remote_cas_stats_t st;
        fci_remote_cas_stats(rc, &st);
        if (st.errors != 0U) {
            ok = false;
        }
        char result[128];
        int  rn = snprintf(result, sizeof(result), "%u %u %u", hits, misses,
                           (unsigned)st.errors);
        char rpath[FCI_MAX_PATH], rname[64];
        (void)snprintf(rname, sizeof(rname), "result_%u.txt", id);
        if (fci_path_join(rpath, sizeof(rpath), root, rname) != FCI_OK) { ok = false; }
        if (rn > 0 && (size_t)rn < sizeof(result)) {
            (void)fci_write_file_atomic(rpath, result, (size_t)rn, 0644U, NULL);
        }
        fci_remote_cas_close(rc);
        return ok ? 0 : 1;
    }
    if (argc > 0 && argv[0] != NULL) {
        (void)snprintf(g_test_self, sizeof(g_test_self), "%s", argv[0]);
    }
    g_test_filter = getenv("FASTCI_TEST_FILTER");
    if (g_test_filter != NULL && g_test_filter[0] == '\0') {
        g_test_filter = NULL;
    }

    printf("Running FastCi %s test suite (%s | %s | ASM=%s)\n",
           FCI_VERSION_STR, fci_os_host_name(),
           FCI_IS_FILC ? "Fil-C" : "Native",
           FCI_HAS_ASM_KERNELS ? "on" : "off");

    RUN_TEST(test_blake3_vectors);
    RUN_TEST(test_blake3_unaligned_input);
    RUN_TEST(test_asm_differential_kernels);
    RUN_TEST(test_arena_and_safety);
    RUN_TEST(test_manifest_and_dag);
    RUN_TEST(test_manifest_version_and_size_contract);
    RUN_TEST(test_manifest_expansion_limits);
    RUN_TEST(test_manifest_canonical_output_overlap);
    RUN_TEST(test_manifest_many_outputs_overlap);
    RUN_TEST(test_dep_scanner);
    RUN_TEST(test_dep_scan_relative_base);
    RUN_TEST(test_dep_scan_msvc_includer_dirs);
    RUN_TEST(test_dep_scan_msvc_includer_dirs_per_chain);
    RUN_TEST(test_dep_scan_digraph_trigraph_directives);
    RUN_TEST(test_dep_scan_incbin_variants);
    RUN_TEST(test_cas_roundtrip_and_gc);
    RUN_TEST(test_cas_metadata_schema_contract);
    RUN_TEST(test_read_file_meta_matches_stat);
    RUN_TEST(test_cas_concurrent_same_key);
    RUN_TEST(test_e2e_parallel_dag_and_cache);
    RUN_TEST(test_ccache_wrapper);
    RUN_TEST(test_implicit_object_output_cached);
    RUN_TEST(test_implicit_depfile_cached);
    RUN_TEST(test_compiler_parity);
    RUN_TEST(test_time_macro_header_not_cached);
    RUN_TEST(test_time_macro_from_define_not_cached);
    RUN_TEST(test_ccache_mj_side_output);
    RUN_TEST(test_preprocessed_computed_include_cache);
    RUN_TEST(test_link_cache);
    RUN_TEST(test_link_cache_cmake_link_flags);
    RUN_TEST(test_link_cache_linker_arg_inputs);
    RUN_TEST(test_link_cache_env_key);
#if defined(FCI_OS_WINDOWS) && !defined(_MSC_VER)
    RUN_TEST(test_link_cache_mingw_dll_implib);
#endif
    RUN_TEST(test_link_cache_library);
    RUN_TEST(test_link_cache_ld_script);
    RUN_TEST(test_link_cache_thin_archive);
    RUN_TEST(test_link_cache_archive_metadata_ignored);
    RUN_TEST(test_link_cache_shared_preferred_over_static);
    RUN_TEST(test_link_cache_lto_library_option);
    RUN_TEST(test_link_filelist_not_cached);
    RUN_TEST(test_link_sanitizer_not_cached);
    RUN_TEST(test_link_script_attached_not_cached);
    RUN_TEST(test_link_implicit_startfile_not_stale);
    RUN_TEST(test_implicit_gch_not_stale);
    RUN_TEST(test_link_fuse_ld_not_stale);
    RUN_TEST(test_framework_include_resolution);
    RUN_TEST(test_framework_include_cache);
    RUN_TEST(test_specs_file_change_not_cached);
    RUN_TEST(test_profile_use_flag_not_cached);
    RUN_TEST(test_msvc_import_not_cached);
    RUN_TEST(test_wrapper_flag_not_cached);
    RUN_TEST(test_default_cc1_identity_not_stale);
    RUN_TEST(test_xclang_file_flag_not_cached);
    RUN_TEST(test_prefix_include_flags_not_cached);
    RUN_TEST(test_cxx_isystem_not_cached);
    RUN_TEST(test_asm_relative_include_not_stale);
    RUN_TEST(test_link_cache_default_library_dir);
    RUN_TEST(test_wp_include_not_cached);
    RUN_TEST(test_preprocessed_asm_include_not_stale);
    RUN_TEST(test_inline_asm_file_directive_not_cached);
    RUN_TEST(test_has_include_not_stale);
    RUN_TEST(test_embed_file_not_stale);
    RUN_TEST(test_implicit_system_include_not_stale);
    RUN_TEST(test_msvc_side_output_flags_not_cached);
    RUN_TEST(test_source_path_spelling_not_stale);
    RUN_TEST(test_debug_info_cwd_not_stale);
    RUN_TEST(test_asm_listing_not_cached);
    RUN_TEST(test_cpp_modules_not_cached);
    RUN_TEST(test_toolchain_prefix_not_stale);
    RUN_TEST(test_statcache_and_fast_io);
    RUN_TEST(test_statcache_reject_malformed_framing);
    RUN_TEST(test_v1_statcache_contract_framing);
    RUN_TEST(test_windows_long_cache_path);
    RUN_TEST(test_cross_process_cache_gc_stress);
    RUN_TEST(test_compile_cache_cross_process_gc);
    RUN_TEST(test_compile_cache_missing_blob);
    RUN_TEST(test_link_cache_cross_process_gc);
    RUN_TEST(test_link_cache_missing_blob);
#if defined(_MSC_VER)
    RUN_TEST(test_msvc_link_cache_direct);
    RUN_TEST(test_msvc_cl_link_mode_cached);
    RUN_TEST(test_msvc_link_cache_dll_implib);
    RUN_TEST(test_msvc_link_cache_drectve_defaultlib);
    RUN_TEST(test_msvc_link_cache_libpath_and_lib_env);
    RUN_TEST(test_msvc_link_cache_response_file);
    RUN_TEST(test_msvc_link_cache_side_outputs);
    RUN_TEST(test_msvc_link_cache_fallback_not_stale);
    RUN_TEST(test_msvc_link_cache_bigobj);
    RUN_TEST(test_msvc_pdb_side_output_passthrough);
    RUN_TEST(test_msvc_fd_without_zi_cached);
    RUN_TEST(test_msvc_fo_directory_cached);
#endif
    RUN_TEST(test_scheduler_statcache_mtime_preserved);
    RUN_TEST(test_action_store_error_does_not_fail_job);
    RUN_TEST(test_stats_log_rollover);
    RUN_TEST(test_statcache_flush_merge);
    RUN_TEST(test_statcache_concurrent_flush);
    RUN_TEST(test_statcache_cross_process_flush);
    RUN_TEST(test_atomic_write_cross_process);
    RUN_TEST(test_multilang_dep_scanner);
    RUN_TEST(test_rust_multiline_dep_tokens);
    RUN_TEST(test_direct_spawn_and_statcache_sched);
    RUN_TEST(test_sched_rust_opaque_scan_deps_uncacheable);
#if defined(FCI_OS_WINDOWS)
    RUN_TEST(test_win_getenv_cache_stability);
    RUN_TEST(test_win_relative_exe_resolved_against_cwd);
    RUN_TEST(test_windows_child_path_resolution);
    RUN_TEST(test_windows_remove_tree_retries_transient_locks);
    RUN_TEST(test_windows_utf8_paths);
    RUN_TEST(test_windows_non_ansi_cache_path_rejected);
    RUN_TEST(test_windows_relative_path_with_long_cwd);
#endif
    RUN_TEST(test_job_timeout_background_children);
#if !defined(FCI_OS_WINDOWS)
    RUN_TEST(test_posix_proc_spawn_errors);
    RUN_TEST(test_posix_proc_sigchld_ignored);
    RUN_TEST(test_posix_proc_inherit_stdio_pgrp);
    RUN_TEST(test_posix_nonregular_file_guard);
    RUN_TEST(test_posix_file_lock_serializes_threads);
    RUN_TEST(test_posix_fopen_exclusive_fdopen_failure_cleanup);
    RUN_TEST(test_posix_remove_tree_symlink_safety);
    RUN_TEST(test_posix_child_stdin_devnull);
    RUN_TEST(test_net_send_deadline_nonblocking);
#endif
    RUN_TEST(test_multilang_wrap_cache);
    RUN_TEST(test_statcache_v2_tamper_and_critical_inputs);
    RUN_TEST(test_statcache_recent_fast_guards);
    RUN_TEST(test_remote_cas_file_backend);
    RUN_TEST(test_remote_cas_blob_integrity_and_parallel);
    RUN_TEST(test_remote_cas_http_server_and_integrity);
    RUN_TEST(test_ccache_rsp_and_toolchain_fingerprint);
    RUN_TEST(test_ccache_toolset_path_identity);
    RUN_TEST(test_remote_cas_mt_keepalive_and_ping);
    RUN_TEST(test_remote_cas_prune_preserves_staging);
    RUN_TEST(test_remote_cas_concurrent_put_prune_stress);
    RUN_TEST(test_remote_cas_http_framing_storm);
    RUN_TEST(test_remote_cas_action_prune_stress);
    RUN_TEST(test_remote_cas_file_limits);
    RUN_TEST(test_remote_cas_http_slowloris_deadline);
    RUN_TEST(test_remote_cas_client_io_deadlines);
#if defined(FCI_OS_WINDOWS)
    RUN_TEST(test_remote_cas_long_storage_path);
#endif
    RUN_TEST(test_remote_cas_http_concurrent_consistency);
    RUN_TEST(test_globs_exclusions_and_toolchain_cmd);
    RUN_TEST(test_security_route_and_exclusion_guards);
    RUN_TEST(test_v1_dist_archive_contract);
    RUN_TEST(test_dist_safety_audit);
    RUN_TEST(test_v1_remote_protocol_contract);
    RUN_TEST(test_blake3_hash4_and_multichunk);
    RUN_TEST(test_os_cas_blob_mem_and_depscan_statcache);
    RUN_TEST(test_remote_cas_http_framing_security);
    RUN_TEST(test_env_include_paths_depscan_and_ccache);
    RUN_TEST(test_dependencies_output_not_cached);
    RUN_TEST(test_locale_env_cache_key);
    RUN_TEST(test_clang_config_env_not_cached);
    RUN_TEST(test_deployment_target_env_cache_key);
    RUN_TEST(test_ccache_header_map_not_cached);
    RUN_TEST(test_ccache_msvc_show_includes_localized);
    RUN_TEST(test_launcher_runs_msvc_linkers);
    RUN_TEST(test_ccache_unmodeled_file_flags_not_cached);
    RUN_TEST(test_ccache_input_modified_during_compile_not_cached);
    RUN_TEST(test_ccache_clock_skew_not_false_positive);
#if defined(_MSC_VER)
    RUN_TEST(test_ccache_msvc_includer_dir_header_change);
    RUN_TEST(test_ccache_clang_cl_embed_change);
#else
    RUN_TEST(test_ccache_record_command_line_output_key);
#endif
    RUN_TEST(test_ccache_dir_change_probe_reuse);
    RUN_TEST(test_ccache_source_edit_skips_extra_probe);
    RUN_TEST(test_msvc_cl_env_not_cached);
    RUN_TEST(test_rust_cargo_env_not_stale);
    RUN_TEST(test_rust_cache_cross_process_gc);
    RUN_TEST(test_rust_cache_missing_blob);
    RUN_TEST(test_cargo_wrapper_cache_hits);
    RUN_TEST(test_long_include_paths_depscan_and_ccache);
    RUN_TEST(test_line_continued_include_depscan_and_ccache);
    RUN_TEST(test_deep_path_normalization_over_256_components);
    RUN_TEST(test_arch_identity_and_native_cpu_guard);
    RUN_TEST(test_dag_inherited_env_cache_invalidation);
    RUN_TEST(test_symlink_and_junction_input_hashing);
    RUN_TEST(test_walk_skips_build_cache_dirs);
    RUN_TEST(test_walk_files_strict_and_tolerant);
    RUN_TEST(test_walk_files_strict_dep_scan_error);
    RUN_TEST(test_walk_files_strict_pack_manifest_and_gc);
    RUN_TEST(test_forced_includes_import_include_next_and_macro_include);
    RUN_TEST(test_statcache_hash_buffer_mt_and_flush_dirty);
#if defined(FCI_OS_WINDOWS)
    RUN_TEST(test_windows_path_long_normalize_and_cas_open);
#endif
    RUN_TEST(test_cas_gc_staging_and_reclaimed_bytes);
    RUN_TEST(test_cas_quarantine_corrupt_archive_and_self_heal);
    RUN_TEST(test_cas_quarantine_corrupt_metadata_and_mismatch);
    RUN_TEST(test_cas_quarantine_explicit_and_idempotent);
    RUN_TEST(test_cas_gc_preserves_quarantine);
    RUN_TEST(test_cas_put_rejects_symlink_outputs);
    RUN_TEST(test_restore_file_atomic_preserves_hardlink);
    RUN_TEST(test_proc_run_env_path_and_cwd_resolution);
    RUN_TEST(test_dep_scan_asm_transitive_headers);
    RUN_TEST(test_ccache_compile_link_linker_flags_and_pp_cache);
    RUN_TEST(test_remote_cas_token_and_fragmented_ping);
    RUN_TEST(test_cli_json_escape_and_gc_max_mb_overflow);
    RUN_TEST(test_os_pal_edge_cases_audit);
    RUN_TEST(test_dep_scanner_language_forms);
    RUN_TEST(test_dep_scan_issue211_stale_cache_fixes);
    RUN_TEST(test_dep_scan_audit_regressions);
    RUN_TEST(test_pipeline_scan_audit_round2);
    RUN_TEST(test_init_scan_audit_round2);
    RUN_TEST(test_hook_dep_dir_hashes_cache_dirs);
    RUN_TEST(test_sched_toolchain_truncated_uncacheable);
    RUN_TEST(test_cas_restore_prunes_stale_outputs);
    RUN_TEST(test_ccache_audit_regressions);
    RUN_TEST(test_ccache_compiler_key_gaps);
    RUN_TEST(test_sched_remote_report_bench_audit);
    RUN_TEST(test_metrics_native_export_render);
    RUN_TEST(test_metrics_cli_export);
    RUN_TEST(test_report_stats_time_saved_and_tools);
    RUN_TEST(test_report_heaviest_entries);
    RUN_TEST(test_report_near_hits);
    RUN_TEST(test_report_render_json_and_text);
    RUN_TEST(test_report_cli);
    RUN_TEST(test_ccache_remote_cache_hit_and_integrity);
    RUN_TEST(test_proc_clear_env);
    RUN_TEST(test_proc_run_concurrent_no_pipe_leak);
    RUN_TEST(test_remote_cas_blob_integrity_immutability_and_keepalive);
    RUN_TEST(test_audit_regressions_128_core);
    RUN_TEST(test_perf_hotpath_manifest_statcache_and_simd);
    RUN_TEST(test_perf_bottlenecks_dag_cond_and_remote_pool);
    RUN_TEST(test_arch_security_hardening_all_five);
    RUN_TEST(test_dotdot_path_false_positives_and_parent_refs);
    RUN_TEST(test_sched_excluded_missing_input);
    RUN_TEST(test_cache_cli_option_validation);
    RUN_TEST(test_compiler_exact_deps_kbuild_and_cow);
    RUN_TEST(test_remote_backend_redis_mock);
    RUN_TEST(test_remote_backend_s3_mock);
    RUN_TEST(test_remote_backend_s3_https_curl_failure);
    RUN_TEST(test_remote_backend_registry_and_url_validation);
    RUN_TEST(test_init_scan_empty_and_errors);
    RUN_TEST(test_init_scan_cmake_and_manifest_builder);
    RUN_TEST(test_init_scan_make_meson_ninja_xcode);
    RUN_TEST(test_init_scan_other_ecosystems);
    RUN_TEST(test_init_scan_refined_manifest_details);
    RUN_TEST(test_hybrid_default_manifest_and_spawn_env);
    RUN_TEST(test_init_scan_case_correct_globs);
    RUN_TEST(test_init_scan_package_scripts);
    RUN_TEST(test_init_scan_package_script_order);
    RUN_TEST(test_init_scan_existing_manifest);
    RUN_TEST(test_init_scan_estimate_and_stats);
    RUN_TEST(test_init_scan_json_escaping_and_cli);
    RUN_TEST(test_hooks_manifest_and_output_validation);
    RUN_TEST(test_hooks_execution_safety);
    RUN_TEST(test_hooks_pipeline_e2e);
    RUN_TEST(test_hooks_ccache_e2e);
    RUN_TEST(test_remote_cas_ac_meta_cap_and_gc_budget);

    printf("FastCi tests finished: %d passed, %d failed (peak RSS = %llu KiB)\n",
           g_passed, g_failed, (unsigned long long)fci_os_self_peak_rss_kb());
    return (g_failed == 0) ? 0 : 1;
}
