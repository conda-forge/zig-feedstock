/*
 * non-unix windres wrapper: translates windres-style -o <out> to resinator's
 * -fo <out> and forwards remaining args to resinator (zig 1708 removed
 * `zig rc`; zig_impl ships the standalone resinator next to zig).
 *
 * Placeholder replaced at install time:
 *   ZIG_BIN_NAME   - resinator filename (e.g. x86_64-w64-mingw32-resinator.exe)
 *
 * Compiled during package build with zig cc.
 */

#include "nonunix_common.h"
#include "nonunix_spawn.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <process.h>
#include <windows.h>

#define ZIG_BIN_NAME "@ZIG_BIN_NAME@"
#define ZIG_FALLBACK_BIN_NAME "@ZIG_FALLBACK_BIN_NAME@"

/* --- Find zig binary --- */
static int find_zig(char *out, size_t out_size) {
    return zig_find_in_prefixes(out, out_size, ZIG_BIN_NAME) != NULL;
}

int main(int argc, char *argv[]) {
    init_zig_global_cache_dir();

    /* Find resinator; else zig with "rc" */
    char zig_path[MAX_PATH];
    int use_rc = 0;
    int found = find_zig(zig_path, MAX_PATH);
    if (!found) {
        /* fallback: pre-1708 zig_impl has no resinator but has `zig rc` */
        found = use_rc = zig_find_in_prefixes(zig_path, MAX_PATH, ZIG_FALLBACK_BIN_NAME) != NULL;
    }
    if (!found) {
        fprintf(stderr, "ERROR: zig-windres: resinator not found (%s)\n", ZIG_BIN_NAME);
        fprintf(stderr, "  PREFIX=%s\n",
                getenv("PREFIX") ? getenv("PREFIX") : "(unset)");
        fprintf(stderr, "  CONDA_PREFIX=%s\n",
                getenv("CONDA_PREFIX") ? getenv("CONDA_PREFIX") : "(unset)");
        return 1;
    }

    /* Allocate new argv: resinator path + translated user args + captured
     * -i input (appended positionally) + NULL sentinel. */
    const char **new_argv = malloc(sizeof(char *) * (argc + 5));
    if (!new_argv) {
        fprintf(stderr, "ERROR: zig-windres: malloc failed\n");
        return 1;
    }

    int ni = 0;
    new_argv[ni++] = zig_path;
    if (use_rc)
        new_argv[ni++] = "rc";

    /* Translate user args: -o <X> -> -fo <X>, -o<X> -> -fo<X>.
     * -i <file>/-i<file> is GNU windres's input file, but resinator's -i means
     * include-dir; capture it and re-emit as a positional arg after all
     * options (resinator requires positional input). Rest unchanged. */
    const char *captured_input = NULL;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];

        if (strcmp(arg, "-o") == 0) {
            /* Two-arg form: -o followed by separate output path */
            new_argv[ni++] = "-fo";
            if (i + 1 < argc) {
                new_argv[ni++] = argv[++i];
            }
        } else if (strncmp(arg, "-o", 2) == 0 && arg[2] != '\0') {
            /* Concatenated form: -o<path> (no space) */
            size_t rest_len = strlen(arg) - 2;  /* length after "-o" */
            char *translated = malloc(3 + rest_len + 1);  /* "-fo" + rest + NUL */
            if (!translated) {
                fprintf(stderr, "ERROR: zig-windres: malloc failed\n");
                free(new_argv);
                return 1;
            }
            strcpy(translated, "-fo");
            strcat(translated, arg + 2);
            new_argv[ni++] = translated;
        } else if (strcmp(arg, "-i") == 0) {
            /* Two-arg form: capture, or forward unchanged if nothing follows */
            if (i + 1 < argc) {
                captured_input = argv[++i];
            } else {
                new_argv[ni++] = arg;
            }
        } else if (strncmp(arg, "-i", 2) == 0 && arg[2] != '\0') {
            /* Concatenated form: -i<file> (no space) */
            captured_input = arg + 2;
        } else {
            new_argv[ni++] = arg;
        }
    }

    if (captured_input)
        new_argv[ni++] = captured_input;

    new_argv[ni] = NULL;

    restore_msys2_system32_path();

    /* Execute resinator */
    int ret = zig_spawn_wait(zig_path, (const char *const *)new_argv);

    if (ret == -1) {
        fprintf(stderr, "ERROR: zig-windres: failed to exec %s: %s\n",
                zig_path, strerror(errno));
        free(new_argv);
        return 1;
    }
    free(new_argv);
    return ret;
}
