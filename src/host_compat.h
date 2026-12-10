/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (C) 2026 Kerem Kilic (Ellic Studio)
 * Mac builds for sample-preview only (tools/build.py --host): Linux calls the engine loader names but, with
 * FM1_ISOLATED 0, never reaches. The MPC builds do not include this. */
#ifdef __APPLE__
#define MFD_CLOEXEC 0u
static inline int memfd_create(const char *name, unsigned flags) { (void)name; (void)flags; return -1; }
#endif

/* The wrapper finds its folder in /proc/self/maps (plugin_dir.h); the Mac has none, so dladdr does it here. */
#if defined(__APPLE__) && !defined(MPC_PLUGIN_DIR_H)
#define MPC_PLUGIN_DIR_H
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
static inline int mpc_plugin_dir(char *buf, size_t n)
{
    Dl_info info;
    if (!n) return 0;
    buf[0] = 0;
    if (!dladdr((const void *)&mpc_plugin_dir, &info) || !info.dli_fname) return 0;
    const char *slash = strrchr(info.dli_fname, '/');
    size_t len = slash ? (size_t)(slash - info.dli_fname) : 0;
    if (!len || len >= n) return 0;
    memcpy(buf, info.dli_fname, len);
    buf[len] = 0;
    return 1;
}
#endif
