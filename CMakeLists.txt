# FastCi - Hardened C17 + Assembly CI/CD pipeline engine (Fil-C + Native)
# Copyright (c) 2026 Seregon.
# SPDX-License-Identifier: GPL-3.0-only
cmake_minimum_required(VERSION 3.21)
project(FastCi VERSION 0.6.0 LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(FASTCI_ASM      "Enable architecture-specific Assembly kernels (SaRCAsm-compatible)" ON)
option(FASTCI_SANITIZE "Enable AddressSanitizer + UndefinedBehaviorSanitizer (native builds)" OFF)
option(FASTCI_FUZZ     "Build Clang libFuzzer harnesses under fuzz/" OFF)
option(FASTCI_TESTS    "Build FastCi unit and integration test suite" ON)
option(FASTCI_BUILD_FFI "Build shared C ABI library for native FFI integrations" ON)
option(FASTCI_SLZ_ZSTD "Enable Zstd codec inside slibz (OFF keeps zero external deps)" OFF)

# ---- Auto-detect Fil-C compiler (__FILC__) ----
include(CheckCSourceCompiles)
check_c_source_compiles("
#ifndef __FILC__
#error not fil-c
#endif
int main(void) { return 0; }
" FASTCI_IS_FILC)

if(FASTCI_IS_FILC)
  message(STATUS "FastCi: Detected Fil-C memory-safe C compiler (SaRCAsm mode enabled)")
else()
  message(STATUS "FastCi: Native C compiler detected (${CMAKE_C_COMPILER_ID})")
endif()

# ---- Third-party library 1: slibz (https://github.com/seregonwar/slibz) ----
if(FASTCI_IS_FILC)
  # Under Fil-C, build slibz in 100% memory-safe mode (no raw-pointer asm or BMI2
  # multi-versioning), leaving third_party/slibz untouched as an upstream submodule.
  set(FCI_SLZ_SOURCES
    third_party/slibz/src/lz4.c
    third_party/slibz/src/native.c
    third_party/slibz/src/sevenz.c
    third_party/slibz/src/crc32.c
    third_party/slibz/src/formats.c
    third_party/slibz/src/os.c
    third_party/slibz/src/extract.c
    src/vendor/slibz_lzma_unit.c
    src/vendor/slibz_inflate_unit.c
  )
  add_library(slz STATIC ${FCI_SLZ_SOURCES})
  target_include_directories(slz
    PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/slibz/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/slibz/src
  )
  target_compile_definitions(slz PRIVATE SLZ_NO_BMI2)
  set_target_properties(slz PROPERTIES C_STANDARD 99 C_EXTENSIONS OFF)
  find_package(Threads REQUIRED)
  target_link_libraries(slz PUBLIC Threads::Threads)
else()
  set(SLZ_TESTS   OFF CACHE BOOL "" FORCE)
  set(SLZ_INSTALL OFF CACHE BOOL "" FORCE)
  set(SLZ_ZSTD    ${FASTCI_SLZ_ZSTD} CACHE BOOL "" FORCE)
  if(FASTCI_SANITIZE)
    set(SLZ_SANITIZE ON CACHE BOOL "" FORCE)
  endif()
  add_subdirectory(third_party/slibz EXCLUDE_FROM_ALL)
endif()

if(FASTCI_FUZZ AND NOT MSVC AND NOT FASTCI_IS_FILC)
  # Instrument all parsed C code linked into the fuzz harnesses.
  target_compile_options(slz PRIVATE
    -fsanitize=fuzzer-no-link,address,undefined -fno-omit-frame-pointer -g)
endif()

# ---- Third-party library 2: sJson (https://github.com/seregonwar/sJson) ----
# Isolated compilation unit so FastCi's -Werror flags do not trip on third-party code.
add_library(fastci_sjson STATIC src/vendor/sjson_unit.c)
target_include_directories(fastci_sjson PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sJson/src)
target_compile_definitions(fastci_sjson PUBLIC JSON_ARENA_ALIGN=16U)
if(FASTCI_SANITIZE AND NOT MSVC AND NOT FASTCI_IS_FILC)
  target_compile_options(fastci_sjson PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
  target_link_options(fastci_sjson PUBLIC -fsanitize=address,undefined)
endif()
if(FASTCI_FUZZ AND NOT MSVC AND NOT FASTCI_IS_FILC)
  target_compile_options(fastci_sjson PRIVATE
    -fsanitize=fuzzer-no-link,address,undefined -fno-omit-frame-pointer -g)
endif()

# ---- FastCi Assembly kernels (SaRCAsm ELF/Mach-O + Windows x64 MASM64) ----
set(FASTCI_ASM_SOURCES "")
if(FASTCI_ASM)
  if(MSVC)
    if(CMAKE_SIZEOF_VOID_P EQUAL 8 AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|x86_64|amd64)$")
      enable_language(ASM_MASM)
      set(FASTCI_ASM_SOURCES src/asm/x86_64_win64.asm)
      message(STATUS "FastCi: Enabling Windows x64 MASM64 Assembly kernels: ${FASTCI_ASM_SOURCES}")
    else()
      message(STATUS "FastCi: Using portable C17 reference kernels on MSVC/${CMAKE_SYSTEM_PROCESSOR}")
    endif()
  else()
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$" AND NOT WIN32 AND NOT APPLE)
      set(FASTCI_ASM_SOURCES src/asm/x86_64.s)
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
      if(APPLE)
        set(FCI_DARWIN_ASM "${CMAKE_CURRENT_BINARY_DIR}/aarch64_darwin.s")
        file(READ "${CMAKE_CURRENT_SOURCE_DIR}/src/asm/aarch64.s" FCI_A64_SRC)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
          "${CMAKE_CURRENT_SOURCE_DIR}/src/asm/aarch64.s")
        # Translate single-source ELF/SaRCAsm AArch64 kernels into Apple Mach-O syntax.
        string(REGEX REPLACE "(^|\n)\\.arch[^\r\n]*\r?\n" "\\1" FCI_A64_SRC "${FCI_A64_SRC}")
        string(REGEX REPLACE "(^|\n)\\.type[^\r\n]*\r?\n" "\\1" FCI_A64_SRC "${FCI_A64_SRC}")
        string(REGEX REPLACE "(^|\n)\\.size[^\r\n]*\r?\n" "\\1" FCI_A64_SRC "${FCI_A64_SRC}")
        string(REGEX REPLACE "(^|\n)\\.section[^\r\n]*\\.note\\.GNU-stack[^\r\n]*\r?\n?" "\\1" FCI_A64_SRC "${FCI_A64_SRC}")
        string(REGEX REPLACE "(^|\n)\\.globl[ \t]+(fci_asm_[A-Za-z0-9_]+)" "\\1.globl _\\2" FCI_A64_SRC "${FCI_A64_SRC}")
        string(REGEX REPLACE "(^|\n)(fci_asm_[A-Za-z0-9_]+):[^\r\n]*" "\\1_\\2:" FCI_A64_SRC "${FCI_A64_SRC}")
        string(REGEX REPLACE "\\.L([A-Za-z0-9_]+)" "L\\1" FCI_A64_SRC "${FCI_A64_SRC}")
        set(FCI_DARWIN_WRITE TRUE)
        if(EXISTS "${FCI_DARWIN_ASM}")
          file(READ "${FCI_DARWIN_ASM}" FCI_DARWIN_PREV)
          if(FCI_DARWIN_PREV STREQUAL FCI_A64_SRC)
            set(FCI_DARWIN_WRITE FALSE)
          endif()
        endif()
        if(FCI_DARWIN_WRITE)
          file(WRITE "${FCI_DARWIN_ASM}" "${FCI_A64_SRC}")
        endif()
        set(FASTCI_ASM_SOURCES "${FCI_DARWIN_ASM}")
      elseif(NOT WIN32)
        set(FASTCI_ASM_SOURCES src/asm/aarch64.s)
      endif()
    endif()

    if(FASTCI_ASM_SOURCES)
      enable_language(ASM)
      message(STATUS "FastCi: Enabling Assembly kernel file: ${FASTCI_ASM_SOURCES}")
      # On ARM64, enable CRC32 ISA extension when assembling aarch64.s on Linux
      if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
        if(NOT FASTCI_IS_FILC AND NOT APPLE)
          set_source_files_properties(${FASTCI_ASM_SOURCES} PROPERTIES COMPILE_OPTIONS "-march=armv8-a+crc")
        endif()
      endif()
    else()
      message(STATUS "FastCi: Using portable C17 reference kernels on ${CMAKE_SYSTEM_NAME}/${CMAKE_SYSTEM_PROCESSOR}")
    endif()
  endif()
endif()

# ---- FastCi Core Static Library ----
set(FASTCI_LIB_SOURCES
  src/core/arena.c
  src/core/hash.c
  src/core/net.c
  src/core/os.c
  src/core/statcache.c
  src/pipeline/manifest.c
  src/pipeline/hooks.c
  src/pipeline/dep_scan.c
  src/pipeline/init_scan.c
  src/cas/cas.c
  src/cas/remote_cas.c
  src/cas/remote_backends.c
  src/sched/sched.c
  src/ccache/ccache.c
  src/ccache/ccache_config.c
  src/ccache/ccache_stats.c
  src/ccache/ccache_rsp.c
  src/ccache/ccache_link.c
  src/ccache/ccache_rust.c
  src/ccache/ccache_lang.c
  src/ccache/ccache_toolchain.c
  src/dist/dist_archive.c
  src/dist/dist_sched.c
  src/dist/dist_http.c
  src/dist/dist_service.c
  src/dist/dist_worker.c
  src/dist/dist_client.c
  src/report/report.c
  src/bench/bench.c
)

add_library(fastci_core STATIC ${FASTCI_LIB_SOURCES} ${FASTCI_ASM_SOURCES})
target_include_directories(fastci_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(fastci_core PUBLIC slz fastci_sjson)

if(FASTCI_ASM_SOURCES)
  target_compile_definitions(fastci_core PUBLIC FCI_USE_ASM=1)
else()
  target_compile_definitions(fastci_core PUBLIC FCI_USE_ASM=0)
endif()

if(NOT WIN32)
  find_package(Threads REQUIRED)
  target_link_libraries(fastci_core PUBLIC Threads::Threads)
else()
  target_link_libraries(fastci_core PUBLIC ws2_32 bcrypt)
endif()

# MinGW's default printf family is msvcrt's, which lacks %zu/%llu checks under -Wformat=2:
# use mingw-w64's C99-conforming stdio (the same output on every Windows runtime).
if(MINGW)
  target_compile_definitions(fastci_core PUBLIC __USE_MINGW_ANSI_STDIO=1)
endif()

# Strict compiler hardening flags on FastCi's own C17 code
if(MSVC)
  target_compile_options(fastci_core PRIVATE
    $<$<COMPILE_LANGUAGE:C>:/W4 /WX /GS /D_CRT_SECURE_NO_WARNINGS /wd4127 /wd4204>
  )
else()
  target_compile_options(fastci_core PRIVATE
    $<$<COMPILE_LANGUAGE:C>:
      -Wall -Wextra -Werror -Wpedantic
      -Wshadow -Wconversion -Wsign-conversion
      -Wstrict-prototypes -Wmissing-prototypes
      -Wformat=2 -Wformat-security -Wundef -fno-common
    >
  )
  # Fil-C provides memory safety via InvisiCaps + FUGC; enable native binary hardening elsewhere
  if(NOT FASTCI_IS_FILC)
    target_compile_options(fastci_core PRIVATE
      $<$<COMPILE_LANGUAGE:C>:-fstack-protector-strong>
    )
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT FASTCI_SANITIZE AND NOT FASTCI_FUZZ)
      target_compile_options(fastci_core PRIVATE
        $<$<AND:$<COMPILE_LANGUAGE:C>,$<OR:$<CONFIG:Release>,$<CONFIG:RelWithDebInfo>>>:-U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=2>
      )
    endif()
  endif()
  if(FASTCI_SANITIZE AND NOT FASTCI_IS_FILC)
    target_compile_options(fastci_core PUBLIC
      $<$<COMPILE_LANGUAGE:C>:-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -g>
    )
    target_link_options(fastci_core PUBLIC -fsanitize=address,undefined)
  endif()
  if(FASTCI_FUZZ AND NOT FASTCI_IS_FILC)
    target_compile_options(fastci_core PRIVATE
      $<$<COMPILE_LANGUAGE:C>:-fsanitize=fuzzer-no-link,address,undefined -fno-omit-frame-pointer -g>
    )
  endif()
endif()

# ---- Windows UTF-8 / long-path manifest ----
# The manifest sets the process active code page to UTF-8 (Windows 10 1903+),
# so ANSI argv/env/file APIs carry UTF-8 and non-ACP paths work. It is embedded
# through one .rc for both MSVC (rc.exe) and MinGW (windres).
set(FCI_WIN_MANIFEST_RC)
if(WIN32)
  enable_language(RC)
  configure_file(resources/fastci.manifest ${CMAKE_CURRENT_BINARY_DIR}/fastci.manifest COPYONLY)
  configure_file(resources/fastci.rc ${CMAKE_CURRENT_BINARY_DIR}/fastci.rc COPYONLY)
  set(FCI_WIN_MANIFEST_RC ${CMAKE_CURRENT_BINARY_DIR}/fastci.rc)
  if(MSVC)
    set_source_files_properties(${FCI_WIN_MANIFEST_RC} PROPERTIES
      COMPILE_FLAGS "/I\"${CMAKE_CURRENT_BINARY_DIR}\"")
  else()
    set_source_files_properties(${FCI_WIN_MANIFEST_RC} PROPERTIES
      COMPILE_FLAGS "-I\"${CMAKE_CURRENT_BINARY_DIR}\"")
  endif()
endif()

# ---- FastCi C ABI shared library (native FFI consumers) ----
if(FASTCI_BUILD_FFI AND NOT FASTCI_FUZZ)
  # The FFI shared library links the static libraries; their objects must be PIC
  # and hide internal symbols so only FASTCI_FFI_API is exported.
  if(NOT MSVC)
    set_target_properties(slz fastci_sjson fastci_core PROPERTIES
      POSITION_INDEPENDENT_CODE ON
      C_VISIBILITY_PRESET hidden)
  endif()
  add_library(fastci_ffi SHARED src/ffi/fastci_ffi.c ${FCI_WIN_MANIFEST_RC})
  set_target_properties(fastci_ffi PROPERTIES
    C_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON)
  target_compile_definitions(fastci_ffi PRIVATE FASTCI_FFI_BUILD)
  target_include_directories(fastci_ffi PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(fastci_ffi PRIVATE fastci_core)
  # Hide Assembly/static-library symbols that C visibility flags cannot cover.
  if(APPLE)
    target_link_options(fastci_ffi PRIVATE
      "-Wl,-exported_symbols_list,${CMAKE_CURRENT_SOURCE_DIR}/src/ffi/fastci_ffi.exports")
  elseif(UNIX)
    target_link_options(fastci_ffi PRIVATE
      "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/src/ffi/fastci_ffi.map")
  endif()
  if(MSVC)
    target_compile_options(fastci_ffi PRIVATE /W4 /WX /GS /D_CRT_SECURE_NO_WARNINGS)
    target_link_options(fastci_ffi PRIVATE /DYNAMICBASE /NXCOMPAT /MANIFEST:NO)
  else()
    target_compile_options(fastci_ffi PRIVATE -Wall -Wextra -Werror -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wstrict-prototypes -Wmissing-prototypes -Wformat=2 -Wformat-security)
    if(NOT FASTCI_IS_FILC)
      target_compile_options(fastci_ffi PRIVATE -fstack-protector-strong)
      if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT FASTCI_SANITIZE)
        target_link_options(fastci_ffi PRIVATE -Wl,-z,relro,-z,now)
      endif()
    endif()
  endif()
endif()

# ---- FastCi CLI Executable ----
if(NOT FASTCI_FUZZ)
  add_executable(fastci src/main.c ${FCI_WIN_MANIFEST_RC})
  target_link_libraries(fastci PRIVATE fastci_core)
  if(MSVC)
    target_compile_options(fastci PRIVATE /W4 /WX /GS /D_CRT_SECURE_NO_WARNINGS)
    target_link_options(fastci PRIVATE /MANIFEST:NO /DYNAMICBASE /NXCOMPAT)
  else()
    target_compile_options(fastci PRIVATE -Wall -Wextra -Werror -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wformat-security)
    if(NOT FASTCI_IS_FILC)
      target_compile_options(fastci PRIVATE -fstack-protector-strong)
      if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT FASTCI_SANITIZE AND NOT FASTCI_FUZZ)
        target_link_options(fastci PRIVATE -Wl,-z,relro,-z,now)
      endif()
    endif()
  endif()
endif()

# ---- Unit & Integration Tests ----
if(FASTCI_TESTS AND NOT FASTCI_FUZZ)
  enable_testing()
  add_executable(fastci_tests
    tests/test_main.c
    tests/test_support.c
    tests/test_cases_core.c
    tests/test_cases_report.c
    tests/test_cases_pipeline.c
    tests/test_cases_ccache.c
    tests/test_cases_link.c
    tests/test_cases_cas.c
    tests/test_cases_remote.c
    tests/test_cases_platform.c
    tests/test_cases_dist.c
    ${FCI_WIN_MANIFEST_RC})
  target_link_libraries(fastci_tests PRIVATE fastci_core)
  # The compiler-parity test drives the real launcher binary.
  add_dependencies(fastci_tests fastci)
  # Configurable mock dependency-scan hook fixture for hook tests.
  add_executable(fastci_fake_hook tests/fake_hook.c)
  target_compile_definitions(fastci_tests PRIVATE
    FASTCI_TEST_BIN="$<TARGET_FILE:fastci>"
    FASTCI_TEST_CC="${CMAKE_C_COMPILER}"
    FASTCI_FAKE_HOOK="$<TARGET_FILE:fastci_fake_hook>")
  add_dependencies(fastci_tests fastci_fake_hook)
  if(FASTCI_SANITIZE AND NOT MSVC AND NOT FASTCI_IS_FILC)
    target_compile_options(fastci_fake_hook PRIVATE -fno-sanitize=all)
    target_link_options(fastci_fake_hook PRIVATE -fno-sanitize=all)
  endif()
  if(MSVC)
    target_compile_options(fastci_fake_hook PRIVATE /W4 /WX /D_CRT_SECURE_NO_WARNINGS)
  else()
    target_compile_options(fastci_fake_hook PRIVATE -Wall -Wextra -Werror -Wpedantic -Wshadow -Wconversion -Wsign-conversion)
  endif()
  if(MSVC)
    target_compile_options(fastci_tests PRIVATE /W4 /WX /D_CRT_SECURE_NO_WARNINGS)
    target_link_options(fastci_tests PRIVATE /MANIFEST:NO)
  else()
    target_compile_options(fastci_tests PRIVATE -Wall -Wextra -Werror -Wpedantic -Wshadow -Wconversion -Wsign-conversion)
  endif()
  add_test(NAME fastci_unit_and_e2e COMMAND fastci_tests)

  # Randomized differential engine: mutates headers, env, toolchain wrappers,
  # archives, Cargo metadata, embedded files and side outputs, then verifies
  # that FastCi and a direct compile agree.
  add_executable(fastci_mutations tests/test_mutations.c ${FCI_WIN_MANIFEST_RC})
  target_link_libraries(fastci_mutations PRIVATE fastci_core)
  add_dependencies(fastci_mutations fastci)
  target_compile_definitions(fastci_mutations PRIVATE FASTCI_TEST_BIN="$<TARGET_FILE:fastci>")
  if(MSVC)
    target_compile_options(fastci_mutations PRIVATE /W4 /WX /D_CRT_SECURE_NO_WARNINGS)
    target_link_options(fastci_mutations PRIVATE /MANIFEST:NO)
  else()
    target_compile_options(fastci_mutations PRIVATE -Wall -Wextra -Werror -Wpedantic -Wshadow -Wconversion -Wsign-conversion)
  endif()
  add_test(NAME fastci_mutation_engine COMMAND fastci_mutations)

  # Distributed scheduler state machine: deterministic time, capability and
  # timeout tests without sockets.
  add_executable(fastci_dist_tests tests/test_dist.c)
  target_link_libraries(fastci_dist_tests PRIVATE fastci_core)
  if(MSVC)
    target_compile_options(fastci_dist_tests PRIVATE /W4 /WX /D_CRT_SECURE_NO_WARNINGS)
  else()
    target_compile_options(fastci_dist_tests PRIVATE -Wall -Wextra -Werror -Wpedantic -Wshadow -Wconversion -Wsign-conversion)
  endif()
  add_test(NAME fastci_dist_scheduler COMMAND fastci_dist_tests)

  # Distributed HTTP transport + scheduler service (loopback, real sockets).
  add_executable(fastci_dist_http_tests tests/test_dist_http.c)
  target_link_libraries(fastci_dist_http_tests PRIVATE fastci_core)
  if(MSVC)
    target_compile_options(fastci_dist_http_tests PRIVATE /W4 /WX /D_CRT_SECURE_NO_WARNINGS)
  else()
    target_compile_options(fastci_dist_http_tests PRIVATE -Wall -Wextra -Werror -Wpedantic -Wshadow -Wconversion -Wsign-conversion)
  endif()
  add_test(NAME fastci_dist_http COMMAND fastci_dist_http_tests)

  # Distributed worker end-to-end (fake compiler, file Remote CAS, loopback).
  add_executable(fastci_fake_cc tests/fake_cc.c)
  # The MSVC /showIncludes parser test copies this helper to a file named cl.
  target_compile_definitions(fastci_tests PRIVATE
    FASTCI_FAKE_CC="$<TARGET_FILE:fastci_fake_cc>")
  add_dependencies(fastci_tests fastci_fake_cc)
  if(FASTCI_SANITIZE AND NOT MSVC AND NOT FASTCI_IS_FILC)
    # The fake compiler is a subprocess fixture. Keep it uninstrumented so the
    # sanitizer runtime is not duplicated in every worker-spawned child.
    target_compile_options(fastci_fake_cc PRIVATE -fno-sanitize=all)
    target_link_options(fastci_fake_cc PRIVATE -fno-sanitize=all)
  endif()
  add_executable(fastci_dist_worker_tests tests/test_dist_worker.c)
  target_link_libraries(fastci_dist_worker_tests PRIVATE fastci_core)
  target_compile_definitions(fastci_dist_worker_tests PRIVATE
    FASTCI_FAKE_CC="$<TARGET_FILE:fastci_fake_cc>")
  add_dependencies(fastci_dist_worker_tests fastci_fake_cc)
  if(MSVC)
    target_compile_options(fastci_fake_cc PRIVATE /W4 /WX /D_CRT_SECURE_NO_WARNINGS)
    target_compile_options(fastci_dist_worker_tests PRIVATE /W4 /WX /D_CRT_SECURE_NO_WARNINGS)
  else()
    target_compile_options(fastci_fake_cc PRIVATE -Wall -Wextra -Werror -Wpedantic -Wshadow -Wconversion -Wsign-conversion)
    target_compile_options(fastci_dist_worker_tests PRIVATE -Wall -Wextra -Werror -Wpedantic -Wshadow -Wconversion -Wsign-conversion)
  endif()
  add_test(NAME fastci_dist_worker COMMAND fastci_dist_worker_tests)

  # C ABI shared-library contract tests (only when the FFI target is built).
  if(TARGET fastci_ffi)
    add_executable(fastci_ffi_tests tests/test_ffi.c ${FCI_WIN_MANIFEST_RC})
    target_link_libraries(fastci_ffi_tests PRIVATE fastci_ffi)
    if(NOT WIN32 AND TARGET Threads::Threads)
      target_link_libraries(fastci_ffi_tests PRIVATE Threads::Threads)
    endif()
    target_compile_definitions(fastci_ffi_tests PRIVATE
      FASTCI_TEST_CC="${CMAKE_C_COMPILER}"
      FASTCI_TEST_VERSION="${PROJECT_VERSION}")
    if(MSVC)
      target_compile_options(fastci_ffi_tests PRIVATE /W4 /WX /D_CRT_SECURE_NO_WARNINGS)
      target_link_options(fastci_ffi_tests PRIVATE /MANIFEST:NO)
    else()
      target_compile_options(fastci_ffi_tests PRIVATE -Wall -Wextra -Werror -Wpedantic -Wshadow -Wconversion -Wsign-conversion)
      if(FASTCI_SANITIZE AND NOT FASTCI_IS_FILC)
        target_compile_options(fastci_ffi_tests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
        target_link_options(fastci_ffi_tests PRIVATE -fsanitize=address,undefined)
      endif()
    endif()
    add_test(NAME fastci_ffi COMMAND fastci_ffi_tests)
  endif()
endif()

# ---- libFuzzer Harnesses (Clang + ASan/UBSan) ----
if(FASTCI_FUZZ AND NOT MSVC AND NOT FASTCI_IS_FILC)
  foreach(_fuzz_name manifest statcache dep_scan http_route dist_http hooks)
    add_executable(fuzz_${_fuzz_name} fuzz/fuzz_${_fuzz_name}.c)
    target_link_libraries(fuzz_${_fuzz_name} PRIVATE fastci_core)
    target_compile_options(fuzz_${_fuzz_name} PRIVATE
      -Wall -Wextra -Werror -Wpedantic -Wshadow -Wconversion -Wsign-conversion
      -fsanitize=fuzzer,address,undefined -fno-omit-frame-pointer -g
    )
    target_link_options(fuzz_${_fuzz_name} PRIVATE -fsanitize=fuzzer,address,undefined)
  endforeach()
endif()

# ---- Install rules ----
include(GNUInstallDirs)
if(NOT FASTCI_FUZZ)
  install(TARGETS fastci RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
if(TARGET fastci_ffi)
  install(TARGETS fastci_ffi
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
endif()
install(DIRECTORY include/fastci DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
