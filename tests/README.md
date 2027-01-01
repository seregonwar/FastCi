# FastCi Test Suite Layout

The core C test binary is composed of small, independently compilable units:

| File | Responsibility |
| --- | --- |
| `test_main.c` | Test runner entry point, `FASTCI_TEST_FILTER` selection and subprocess worker modes |
| `test_support.h` / `test_support.c` | Shared headers, assertion/RUN_TEST macros, fixtures, environment/process helpers |
| `test_cases.h` | Prototypes of the registered test cases |
| `test_cases_core.c` | Hashing/ASM kernels, arena, manifests, statcache, OS/path/walkers |
| `test_cases_report.c` | Report, metrics, CLI validation and performance/audit regressions |
| `test_cases_pipeline.c` | Dependency scanners, `fastci init`, hooks and DAG scheduler |
| `test_cases_ccache.c` | Compiler cache wrapper (C/C++, MSVC, Rust/Cargo, script launchers) |
| `test_cases_link.c` | Link cache (Unix linkers, MSVC `link.exe`/`lld-link`) |
| `test_cases_cas.c` | Local CAS, blobs, quarantine and restore |
| `test_cases_remote.c` | Remote CAS transports, HTTP server, Redis/S3 backends |
| `test_cases_platform.c` | Process, networking, Windows/POSIX platform behavior |
| `test_cases_dist.c` | Distributed archive/worker safety |

Run a subset with `FASTCI_TEST_FILTER=<substring> ./fastci_tests`. Test execution order is kept in `test_main.c` and matches the historical single-file suite; helpers and fixtures live in `test_support.c` so modules share one definition and can be changed without touching unrelated tests.
