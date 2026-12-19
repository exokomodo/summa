#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#define SUMMA_TEST_IMPLEMENTATION
#include <daybreak/db_codegen.h>
#include <daybreak/db_lexer.h>
#include <daybreak/db_parser.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

typedef char* DbOwnedStr;

#define SCOPED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(DbOwnedStr, var, init, free)

static void free_tokens(DbTokenList toks) {
    db_token_list_free(&toks);
}

#define SCOPED_TOKENS(var, init) SUMMA_TEST_SCOPED_VALUE(DbTokenList, var, init, free_tokens)

static const char* test_tmpdir(void) {
    const char* t = getenv("TEST_TMPDIR");
    return (t && t[0]) ? t : "/tmp";
}

static bool write_text_file(const char* path, const char* content, size_t len) {
    FILE* f = fopen(path, "wb");
    if (!f)
        return false;
    size_t n  = fwrite(content, 1u, len, f);
    int    rc = fclose(f);
    return n == len && rc == 0;
}

static bool file_exists_exec(const char* path) {
    struct stat st = {0};
    return path && path[0] && stat(path, &st) == 0 && S_ISREG(st.st_mode) && access(path, X_OK) == 0;
}

static bool find_cc_exe(char* out, size_t cap) {
    static const char* const CANDIDATES[] = {"/usr/bin/cc", "/usr/bin/clang", "/usr/bin/gcc", "cc", "clang", "gcc"};
    for (size_t i = 0; i < sizeof(CANDIDATES) / sizeof(CANDIDATES[0]); ++i) {
        if (CANDIDATES[i][0] == '/') {
            if (file_exists_exec(CANDIDATES[i])) {
                snprintf(out, cap, "%s", CANDIDATES[i]);
                return true;
            }
        } else {
            const char* path_env = getenv("PATH");
            if (!path_env)
                continue;
            const char* p = path_env;
            while (*p) {
                const char* colon = strchr(p, ':');
                size_t      dlen  = colon ? (size_t)(colon - p) : strlen(p);
                if (dlen > 0 && dlen + strlen(CANDIDATES[i]) + 2u < cap) {
                    char cand[1024];
                    if (dlen + strlen(CANDIDATES[i]) + 2u < sizeof(cand)) {
                        memcpy(cand, p, dlen);
                        cand[dlen] = '/';
                        snprintf(cand + dlen + 1u, sizeof(cand) - dlen - 1u, "%s", CANDIDATES[i]);
                        if (file_exists_exec(cand)) {
                            size_t clen = strlen(cand);
                            if (clen < cap) {
                                memcpy(out, cand, clen + 1u);
                                return true;
                            }
                        }
                    }
                }
                if (!colon)
                    break;
                p = colon + 1;
            }
        }
    }
    return false;
}

static bool run_argv_ok(const char* const* argv) {
    pid_t pid = fork();
    if (pid < 0)
        return false;
    if (pid == 0) {
        execvp(argv[0], (char* const*)argv);
        _exit(127);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) != pid)
        return false;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

static void test_lexer_tokens_and_comments(void) {
    static const char* SRC      = "#!/usr/bin/env daybreak\n"
                                  "? leading comment\n"
                                  "fun add2 (x: int y: int) int do\n"
                                  "  let s: ccstring <- \"ok\"\n"
                                  "  (add x y)\n"
                                  "end\n";
    DbTokenList        toks     = {0};
    char               err[256] = {0};
    SUMMA_TEST_ASSERT(db_lex(SRC, &toks, err, sizeof(err)));
    SCOPED_TOKENS(scoped_toks, toks) {
        SUMMA_TEST_ASSERT(scoped_toks.count > 10u);
        SUMMA_TEST_ASSERT_EQ(DB_TOK_KW_FUN, scoped_toks.tokens[0].kind);
        SUMMA_TEST_ASSERT_EQ(DB_TOK_EOF, scoped_toks.tokens[scoped_toks.count - 1u].kind);
    }
}

static void test_parser_diagnostics_and_cleanup(void) {
    DbProgram prog     = {0};
    char      err[256] = {0};
    SUMMA_TEST_ASSERT(!db_parse_cstr("fun broken (x: int do 0 end", &prog, err, sizeof(err)));
    SUMMA_TEST_ASSERT(err[0] != '\0');

    DbTokenList toks = {0};
    SUMMA_TEST_ASSERT(!db_lex("let s <- \"unterminated", &toks, err, sizeof(err)));
    SUMMA_TEST_ASSERT(strstr(err, "unterminated") != nullptr);
}

