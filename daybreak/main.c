#include <daybreak/db_codegen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(void) {
    printf("Usage:\n");
    printf("  daybreak emit <file.day> [-o out.c] [-I dir ...]\n");
    printf("  daybreak check <file.day> [-I dir ...]\n");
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

    const char* input_path  = nullptr;
    const char* output_path = nullptr;
    const char* search_dirs[32];
    size_t      search_count = 0;

    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            output_path = argv[++i];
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
    char   err[256] = {0};
    if (!db_compile_file_to_cstr(input_path, search_dirs, search_count, &c_src, &c_len, err, sizeof(err))) {
        fprintf(stderr, "daybreak error: %s\n", err[0] ? err : "compilation failed");
        return 1;
    }

    if (is_check) {
        free(c_src);
        return 0;
    }

    if (output_path) {
        FILE* f = fopen(output_path, "wb");
        if (!f) {
            fprintf(stderr, "Failed to open output file: %s\n", output_path);
            free(c_src);
            return 1;
        }
        size_t written = fwrite(c_src, 1, c_len, f);
        int    rc      = fclose(f);
        free(c_src);
        return (written == c_len && rc == 0) ? 0 : 1;
    }

    fwrite(c_src, 1, c_len, stdout);
    free(c_src);
    return 0;
}
