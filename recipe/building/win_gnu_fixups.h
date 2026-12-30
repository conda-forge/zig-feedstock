/*
 * win_gnu_fixups.h - windows-gnu linker-arg fixups shared by zig-cc-unix.c and
 * zig-cc-nonunix.c, so the two wrappers cannot drift.
 *
 * Callers set wgf_dynbase_drop (1 on aarch64/arm64 targets) and call
 * windows_gnu_fixups() on the final arg list when the effective target is
 * windows-gnu.  Self-contained: no dependency on the including file's helpers.
 */

#ifndef WIN_GNU_FIXUPS_H
#define WIN_GNU_FIXUPS_H

#include <stdlib.h>
#include <string.h>

#define DYNBASE_OLD "--disable-dynamicbase"
#define DYNBASE_NEW "--no-dynamicbase"

static inline int wgf_eq(const char *a, const char *b) {
    return strcmp(a, b) == 0;
}

static inline int wgf_sw(const char *s, const char *prefix) {
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

/* 1 when zig resolves target t to windows-gnu: OS "windows[.ver]" with ABI gnu
 * or none (zig's default), or a *-w64-mingw32 triplet.  msvc etc. stay 0. */
static int wgf_target_is_win_gnu(const char *t) {
    const char *p = t;
    if (strstr(t, "w64-mingw32"))
        return 1;
    while (p) {
        size_t n = strcspn(p, "-");
        const char *next = p[n] ? p + n + 1 : NULL;
        if (n >= 7 && strncmp(p, "windows", 7) == 0 && (n == 7 || p[7] == '.')) {
            size_t an;
            if (!next)
                return 1;
            an = strcspn(next, "-");
            return an == 3 && strncmp(next, "gnu", 3) == 0 && !next[an];
        }
        p = next;
    }
    return 0;
}

/* 1 on aarch64 targets: ASLR is mandatory on Windows ARM64, so
 * --disable-dynamicbase is dropped instead of renamed. */
static int wgf_dynbase_drop = 0;

/* GNU-ld-only options zig's lld rejects: --hash-size[=N], --reduce-memory-overheads,
 * and the PE flags R7 drops standalone (mirrored for comma lists / -Xlinker).
 * Returns 1 if dropped; *takes_val = 1 for the bare "--hash-size" (value follows). */
static int is_gnu_ld_only(const char *s, int *takes_val) {
    *takes_val = wgf_eq(s, "--hash-size");
    return *takes_val || wgf_sw(s, "--hash-size=") ||
           wgf_eq(s, "--reduce-memory-overheads") ||
           wgf_eq(s, "--enable-auto-import") || wgf_eq(s, "--disable-auto-import") ||
           wgf_eq(s, "--no-high-entropy-va") || wgf_eq(s, "--disable-high-entropy-va");
}

/* -Wl,a,--disable-dynamicbase,b -> malloc'd copy with that element renamed and
 * GNU-ld-only elements removed; NULL when nothing to rewrite.  *drop = 1 when
 * the whole arg ends up empty. */
static char *wl_rewrite(const char *arg, int *drop, int *pend) {
    size_t lo = strlen(DYNBASE_OLD), ln = strlen(DYNBASE_NEW);
    const char *p;
    char *out, *w;
    int hit = 0, kept = 0, skip_val = *pend;
    *drop = 0;
    *pend = 0;
    if (!wgf_sw(arg, "-Wl,") || !(out = (char *)malloc(strlen(arg) + 1)))
        return NULL;
    p = arg + 4;
    memcpy(out, arg, 4);
    w = out + 4;
    for (;;) {
        const char *e = strchr(p, ',');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        char elem[64];
        int tv = 0, skip = skip_val;
        skip_val = 0;
        if (!skip && n < sizeof(elem)) {
            memcpy(elem, p, n);
            elem[n] = '\0';
            if (is_gnu_ld_only(elem, &tv)) {
                skip = 1;
                skip_val = tv;
            } else if (wgf_dynbase_drop && wgf_eq(elem, DYNBASE_OLD)) {
                skip = 1;
            }
        }
        if (skip) {
            hit = 1;
        } else {
            if (kept++)
                *w++ = ',';
            if (n == lo && strncmp(p, DYNBASE_OLD, lo) == 0) {
                memcpy(w, DYNBASE_NEW, ln);
                w += ln;
                hit = 1;
            } else {
                memcpy(w, p, n);
                w += n;
            }
        }
        if (!e)
            break;
        p = e + 1;
    }
    *w = '\0';
    *pend = skip_val; /* a trailing bare --hash-size takes the next -Wl, arg's first element */
    if (!hit || !kept) {
        free(out);
        *drop = hit && !kept;
        return NULL;
    }
    return out;
}

/* windows-gnu only: zig rejects --disable-dynamicbase (use --no-dynamicbase),
 * -lucrt and -lchkstk_ms (compiler_rt provides ___chkstk_ms; UCRT is linked
 * via api-ms-win-crt-*), and GNU-ld-only --hash-size/--reduce-memory-overheads.
 * Rewrites/compacts in place; returns the new count. */
static int windows_gnu_fixups(const char **a, int n) {
    int i, wi = 0, pend = 0;
    for (i = 0; i < n; i++) {
        const char *s = a[i], *r;
        int tv = 0, drop = 0;
        if (wgf_eq(s, "-Xlinker") && i + 1 < n && is_gnu_ld_only(a[i + 1], &tv)) {
            /* "-Xlinker --hash-size -Xlinker N" has a second pair */
            if (tv && i + 3 < n && wgf_eq(a[i + 2], "-Xlinker"))
                i += 2;
            i++;
            continue;
        }
        if (wgf_eq(s, "-lucrt") || wgf_eq(s, "-lchkstk_ms"))
            continue;
        if (wgf_eq(s, "-l") && i + 1 < n &&
            (wgf_eq(a[i + 1], "ucrt") || wgf_eq(a[i + 1], "chkstk_ms"))) {
            i++;
            continue;
        }
        if (wgf_eq(s, DYNBASE_OLD) && wi > 0 && wgf_eq(a[wi - 1], "-Xlinker")) {
            if (wgf_dynbase_drop) {
                wi--;
                continue;
            }
            s = DYNBASE_NEW;
        }
        else if ((r = wl_rewrite(s, &drop, &pend)) != NULL)
            s = r;
        else if (drop)
            continue;
        a[wi++] = s;
    }
    return wi;
}

#endif /* WIN_GNU_FIXUPS_H */