static void test_codegen_struct_enum_and_match(void) {
    static const char* SRC = "type Color enum is Red Green Blue end\n"
                             "type Pair struct is a: int b: int end\n"
                             "fun pick (c: Color) int do\n"
                             "  match\n"
                             "    (eq c #Color.Red) => 10\n"
                             "    (default) => 20\n"
                             "  end\n"
                             "end\n"
                             "fun main () int do\n"
                             "  let p <- {Pair a <- 1 b <- 2}\n"
                             "  (add p.a (pick #Color.Red))\n"
                             "end\n";

    char*  c_out    = nullptr;
    size_t c_len    = 0;
    char   err[256] = {0};
    SUMMA_TEST_ASSERT(db_compile_cstr_to_cstr(SRC, ".", nullptr, 0, &c_out, &c_len, err, sizeof(err)));
    SCOPED_STR(owned_c, c_out) {
        SUMMA_TEST_ASSERT(owned_c != nullptr && c_len > 0);
        SUMMA_TEST_ASSERT(strstr(owned_c, "Color_Red") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_c, "typedef struct Pair Pair;") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_c, "if ((c) == (Color_Red))") != nullptr);
    }
}

static void test_import_resolution_euler(void) {
    const char* dirs[]   = {"daybreak/examples"};
    char*       c_out    = nullptr;
    size_t      c_len    = 0;
    char        err[256] = {0};
    SUMMA_TEST_ASSERT(
        db_compile_file_to_cstr("daybreak/examples/euler/001.day", dirs, 1u, &c_out, &c_len, err, sizeof(err)));
    SCOPED_STR(owned_c, c_out) {
        SUMMA_TEST_ASSERT(strstr(owned_c, "partial_sum") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_c, "233168") != nullptr);
    }
}

static void test_debug_line_directives_multi_module(void) {
    const char*      dirs[]   = {"daybreak/examples"};
    DbCompileOptions opts     = {.emit_line_directives = true};
    char*            c_out    = nullptr;
    size_t           c_len    = 0;
    char*            map_json = nullptr;
    size_t           map_len  = 0;
    char             err[256] = {0};

    SUMMA_TEST_ASSERT(db_compile_file_to_cstr_ex(
        "daybreak/examples/euler/001.day", dirs, 1u, &opts, &c_out, &c_len, &map_json, &map_len, err, sizeof(err)));
    SCOPED_STR(owned_c, c_out)
    SCOPED_STR(owned_map, map_json) {
        SUMMA_TEST_ASSERT(owned_c != nullptr && c_len > 0);
        SUMMA_TEST_ASSERT(owned_map != nullptr && map_len > 0);

        /* Must never leak <memory> when compiling from a real file */
        SUMMA_TEST_ASSERT(strstr(owned_c, "<memory>") == nullptr);

        /* Must emit #line directives for both entry 001.day and imported helpers.day */
        const char* inc_rt = strstr(owned_c, "#include <daybreak/db_runtime.h>");
        SUMMA_TEST_ASSERT(inc_rt != nullptr);
        const char* first_line_dir = strstr(owned_c, "#line ");
        SUMMA_TEST_ASSERT(first_line_dir != nullptr);
        SUMMA_TEST_ASSERT(first_line_dir > inc_rt);

        SUMMA_TEST_ASSERT(strstr(owned_c, "001.day\"") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_c, "helpers.day\"") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_c, "#line 3 \"") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_c, "#line 8 \"") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_c, "#line 23 \"") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_c, "#line 24 \"") != nullptr);

        /* Verify .daymap.json contents */
        SUMMA_TEST_ASSERT(strstr(owned_map, "\"version\": 1") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_map, "\"modules\":") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_map, "001.day") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_map, "helpers.day") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_map, "\"name\": \"_problem001\"") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_map, "\"name\": \"main\"") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_map, "\"name\": \"partial_sum\"") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_map, "\"name\": \"welcome\"") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_map, "\"name\": \"check_solution\"") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_map, "\"synthetic_prefixes\": [\"db_match_\", \"_db_\", \"__db_\"]") !=
                          nullptr);
    }
}

