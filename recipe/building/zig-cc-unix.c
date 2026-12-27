/*
 * unix toolchain wrapper: a busybox-style multiplexer.
 *
 * ONE binary, compiled once at install time and cp -f'd to each wrapper name.
 * The tool is selected by basename(argv[0]) with @WRAPPER_PREFIX@ stripped:
 *
 *   zig-cc       -> zig cc   + full flag filtering  (see run_cc)
 *   zig-cxx      -> zig c++  + full flag filtering  (see run_cc; linux-gnu:
 *                   zig cc + GCC libstdc++, STEP 10a)
 *   zig-ar       -> zig ar,     thin-archive 'T' modifier stripped
 *   zig-ranlib   -> zig ranlib, passthrough
 *   zig-rc       -> zig rc,     passthrough
 *   zig-lld      -> zig ld.lld / ld64.lld by platform
 *   zig-windres  -> zig rc,     -o/-o<x> rewritten to -fo/-fo<x>
 *   zig-asm      -> zig cc -target <t> -mcpu=baseline [-isysroot <sr>]
 *   zig-force-load-cc  -> alias of zig-cc   (see STEP 10b in run_cc)
 *   zig-force-load-cxx -> alias of zig-cxx  (see STEP 10b in run_cc)
 *
 * Replaces recipe/scripts/{zig-cc,zig-cxx,zig-ar,zig-ranlib,zig-rc,zig-lld,
 * zig-windres,zig-asm,zig-force-load-cc,zig-force-load-cxx}.sh.  Each runner
 * below cites the bash file:line it replaces so the two stay auditable until
 * the bash wrappers are retired.
 *
 * run_cc() is a port of recipe/scripts/_zig-cc-common.sh (sourced by
 * zig-cc.sh / zig-cxx.sh).  Every numbered STEP inside it cites the bash line
 * range it replaces.  The R1-R13 de-dup rules (see recipe/building/
 * flag_rules.py) are delegated to the generated, portable
 * zig_translate_flags() (_translate.inc); only the out-of-scope hand-written
 * logic (sysroot, the extra LLD-trigger scan, the -Xlinker general pre-filter,
 * the ppc64le + LLD warning, the GCC-only post-translation drops, and the macOS
 * deployment-target rewrite) remains there.
 *
 * Opt-in mingw (win-64): ZIG_WIN_ABI=gnu swaps a baked -windows-msvc target
 * to -windows-gnu; the <arch>-w64-mingw32-{gcc,g++,cc,c++,cpp} names force
 * <arch>-windows-gnu (mingw_mode).  ZIG_MINGW_SYSROOT routes to clang.
 *
 * Placeholders replaced at install time:
 *   ZIG_BIN          - baked zig path.  NOTE: install bakes the LITERAL
 *                      "${CONDA_PREFIX}/bin/<triplet>-zig"; C cannot expand
 *                      that, so it is resolved via zig_resolve_zig_bin(),
 *                      which prefers self-location.  See unix_common.h.
 *   ZIG_TARGET       - zig target triplet (e.g. x86_64-linux-gnu)
 *   ZIG_TARGET_ARCH  - zig target arch (e.g. "x86_64", "aarch64")
 *   WRAPPER_PREFIX   - installed-name prefix (e.g. "x86_64-conda-linux-gnu-")
 *
 * Compiled during package build with zig cc.
 */

#include "unix_common.h"
#include "_translate.inc"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include <stdarg.h>

#define ZIG_BIN "@ZIG_BIN@"
#define ZIG_TARGET "@ZIG_TARGET@"
#define ZIG_TARGET_ARCH "@ZIG_TARGET_ARCH@"
#define WRAPPER_PREFIX "@WRAPPER_PREFIX@"

