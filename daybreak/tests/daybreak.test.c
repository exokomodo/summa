#define SUMMA_TEST_IMPLEMENTATION
#include <daybreak/db_codegen.h>
#include <daybreak/db_lexer.h>
#include <daybreak/db_parser.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>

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
    SUMMA_TEST_ASSERT(toks.count > 10u);
    SUMMA_TEST_ASSERT_EQ(DB_TOK_KW_FUN, toks.tokens[0].kind);
    SUMMA_TEST_ASSERT_EQ(DB_TOK_EOF, toks.tokens[toks.count - 1u].kind);
    db_token_list_free(&toks);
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
    SUMMA_TEST_ASSERT(c_out != nullptr && c_len > 0);
    SUMMA_TEST_ASSERT(strstr(c_out, "Color_Red") != nullptr);
    SUMMA_TEST_ASSERT(strstr(c_out, "typedef struct Pair Pair;") != nullptr);
    SUMMA_TEST_ASSERT(strstr(c_out, "if ((c) == (Color_Red))") != nullptr);
    free(c_out);
}

static void test_import_resolution_euler(void) {
    const char* dirs[]   = {"daybreak/examples"};
    char*       c_out    = nullptr;
    size_t      c_len    = 0;
    char        err[256] = {0};
    SUMMA_TEST_ASSERT(
        db_compile_file_to_cstr("daybreak/examples/euler/001.day", dirs, 1u, &c_out, &c_len, err, sizeof(err)));
    SUMMA_TEST_ASSERT(strstr(c_out, "partial_sum") != nullptr);
    SUMMA_TEST_ASSERT(strstr(c_out, "233168") != nullptr);
    free(c_out);
}

int main(int argc, char** argv) {
    summa_test_begin("daybreak_test", argc, argv);
    SUMMA_TEST_RUN(test_lexer_tokens_and_comments);
    SUMMA_TEST_RUN(test_parser_diagnostics_and_cleanup);
    SUMMA_TEST_RUN(test_codegen_struct_enum_and_match);
    SUMMA_TEST_RUN(test_import_resolution_euler);
    return summa_test_end();
}