static void test_debug_map_enums_structs_and_match(void) {
    const char*      dirs[]   = {"daybreak/examples"};
    DbCompileOptions opts     = {.emit_line_directives = true};
    char             err[256] = {0};

    /* Enums with explicit and implicit values */
    char*  enum_c   = nullptr;
    size_t enum_cl  = 0;
    char*  enum_map = nullptr;
    size_t enum_ml  = 0;
    SUMMA_TEST_ASSERT(db_compile_file_to_cstr_ex(
        "daybreak/examples/enum.day", dirs, 1u, &opts, &enum_c, &enum_cl, &enum_map, &enum_ml, err, sizeof(err)));
    SCOPED_STR(owned_enum_c, enum_c)
    SCOPED_STR(owned_enum_map, enum_map) {
        SUMMA_TEST_ASSERT(owned_enum_c != nullptr && strstr(owned_enum_c, "enum.day\"") != nullptr);
        SUMMA_TEST_ASSERT(owned_enum_map != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_enum_map, "{\"name\": \"None\", \"c_name\": \"Option_None\", \"value\": 0}") !=
                          nullptr);
        SUMMA_TEST_ASSERT(
            strstr(owned_enum_map, "{\"name\": \"Some\", \"c_name\": \"Option_Some\", \"value\": 100}") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_enum_map, "{\"name\": \"Red\", \"c_name\": \"Color_Red\", \"value\": 0}") !=
                          nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_enum_map, "{\"name\": \"Green\", \"c_name\": \"Color_Green\", \"value\": 1}") !=
                          nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_enum_map, "{\"name\": \"Blue\", \"c_name\": \"Color_Blue\", \"value\": 2}") !=
                          nullptr);
    }

    /* Structs & unions */
    char*  types_c   = nullptr;
    size_t types_cl  = 0;
    char*  types_map = nullptr;
    size_t types_ml  = 0;
    SUMMA_TEST_ASSERT(db_compile_file_to_cstr_ex(
        "daybreak/examples/types.day", dirs, 1u, &opts, &types_c, &types_cl, &types_map, &types_ml, err, sizeof(err)));
    SCOPED_STR(owned_types_c, types_c)
    SCOPED_STR(owned_types_map, types_map) {
        SUMMA_TEST_ASSERT(owned_types_c != nullptr && strstr(owned_types_c, "types.day\"") != nullptr);
        SUMMA_TEST_ASSERT(owned_types_map != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_types_map, "\"name\": \"Foo\"") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_types_map, "\"name\": \"Bar\"") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_types_map, "\"name\": \"Baz\"") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_types_map, "\"kind\": \"union\"") != nullptr);
    }

    /* Match arms carry their own .day line numbers */
    char*  match_c   = nullptr;
    size_t match_cl  = 0;
    char*  match_map = nullptr;
    size_t match_ml  = 0;
    SUMMA_TEST_ASSERT(db_compile_file_to_cstr_ex(
        "daybreak/examples/match.day", dirs, 1u, &opts, &match_c, &match_cl, &match_map, &match_ml, err, sizeof(err)));
    SCOPED_STR(owned_match_c, match_c)
    SCOPED_STR(owned_match_map, match_map) {
        SUMMA_TEST_ASSERT(owned_match_c != nullptr);
        SUMMA_TEST_ASSERT(owned_match_map != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_match_c, "#line 3 \"") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_match_c, "#line 7 \"") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_match_c, "#line 8 \"") != nullptr);
        SUMMA_TEST_ASSERT(strstr(owned_match_c, "#line 19 \"") != nullptr);
    }
}

static void test_debug_emitted_c_compiles_and_runs_pedantic(void) {
    char cc_exe[512] = {0};
    if (!find_cc_exe(cc_exe, sizeof(cc_exe))) {
        printf("    (skip: no host C compiler available)\n");
        return;
    }

    const char*      dirs[]   = {"daybreak/examples"};
    DbCompileOptions opts     = {.emit_line_directives = true};
    char*            c_out    = nullptr;
    size_t           c_len    = 0;
    char             err[256] = {0};
    SUMMA_TEST_ASSERT(db_compile_file_to_cstr_ex(
        "daybreak/examples/euler/001.day", dirs, 1u, &opts, &c_out, &c_len, nullptr, nullptr, err, sizeof(err)));

    char c_path[512];
    char bin_path[512];
    snprintf(c_path, sizeof(c_path), "%.420s/daybreak_dbg_%ld.c", test_tmpdir(), (long)getpid());
    snprintf(bin_path, sizeof(bin_path), "%.420s/daybreak_dbg_%ld", test_tmpdir(), (long)getpid());

    SCOPED_STR(owned_c, c_out) {
        SUMMA_TEST_ASSERT(write_text_file(c_path, owned_c, c_len));
        const char* const compile_argv[] = {
            cc_exe,
            "-std=c2x",
            "-Wall",
            "-Wextra",
            "-Wpedantic",
            "-Werror",
            "-g",
            "-O0",
            "-Idaybreak/include",
            "-Iinclude",
            "-o",
            bin_path,
            c_path,
            "-lm",
            nullptr,
        };
        SUMMA_TEST_ASSERT(run_argv_ok(compile_argv));
        const char* const run_argv[] = {bin_path, nullptr};
        SUMMA_TEST_ASSERT(run_argv_ok(run_argv));
    }

    unlink(c_path);
    unlink(bin_path);
    char dsym[520];
    snprintf(dsym, sizeof(dsym), "%s.dSYM", bin_path);
    const char* const rm_argv[] = {"rm", "-rf", dsym, nullptr};
    (void)run_argv_ok(rm_argv);
}

int main(int argc, char** argv) {
    summa_test_begin("daybreak_test", argc, argv);
    SUMMA_TEST_RUN(test_lexer_tokens_and_comments);
    SUMMA_TEST_RUN(test_parser_diagnostics_and_cleanup);
    SUMMA_TEST_RUN(test_codegen_struct_enum_and_match);
    SUMMA_TEST_RUN(test_import_resolution_euler);
    SUMMA_TEST_RUN(test_debug_line_directives_multi_module);
    SUMMA_TEST_RUN(test_debug_map_enums_structs_and_match);
    SUMMA_TEST_RUN(test_debug_emitted_c_compiles_and_runs_pedantic);
    return summa_test_end();
}
