#include <daybreak/db_codegen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(void) {
    printf("Usage:\n");
    printf("  daybreak emit <file.day> [-o out.c] [-I dir ...] [-g|--debug] [--debug-map out.daymap.json]\n");
    printf("  daybreak check <file.day> [-I dir ...]\n");
}

static bool write_file_all(const char* path, const char* data, size_t len) {
    FILE* f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "Failed to open output file: %s\n", path);
        return false;
    }
    size_t written = fwrite(data, 1, len, f);
    int    rc      = fclose(f);
    return written == len && rc == 0;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        print_usage();
        return 1;
    }
    const char* cmd      = argv[1];
    bool        is_emit  = (strcmp(cmd, "emit") == 0);
    bool        is_check = (strcmp(cmd, "check") == 0);
    if (!is_emit && !is_check) {
        print_usage();
        return 1;
    }

    const char*      input_path     = nullptr;
    const char*      output_path    = nullptr;
    const char*      debug_map_path = nullptr;
    DbCompileOptions opts           = {0};
    const char*      search_dirs[32];
    size_t           search_count = 0;

    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            output_path = argv[++i];
        } else if (strcmp(argv[i], "-g") == 0 || strcmp(argv[i], "--debug") == 0) {
            opts.emit_line_directives = true;
        } else if (strcmp(argv[i], "--debug-map") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "Missing argument for --debug-map\n");
                return 1;
            }
            debug_map_path = argv[++i];
        } else if (strcmp(argv[i], "-I") == 0 && i + 1 < argc) {
            if (search_count < 32u)
                search_dirs[search_count++] = argv[++i];
        } else if (strncmp(argv[i], "-I", 2) == 0 && argv[i][2]) {
            if (search_count < 32u)
                search_dirs[search_count++] = argv[i] + 2;
        } else if (!input_path && argv[i][0] != '-') {
            input_path = argv[i];
        } else {
            fprintf(stderr, "Unknown argument: %s\n", argv[i]);
            return 1;
        }
    }
    if (!input_path) {
        print_usage();
        return 1;
    }

    char*  c_src    = nullptr;
    size_t c_len    = 0;
    char*  map_json = nullptr;
    size_t map_len  = 0;
    char   err[256] = {0};
    if (!db_compile_file_to_cstr_ex(input_path,
                                    search_dirs,
                                    search_count,
                                    &opts,
                                    &c_src,
                                    &c_len,
                                    debug_map_path ? &map_json : nullptr,
                                    debug_map_path ? &map_len : nullptr,
                                    err,
                                    sizeof(err))) {
        fprintf(stderr, "daybreak error: %s\n", err[0] ? err : "compilation failed");
        free(c_src);
        free(map_json);
        return 1;
    }

    if (is_check) {
        free(c_src);
        free(map_json);
        return 0;
    }

    int exit_code = 0;
    if (debug_map_path) {
        if (!write_file_all(debug_map_path, map_json ? map_json : "", map_len)) {
            exit_code = 1;
        }
    }
    if (exit_code == 0) {
        if (output_path) {
            if (!write_file_all(output_path, c_src, c_len)) {
                exit_code = 1;
            }
        } else {
            if (fwrite(c_src, 1, c_len, stdout) != c_len) {
                exit_code = 1;
            }
        }
    }

    free(c_src);
    free(map_json);
    return exit_code;
}
