/* Internal Windows UTF-8 -> UTF-16 path helpers shared by core modules.
 * Copyright (c) 2026 Seregon. SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef FCI_WIN_WIDE_H
#define FCI_WIN_WIDE_H

#if defined(FCI_OS_WINDOWS)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <stdbool.h>
#  include <stddef.h>
#  include <stdio.h>
#  include <wchar.h>

enum { FCI_WIN_WSTR_STACK = 520U };

/* Small-buffer-optimized wide string. Callers must initialize with
 * fci_win_wstr_from_utf8()/fci_win_wstr_alloc() or zero-init and always
 * release with fci_win_wstr_free(). */
typedef struct {
    wchar_t  stack[FCI_WIN_WSTR_STACK];
    wchar_t *ptr;
    bool     heap;
} fci_win_wstr_t;

bool   fci_win_wstr_from_utf8(const char *s, fci_win_wstr_t *out);
bool   fci_win_wstr_alloc(fci_win_wstr_t *out, size_t chars);
void   fci_win_wstr_free(fci_win_wstr_t *w);
bool   fci_win_wpath_from_utf8(const char *path, fci_win_wstr_t *out);
char  *fci_win_wide_to_utf8(const wchar_t *w);

HANDLE fci_win_open_file(const char *path, DWORD access, DWORD share,
                         DWORD disposition, DWORD flags);
DWORD  fci_win_file_attrs(const char *path);
bool   fci_win_file_attrs_ex(const char *path, WIN32_FILE_ATTRIBUTE_DATA *out);

#endif /* FCI_OS_WINDOWS */
#endif /* FCI_WIN_WIDE_H */
