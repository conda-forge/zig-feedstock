/*
 * non-unix simple tool wrapper: prepends configured args to argv and execs zig.
 *
 * Compiled once per tool at install time with different @ZIG_PREFIX_ARGS@:
 *   zig-ar.exe      args = { "ar" }
 *   zig-ranlib.exe  args = { "ranlib" }
 *   zig-rc.exe      args = { }  (ZIG_BIN_NAME is <triplet>-resinator.exe)
 *   zig-lld.exe     args = { "lld-link" }
 *   zig-asm.exe     args = { "cc", "-target", "<triplet>", "-mcpu=baseline" }
 *
 * No flag filtering. Mirrors the MSYS2 PATH and ZIG_GLOBAL_CACHE_DIR
 * setup from zig-cc-nonunix.c so behavior is identical to those shims.
 *
 * Placeholders replaced at install time:
 *   ZIG_BIN_NAME     - binary filename (e.g. x86_64-w64-mingw32-zig.exe)
 *   ZIG_PREFIX_ARGS  - C array initializer fragment of prepended args, each
 *                      followed by ", " (may be empty; NULL terminates)
 *
 * Compiled during package build with zig cc (same as zig-cc-nonunix.c).
 */

#include "nonunix_common.h"
#include "nonunix_spawn.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <process.h>
#include <windows.h>

#define ZIG_BIN_NAME "@ZIG_BIN_NAME@"
/* Non-empty only for zig-rc: zig binary used with "rc" when resinator is absent. */
#define ZIG_FALLBACK_BIN_NAME "@ZIG_FALLBACK_BIN_NAME@"

static const char *PREFIX_ARGS[] = { @ZIG_PREFIX_ARGS@ NULL };
static const size_t PREFIX_ARGS_COUNT = sizeof(PREFIX_ARGS) / sizeof(PREFIX_ARGS[0]) - 1;

static int find_zig(char *out, size_t out_size) {
    return zig_find_in_prefixes(out, out_size, ZIG_BIN_NAME) != NULL;
}

int main(int argc, char *argv[]) {
    init_zig_global_cache_dir();

    /* Find zig binary. */
    char zig_path[MAX_PATH];
    int use_rc = 0;
    int found = find_zig(zig_path, MAX_PATH);
    if (!found && ZIG_FALLBACK_BIN_NAME[0] != '\0') {
        /* fallback: pre-1708 zig_impl has no resinator but has `zig rc` */
        found = use_rc = zig_find_in_prefixes(zig_path, MAX_PATH, ZIG_FALLBACK_BIN_NAME) != NULL;
    }
    if (!found) {
        fprintf(stderr, "ERROR: zig-tool: zig binary not found (%s)\n", ZIG_BIN_NAME);
        fprintf(stderr, "  PREFIX=%s\n",
                getenv("PREFIX") ? getenv("PREFIX") : "(unset)");
        fprintf(stderr, "  CONDA_PREFIX=%s\n",
                getenv("CONDA_PREFIX") ? getenv("CONDA_PREFIX") : "(unset)");
        return 1;
    }

    /* Build new argv: zig_path PREFIX_ARGS... argv[1..argc-1] NULL */
    int new_argc = 1 + use_rc + (int)PREFIX_ARGS_COUNT + (argc - 1);
    const char **new_argv = malloc(sizeof(char *) * (new_argc + 1));
    if (!new_argv) {
        fprintf(stderr, "ERROR: zig-tool: malloc failed\n");
        return 1;
    }

    int ni = 0;
    new_argv[ni++] = zig_path;
    if (use_rc)
        new_argv[ni++] = "rc";
    for (size_t i = 0; i < PREFIX_ARGS_COUNT; i++)
        new_argv[ni++] = PREFIX_ARGS[i];
    for (int i = 1; i < argc; i++)
        new_argv[ni++] = argv[i];
    new_argv[ni] = NULL;

    restore_msys2_system32_path();

    /* Execute zig. */
    int ret = zig_spawn_wait(zig_path, (const char *const *)new_argv);
    free(new_argv);

    if (ret == -1) {
        fprintf(stderr, "ERROR: zig-tool: failed to exec %s: %s\n",
                zig_path, strerror(errno));
        return 1;
    }
    return ret;
}