/* --- small string helpers --- */
static int starts_with(const char *s, const char *prefix) {
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

static int ends_with(const char *s, const char *suffix) {
    size_t ls = strlen(s), lx = strlen(suffix);
    return ls >= lx && strcmp(s + (ls - lx), suffix) == 0;
}

/* malloc'd "<arch>-windows-gnu" for an ABI-less windows or w64-mingw32 target, else NULL */
static char *gnu_target_for(const char *t) {
    int mingw = strstr(t, "w64-mingw32") != NULL;
    int bare = strstr(t, "windows") != NULL && strstr(t, "-msvc") == NULL &&
               strstr(t, "-gnu") == NULL && strstr(t, "-itanium") == NULL &&
               strstr(t, "mingw") == NULL;
    if (!mingw && !bare)
        return NULL;
    const char *dash = strchr(t, '-');
    size_t alen = dash ? (size_t)(dash - t) : strlen(t);
    char *r = (char *)malloc(alen + sizeof("-windows-gnu"));
    if (!r)
        return NULL;
    memcpy(r, t, alen);
    memcpy(r + alen, "-windows-gnu", sizeof("-windows-gnu"));
    return r;
}

/* -all_load applies to archives actually present on the link line; mirrors
 * bash's `[[ "$_a" == *.a ]] && [[ -f "$_a" ]]`
 * (_zig-force-load-common.sh:66). */
static int is_regular_file(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static int str_eq(const char *a, const char *b) {
    return strcmp(a, b) == 0;
}

/* Effective target: ZIG_TARGET, or *-windows-gnu (opt-in mingw, see
 * select_gnu_target and mode_from_argv0). */
static const char *zig_target = ZIG_TARGET;

/* ZIG_WIN_ABI=gnu swaps a baked *-windows-msvc target to *-windows-gnu;
 * force != 0 selects <arch>-windows-gnu outright.  Inert for other targets. */
static void select_gnu_target(int force) {
    static char buf[128];
    const char *sfx = "-windows-msvc";
    const char *abi = getenv("ZIG_WIN_ABI");
    const char *baked = ZIG_TARGET;
    size_t tl = strlen(baked), sl = strlen(sfx);
    if (force) {
        zig_target = ZIG_TARGET_ARCH "-windows-gnu";
        return;
    }
    if (!abi || strcmp(abi, "gnu") != 0 || tl <= sl || strcmp(baked + tl - sl, sfx) != 0)
        return;
    if (snprintf(buf, sizeof buf, "%.*s-windows-gnu", (int)(tl - sl), baked) > 0)
        zig_target = buf;
}

/* -Wl,-O[0-9]* glob: literal "-Wl,-O" followed by at least one digit,
 * then anything. _zig-cc-common.sh:73 -- this is a shell glob, not a
 * literal string; ported the same way _translate.inc:63-75 ports the
 * sibling -Wl,-O* case for R9. */
static int is_wl_o_digit(const char *arg) {
    if (!starts_with(arg, "-Wl,-O")) return 0;
    const char *suffix = arg + 6; /* strlen("-Wl,-O") */
    return suffix[0] != '\0' && isdigit((unsigned char)suffix[0]);
}

/*
 * Raw single-token LLD-trigger scan. Mirrors the outer `case "$_a" in`
 * arms at _zig-cc-common.sh:61-82, EXCLUDING the "-Xlinker) ..." arm
 * itself (line 62, handled separately by the -Xlinker lookahead below)
 * and EXCLUDING "-fuse-ld=lld" (checked by the caller directly, same
 * as bash line 63, folded in here for a single call site).
 */
static int is_lld_trigger(const char *arg) {
    if (str_eq(arg, "-fuse-ld=lld")) return 1;                                   /* :63 */
    if (str_eq(arg, "-Wl,--version-script") ||
        starts_with(arg, "-Wl,--version-script,")) return 1;                     /* :65 */
    if (str_eq(arg, "-Wl,--dynamic-list") ||
        starts_with(arg, "-Wl,--dynamic-list,") ||
        starts_with(arg, "-Wl,--dynamic-list=")) return 1;                       /* :66 */
    if (str_eq(arg, "-Wl,-z,defs") || str_eq(arg, "-Wl,-z,nodelete")) return 1;   /* :67 */
    if (str_eq(arg, "-Wl,--gc-sections") || str_eq(arg, "-Wl,--no-gc-sections")) return 1; /* :68 */
    if (str_eq(arg, "-Wl,--build-id") || starts_with(arg, "-Wl,--build-id=")) return 1;     /* :69 */
    if (str_eq(arg, "-Wl,--allow-shlib-undefined") ||
        str_eq(arg, "-Wl,--no-allow-shlib-undefined")) return 1;                 /* :70 */
    if (str_eq(arg, "-Wl,-Bsymbolic-functions") || str_eq(arg, "-Wl,-Bsymbolic")) return 1; /* :71 */
    if (str_eq(arg, "-Bsymbolic-functions") || str_eq(arg, "-Bsymbolic")) return 1;         /* :72 */
    if (is_wl_o_digit(arg)) return 1;                                            /* :73 */
    if (str_eq(arg, "-Wl,-exported_symbols_list") ||
        starts_with(arg, "-Wl,-exported_symbols_list,")) return 1;               /* :75 */
    if (str_eq(arg, "-Wl,-unexported_symbols_list") ||
        starts_with(arg, "-Wl,-unexported_symbols_list,")) return 1;             /* :76 */
    if (str_eq(arg, "-Wl,-reexported_symbols_list") ||
        starts_with(arg, "-Wl,-reexported_symbols_list,")) return 1;             /* :77 */
    if (str_eq(arg, "-Wl,-force_symbols_not_weak_list") ||
        starts_with(arg, "-Wl,-force_symbols_not_weak_list,")) return 1;         /* :78 */
    if (str_eq(arg, "-Wl,-force_symbols_weak_list") ||
        starts_with(arg, "-Wl,-force_symbols_weak_list,")) return 1;             /* :79 */
    if (str_eq(arg, "-Wl,-all_load") || starts_with(arg, "-Wl,-force_load,")) return 1;     /* :80 */
    if (str_eq(arg, "-all_load") || str_eq(arg, "-force_load")) return 1;        /* :81 */
    return 0;
}

/*
 * LLD-trigger set checked against the token immediately following a
 * literal "-Xlinker". Mirrors _zig-cc-common.sh:52-57. Note this list
 * is NOT identical to is_lld_trigger(): e.g. bare "--gc-sections" only
 * triggers here (as an -Xlinker argument), never as a standalone token.
 */
static int is_xlinker_lld_trigger(const char *arg) {
    if (str_eq(arg, "--dynamic-list") || starts_with(arg, "--dynamic-list=") ||
        str_eq(arg, "--version-script") || starts_with(arg, "--version-script=")) return 1; /* :52 */
    if (str_eq(arg, "--gc-sections") || str_eq(arg, "--no-gc-sections") ||
        str_eq(arg, "--build-id") || starts_with(arg, "--build-id=")) return 1;  /* :53 */
    if (str_eq(arg, "--allow-shlib-undefined") ||
        str_eq(arg, "--no-allow-shlib-undefined")) return 1;                     /* :54 */
    if (str_eq(arg, "-exported_symbols_list") ||
        starts_with(arg, "-exported_symbols_list,")) return 1;                   /* :55 */
    if (str_eq(arg, "-unexported_symbols_list") ||
        starts_with(arg, "-unexported_symbols_list,")) return 1;                 /* :56 */
    if (str_eq(arg, "-all_load") || str_eq(arg, "-force_load") ||
        starts_with(arg, "-force_load,")) return 1;                              /* :57 */
    return 0;
}

/* -Xlinker <arg> pairs to drop entirely (both tokens). _zig-cc-common.sh:104. */
static int is_xlinker_drop(const char *arg) {
    return str_eq(arg, "--color-diagnostics") || starts_with(arg, "--dependency-file=");
}

/* -l:libpthread.so* prefix match (GNU ld colon-exact-filename syntax). */
static int is_l_libpthread_so(const char *arg) {
    return starts_with(arg, "-l:libpthread.so");
}

/*
 * Post-translation drop filter: unix-only drops NOT covered by the
 * generated R1-R9 manifest (GCC-specific flags Clang rejects, GCC
 * runtime libs zig doesn't ship / can't link). Mirrors the `case "$_fa"
 * in` arms at _zig-cc-common.sh:142-159; everything not matched here is
 * kept (bash's `*) _final_args+=("$_fa") ;;` at :159).
 */
static int is_post_translate_drop(const char *arg) {
    return starts_with(arg, "-march=") || starts_with(arg, "-mtune=") ||
           str_eq(arg, "-ftree-vectorize") ||                                     /* :144 */
           str_eq(arg, "-fstack-protector-strong") ||
           str_eq(arg, "-fstack-protector") || str_eq(arg, "-fno-plt") ||         /* :145 */
           str_eq(arg, "-fno-partial-inlining") ||
           str_eq(arg, "-fno-ipa-cp-clone") ||                                    /* :146 */
           starts_with(arg, "-fdebug-prefix-map=") ||                             /* :147 */
           starts_with(arg, "-stdlib=") ||                                        /* :148 */
           str_eq(arg, "-lgcc_eh") || str_eq(arg, "-lgcc_s") ||                   /* :152 */
           str_eq(arg, "-l:libpthread.a") || is_l_libpthread_so(arg);             /* :158 */
}

#define DYNBASE_OLD "--disable-dynamicbase"
#define DYNBASE_NEW "--no-dynamicbase"

/* 1 on aarch64 targets: ASLR is mandatory on Windows ARM64, so
 * --disable-dynamicbase is dropped instead of renamed. */
static int dynbase_drop = 0;

/* GNU-ld-only options zig's lld rejects: --hash-size[=N], --reduce-memory-overheads,
 * and the PE flags R7 drops standalone (mirrored for comma lists / -Xlinker).
 * Returns 1 if dropped; *takes_val = 1 for the bare "--hash-size" (value follows). */
static int is_gnu_ld_only(const char *s, int *takes_val) {
    *takes_val = str_eq(s, "--hash-size");
    return *takes_val || starts_with(s, "--hash-size=") ||
           str_eq(s, "--reduce-memory-overheads") ||
           str_eq(s, "--enable-auto-import") || str_eq(s, "--disable-auto-import") ||
           str_eq(s, "--no-high-entropy-va") || str_eq(s, "--disable-high-entropy-va");
}

/* -Wl,a,--disable-dynamicbase,b -> malloc'd copy with that element renamed and
 * GNU-ld-only elements removed; NULL when nothing to rewrite.  *drop = 1 when
 * the whole arg ends up empty. */
static char *wl_rewrite(const char *arg, int *drop) {
    size_t lo = strlen(DYNBASE_OLD), ln = strlen(DYNBASE_NEW);
    const char *p;
    char *out, *w;
    int hit = 0, kept = 0, skip_val = 0;
    *drop = 0;
    if (!starts_with(arg, "-Wl,") || !(out = (char *)malloc(strlen(arg) + 1)))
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
            } else if (dynbase_drop && str_eq(elem, DYNBASE_OLD)) {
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
    int i, wi = 0;
    for (i = 0; i < n; i++) {
        const char *s = a[i], *r;
        int tv = 0, drop = 0;
        if (str_eq(s, "-Xlinker") && i + 1 < n && is_gnu_ld_only(a[i + 1], &tv)) {
            /* "-Xlinker --hash-size -Xlinker N" has a second pair */
            if (tv && i + 3 < n && str_eq(a[i + 2], "-Xlinker"))
                i += 2;
            i++;
            continue;
        }
        if (str_eq(s, "-lucrt") || str_eq(s, "-lchkstk_ms"))
            continue;
        if (str_eq(s, "-l") && i + 1 < n &&
            (str_eq(a[i + 1], "ucrt") || str_eq(a[i + 1], "chkstk_ms"))) {
            i++;
            continue;
        }
        if (str_eq(s, DYNBASE_OLD) && wi > 0 && str_eq(a[wi - 1], "-Xlinker")) {
            if (dynbase_drop) {
                wi--;
                continue;
            }
            s = DYNBASE_NEW;
        }
        else if ((r = wl_rewrite(s, &drop)) != NULL)
            s = r;
        else if (drop)
            continue;
        a[wi++] = s;
    }
    return wi;
}

/* Build a malloc'd "-L<sysroot><suffix>" flag. Exits the process on OOM
 * (no graceful unwind path exists this early in main()). */
static char *build_l_flag(const char *sysroot, const char *suffix) {
    size_t len = strlen("-L") + strlen(sysroot) + strlen(suffix) + 1;
    char *buf = (char *)malloc(len);
    if (!buf) {
        fprintf(stderr, "ERROR: zig-wrapper: malloc failed\n");
        exit(1);
    }
    snprintf(buf, len, "-L%s%s", sysroot, suffix);
    return buf;
}

/* ---- linux-gnu C++ runtime: conda-forge GCC libstdc++, not zig libc++ ---- */

static int cxx_runtime_optout(int argc, char **argv) {
    const char *rt = getenv("ZIG_CXX_RUNTIME");
    int i;
    if (rt && str_eq(rt, "zig"))
        return 1;
    for (i = 0; i < argc; i++) {
        const char *a = argv[i];
        if (str_eq(a, "-nostdlib++") || str_eq(a, "-nostdlib") ||
            str_eq(a, "-nodefaultlibs") || starts_with(a, "-stdlib=") ||
            str_eq(a, "-nostdinc++") || str_eq(a, "-nostdinc") ||
            str_eq(a, "-static") || str_eq(a, "-static-libstdc++"))
            return 1;
    }
    return 0;
}

static int is_linux_gnu_target(void) {
    return strstr(WRAPPER_PREFIX, "-linux-gnu") != NULL &&
           (strstr(ZIG_TARGET, "-linux-gnu") != NULL || str_eq(ZIG_TARGET, "native"));
}

/* 1 if the invocation links: no compile-only/query flag and at least one
 * existing input file (or @response file). */
static int invocation_links(const char **args, int n) {
    int i, has_input = 0;
    for (i = 0; i < n; i++) {
        const char *a = args[i];
        if (str_eq(a, "-c") || str_eq(a, "-S") || str_eq(a, "-E") ||
            str_eq(a, "-M") || str_eq(a, "-MM") || str_eq(a, "-fsyntax-only") ||
            str_eq(a, "-###") || str_eq(a, "--version") || str_eq(a, "--help") ||
            starts_with(a, "-print-") || starts_with(a, "-dump"))
            return 0;
        if (a[0] == '@' ? is_regular_file(a + 1) : (a[0] != '-' && is_regular_file(a)))
            has_input = 1;
    }
    return has_input;
}

/* Numeric compare of dotted version strings (digits and dots only). */
static int version_cmp(const char *a, const char *b) {
    while (*a || *b) {
        char *ea, *eb;
        long x = strtol(a, &ea, 10), y = strtol(b, &eb, 10);
        if (x != y)
            return x < y ? -1 : 1;
        a = *ea == '.' ? ea + 1 : ea;
        b = *eb == '.' ? eb + 1 : eb;
    }
    return 0;
}

/* <prefix>/lib/gcc/<triplet>/<highest version with include/c++>. */
static int find_gcc_dir(const char *prefix, const char *triplet, char *out, size_t outsz) {
    char base[PATH_MAX], probe[PATH_MAX], best[256] = "";
    int n = snprintf(base, sizeof base, "%s/lib/gcc/%s", prefix, triplet);
    if (n <= 0 || (size_t)n >= sizeof base)
        return -1;
    DIR *d = opendir(base);
    if (!d)
        return -1;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        const char *v = e->d_name;
        size_t vl = strlen(v);
        if (!vl || v[0] == '.' || strspn(v, "0123456789.") != vl || vl >= sizeof best)
            continue;
        n = snprintf(probe, sizeof probe, "%s/%s/include/c++", base, v);
        if (n <= 0 || (size_t)n >= sizeof probe || !zig_sysroot_is_dir(probe))
            continue;
        if (!best[0] || version_cmp(v, best) > 0)
            memcpy(best, v, vl + 1);
    }
    closedir(d);
    if (!best[0])
        return -1;
    n = snprintf(out, outsz, "%s/%s", base, best);
    return (n > 0 && (size_t)n < outsz) ? 0 : -1;
}

/* Install prefix of this wrapper (<prefix>/bin/<name>); CONDA_PREFIX fallback. */
static int wrapper_prefix(char *buf, size_t sz) {
    if (zig_self_path(buf, sz) == 0) {
        int k;
        for (k = 0; k < 2; k++) {
            char *s = strrchr(buf, '/');
            if (!s)
                return -1;
            *s = '\0';
        }
        return 0;
    }
    const char *cp = getenv("CONDA_PREFIX");
    if (!cp || !*cp)
        return -1;
    int n = snprintf(buf, sz, "%s", cp);
    return (n > 0 && (size_t)n < sz) ? 0 : -1;
}

static char cxx_slots[6][PATH_MAX];

__attribute__((format(printf, 2, 3)))
static const char *cxx_fmt(int slot, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(cxx_slots[slot], PATH_MAX, fmt, ap);
    va_end(ap);
    return (n > 0 && n < PATH_MAX) ? cxx_slots[slot] : NULL;
}

/* Fill pre (before user args) and post (after, at most 10) with the flags that
 * build C++ against <gccdir>'s libstdc++; returns 0 (zig libc++ kept) if not
 * found.  reset_x: user args set -x, so end it before the appended libs.
 * The overlay shadows sys/single_threaded.h, which zig's generic glibc
 * headers #error on below 2.32. */
static int gnu_libstdcxx_args(int links, int reset_x, const char **pre, int *n_pre,
                              const char **post, int *n_post) {
    char triplet[256], prefix[PATH_MAX] = "", gcc[PATH_MAX];
    const char *dbg = getenv("DEBUG_ZIG_BUILD");
    size_t tl = strlen(WRAPPER_PREFIX);
    if (tl < 2 || tl > sizeof triplet)
        return 0;
    memcpy(triplet, WRAPPER_PREFIX, tl - 1);
    triplet[tl - 1] = '\0';

    const char *ov = NULL, *i1 = NULL, *i2 = NULL, *i3 = NULL, *l1 = NULL, *l2 = NULL;
    if (wrapper_prefix(prefix, sizeof prefix) == 0 &&
        find_gcc_dir(prefix, triplet, gcc, sizeof gcc) == 0) {
        ov = cxx_fmt(0, "-I%s/share/zig/cxx-overlay/%s", prefix, triplet);
        i1 = cxx_fmt(1, "-I%s/include/c++", gcc);
        i2 = cxx_fmt(2, "-I%s/include/c++/%s", gcc, triplet);
        i3 = cxx_fmt(3, "-I%s/include/c++/backward", gcc);
        l1 = cxx_fmt(4, "%s/libstdc++.so", gcc);
        l2 = cxx_fmt(5, "%s/libgcc_s.so.1", gcc);
    }
    if (!ov || !i1 || !i2 || !i3 || !l1 || !l2 || !zig_sysroot_is_dir(ov + 2)) {
        if (dbg && str_eq(dbg, "1"))
            fprintf(stderr, "zig-wrapper: no GCC libstdc++/overlay for %s under '%s'; "
                            "using zig libc++\n", triplet, prefix);
        return 0;
    }
    pre[(*n_pre)++] = "-nostdlib++";
    post[(*n_post)++] = ov;
    post[(*n_post)++] = i1;
    post[(*n_post)++] = i2;
    post[(*n_post)++] = i3;
    if (links) {
        if (reset_x) {
            post[(*n_post)++] = "-x";
            post[(*n_post)++] = "none";
        }
        post[(*n_post)++] = l1;
        post[(*n_post)++] = l2;
        post[(*n_post)++] = "-lm";
        /* conda's libgcc_s/libstdc++ may need a newer glibc than the target;
         * the runtime dep enforces it.  ZIG_ALLOW_SHLIB_UNDEFINED=0 opts out. */
        const char *asu = getenv("ZIG_ALLOW_SHLIB_UNDEFINED");
        if (!(asu && str_eq(asu, "0")))
            post[(*n_post)++] = "-Wl,--allow-shlib-undefined";
    }
    return 1;
}

/* Linux-hosted win-64 MSVC ABI: when the effective target is
 * *-windows-msvc and ZIG_MSVC_LIBC_FILE is set, set ZIG_LIBC=<file> (zig cc
 * rejects --libc; a user --libc or non-empty ZIG_LIBC is left alone) and build
 * `-fms-runtime-lib=dll [-dynamic] [-isystem <dir>]...` (extra dirs
 * from colon-separated ZIG_MSVC_EXTRA_INCLUDES).  -dynamic only on link steps:
 * zig picks msvcrt/vcruntime/ucrt import libs only from the link mode.  Returns a malloc'd array
 * (*n entries, may be 0), or NULL on allocation failure.  The dir strings
 * live in a single leaked copy; the process execs right after. */
static const char **msvc_libc_args(const char *const *args, int n_args,
                                   const char *default_target, int *n) {
    const char *target = default_target;
    const char *libc_file = getenv("ZIG_MSVC_LIBC_FILE");
    const char *extra = getenv("ZIG_MSVC_EXTRA_INCLUDES");
    int i, user_libc = 0, user_rt = 0, cap = 4; /* rt, -dynamic, 1st dir pair */
    int compile_only = 0, user_lm = 0;
    for (i = 0; i < n_args; i++) {
        if (str_eq(args[i], "-target") && i + 1 < n_args) target = args[i + 1];
        else if (starts_with(args[i], "--target=")) target = args[i] + 9;
        else if (str_eq(args[i], "--libc") || starts_with(args[i], "--libc=")) user_libc = 1;
        else if (starts_with(args[i], "-fms-runtime-lib=")) user_rt = 1;
        else if (str_eq(args[i], "-c") || str_eq(args[i], "-S") || str_eq(args[i], "-E")) compile_only = 1;
        else if (str_eq(args[i], "-static") || str_eq(args[i], "-dynamic")) user_lm = 1;
    }
    *n = 0;
    const char *env_libc = getenv("ZIG_LIBC");
    if (env_libc && *env_libc) user_libc = 1;
    if (!strstr(target, "-windows-msvc") || user_libc || !libc_file || !*libc_file)
        return (const char **)calloc(1, sizeof(char *));
    size_t extra_len = extra ? strlen(extra) : 0;
    for (i = 0; (size_t)i < extra_len; i++)
        if (extra[i] == ':') cap += 2;
    const char **out = (const char **)malloc(sizeof(char *) * (size_t)cap);
    char *buf = (char *)malloc(extra_len + 1);
    if (!out || !buf) { free(out); free(buf); return NULL; }
    setenv("ZIG_LIBC", libc_file, 1);
    if (!user_rt) out[(*n)++] = "-fms-runtime-lib=dll";
    if (!user_rt && !compile_only && !user_lm) out[(*n)++] = "-dynamic";
    if (extra_len) {
        char *dir, *save = NULL;
        memcpy(buf, extra, extra_len + 1);
        for (dir = strtok_r(buf, ":", &save); dir; dir = strtok_r(NULL, ":", &save)) {
            out[(*n)++] = "-isystem";
            out[(*n)++] = dir;
        }
    }
    return out;
}

/* ---- ZIG_MINGW_SYSROOT mode: windows-gnu C goes to LLVM clang + an m2w64
 * sysroot instead of zig cc. ---- */

/* Last caller target in the raw args, or NULL; a trailing -target is ignored. */
static const char *raw_target(char *const *args, int n) {
    int i;
    const char *t = NULL;
    for (i = 0; i < n; i++) {
        if (str_eq(args[i], "-target")) {
            if (i + 1 < n) t = args[++i];
        } else if (starts_with(args[i], "--target=")) {
            t = args[i] + 9;
        }
    }
    return t;
}

/* Same verdict as the eff_win_gnu computation in run_cc, from the raw args. */
static int raw_eff_win_gnu(char *const *args, int n) {
    int wg = ends_with(zig_target, "-windows-gnu");
    const char *t = raw_target(args, n);
    if (!t)
        return wg;
    if (wg) {
        char *g = gnu_target_for(t);
        if (g) {
            free(g);
            return 1;
        }
    }
    return ends_with(t, "-windows-gnu") || strstr(t, "w64-mingw32") != NULL ||
           strstr(t, "windows-gnu") != NULL;
}

/* --hash-size[=N] / --reduce-memory-overheads over p[0..n); *tv = 1 when a value follows. */
static int elem_is_hash(const char *p, size_t n, int *tv) {
    *tv = n == 11 && memcmp(p, "--hash-size", 11) == 0;
    return *tv || (n >= 12 && memcmp(p, "--hash-size=", 12) == 0) ||
           (n == 25 && memcmp(p, "--reduce-memory-overheads", 25) == 0);
}

static int is_hash_or_rmo(const char *s, int *tv) {
    return elem_is_hash(s, strlen(s), tv);
}

/* -Wl,a,b list minus the elements above and empty ones: malloc'd rebuilt arg,
 * or NULL with *drop = 1 when nothing is left (or NULL, *drop = 0: not -Wl,). */
static char *wl_strip_hash(const char *arg, int *drop) {
    const char *p;
    char *out, *w;
    int kept = 0, skip_val = 0;
    *drop = 0;
    if (!starts_with(arg, "-Wl,"))
        return NULL;
    out = (char *)malloc(strlen(arg) + 1);
    if (!out) {
        fprintf(stderr, "zig-cc: out of memory\n");
        exit(1);
    }
    memcpy(out, arg, 4);
    w = out + 4;
    for (p = arg + 4;;) {
        const char *e = strchr(p, ',');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        int tv = 0, skip = skip_val;
        skip_val = 0;
        if (!skip && n && elem_is_hash(p, n, &tv)) {
            skip = 1;
            skip_val = tv;
        }
        if (!skip && n) {
            if (kept++)
                *w++ = ',';
            memcpy(w, p, n);
            w += n;
        }
        if (!e)
            break;
        p = e + 1;
    }
    *w = '\0';
    if (!kept) {
        free(out);
        *drop = 1;
        return NULL;
    }
    return out;
}

/* ZIG_MINGW_LD, else an executable ld.lld beside the wrapper or in
 * $CONDA_PREFIX/bin; NULL when none. Static storage. */
static const char *sysroot_ld(void) {
    static char buf[PATH_MAX];
    char self[PATH_MAX];
    const char *env = getenv("ZIG_MINGW_LD"), *cp;
    char *slash;
    int n;
    if (env && *env)
        return env;
    if (zig_self_path(self, sizeof self) == 0 && (slash = strrchr(self, '/')) != NULL) {
        *slash = '\0';
        n = snprintf(buf, sizeof buf, "%s/ld.lld", self);
        if (n > 0 && (size_t)n < sizeof buf && access(buf, X_OK) == 0)
            return buf;
    }
    cp = getenv("CONDA_PREFIX");
    if (cp && *cp) {
        n = snprintf(buf, sizeof buf, "%s/bin/ld.lld", cp);
        if (n > 0 && (size_t)n < sizeof buf && access(buf, X_OK) == 0)
            return buf;
    }
    return NULL;
}

/* zig lib dir (<prefix>/lib/zig) holding include/, found from the wrapper dir
 * or $CONDA_PREFIX; used as clang's -resource-dir. NULL when none. */
static const char *sysroot_zig_lib(void) {
    static char buf[PATH_MAX], inc[PATH_MAX + 16];
    char self[PATH_MAX];
    const char *cp;
    char *slash;
    int n, m;
    if (zig_self_path(self, sizeof self) == 0 && (slash = strrchr(self, '/')) != NULL) {
        *slash = '\0';
        n = snprintf(buf, sizeof buf, "%s/../lib/zig", self);
        m = snprintf(inc, sizeof inc, "%s/include", buf);
        if (n > 0 && (size_t)n < sizeof buf && m > 0 && (size_t)m < sizeof inc && access(inc, R_OK) == 0)
            return buf;
    }
    cp = getenv("CONDA_PREFIX");
    if (cp && *cp) {
        n = snprintf(buf, sizeof buf, "%s/lib/zig", cp);
        m = snprintf(inc, sizeof inc, "%s/include", buf);
        if (n > 0 && (size_t)n < sizeof buf && m > 0 && (size_t)m < sizeof inc && access(inc, R_OK) == 0)
            return buf;
    }
    return NULL;
}

static int sysroot_check_file(const char *root, const char *rel) {
    char path[PATH_MAX + 64];
    int n = snprintf(path, sizeof path, "%s%s", root, rel);
    if (n > 0 && (size_t)n < sizeof path && access(path, R_OK) == 0)
        return 1;
    fprintf(stderr, "zig-cc: ZIG_MINGW_SYSROOT=%s: missing %s%s\n", root, root, rel);
    return 0;
}

/* "<root>/../../lib/gcc/x86_64-w64-mingw32/<highest version>" with the two
 * parents trimmed from root (<win>/Library/x86_64-w64-mingw32/sysroot); libgcc*.a
 * and libstdc++ live outside the sysroot. malloc'd; NULL when no such dir exists. */
static char *sysroot_gcc_dir(const char *root) {
    static const char sub[] = "/lib/gcc/x86_64-w64-mingw32";
    char base[PATH_MAX], best[256] = "", *flag, *s;
    struct dirent *e;
    DIR *d;
    size_t len = strlen(root);
    int k;
    if (len >= sizeof base - sizeof sub)
        return NULL;
    memcpy(base, root, len + 1);
    for (k = 0; k < 2; k++) {
        while (len > 1 && base[len - 1] == '/')
            base[--len] = '\0';
        if ((s = strrchr(base, '/')) == NULL || s == base)
            return NULL;
        *s = '\0';
        len = (size_t)(s - base);
    }
    memcpy(base + len, sub, sizeof sub);
    if ((d = opendir(base)) == NULL)
        return NULL;
    while ((e = readdir(d)) != NULL) {
        const char *v = e->d_name;
        size_t vl = strlen(v);
        if (!vl || v[0] == '.' || strspn(v, "0123456789.") != vl || vl >= sizeof best)
            continue;
        if (!best[0] || version_cmp(v, best) > 0)
            memcpy(best, v, vl + 1);
    }
    closedir(d);
    if (!best[0])
        return NULL;
    flag = (char *)malloc(strlen(base) + strlen(best) + 2);
    if (flag)
        sprintf(flag, "%s/%s", base, best);
    return flag;
}

/* "<pre><dir><rel>" malloc'd, or NULL. */
static char *path_join(const char *pre, const char *dir, const char *rel) {
    char *p = (char *)malloc(strlen(pre) + strlen(dir) + strlen(rel) + 1);
    if (p)
        sprintf(p, "%s%s%s", pre, dir, rel);
    return p;
}

static int args_has(char *const *args, int n, const char *a, const char *b) {
    int i;
    for (i = 0; i < n; i++)
        if (str_eq(args[i], a) || str_eq(args[i], b))
            return 1;
    return 0;
}

/* 1 when the args compile/preprocess only (no link step). */
static int args_no_link(char *const *args, int n) {
    int i;
    for (i = 0; i < n; i++)
        if (str_eq(args[i], "-c") || str_eq(args[i], "-S") || str_eq(args[i], "-E") ||
            str_eq(args[i], "-M") || str_eq(args[i], "-MM") ||
            str_eq(args[i], "-fsyntax-only"))
            return 1;
    return 0;
}

/* Returns -1 when sysroot mode does not apply, else the exit code (exec does
 * not return on success). */
static int run_mingw_sysroot(const char *zig_bin, int mode_is_cxx, int argc, char *argv[]) {
    const char *root = getenv("ZIG_MINGW_SYSROOT");
    const char *ext = getenv("ZIG_MINGW_CLANG");
    const char *clang, *tgt, *dash, *libdir = NULL, *ld = NULL;
    char **out, *sr, *ldarg = NULL, *gdir, *gl = NULL;
    char *cxx1 = NULL, *cxx2 = NULL;
    size_t srlen;
    int i, n = 0, links, is_static, no_default_libs = 0;

    if (!root || !*root || !raw_eff_win_gnu(argv + 1, argc - 1))
        return -1;
    tgt = raw_target(argv + 1, argc - 1);
    if (!tgt)
        tgt = zig_target;
    dash = strchr(tgt, '-');
    if ((dash ? (size_t)(dash - tgt) : strlen(tgt)) != 6 || strncmp(tgt, "x86_64", 6) != 0) {
        fprintf(stderr, "zig-cc: ZIG_MINGW_SYSROOT mode supports x86_64 only; aarch64 sysroot mode is unsupported (got %s)\n", tgt);
        return 1;
    }
    if (!sysroot_check_file(root, "/usr/include/_mingw.h") ||
        !sysroot_check_file(root, "/usr/lib/crt2.o"))
        return 1;
    links = !args_no_link(argv + 1, argc - 1);
    gdir = sysroot_gcc_dir(root);
    if (mode_is_cxx) {
        char *inc = gdir ? path_join("", gdir, "/include/c++") : NULL;
        if (!inc || access(inc, R_OK) != 0) {
            fprintf(stderr, "zig-cc: ZIG_MINGW_SYSROOT C++ mode: missing %s (install libstdcxx-devel_win-64)\n",
                    inc ? inc : "<gcc dir>/include/c++");
            return 1;
        }
        free(inc);
        cxx1 = path_join("-I", gdir, "/include/c++");
        cxx2 = path_join("-I", gdir, "/include/c++/x86_64-w64-mingw32");
        if (!cxx1 || !cxx2) {
            fprintf(stderr, "ERROR: zig-cc: malloc failed\n");
            return 1;
        }
    }
    is_static = args_has(argv + 1, argc - 1, "-static", "-static-libstdc++");
    no_default_libs = args_has(argv + 1, argc - 1, "-nostdlib", "-nostdlib++") ||
                      args_has(argv + 1, argc - 1, "-nodefaultlibs", "-nodefaultlibs");
    if (ext && *ext) {
        clang = ext;
    } else {
        clang = zig_bin;
        libdir = sysroot_zig_lib();
        ld = sysroot_ld();
        if (!libdir) {
            fprintf(stderr, "zig-cc: ZIG_MINGW_SYSROOT mode: lib/zig/include not found next to the wrapper or in CONDA_PREFIX\n");
            return 1;
        }
        if (!ld) {
            fprintf(stderr, "zig-cc: ZIG_MINGW_SYSROOT mode needs ld.lld next to the wrapper or ZIG_MINGW_LD\n");
            return 1;
        }
    }
    srlen = strlen("--sysroot=") + strlen(root) + strlen("/usr") + 1;
    sr = (char *)malloc(srlen);
    out = (char **)malloc(sizeof(char *) * (size_t)(argc + 24));
    if (ld)
        ldarg = (char *)malloc(strlen("--ld-path=") + strlen(ld) + 1);
    if (!sr || !out || (ld && !ldarg)) {
        fprintf(stderr, "ERROR: zig-cc: malloc failed\n");
        return 1;
    }
    snprintf(sr, srlen, "--sysroot=%s/usr", root);
    out[n++] = (char *)clang;
    if (!(ext && *ext))
        out[n++] = (char *)"clang";
    out[n++] = (char *)"--target=x86_64-w64-mingw32";
    out[n++] = sr;
    if (libdir) {
        out[n++] = (char *)"-resource-dir";
        out[n++] = (char *)libdir;
    }
    out[n++] = (char *)"-fuse-ld=lld";
    if (ldarg) {
        sprintf(ldarg, "--ld-path=%s", ld);
        out[n++] = ldarg;
    }
    /* GNU ld keeps .llvm_addrsig and yields an unloadable exe; behave like gcc */
    for (i = 1; i < argc; i++)
        if (str_eq(argv[i], "-faddrsig") || str_eq(argv[i], "-fno-addrsig"))
            break;
    if (i == argc)
        out[n++] = (char *)"-fno-addrsig";
    if (mode_is_cxx) {
        out[n++] = (char *)"--driver-mode=g++";
        out[n++] = (char *)"-nostdlib++";
    }
    for (i = 1; i < argc; i++) {
        char *s = argv[i], *r;
        int tv = 0, drop = 0;
        if (str_eq(s, "-target")) {
            if (i + 1 < argc)
                i++;
            continue;
        }
        if (starts_with(s, "-target=") || starts_with(s, "--target="))
            continue;
        if (str_eq(s, "-Xlinker") && i + 1 < argc && is_hash_or_rmo(argv[i + 1], &tv)) {
            if (tv && i + 3 < argc && str_eq(argv[i + 2], "-Xlinker"))
                i += 2;
            i++;
            continue;
        }
        if ((r = wl_strip_hash(s, &drop)) != NULL)
            s = r;
        else if (drop)
            continue;
        out[n++] = s;
    }
    /* -I, not -isystem: libstdc++'s #include_next <stdlib.h> must still find the libc */
    if (mode_is_cxx) {
        out[n++] = cxx1;
        out[n++] = cxx2;
    }
    /* after caller args so their -L wins */
    if (links && gdir) {
        gl = path_join("-L", gdir, "");
        if (!gl) {
            fprintf(stderr, "ERROR: zig-cc: malloc failed\n");
            return 1;
        }
        out[n++] = gl;
    }
    /* full paths, not -l: the link needs these exact files */
    if (mode_is_cxx && links && gdir && !no_default_libs) {
        const char *rt[3] = {NULL, NULL, NULL};
        int k;
        for (i = 1; i < argc; i++)
            if (starts_with(argv[i], "-x"))
                break;
        if (i < argc) {
            out[n++] = (char *)"-x";
            out[n++] = (char *)"none";
        }
        if (is_static) {
            rt[0] = "/libstdc++.a";
            rt[1] = "/libgcc_eh.a";
        } else {
            rt[0] = "/libstdc++.dll.a";
            rt[1] = "/libgcc_s.a";
            rt[2] = "/usr/lib/libwinpthread.dll.a";
        }
        for (k = 0; k < 3 && rt[k]; k++) {
            char *p = path_join("", k == 2 ? root : gdir, rt[k]);
            if (!p) {
                fprintf(stderr, "ERROR: zig-cc: malloc failed\n");
                return 1;
            }
            out[n++] = p;
        }
    }
    out[n] = NULL;
    if (strchr(clang, '/'))
        execv(clang, out);
    else
        execvp(clang, out);
    fprintf(stderr, "zig-cc: cannot exec %s: %s\n", clang, strerror(errno));
    return 127;
}

/* Last caller -target/-target=/--target= in argv, else the baked target. */
static const char *caller_effective_target(int argc, char *argv[]) {
    const char *t = zig_target;
    int i;
    for (i = 1; i < argc; i++) {
        if (str_eq(argv[i], "-target") && i + 1 < argc)
            t = argv[++i];
        else if (starts_with(argv[i], "--target="))
            t = argv[i] + 9;
        else if (starts_with(argv[i], "-target="))
            t = argv[i] + 8;
    }
    return t;
}

/* Windows targets: drop CONDA_BUILD_SYSROOT so nothing downstream sees it. */
static int drop_sysroot_for_windows(int argc, char *argv[]) {
    if (strstr(caller_effective_target(argc, argv), "-windows") == NULL)
        return 0;
    unsetenv("CONDA_BUILD_SYSROOT");
    return 1;
}

/* zig-cc / zig-cxx.  Port of recipe/scripts/_zig-cc-common.sh.
 * argv is the FULL argv (argv[0] is the wrapper name); raw args start at 1,
 * exactly as before the multiplexer refactor. */
static int run_cc(const char *zig_bin, const char *prog, int mode_is_cxx,
                  int argc, char *argv[]) {
    int i;

    {
        int sr = run_mingw_sysroot(zig_bin, mode_is_cxx, argc, argv);
        if (sr >= 0)
            return sr;
    }

    const char *conda_prefix = getenv("CONDA_PREFIX");

    /* ---- STEP 1 (_zig-cc-common.sh:29-38): sysroot detection ----
     * zig_resolve_sysroot() already encodes bash's `uname -s == Linux`
     * gate via #ifdef __linux__ (returns "" on other platforms), and
     * the CONDA_BUILD_SYSROOT fallback + is-a-directory probe are
     * folded into it. The returned string feeds profile.sysroot
     * REGARDLESS of whether it is a directory (R12 prints it verbatim,
     * see _translate.inc's zig_tr_print_sysroot); the -isysroot/-L
     * flag group below is gated separately on zig_sysroot_is_dir(). */
    int target_is_native = str_eq(ZIG_TARGET, "native");
    const char *sysroot = drop_sysroot_for_windows(argc, argv)
        ? ""
        : zig_resolve_sysroot(conda_prefix, ZIG_TARGET_ARCH, target_is_native);

    /* Exactly 6 slots: -isysroot, <sr>, and 4 -L flags -- a fixed,
     * known count (not a guessed bound), mirroring bash's fixed
     * 6-element _sysroot_flags group at :36. */
    const char *sysroot_flags[6];
    int n_sysroot_flags = 0;
    /* Windows targets never use a linux sysroot (the macos rewrite
     * below cannot change this, so zig_target is the final target). */
    if (strstr(zig_target, "-windows") == NULL && zig_sysroot_is_dir(sysroot)) {
        sysroot_flags[n_sysroot_flags++] = "-isysroot";
        sysroot_flags[n_sysroot_flags++] = sysroot;
        sysroot_flags[n_sysroot_flags++] = build_l_flag(sysroot, "/usr/lib64");
        sysroot_flags[n_sysroot_flags++] = build_l_flag(sysroot, "/usr/lib");
        sysroot_flags[n_sysroot_flags++] = build_l_flag(sysroot, "/lib64");
        sysroot_flags[n_sysroot_flags++] = build_l_flag(sysroot, "/lib");
    }

    /* ---- STEP 2+3 (_zig-cc-common.sh:45-83, :93-113): raw LLD-trigger
     * scan fused with the -Xlinker general pre-filter. Both are
     * independent passes over the SAME raw argv in bash (two separate
     * loops that don't share state), so fusing them into one loop is
     * behaviorally equivalent and mirrors zig-cc-nonunix.c's style.
     * bash's `break` on first LLD-trigger match is dropped (harmless:
     * OR-ing a boolean flag repeatedly is idempotent).
     *
     * grab_next is checked BEFORE the trigger checks (unlike
     * zig-cc-nonunix.c, which checks triggers first): bash's
     * _xlinker_next branch `continue`s immediately after matching
     * against the lookahead-only list, so a token that is itself being
     * CONSUMED as an -Xlinker value is never reprocessed as a fresh
     * "-Xlinker" trigger point even if it happens to equal the literal
     * string "-Xlinker" (e.g. pathological input "-Xlinker -Xlinker
     * foo"). This ordering is a deliberate deviation from
     * zig-cc-nonunix.c for exactness against the bash source -- see
     * report caveat (c). */
    int raw_argc = argc - 1;
    char **raw_argv = argv + 1;
    const char **pre_args = (const char **)malloc(sizeof(char *) * (size_t)(raw_argc + 1));
    if (!pre_args) {
        fprintf(stderr, "ERROR: %s: malloc failed\n", prog);
        return 1;
    }
    int pi = 0;
    int use_lld_raw = 0;
    {
        int grab_next = 0;
        for (i = 0; i < raw_argc; i++) {
            const char *arg = raw_argv[i];

            if (grab_next) {
                grab_next = 0;
                if (is_xlinker_lld_trigger(arg)) use_lld_raw = 1;
                if (!is_xlinker_drop(arg)) {
                    pre_args[pi++] = "-Xlinker";
                    pre_args[pi++] = arg;
                }
                continue;
            }

            if (is_lld_trigger(arg)) use_lld_raw = 1;

            if (str_eq(arg, "-Xlinker")) {
                grab_next = 1;
                continue;
            }

            pre_args[pi++] = arg;
        }
        /* A trailing "-Xlinker" with no following token leaves
         * grab_next == 1 with the loop exhausted: it is simply never
         * appended, matching bash's dropped-trailing-token edge case
         * at :101 (the `if` guarding the next-token lookup fails). */
    }

    /* ---- STEP 4 (_zig-cc-common.sh:116-123): fill the translate
     * profile and delegate the R1-R9 de-dup rules to the generated
     * translator. ---- */
    zig_translate_profile profile;
    profile.is_win = 0;
    profile.is_win_target = strstr(zig_target, "-windows-") != NULL; /* :120 */
    profile.conda_prefix = conda_prefix;
    profile.zig_target_arch = ZIG_TARGET_ARCH;
    profile.sysroot = sysroot;

    /* mode_is_cxx is the caller's parameter (:122, caller-owns-init per
     * _translate.inc); zig_translate_flags may flip it. */
    char **out_argv = NULL;
    int out_argc = 0;
    int use_lld_gen = 0;
    int tr_rc = zig_translate_flags(pi, (char *const *)pre_args, &profile,
                                     &out_argv, &out_argc, &use_lld_gen, &mode_is_cxx);
    free(pre_args);

    /* R2/R3/etc intercepts already printed to stdout; bash's
     * intercepts `exit 0`. */
    if (tr_rc == 2)
        return 0;
    if (tr_rc != 0) {
        fprintf(stderr, "ERROR: %s: malloc failed\n", prog);
        return 1;
    }

    /* ---- STEP 5 (_zig-cc-common.sh:128): merge the generated fn's
     * own R8/R9 trigger scan with the hand-written out-of-scope scan
     * above. ---- */
    int use_lld = use_lld_raw || use_lld_gen;

    /* ---- STEP 6: ppc64le + LLD warning (non-fatal).
     * Measured working (ablation round 4: PASS lld_link_linux). LLD does
     * handle PPC64 TOC relocations; it does not implement the inline-PLT
     * family (R_PPC64_PLT16_HA/PLT16_LO_DS/PLTSEQ/PLTCALL), which is what
     * conda-forge's ppc64le GCC emits by default (-fno-plt), not zig-
     * compiled code. LLD's unhandled-relocation path is llvm_unreachable,
     * a silent crash in a Release build, so this warning is kept as the
     * only breadcrumb even though the flag now passes through. */
    if (use_lld && str_eq(ZIG_TARGET_ARCH, "powerpc64le")) {
        fprintf(stderr, "WARNING: zig cc: -fuse-ld=lld on ppc64le works for zig-compiled code, but\n");
        fprintf(stderr, "  can fail on objects built by conda-forge's ppc64le GCC (default -fno-plt\n");
        fprintf(stderr, "  emits inline-PLT relocations LLD lacks); recompile with -fplt if hit.\n");
    }

    /* ---- STEP 7 (_zig-cc-common.sh:140-161): post-translation drop
     * filter over the translated args. ---- */
    const char **filtered = (const char **)malloc(sizeof(char *) * (size_t)(out_argc + 1));
    if (!filtered) {
        fprintf(stderr, "ERROR: %s: malloc failed\n", prog);
        free(out_argv);
        return 1;
    }
    int fi = 0;
    for (i = 0; i < out_argc; i++) {
        const char *arg = out_argv[i];
        if (is_post_translate_drop(arg))
            continue;
        filtered[fi++] = arg;
    }
    free(out_argv);
    /* effective target: the caller's -target/--target= (last wins) else the baked one */
    const char *eff_target = zig_target;
    int eff_from_caller = 0;
    int wrapper_win_gnu = ends_with(zig_target, "-windows-gnu");
    for (i = 0; i < fi; i++) {
        if (str_eq(filtered[i], "-target") && i + 1 < fi) {
            i++;
            char *g = wrapper_win_gnu ? gnu_target_for(filtered[i]) : NULL;
            if (g)
                filtered[i] = g;
            eff_target = filtered[i];
            eff_from_caller = 1;
        } else if (starts_with(filtered[i], "--target=")) {
            char *g = wrapper_win_gnu ? gnu_target_for(filtered[i] + 9) : NULL;
            if (g) {
                size_t gl = strlen(g);
                char *full = (char *)malloc(gl + 10);
                if (full) {
                    memcpy(full, "--target=", 9);
                    memcpy(full + 9, g, gl + 1);
                    filtered[i] = full;
                }
                free(g);
            }
            eff_target = filtered[i] + 9;
            eff_from_caller = 1;
        }
    }
    int eff_win_gnu = eff_from_caller
        ? (ends_with(eff_target, "-windows-gnu") || strstr(eff_target, "w64-mingw32") != NULL ||
           strstr(eff_target, "windows-gnu") != NULL)
        : ends_with(zig_target, "-windows-gnu");
    dynbase_drop = starts_with(eff_target, "aarch64") || starts_with(eff_target, "arm64");
    if (eff_win_gnu)
        fi = windows_gnu_fixups(filtered, fi);

    /* ---- STEP 8 (_zig-cc-common.sh:163-171): final mode + macOS
     * deployment-target rewrite of the target triple. ---- */
    const char *mode = mode_is_cxx ? "c++" : "cc"; /* :163 */

    const char *macos_dep = getenv("MACOSX_DEPLOYMENT_TARGET");
    const char *zig_target_final = zig_target;
    char rewritten_target[512];
    if (macos_dep && *macos_dep && strstr(ZIG_TARGET, "-macos") != NULL) {
        /* bash :170 -- ${_zig_target%%-macos*} removes the LONGEST
         * matching suffix of the pattern "-macos*", which (since the
         * trailing "*" matches everything to end-of-string) is
         * equivalent to truncating at the FIRST occurrence of
         * "-macos". ${_zig_target##*macos*-} removes the LONGEST
         * matching prefix of "*macos*-", i.e. everything through the
         * LAST "-" in the string (any "-" qualifies since "macos"
         * necessarily appears earlier in the string, having already
         * been gated on by the `[[ == *-macos* ]]` check above) --
         * equivalent to "everything after the last '-'". */
        const char *macos_pos = strstr(ZIG_TARGET, "-macos");
        size_t head_len = (size_t)(macos_pos - ZIG_TARGET);
        const char *last_dash = strrchr(ZIG_TARGET, '-');
        const char *tail = last_dash ? last_dash + 1 : ZIG_TARGET;
        /* arm64 macOS floor is 11.0 (clang bumps lower targets) */
        if (strncmp(ZIG_TARGET, "aarch64-", 8) == 0 && strtol(macos_dep, NULL, 10) < 11)
            macos_dep = "11.0";
        snprintf(rewritten_target, sizeof(rewritten_target), "%.*s-macos.%s-%s",
                 (int)head_len, ZIG_TARGET, macos_dep, tail);
        zig_target_final = rewritten_target;
    }

    /* ---- STEP 9 (_zig-cc-common.sh:173-181): inject -fuse-ld=lld
     * only if promoted and not already present. ---- */
    int has_lld_flag = 0;
    for (i = 0; i < fi; i++) {
        if (str_eq(filtered[i], "-fuse-ld=lld")) { has_lld_flag = 1; break; }
    }
    int inject_lld = use_lld && !has_lld_flag;

    /* ---- STEP 10 (_zig-cc-common.sh:183-190): inject a default
     * -target only if the filtered args contain neither -target nor
     * any --target= prefixed token. ---- */
    int has_target = 0;
    for (i = 0; i < fi; i++) {
        if (str_eq(filtered[i], "-target") || starts_with(filtered[i], "--target=")) {
            has_target = 1;
            break;
        }
    }
    int inject_target = !has_target;

    /* ---- STEP 10a: linux-gnu c++ builds against conda-forge's GCC
     * libstdc++ via `zig cc -nostdlib++`, as conda-forge clang does.
     * ZIG_CXX_RUNTIME=zig keeps zig's libc++. ---- */
    const char *cxx_pre[1];
    const char *cxx_post[10];
    int n_cxx_pre = 0, n_cxx_post = 0;
    if (mode_is_cxx && inject_target && is_linux_gnu_target() &&
        !cxx_runtime_optout(raw_argc, raw_argv)) {
        int reset_x = 0;
        for (i = 0; i < fi; i++)
            if (starts_with(filtered[i], "-x")) { reset_x = 1; break; }
        if (gnu_libstdcxx_args(invocation_links(filtered, fi), reset_x,
                               cxx_pre, &n_cxx_pre, cxx_post, &n_cxx_post))
            mode = "cc";
    }

    /* ---- STEP 10b (replaces recipe/scripts/_zig-force-load-common.sh:29-96):
     * -all_load rewrite.
     *
     * zig's CLI already turns `-force_load <archive>` into a link input with
     * must_link = true (upstream src/main.zig, since PR #10584), and our
     * Mach-O LLD patch emits -force_load back out for must_link archives
     * (recipe/patches/Lld.zig-macho-lld-support.patch:234).  Both the bare
     * and the -Wl,-force_load,<a> spellings reach that handler, so -force_load
     * round-trips untouched and needs nothing from us.
     *
     * -all_load has no handler at all: it falls through to main.zig's terminal
     * `fatal("unsupported linker arg: {s}")` and kills the link.  It is the
     * only spelling needing a rewrite, and the rewrite is one -force_load per
     * archive on the line -- which is what -all_load means.  The bash
     * version's mktemp -d + `ar x` extraction existed only because it assumed
     * zig understood neither flag. */
    int has_all_load = 0;
    for (i = 0; i < fi; i++) {
        if (str_eq(filtered[i], "-all_load") || str_eq(filtered[i], "-Wl,-all_load")) {
            has_all_load = 1;
            break;
        }
    }

    const char **force_load_extra = NULL;
    int n_force_load_extra = 0;
    if (has_all_load) {
        force_load_extra = (const char **)malloc(sizeof(char *) * (size_t)(2 * fi + 1));
        if (!force_load_extra) {
            fprintf(stderr, "ERROR: %s: malloc failed\n", prog);
            free(filtered);
            return 1;
        }
        /* Drop every -all_load token.  A bare one may have come from
         * `-Xlinker -all_load`, whose now-orphaned -Xlinker would otherwise
         * consume the following argument, so drop that too. */
        int wi = 0;
        for (i = 0; i < fi; i++) {
            const char *arg = filtered[i];
            if (str_eq(arg, "-Wl,-all_load"))
                continue;
            if (str_eq(arg, "-all_load")) {
                if (wi > 0 && str_eq(filtered[wi - 1], "-Xlinker"))
                    wi--;
                continue;
            }
            filtered[wi++] = arg;
        }
        fi = wi;

        /* Emit -force_load per archive, skipping any already named by an
         * explicit -force_load so the same input is not marked must_link
         * twice. */
        for (i = 0; i < fi; i++) {
            const char *arg = filtered[i];
            if (str_eq(arg, "-force_load")) { i++; continue; }
            if (starts_with(arg, "-Wl,-force_load,")) continue;
            if (!ends_with(arg, ".a") || !is_regular_file(arg)) continue;
            int dup = 0, j;
            for (j = 0; j < fi; j++) {
                if (str_eq(filtered[j], "-force_load") && j + 1 < fi
                    && str_eq(filtered[j + 1], arg)) { dup = 1; break; }
                if (starts_with(filtered[j], "-Wl,-force_load,")
                    && str_eq(filtered[j] + strlen("-Wl,-force_load,"), arg)) { dup = 1; break; }
            }
            if (dup) continue;
            force_load_extra[n_force_load_extra++] = "-force_load";
            force_load_extra[n_force_load_extra++] = arg;
        }
    }

    /* ---- STEP 11 (_zig-cc-common.sh:192): assemble the final argv
     * and exec. argv[0] is the zig binary path itself, matching
     * zig-cc.sh/zig-cxx.sh's `exec "@ZIG_BIN@" "${_exec_args[@]}"`
     * (bash sets argv[0] to the exec'd command name, here @ZIG_BIN@).
     * Order: argv0, mode, [lld], [target x2], sysroot flags, filtered
     * args, NULL -- matching bash's
     * _exec_args=("${_mode}" "${_lld_flag[@]}" "${_target_flag[@]}"
     * "${_sysroot_flags[@]}" "${_final_args[@]}"). */
    /* ppc64le: zig defaults long double to IEEE128, which makes glibc headers
     * reference __printfieee128 (glibc 2.32+); we target 2.17. */
    int has_mabi = 0;
    for (i = 0; i < fi; i++) {
        if (starts_with(filtered[i], "-mabi=")) { has_mabi = 1; break; }
    }
    int inject_mabi = inject_target && !has_mabi &&
                      str_eq(ZIG_TARGET_ARCH, "powerpc64le");

    /* windows-gnu: objects are linked by real mingw gcc, which has no UBSan
     * runtime; zig cc without -O enables UBSan, gcc never does. */
    int has_san = 0;
    for (i = 0; i < fi; i++) {
        const char *f = filtered[i];
        if (starts_with(f, "-fsanitize=") || starts_with(f, "-fno-sanitize=") ||
            starts_with(f, "-fsanitize-") || starts_with(f, "-fno-sanitize-")) {
            has_san = 1;
            break;
        }
    }
    int inject_nosan = !has_san && eff_win_gnu;

    int n_msvc = 0;
    const char **msvc_args = msvc_libc_args((const char *const *)filtered, fi,
                                            zig_target_final, &n_msvc);
    int max_args = fi + n_sysroot_flags + n_force_load_extra + n_cxx_pre + n_cxx_post +
                   n_msvc + 10;
    const char **new_argv = (const char **)malloc(sizeof(char *) * (size_t)max_args);
    if (!new_argv || !msvc_args) {
        fprintf(stderr, "ERROR: %s: malloc failed\n", prog);
        free(filtered);
        free(force_load_extra);
        free(new_argv);
        free(msvc_args);
        return 1;
    }

    int ni = 0;
    new_argv[ni++] = zig_bin;
    new_argv[ni++] = mode;
    for (i = 0; i < n_cxx_pre; i++)
        new_argv[ni++] = cxx_pre[i];
    if (inject_lld)
        new_argv[ni++] = "-fuse-ld=lld";
    if (inject_target) {
        new_argv[ni++] = "-target";
        new_argv[ni++] = zig_target_final;
    }
    if (inject_mabi)
        new_argv[ni++] = "-mabi=ibmlongdouble";
    if (inject_nosan)
        new_argv[ni++] = "-fno-sanitize=undefined";
    for (i = 0; i < n_sysroot_flags; i++)
        new_argv[ni++] = sysroot_flags[i];
    for (i = 0; i < n_msvc; i++)
        new_argv[ni++] = msvc_args[i];
    for (i = 0; i < fi; i++)
        new_argv[ni++] = filtered[i];
    for (i = 0; i < n_force_load_extra; i++)
        new_argv[ni++] = force_load_extra[i];
    for (i = 0; i < n_cxx_post; i++)
        new_argv[ni++] = cxx_post[i];
    new_argv[ni] = NULL;

    /* exec_zig() replaces this process on success and returns only on
     * failure (it prints its own error). filtered/new_argv are
     * intentionally not freed on the success path -- the process image
     * is about to be replaced. */
    return exec_zig(zig_bin, (char *const *)new_argv);
}

/* ================= simple tool runners ================= */

/* Item 14: trivial exec passthrough.  zig-ranlib.sh:4, zig-rc.sh:4.
 * Also the tail of run_ar / run_lld. */
static int run_passthrough(const char *zig_bin, const char *prog,
                           const char *subcmd, int argc, char *argv[]) {
    const char **new_argv =
        (const char **)malloc(sizeof(char *) * (size_t)(argc + 2));
    if (!new_argv) {
        fprintf(stderr, "ERROR: %s: malloc failed\n", prog);
        return 1;
    }
    int ni = 0, i;
    new_argv[ni++] = zig_bin;
    new_argv[ni++] = subcmd;
    for (i = 1; i < argc; i++)
        new_argv[ni++] = argv[i];
    new_argv[ni] = NULL;
    return exec_zig(zig_bin, (char *const *)new_argv);
}

/* Item 10 (zig-ar.sh:6-13): strip the 'T' (thin archive) modifier.
 * zig's linker frontend cannot parse thin archives even though zig ar
 * (llvm-ar) can create them, and Meson unconditionally passes csrDT on Linux.
 *
 * Faithful to bash: the guard is `${#_args[@]} -eq 0`, and every branch
 * appends, so the rewrite applies to the FIRST argument ONLY.  The arg must
 * match ^[a-zA-Z]+$ and contain a T; ALL T's are then removed
 * (`${_a//T/}`), which can legitimately yield an empty string -- bash appends
 * that empty positional arg, so we do too. */
static int is_ar_modifier_with_T(const char *a) {
    int has_T = 0;
    const char *p;
    if (!*a) return 0;
    for (p = a; *p; p++) {
        if (!isalpha((unsigned char)*p)) return 0;
        if (*p == 'T') has_T = 1;
    }
    return has_T;
}

#ifdef __APPLE__
/* zig 0.17 `zig ar` cannot create a new archive on Darwin (see _mingw.sh). */
static int ar_creates_missing(int argc, char *argv[]) {
    struct stat st;
    const char *op;
    int i;
    if (argc < 3)
        return 0;
    op = argv[1][0] == '-' ? argv[1] + 1 : argv[1];
    if (!*op || strspn(op, "abcdfilmnopqrstuvxzDTUV") != strlen(op) ||
        (!strchr(op, 'r') && !strchr(op, 'q')))
        return 0;
    for (i = 2; i < argc; i++)
        if (argv[i][0] != '-')
            return stat(argv[i], &st) != 0;
    return 0;
}

static int ar_find_tool(const char *zig_bin, char *out, size_t sz) {
    const char *cp = getenv("CONDA_PREFIX");
    const char *slash = strrchr(zig_bin, '/');
    int n;
    if (slash) {
        n = snprintf(out, sz, "%.*s/llvm-ar", (int)(slash - zig_bin), zig_bin);
        if (n > 0 && (size_t)n < sz && access(out, X_OK) == 0)
            return 1;
    }
    if (cp && *cp) {
        n = snprintf(out, sz, "%s/bin/llvm-ar", cp);
        if (n > 0 && (size_t)n < sz && access(out, X_OK) == 0)
            return 1;
    }
    return 0;
}
#endif

static int run_ar(const char *zig_bin, const char *prog, int argc, char *argv[]) {
    const char **new_argv =
        (const char **)malloc(sizeof(char *) * (size_t)(argc + 2));
    if (!new_argv) {
        fprintf(stderr, "ERROR: %s: malloc failed\n", prog);
        return 1;
    }
    int ni = 0, i;
    new_argv[ni++] = zig_bin;
    new_argv[ni++] = "ar";
    for (i = 1; i < argc; i++) {
        if (i == 1 && is_ar_modifier_with_T(argv[i])) {
            char *stripped = (char *)malloc(strlen(argv[i]) + 1);
            if (!stripped) {
                fprintf(stderr, "ERROR: %s: malloc failed\n", prog);
                free(new_argv);
                return 1;
            }
            char *w = stripped;
            const char *r;
            for (r = argv[i]; *r; r++)
                if (*r != 'T') *w++ = *r;
            *w = '\0';
            new_argv[ni++] = stripped;
        } else {
            new_argv[ni++] = argv[i];
        }
    }
    new_argv[ni] = NULL;
#ifdef __APPLE__
    if (ar_creates_missing(argc, argv)) {
        char tool[PATH_MAX];
        if (!ar_find_tool(zig_bin, tool, sizeof tool))
            snprintf(tool, sizeof tool, "/usr/bin/ar");
        new_argv[1] = tool;
        return exec_zig(tool, (char *const *)(new_argv + 1));
    }
#endif
    return exec_zig(zig_bin, (char *const *)new_argv);
}

/* Item 11 (zig-lld.sh:6-9): ld.lld for ELF, ld64.lld for Mach-O.
 * bash branches on `uname -s` at RUNTIME; this branches at COMPILE time.
 * Equivalent here because the shim is compiled for the machine it will run on
 * (natively, or with -target for an unhosted cross), which is the same
 * assumption zig_resolve_sysroot's #ifdef __linux__ already makes. */
static int run_lld(const char *zig_bin, const char *prog, int argc, char *argv[]) {
#if defined(__APPLE__)
    const char *lld = "ld64.lld";
#else
    const char *lld = "ld.lld";
#endif
    return run_passthrough(zig_bin, prog, lld, argc, argv);
}

/* Item 12 (zig-windres.sh:7-13): rewrite -o <out> to -fo <out> and -o<out>
 * to -fo<out>, then hand off to zig rc.
 *
 * The exact "-o" arm is checked before the "-o*" prefix arm, matching bash's
 * case-order.  A trailing bare "-o" makes bash's `shift 2` fail under
 * `set -e`, exiting non-zero WITHOUT exec'ing; we mirror that with an explicit
 * error rather than silently forwarding a dangling flag.
 *
 * GNU windres's -i is the input FILE; zig rc's -i is an include DIRECTORY.
 * Both spaced and concatenated -i are captured and re-emitted as a
 * positional arg after all options (resinator requires positional input),
 * rather than left as a stray -i that zig rc would misparse. */
static int run_windres(const char *zig_bin, const char *prog, int argc, char *argv[]) {
    const char **new_argv =
        (const char **)malloc(sizeof(char *) * (size_t)(2 * argc + 2));
    if (!new_argv) {
        fprintf(stderr, "ERROR: %s: malloc failed\n", prog);
        return 1;
    }
    int ni = 0, i;
    new_argv[ni++] = zig_bin;
    new_argv[ni++] = "rc";
    const char *captured_input = NULL;
    for (i = 1; i < argc; i++) {
        if (str_eq(argv[i], "-o")) {
            if (i + 1 >= argc) {
                fprintf(stderr, "%s: -o requires an argument\n", prog);
                free(new_argv);
                return 1;
            }
            new_argv[ni++] = "-fo";
            new_argv[ni++] = argv[++i];
        } else if (starts_with(argv[i], "-o")) {
            const char *tail = argv[i] + 2;
            size_t len = strlen("-fo") + strlen(tail) + 1;
            char *buf = (char *)malloc(len);
            if (!buf) {
                fprintf(stderr, "ERROR: %s: malloc failed\n", prog);
                free(new_argv);
                return 1;
            }
            snprintf(buf, len, "-fo%s", tail);
            new_argv[ni++] = buf;
        } else if (str_eq(argv[i], "-i")) {
            /* Two-arg form: capture, or forward unchanged if nothing
             * follows (do not read past argv). */
            if (i + 1 < argc) {
                captured_input = argv[++i];
            } else {
                new_argv[ni++] = argv[i];
            }
        } else if (starts_with(argv[i], "-i")) {
            /* Concatenated form: -i<file> */
            captured_input = argv[i] + 2;
        } else {
            new_argv[ni++] = argv[i];
        }
    }
    if (captured_input)
        new_argv[ni++] = captured_input;
    new_argv[ni] = NULL;
    return exec_zig(zig_bin, (char *const *)new_argv);
}

/* zig-asm.sh:5-14.  Note this is inventory item 2's DUPLICATED sysroot block:
 * unlike run_cc it injects -isysroot ONLY (no -L group).  Preserved as-is --
 * unifying it is a behavior change and belongs in its own commit. */
static int run_asm(const char *zig_bin, const char *prog, int argc, char *argv[]) {
    int target_is_native = str_eq(zig_target, "native");
    const char *sysroot = drop_sysroot_for_windows(argc, argv)
        ? ""
        : zig_resolve_sysroot(getenv("CONDA_PREFIX"), ZIG_TARGET_ARCH, target_is_native);
    int have_sysroot = zig_sysroot_is_dir(sysroot);

    /* zig_bin, "cc", "-target", <t>, "-mcpu=baseline", [-isysroot, <sr>],
     * args..., NULL */
    const char **new_argv =
        (const char **)malloc(sizeof(char *) * (size_t)(argc + 8));
    if (!new_argv) {
        fprintf(stderr, "ERROR: %s: malloc failed\n", prog);
        return 1;
    }
    int ni = 0, i;
    new_argv[ni++] = zig_bin;
    new_argv[ni++] = "cc";
    new_argv[ni++] = "-target";
    new_argv[ni++] = ZIG_TARGET;
    new_argv[ni++] = "-mcpu=baseline";
    if (have_sysroot) {
        new_argv[ni++] = "-isysroot";
        new_argv[ni++] = sysroot;
    }
    for (i = 1; i < argc; i++)
        new_argv[ni++] = argv[i];
    new_argv[ni] = NULL;
    return exec_zig(zig_bin, (char *const *)new_argv);
}

/* ================= dispatch ================= */

typedef enum {
    MODE_UNKNOWN = 0,
    MODE_CC, MODE_CXX, MODE_AR, MODE_RANLIB,
    MODE_ASM, MODE_RC, MODE_LLD, MODE_WINDRES,
    MODE_FORCE_LOAD_CC, MODE_FORCE_LOAD_CXX,
    MODE_CPP                /* mingw alias name only */
} zig_mode;

#define MINGW_PREFIX ZIG_TARGET_ARCH "-w64-mingw32-"

/* Hand-rolled rather than <libgen.h> basename(): the POSIX version may modify
 * its argument and the GNU version has different semantics for trailing
 * slashes.  argv[0] never has a trailing slash in practice, and this keeps the
 * behavior identical on both. */
static const char *base_name(const char *path) {
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

/* <arch>-w64-mingw32-<tool> aliases: forces <arch>-windows-gnu, no env needed. */
static zig_mode mingw_mode(const char *tool) {
    if (str_eq(tool, "gcc") || str_eq(tool, "cc"))  return MODE_CC;
    if (str_eq(tool, "g++") || str_eq(tool, "c++")) return MODE_CXX;
    if (str_eq(tool, "cpp"))     return MODE_CPP;
    return MODE_UNKNOWN;
}

static zig_mode mode_from_argv0(const char *argv0, const char **out_prog) {
    const char *base = base_name(argv0);
    *out_prog = base;

    /* Item 13: self-location is moot under dispatch -- the wrapper no longer
     * needs to find a sibling helper script, it IS the helper. */
    size_t plen = strlen(WRAPPER_PREFIX);
    if (plen && strncmp(base, WRAPPER_PREFIX, plen) == 0)
        base += plen;
    else if (starts_with(base, MINGW_PREFIX)) {
        select_gnu_target(1);
        return mingw_mode(base + strlen(MINGW_PREFIX));
    }

    if (str_eq(base, "zig-cc"))      return MODE_CC;
    if (str_eq(base, "zig-cxx"))     return MODE_CXX;
    if (str_eq(base, "zig-ar"))      return MODE_AR;
    if (str_eq(base, "zig-ranlib"))  return MODE_RANLIB;
    if (str_eq(base, "zig-asm"))     return MODE_ASM;
    if (str_eq(base, "zig-rc"))      return MODE_RC;
    if (str_eq(base, "zig-lld"))     return MODE_LLD;
    if (str_eq(base, "zig-windres")) return MODE_WINDRES;
    /* Aliases of cc/c++: zig honours -force_load itself and STEP 10b rewrites
     * -all_load, so these need no distinct runner.  The names are kept because
     * build systems invoke them by name. */
    if (str_eq(base, "zig-force-load-cc"))  return MODE_FORCE_LOAD_CC;
    if (str_eq(base, "zig-force-load-cxx")) return MODE_FORCE_LOAD_CXX;
    return MODE_UNKNOWN;
}

int main(int argc, char *argv[]) {
    /* Uniform across every tool -- this is the Phase 0 cache-dir fix that the
     * bash side achieves by having all ten wrappers source
     * _zig-cache-common.sh. */
    init_zig_global_cache_dir();

    select_gnu_target(0);
    const char *prog = NULL;
    zig_mode mode = mode_from_argv0(argv[0] ? argv[0] : "zig-cc", &prog);
    if (mode == MODE_UNKNOWN) {
        fprintf(stderr,
                "%s: not a recognized zig wrapper name.\n"
                "  Expected " WRAPPER_PREFIX "zig-{cc,cxx,ar,ranlib,asm,rc,lld,windres,"
                "force-load-cc,force-load-cxx}.\n",
                prog);
        return 127;
    }

    const char *zig_bin = zig_resolve_zig_bin(ZIG_BIN, WRAPPER_PREFIX);

    switch (mode) {
    case MODE_CC:      return run_cc(zig_bin, prog, 0, argc, argv);
    case MODE_CXX:     return run_cc(zig_bin, prog, 1, argc, argv);
    case MODE_AR:      return run_ar(zig_bin, prog, argc, argv);
    case MODE_RANLIB:  return run_passthrough(zig_bin, prog, "ranlib", argc, argv);
    case MODE_RC:      return run_passthrough(zig_bin, prog, "rc", argc, argv);
    case MODE_LLD:     return run_lld(zig_bin, prog, argc, argv);
    case MODE_WINDRES: return run_windres(zig_bin, prog, argc, argv);
    case MODE_ASM:     return run_asm(zig_bin, prog, argc, argv);
    case MODE_FORCE_LOAD_CC:  return run_cc(zig_bin, prog, 0, argc, argv);
    case MODE_FORCE_LOAD_CXX: return run_cc(zig_bin, prog, 1, argc, argv);
    case MODE_CPP: {
        char **cpp_argv = (char **)malloc(sizeof(char *) * (size_t)(argc + 2));
        int k;
        if (!cpp_argv) return 1;
        cpp_argv[0] = argv[0];
        cpp_argv[1] = (char *)"-E";
        for (k = 1; k <= argc; k++) cpp_argv[k + 1] = argv[k];
        return run_cc(zig_bin, prog, 0, argc + 1, cpp_argv);
    }
    default:          return 127;   /* unreachable; silences -Wswitch */
    }
}
