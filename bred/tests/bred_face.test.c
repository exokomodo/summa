/* Faces, text properties, overlays, and highlighters defined in Scheme. */

#include <bred/bred_editor.h>
#include <bred/bred_extension.h>
#include <bred/bred_face.h>
#include <bred/bred_highlight.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

typedef struct {
    KmEngine   eng;
    BredEditor ed;
} Env;

typedef Env* EnvPtr;

static void env_free(EnvPtr env) {
    if (!env)
        return;
    bred_editor_free(&env->ed);
    km_engine_free(&env->eng);
    free(env);
}

static EnvPtr env_make(void) {
    EnvPtr                env  = calloc(1u, sizeof(*env));
    const BredInitOptions opts = {.no_init = true};
    if (!env || !km_engine_init(&env->eng, 800u, 600u, 1u) ||
        !bred_editor_init_with_options(&env->ed, &env->eng, &opts)) {
        fprintf(stderr, "cannot set up an editor\n");
        exit(1);
    }
    return env;
}

#define SCOPED_ENV(var) SUMMA_TEST_SCOPED_VALUE(EnvPtr, var, env_make(), env_free)

typedef char* OwnedStr;

static void free_str(OwnedStr s) {
    free(s);
}

typedef KmDrawList* DrawListPtr;

static void draw_free(DrawListPtr dl) {
    km_draw_free(dl);
    free(dl);
}

/* What the editor draws now. */
static DrawListPtr draw_frame(Env* env) {
    DrawListPtr dl = calloc(1u, sizeof(*dl));
    if (!dl)
        exit(1);
    km_draw_init(dl);
    bred_editor_render_to_list(&env->ed, &env->eng, dl, (KmRect){0.0f, 0.0f, 800.0f, 600.0f});
    return dl;
}

#define SCOPED_FRAME(var, env) SUMMA_TEST_SCOPED_VALUE(DrawListPtr, var, draw_frame(env), draw_free)

static bool eval_is(Env* env, const char* expr, const char* expected) {
    char       out[512] = {0};
    const bool ok       = bred_editor_eval_cstr(&env->ed, expr, out, sizeof(out)) && strcmp(out, expected) == 0;
    if (!ok)
        fprintf(stderr, "eval_is: %s\n  expected %s\n  got      %s\n", expr, expected, out);
    return ok;
}

static bool eval_fails(Env* env, const char* expr, const char* needle) {
    char       out[256] = {0};
    const bool ok       = !bred_editor_eval_cstr(&env->ed, expr, out, sizeof(out)) && strstr(out, needle) != nullptr;
    if (!ok)
        fprintf(stderr, "eval_fails: %s\n  expected an error with %s\n  got %s\n", expr, needle, out);
    return ok;
}

static BredBuffer* active(Env* env) {
    return bred_editor_active_buffer(&env->ed);
}

/* The first text command that is exactly `text`, or null. */
static const KmDrawCmd* find_text(const KmDrawList* dl, const char* text) {
    for (size_t i = 0; i < dl->count; ++i) {
        const char* s = dl->cmds[i].kind == KM_CMD_TEXT ? km_draw_cmd_text_ptr(dl, &dl->cmds[i]) : nullptr;
        if (s && dl->cmds[i].as.text.len == strlen(text) && memcmp(s, text, strlen(text)) == 0)
            return &dl->cmds[i];
    }
    return nullptr;
}

static size_t count_text(const KmDrawList* dl, const char* text) {
    size_t n = 0;
    for (size_t i = 0; i < dl->count; ++i) {
        const char* s = dl->cmds[i].kind == KM_CMD_TEXT ? km_draw_cmd_text_ptr(dl, &dl->cmds[i]) : nullptr;
        n += s && dl->cmds[i].as.text.len == strlen(text) && memcmp(s, text, strlen(text)) == 0;
    }
    return n;
}

static bool same_color(KmColor a, KmColor b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static bool text_has_color(const KmDrawList* dl, const char* text, KmColor color) {
    const KmDrawCmd* cmd = find_text(dl, text);
    return cmd && same_color(cmd->color, color);
}

static bool has_rect_colored(const KmDrawList* dl, KmColor color) {
    for (size_t i = 0; i < dl->count; ++i) {
        if (dl->cmds[i].kind == KM_CMD_RECT && same_color(dl->cmds[i].color, color))
            return true;
    }
    return false;
}

/* The highlighting of a line as one letter per byte: the first letter of the face, '.' for default. */
static const char* faces_of(Env* env, size_t line) {
    static char         out[256];
    BredBuffer*         buf   = active(env);
    const BredSpanList* spans = bred_syntax_cache_get_line(buf, line);
    memset(out, 0, sizeof(out));
    memset(out, '?', buf->lines[line].len);
    for (size_t i = 0; spans && i < spans->count; ++i) {
        const char* name = bred_face_name(&env->ed.faces, spans->items[i].kind);
        for (size_t c = 0; c < spans->items[i].len; ++c)
            out[spans->items[i].start + c] = strcmp(name, "default") == 0 ? '.' : name[0];
    }
    return out;
}

/* ── Faces ─── */

static void test_faces_define_inherit_and_draw(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval_is(env,
                                  "(begin (bred/define-face! 'my-base #:fg '(1 2 3) #:underline #t)"
                                  " (bred/define-face! \"my-head\" #:bg \"#0a0b0c\" #:bold #t #:inherit 'my-base)"
                                  " (bred/define-face! 'my-loud #:inherit 'my-head #:bold #f #:fg \"red\")"
                                  " (bred/set-buffer-text! \"head loud rest\")"
                                  " (bred/put-text-property! 1 0 1 4 'face 'my-head)"
                                  " (bred/put-text-property! 1 5 1 9 'face \"my-loud\"))",
                                  "#t"));
        SCOPED_FRAME(dl, env) {
            SUMMA_TEST_ASSERT(text_has_color(dl, "head", km_color_rgb(1, 2, 3)));
            SUMMA_TEST_ASSERT(count_text(dl, "head") == 2u); /* bold draws twice */
            SUMMA_TEST_ASSERT(text_has_color(dl, "loud", km_color_rgb(255, 0, 0)));
            SUMMA_TEST_ASSERT(count_text(dl, "loud") == 1u);
            SUMMA_TEST_ASSERT(has_rect_colored(dl, km_color_rgb(10, 11, 12)));
            SUMMA_TEST_ASSERT(has_rect_colored(dl, km_color_rgb(1, 2, 3))); /* the underline */
        }
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/define-face! 'x #:fg \"no-such-color\")", "#:fg"));
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/define-face! 'x #:fg '(1 2))", "#:fg"));
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/define-face! 'x #:bold 1)", "#:bold"));
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/define-face! 'x #:inherit 'nope)", "nope"));
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/define-face! 'my-base #:inherit 'my-loud)", "itself"));
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/define-face! \"\")", "name"));
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/put-text-property! 1 0 1 4 'face 'nope)", "nope"));
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/put-text-property! 1 0 1 4 'face 7)", "face"));
    }
}

static void test_faces_italic_draws_slanted(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval_is(env,
                                  "(begin (bred/define-face! 'slant #:italic #t) (bred/set-buffer-text! \"lean\")"
                                  " (bred/put-text-property! 1 0 1 4 'face 'slant))",
                                  "#t"));
        SCOPED_FRAME(dl, env) {
            float  lo = 1e9f;
            float  hi = -1e9f;
            size_t n  = 0;
            for (size_t i = 0; i < dl->count; ++i) {
                const char* s = dl->cmds[i].kind == KM_CMD_TEXT ? km_draw_cmd_text_ptr(dl, &dl->cmds[i]) : nullptr;
                if (!s || dl->cmds[i].as.text.len != 4u || memcmp(s, "lean", 4u) != 0)
                    continue;
                lo = dl->cmds[i].as.text.x < lo ? dl->cmds[i].as.text.x : lo;
                hi = dl->cmds[i].as.text.x > hi ? dl->cmds[i].as.text.x : hi;
                n++;
            }
            SUMMA_TEST_ASSERT(n > 1u && hi > lo);
        }
    }
}

static void test_faces_follow_the_theme(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(
            eval_is(env,
                    "(begin (bred/define-face! 'slotted #:fg \"accent\")"
                    " (bred/set-buffer-text! \"(if word)\") (bred/set-buffer-mode! \"Scheme\")"
                    " (bred/put-text-property! 1 4 1 8 'face 'slotted)"
                    " (bred/set-theme-color! \"accent\" 9 8 7) (bred/set-theme-color! \"keyword-fg\" 6 5 4))",
                    "#t"));
        SCOPED_FRAME(dl, env) {
            SUMMA_TEST_ASSERT(text_has_color(dl, "word", km_color_rgb(9, 8, 7)));
            SUMMA_TEST_ASSERT(text_has_color(dl, "if", km_color_rgb(6, 5, 4)));
        }
        /* A theme restyles faces, built-in ones included, whatever their definition says later. */
        SUMMA_TEST_ASSERT(eval_is(env,
                                  "(begin (bred/set-theme-face! 'keyword #:fg '(30 31 32) #:theme 'dark)"
                                  " (bred/set-theme-face! 'slotted #:fg '(40 41 42) #:theme 'light)"
                                  " (bred/define-face! 'keyword #:fg '(1 1 1) #:underline #t))",
                                  "#t"));
        SCOPED_FRAME(dl, env) {
            SUMMA_TEST_ASSERT(text_has_color(dl, "if", km_color_rgb(30, 31, 32)));
            SUMMA_TEST_ASSERT(text_has_color(dl, "word", km_color_rgb(9, 8, 7)));
        }
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/theme-toggle!)", "\"light\""));
        SCOPED_FRAME(dl, env) {
            SUMMA_TEST_ASSERT(text_has_color(dl, "if", km_color_rgb(1, 1, 1)));
            SUMMA_TEST_ASSERT(text_has_color(dl, "word", km_color_rgb(40, 41, 42)));
        }
        SUMMA_TEST_ASSERT(eval_is(env, "(begin (bred/theme-toggle!) (bred/reset-theme-colors!))", "#t"));
        SCOPED_FRAME(dl, env) {
            SUMMA_TEST_ASSERT(text_has_color(dl, "if", km_color_rgb(1, 1, 1)));
            SUMMA_TEST_ASSERT(text_has_color(dl, "word", bred_theme_default(true).accent));
        }
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/set-theme-face! 'nope #:fg \"red\")", "nope"));
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/set-theme-face! 'keyword #:theme 'blue)", "#:theme"));
    }
}

/* ── Text properties ─── */

static void test_properties_get_put_remove(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/set-buffer-text! \"abcdef\\nghi\\njkl\")", "#t"));
        SUMMA_TEST_ASSERT(eval_is(env,
                                  "(begin (define v (list 1 (vector 'a \"b\"))) (define (at l c) "
                                  "(bred/get-text-property l c 'tag))"
                                  " (bred/put-text-property! 1 4 3 1 'tag v))",
                                  "#t"));
        SUMMA_TEST_ASSERT(eval_is(env,
                                  "(list (at 1 3) (eq? v (at 1 4)) (eq? v (at 1 6)) (eq? v (at 2 0)) (eq? v (at 2 3))"
                                  " (eq? v (at 3 0)) (at 3 1))",
                                  "(#f #t #t #t #t #t #f)"));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/get-text-property 1 0 'tag 'none)", "none"));
        /* The latest value replaces the old one in its range only. */
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/put-text-property! 2 1 2 2 'tag 'mid)", "#t"));
        SUMMA_TEST_ASSERT(eval_is(env, "(list (eq? v (at 2 0)) (at 2 1) (eq? v (at 2 2)))", "(#t mid #t)"));
        SUMMA_TEST_ASSERT(eval_is(env,
                                  "(begin (bred/put-text-property! 2 0 2 3 'other 5)"
                                  " (bred/remove-text-properties! 2 0 2 2 'tag)"
                                  " (list (at 2 1) (eq? v (at 2 2)) (bred/get-text-property 2 1 'other)))",
                                  "(#f #t 5)"));
        SUMMA_TEST_ASSERT(eval_is(env,
                                  "(begin (bred/remove-text-properties! 1 0 3 3)"
                                  " (list (at 1 5) (at 2 2) (at 3 0) (bred/get-text-property 2 1 'other)))",
                                  "(#f #f #f #f)"));
        /* #f is the same as no property. */
        SUMMA_TEST_ASSERT(
            eval_is(env,
                    "(begin (bred/put-text-property! 1 0 1 3 'tag 1) (bred/put-text-property! 1 0 1 2 'tag #f)"
                    " (list (at 1 0) (at 1 2)))",
                    "(#f 1)"));
        SUMMA_TEST_ASSERT(eval_is(env, "(begin (bred/set-buffer-text! \"abcdef\") (at 1 2))", "#f"));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/buffer-text)", "\"abcdef\""));
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/put-text-property! 1 0 1 'tag 3)", "expects"));
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/put-text-property! 0 0 1 2 'tag 3)", "position"));
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/get-text-property 9 0 'tag)", "position"));
    }
}

/* The columns of a line that carry 'tag, as one character per byte and one for the newline. */
static const char* tagged(const BredBuffer* buf, size_t line) {
    static char out[128];
    size_t      c = 0;
    for (; c <= buf->lines[line].len; ++c)
        out[c] = bred_buffer_property_at(buf, line, c, "tag") ? '#' : '-';
    out[c] = '\0';
    return out;
}

static void test_properties_follow_edits_and_undo(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/set-buffer-text! \"abcdef\\nghijkl\")", "#t"));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/put-text-property! 1 2 1 5 'tag 1)", "#t"));
        BredBuffer* buf = active(env);
        SUMMA_TEST_ASSERT_EQ_STR("--###--", tagged(buf, 0u));

        /* Text typed inside takes the property; text typed at either edge does not. */
        SUMMA_TEST_ASSERT(bred_buffer_replace_range(buf, 0u, 2u, 0u, 2u, "X", 1u, true));
        SUMMA_TEST_ASSERT_EQ_STR("---###--", tagged(buf, 0u));
        SUMMA_TEST_ASSERT(bred_buffer_replace_range(buf, 0u, 6u, 0u, 6u, "Y", 1u, true));
        SUMMA_TEST_ASSERT_EQ_STR("---###---", tagged(buf, 0u));
        SUMMA_TEST_ASSERT(bred_buffer_replace_range(buf, 0u, 4u, 0u, 4u, "1\n\n2", 4u, true));
        SUMMA_TEST_ASSERT_EQ(4u, buf->line_count);
        SUMMA_TEST_ASSERT_EQ_STR("---###", tagged(buf, 0u));
        SUMMA_TEST_ASSERT_EQ_STR("#", tagged(buf, 1u));
        SUMMA_TEST_ASSERT_EQ_STR("###---", tagged(buf, 2u));
        SUMMA_TEST_ASSERT_EQ_STR("-------", tagged(buf, 3u));
        /* The start of a line in the middle of the range counts as inside. */
        SUMMA_TEST_ASSERT(bred_buffer_replace_range(buf, 2u, 0u, 2u, 0u, "Z", 1u, true));
        SUMMA_TEST_ASSERT_EQ_STR("####---", tagged(buf, 2u));

        for (int i = 0; i < 4; ++i)
            SUMMA_TEST_ASSERT(bred_buffer_undo(buf));
        SUMMA_TEST_ASSERT_EQ_STR("abcdef", buf->lines[0].text);
        SUMMA_TEST_ASSERT_EQ_STR("--###--", tagged(buf, 0u));
        for (int i = 0; i < 4; ++i)
            SUMMA_TEST_ASSERT(bred_buffer_redo(buf));
        SUMMA_TEST_ASSERT_EQ_STR("---###", tagged(buf, 0u));
        SUMMA_TEST_ASSERT_EQ_STR("####---", tagged(buf, 2u));
        for (int i = 0; i < 4; ++i)
            SUMMA_TEST_ASSERT(bred_buffer_undo(buf));

        /* Deleting a range across lines and undoing it brings the properties back. */
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/put-text-property! 2 1 2 4 'tag \"two\")", "#t"));
        SUMMA_TEST_ASSERT(bred_buffer_delete_range(buf, 0u, 3u, 1u, 2u, true));
        SUMMA_TEST_ASSERT_EQ_STR("abcijkl", buf->lines[0].text);
        SUMMA_TEST_ASSERT_EQ_STR("--###---", tagged(buf, 0u));
        SUMMA_TEST_ASSERT(
            eval_is(env, "(list (bred/get-text-property 1 2 'tag) (bred/get-text-property 1 3 'tag))", "(1 \"two\")"));
        SUMMA_TEST_ASSERT(bred_buffer_undo(buf));
        SUMMA_TEST_ASSERT_EQ_STR("--###--", tagged(buf, 0u));
        SUMMA_TEST_ASSERT_EQ_STR("-###---", tagged(buf, 1u));
        SUMMA_TEST_ASSERT(
            eval_is(env, "(list (bred/get-text-property 1 4 'tag) (bred/get-text-property 2 1 'tag))", "(1 \"two\")"));

        /* Backspaces that merge into one undo step keep each character's properties. */
        buf->cursor_line = 0u;
        buf->cursor_col  = 6u;
        for (int i = 0; i < 5; ++i)
            SUMMA_TEST_ASSERT(bred_buffer_backspace(buf, true));
        SUMMA_TEST_ASSERT_EQ_STR("--", tagged(buf, 0u));
        SUMMA_TEST_ASSERT(bred_buffer_undo(buf));
        SUMMA_TEST_ASSERT_EQ_STR("abcdef", buf->lines[0].text);
        SUMMA_TEST_ASSERT_EQ_STR("--###--", tagged(buf, 0u));

        /* An inserted text's properties survive undo and redo of the insertion. */
        SUMMA_TEST_ASSERT(bred_buffer_replace_range(buf, 1u, 6u, 1u, 6u, "\nnew", 4u, true));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/put-text-property! 3 0 3 2 'tag 3)", "#t"));
        SUMMA_TEST_ASSERT(bred_buffer_undo(buf));
        SUMMA_TEST_ASSERT_EQ(2u, buf->line_count);
        SUMMA_TEST_ASSERT(bred_buffer_redo(buf));
        SUMMA_TEST_ASSERT_EQ_STR("##--", tagged(buf, 2u));
    }
}

/* Random edits against a model that keeps one flag per character; then everything is undone and redone. */
static void test_properties_random_edits(void) {
    SCOPED_ENV(env) {
        BredBuffer* buf  = active(env);
        unsigned    seed = 12345u;
        for (int round = 0; round < 20; ++round) {
            SUMMA_TEST_ASSERT(
                eval_is(env,
                        "(begin (bred/set-buffer-text! \"abc\\ndefgh\\n\\nij\\nklmnop\")"
                        " (bred/put-text-property! 1 1 2 2 'tag 1) (bred/put-text-property! 2 4 4 1 'tag 2)"
                        " (bred/put-text-property! 5 2 5 5 'tag 3))",
                        "#t"));
            char before[256] = {0};
            char after[256]  = {0};
            for (size_t l = 0; l < buf->line_count; ++l)
                strcat(before, tagged(buf, l));
            enum {
                EDITS = 30
            };
            for (int i = 0; i < EDITS; ++i) {
                char model[512] = {0};
                char expect[512];
                for (size_t l = 0; l < buf->line_count; ++l)
                    strcat(model, tagged(buf, l));
                size_t pos[2];
                size_t lines[2];
                size_t cols[2];
                for (int k = 0; k < 2; ++k) {
                    seed     = seed * 1103515245u + 12345u;
                    lines[k] = (seed >> 16u) % buf->line_count;
                    seed     = seed * 1103515245u + 12345u;
                    cols[k]  = (seed >> 16u) % (buf->lines[lines[k]].len + 1u);
                    pos[k]   = cols[k];
                    for (size_t l = 0; l < lines[k]; ++l)
                        pos[k] += buf->lines[l].len + 1u;
                }
                if (i % 2 == 0) {
                    const size_t a = pos[0] < pos[1] ? pos[0] : pos[1];
                    const size_t b = pos[0] < pos[1] ? pos[1] : pos[0];
                    snprintf(expect, sizeof(expect), "%.*s%s", (int)a, model, model + b);
                    bred_buffer_delete_range(buf, lines[0], cols[0], lines[1], cols[1], true);
                } else {
                    const char* text = (seed & 0x10000u) ? "x\ny" : "zz";
                    SUMMA_TEST_ASSERT(bred_buffer_replace_range(
                        buf, lines[0], cols[0], lines[0], cols[0], text, strlen(text), true));
                    /* Whether the new text is tagged depends on both neighbors having the same property. */
                    snprintf(expect,
                             sizeof(expect),
                             "%.*s%.*s%s",
                             (int)pos[0],
                             model,
                             (int)strlen(text),
                             "???",
                             model + pos[0]);
                }
                char got[512] = {0};
                for (size_t l = 0; l < buf->line_count; ++l)
                    strcat(got, tagged(buf, l));
                SUMMA_TEST_ASSERT_EQ(strlen(expect), strlen(got));
                for (size_t c = 0; expect[c] && got[c]; ++c)
                    SUMMA_TEST_ASSERT(expect[c] == '?' || expect[c] == got[c]);
            }
            for (size_t l = 0; l < buf->line_count; ++l)
                strcat(after, tagged(buf, l));
            while (bred_buffer_undo(buf)) {
            }
            char got[256] = {0};
            for (size_t l = 0; l < buf->line_count; ++l)
                strcat(got, tagged(buf, l));
            SUMMA_TEST_ASSERT_EQ_STR(before, got);
            while (bred_buffer_redo(buf)) {
            }
            got[0] = '\0';
            for (size_t l = 0; l < buf->line_count; ++l)
                strcat(got, tagged(buf, l));
            SUMMA_TEST_ASSERT_EQ_STR(after, got);
        }
    }
}

static void type_text(Env* env, const char* text) {
    KmInputState in = {0};
    in.text_len     = strlen(text);
    memcpy(in.text_input, text, in.text_len);
    bred_editor_update(&env->ed, &in);
}

static void test_read_only_property(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval_is(env,
                                  "(begin (bred/set-buffer-text! \"you> hi\\nbot> yo\\n\")"
                                  " (bred/put-text-property! 1 0 3 0 'read-only #t) (bred/set-point! 1 5))",
                                  "#t"));
        BredBuffer* buf = active(env);
        type_text(env, "x");
        SUMMA_TEST_ASSERT_EQ_STR("you> hi", buf->lines[0].text);
        SUMMA_TEST_ASSERT_EQ_STR("Text is read-only", env->ed.echo);
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/insert! \"x\")", "read-only"));
        SUMMA_TEST_ASSERT(!bred_buffer_backspace(buf, true));
        SUMMA_TEST_ASSERT(!bred_buffer_delete_char(buf, true));
        SUMMA_TEST_ASSERT(!bred_buffer_delete_range(buf, 1u, 6u, 2u, 0u, true));
        SUMMA_TEST_ASSERT(!bred_buffer_replace_range(buf, 1u, 6u, 2u, 0u, "z", 1u, true));
        SUMMA_TEST_ASSERT(!bred_buffer_replace_range(buf, 1u, 0u, 1u, 0u, "z", 1u, true)); /* between two lines */
        SUMMA_TEST_ASSERT(bred_buffer_kill_line(buf, true) == nullptr);

        /* The edges take text, and that text can be edited and undone. */
        SUMMA_TEST_ASSERT(eval_is(env, "(begin (bred/set-point! 3 0) (bred/insert! \"ok\"))", "#t"));
        SUMMA_TEST_ASSERT(eval_is(env, "(begin (bred/set-point! 1 0) (bred/insert! \"top \"))", "#t"));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/buffer-text)", "\"top you> hi\nbot> yo\nok\""));
        SUMMA_TEST_ASSERT(bred_buffer_undo(buf));
        SUMMA_TEST_ASSERT(bred_buffer_undo(buf));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/buffer-text)", "\"you> hi\nbot> yo\n\""));

        /* Undo cannot remove text that became read-only, and a refused group leaves nothing half done. */
        SUMMA_TEST_ASSERT(eval_is(env, "(begin (bred/set-buffer-text! \"one two\") (bred/set-point! 1 0))", "#t"));
        bred_buffer_undo_begin_group(buf);
        SUMMA_TEST_ASSERT(bred_buffer_insert_text(buf, "A", 1u, true));
        SUMMA_TEST_ASSERT(bred_buffer_replace_range(buf, 0u, 5u, 0u, 8u, "B", 1u, true));
        bred_buffer_undo_end_group(buf);
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/buffer-text)", "\"Aone B\""));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/put-text-property! 1 0 1 1 'read-only #t)", "#t"));
        SUMMA_TEST_ASSERT(!bred_buffer_undo(buf));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/buffer-text)", "\"Aone B\""));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/remove-text-properties! 1 0 1 1 'read-only)", "#t"));
        SUMMA_TEST_ASSERT(bred_buffer_undo(buf));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/buffer-text)", "\"one two\""));
    }
}

static void test_invisible_property(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval_is(env,
                                  "(begin (bred/set-buffer-text! \"head\\nfold1\\nfold2\\nab<b>cd\\ntail\")"
                                  " (bred/put-text-property! 2 0 4 0 'invisible #t)"
                                  " (bred/put-text-property! 4 2 4 5 'invisible #t) (bred/set-point! 1 0))",
                                  "#t"));
        BredBuffer* buf    = active(env);
        float       y1     = 0.0f;
        float       cd_x   = 0.0f;
        float       tail_y = 0.0f;
        SCOPED_FRAME(dl, env) {
            SUMMA_TEST_ASSERT(!find_text(dl, "fold1") && !find_text(dl, "fold2") && !find_text(dl, "<b>"));
            const KmDrawCmd* head = find_text(dl, "head");
            const KmDrawCmd* ab   = find_text(dl, "ab");
            const KmDrawCmd* cd   = find_text(dl, "cd");
            const KmDrawCmd* tail = find_text(dl, "tail");
            SUMMA_TEST_ASSERT(head && ab && cd && tail);
            if (head && ab && cd && tail) {
                const float char_w = bred_editor_gutter_metrics(&env->ed, buf).char_w;
                y1                 = ab->as.text.y;
                cd_x               = cd->as.text.x;
                tail_y             = tail->as.text.y;
                SUMMA_TEST_ASSERT(cd->as.text.x == ab->as.text.x + 2.0f * char_w);
                SUMMA_TEST_ASSERT(y1 - head->as.text.y == tail_y - y1); /* folded lines take no row */
            }
        }
        /* A click lands on the character drawn there. */
        KmInputState in     = {0};
        in.mouse_x          = cd_x + bred_editor_gutter_metrics(&env->ed, buf).char_w;
        in.mouse_y          = y1 + 2.0f;
        in.mouse_pressed[0] = true;
        in.mouse_down[0]    = true;
        in.mouse_clicks[0]  = 1u;
        bred_editor_update(&env->ed, &in);
        SUMMA_TEST_ASSERT(eval_is(env, "(list (bred/point-line) (bred/point-col))", "(4 6)"));

        /* Motion skips what is hidden. */
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/set-point! 1 1)", "#t"));
        bred_buffer_move(buf, 1, 0);
        SUMMA_TEST_ASSERT(buf->cursor_line == 3u && buf->cursor_col == 1u);
        bred_buffer_move(buf, 0, 1);
        SUMMA_TEST_ASSERT_EQ(5u, buf->cursor_col);
        bred_buffer_move(buf, 0, -1);
        SUMMA_TEST_ASSERT_EQ(1u, buf->cursor_col);
        bred_buffer_move(buf, -1, 0);
        SUMMA_TEST_ASSERT_EQ(0u, buf->cursor_line);

        SUMMA_TEST_ASSERT(eval_is(env, "(bred/remove-text-properties! 1 0 5 0 'invisible)", "#t"));
        SCOPED_FRAME(dl, env) {
            SUMMA_TEST_ASSERT(find_text(dl, "fold1") && find_text(dl, "ab<b>cd"));
        }
    }
}

/* ── Overlays ─── */

static void test_overlays(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(
            eval_is(env,
                    "(begin (bred/define-face! 'hot #:bg '(50 0 0)) (bred/define-face! 'cold #:fg '(0 0 50))"
                    " (bred/set-buffer-text! \"one two\\nthree\")"
                    " (bred/put-text-property! 1 4 1 7 'face 'cold)"
                    " (define o1 (bred/make-overlay! 1 4 1 7 'hot))"
                    " (define o2 (bred/make-overlay! 1 6 2 2 'cold)) (= o1 o2))",
                    "#f"));
        SCOPED_FRAME(dl, env) {
            SUMMA_TEST_ASSERT(text_has_color(dl, "tw", km_color_rgb(0, 0, 50)));
            SUMMA_TEST_ASSERT(text_has_color(dl, "th", km_color_rgb(0, 0, 50)));
            SUMMA_TEST_ASSERT(has_rect_colored(dl, km_color_rgb(50, 0, 0)));
        }
        BredBuffer* buf = active(env);
        SUMMA_TEST_ASSERT(bred_buffer_replace_range(buf, 0u, 0u, 0u, 0u, "x\n", 2u, true));
        SUMMA_TEST_ASSERT(buf->overlays.items[0].l0 == 1u && buf->overlays.items[0].c0 == 4u &&
                          buf->overlays.items[0].l1 == 1u && buf->overlays.items[0].c1 == 7u);
        SUMMA_TEST_ASSERT(buf->overlays.items[1].l0 == 1u && buf->overlays.items[1].l1 == 2u &&
                          buf->overlays.items[1].c1 == 2u);
        /* An overlay shrinks with its text and goes away with the last of it; undo does not bring it back. */
        SUMMA_TEST_ASSERT(bred_buffer_delete_range(buf, 1u, 3u, 1u, 7u, true));
        SUMMA_TEST_ASSERT_EQ(1u, buf->overlays.count);
        SUMMA_TEST_ASSERT(buf->overlays.items[0].l0 == 1u && buf->overlays.items[0].c0 == 3u &&
                          buf->overlays.items[0].l1 == 2u);
        SUMMA_TEST_ASSERT(bred_buffer_undo(buf));
        SUMMA_TEST_ASSERT_EQ(1u, buf->overlays.count);

        SUMMA_TEST_ASSERT(eval_is(env, "(list (bred/delete-overlay! o1) (bred/delete-overlay! o2))", "(#f #t)"));
        SUMMA_TEST_ASSERT(eval_is(env,
                                  "(begin (bred/make-overlay! 1 0 1 1 'hot) (bred/make-overlay! 2 0 2 1 'hot)"
                                  " (bred/clear-overlays!))",
                                  "#t"));
        SUMMA_TEST_ASSERT_EQ(0u, buf->overlays.count);
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/make-overlay! 1 0 1 1 'nope)", "nope"));
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/make-overlay! 1 0)", "expects"));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/make-overlay! 1 1 1 1 'hot)", "#f"));
    }
}

/* ── Highlighters ─── */

static const char* const TOY = "(begin (bred/define-mode! \"Toy\")"
                               " (bred/define-highlighter! \"Toy\""
                               "  '((\"\\\\b(if|end)\\\\b\" keyword)"
                               "    (\"\\\\b[0-9]+\\\\b\" number)"
                               "    (\"\\\\b(fun)\\\\s+(\\\\w+)\" (keyword type))"
                               "    (\"\\\"\" string #:end \"\\\"\" #:escape \"\\\\\\\\.\")"
                               "    (\"/\\\\*\" comment #:end \"\\\\*/\" #:nested #t)"
                               "    (\"//.*\" comment)))"
                               " (bred/set-buffer-mode! \"Toy\"))";

static void test_highlighter_rules_across_lines(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval_is(env, TOY, "#t"));
        SUMMA_TEST_ASSERT(eval_is(env,
                                  "(bred/set-buffer-text! \"if iffy 12 fun go // if\\n"
                                  "a \\\"s if\\nstill \\\\\\\" in\\\" if\\n"
                                  "x /* c \\\" /* in */ if\\n\\nend */ end\\n\")",
                                  "#t"));
        SUMMA_TEST_ASSERT_EQ_STR("kk......nn.kkk.tt.ccccc", faces_of(env, 0u));
        SUMMA_TEST_ASSERT_EQ_STR("..sssss", faces_of(env, 1u));
        SUMMA_TEST_ASSERT_EQ_STR("ssssssssssss.kk", faces_of(env, 2u));
        SUMMA_TEST_ASSERT_EQ_STR("..cccccccccccccccccc", faces_of(env, 3u));
        SUMMA_TEST_ASSERT_EQ_STR("cccccc.kkk", faces_of(env, 5u));

        SCOPED_FRAME(dl, env) {
            const BredTheme th = env->ed.custom_dark;
            SUMMA_TEST_ASSERT(text_has_color(dl, "12", th.number_fg));
            SUMMA_TEST_ASSERT(text_has_color(dl, "// if", th.comment_fg));
        }

        /* Matching parentheses skips the ones in strings and comments. */
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/set-buffer-text! \"f(1, \\\")\\\" /* ) */\\n)\")", "#t"));
        size_t line = 0, col = 0;
        bool   mismatch = true;
        SUMMA_TEST_ASSERT(
            bred_syntax_find_matching_paren(active(env), 0u, 1u, nullptr, nullptr, &line, &col, &mismatch));
        SUMMA_TEST_ASSERT(!mismatch && line == 1u && col == 0u);
    }
}

static void test_highlighter_rehighlights_incrementally(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval_is(env, TOY, "#t"));
        BredBuffer* buf = active(env);
        enum {
            LINES = 5000
        };
        char* text = calloc((size_t)LINES, 16u);
        SUMMA_TEST_ASSERT(text != nullptr);
        for (size_t i = 0; text && i < (size_t)LINES; ++i)
            memcpy(text + i * 9u, i % 100u == 99u ? "a */ end\n" : "if x end\n", 9u);
        SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, text));
        free(text);
        SUMMA_TEST_ASSERT_EQ_STR("kk...kkk", faces_of(env, (size_t)LINES - 2u));

        SUMMA_TEST_ASSERT(bred_buffer_replace_range(buf, 10u, 0u, 10u, 0u, "x ", 2u, true));
        bred_syntax_cache_prepare(buf, 20u);
        SUMMA_TEST_ASSERT(buf->syntax_cache.last_relexed_count <= 2u);

        /* An opened comment recolors down to where it closes, and no further. */
        SUMMA_TEST_ASSERT(bred_buffer_replace_range(buf, 50u, 3u, 50u, 3u, "/* ", 3u, true));
        SUMMA_TEST_ASSERT_EQ_STR("kk.cccccccc", faces_of(env, 50u));
        SUMMA_TEST_ASSERT(buf->syntax_cache.last_relexed_count <= 52u);
        SUMMA_TEST_ASSERT_EQ_STR("cccccccc", faces_of(env, 98u));
        SUMMA_TEST_ASSERT_EQ_STR("cccc.kkk", faces_of(env, 99u));
        SUMMA_TEST_ASSERT_EQ_STR("kk...kkk", faces_of(env, 100u));
        SUMMA_TEST_ASSERT(bred_buffer_undo(buf));
        SUMMA_TEST_ASSERT_EQ_STR("kk...kkk", faces_of(env, 98u));
        /* Splitting and joining lines inside a string. */
        SUMMA_TEST_ASSERT(bred_buffer_replace_range(buf, 0u, 0u, 1u, 0u, "\"if\nif\" if\n", 11u, true));
        SUMMA_TEST_ASSERT_EQ_STR("sss", faces_of(env, 0u));
        SUMMA_TEST_ASSERT_EQ_STR("sss.kk", faces_of(env, 1u));
        SUMMA_TEST_ASSERT(bred_buffer_delete_range(buf, 0u, 3u, 1u, 0u, true));
        SUMMA_TEST_ASSERT_EQ_STR("ssssss.kk", faces_of(env, 0u));
    }
}

static void test_highlighter_modes_and_errors(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval_is(env, TOY, "#t"));
        /* A child mode inherits it, a redefinition takes effect at once, and a built-in mode can have one too. */
        SUMMA_TEST_ASSERT(eval_is(env,
                                  "(begin (bred/define-mode! \"Toy Child\" #:parent \"Toy\")"
                                  " (bred/set-buffer-mode! \"Toy Child\") (bred/set-buffer-text! \"if x\"))",
                                  "#t"));
        SUMMA_TEST_ASSERT_EQ_STR("kk..", faces_of(env, 0u));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/define-highlighter! 'toy '((\"x\" builtin)))", "#t"));
        SUMMA_TEST_ASSERT_EQ_STR("...b", faces_of(env, 0u));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/define-mode! \"Toy\")", "#t"));
        SUMMA_TEST_ASSERT_EQ_STR("...b", faces_of(env, 0u));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/set-buffer-mode! \"C\")", "#t"));
        SUMMA_TEST_ASSERT_EQ_STR("kk..", faces_of(env, 0u));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/define-highlighter! \"C\" '((\"i\" string)))", "#t"));
        SUMMA_TEST_ASSERT_EQ_STR("s...", faces_of(env, 0u));
        /* The built-in C highlighter was defined by init too, so it went with the redefinition; loading
         * modes/c.scm again brings it back. */
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/define-highlighter! \"C\" #f)", "#t"));
        SUMMA_TEST_ASSERT_EQ_STR("....", faces_of(env, 0u));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/load-file \"modes/c.scm\")", "#t"));
        SUMMA_TEST_ASSERT_EQ_STR("kk..", faces_of(env, 0u));

        /* Matches that are empty, or that start with one another, still make progress. */
        SUMMA_TEST_ASSERT(
            eval_is(env,
                    "(begin (bred/set-buffer-mode! \"Toy\") (bred/set-buffer-text! \"aab # c\\nif\\n\\nif\")"
                    " (bred/define-highlighter! \"Toy\" '((\"a*\" string) (\"b|ab\" type)"
                    "  (\"#\" comment #:end \"^$\") (\"if\" keyword))))",
                    "#t"));
        SUMMA_TEST_ASSERT_EQ_STR("sst.ccc", faces_of(env, 0u));
        SUMMA_TEST_ASSERT_EQ_STR("cc", faces_of(env, 1u));
        SUMMA_TEST_ASSERT_EQ_STR("kk", faces_of(env, 3u));

        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/define-highlighter! \"Nope\" '())", "Nope"));
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/define-highlighter! \"Toy\" 3)", "expects"));
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/define-highlighter! \"Toy\" '((\"(\" string)))", "rule 1"));
        SUMMA_TEST_ASSERT(
            eval_fails(env, "(bred/define-highlighter! \"Toy\" '((\"a\" string) (\"a\" nope)))", "nope"));
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/define-highlighter! \"Toy\" '((\"a\")))", "rule 1"));
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/define-highlighter! \"Toy\" '((\"a\" string #:end 3)))", "#:end"));
        SUMMA_TEST_ASSERT(
            eval_fails(env, "(bred/define-highlighter! \"Toy\" '((\"a\" string #:nested #t)))", "#:end"));
        SUMMA_TEST_ASSERT_EQ_STR("sst.ccc", faces_of(env, 0u)); /* a bad table leaves the old one */
    }
}

static void test_highlighter_procedure(void) {
    SCOPED_ENV(env) {
        /* Colors everything after a % as a comment until a line that starts with one. */
        SUMMA_TEST_ASSERT(
            eval_is(env,
                    "(begin (bred/define-mode! \"Pct\") (bred/set-buffer-mode! \"Pct\")"
                    " (bred/set-buffer-text! \"ab%\\nc\\n%d\\ne\")"
                    " (bred/define-highlighter! \"Pct\" (lambda (line state)"
                    "  (let ((n (string-length line)))"
                    "   (cond ((and (= state 7) (char=? (string-ref line 0) #\\%)) '((0 1 comment) (1 99 type)))"
                    "         ((= state 7) (list 7 (list 0 n 'comment)))"
                    "         ((and (> n 0) (char=? (string-ref line (- n 1)) #\\%))"
                    "          (list 7 (list (- n 1) n 'comment)))"
                    "         (else '()))))))",
                    "#t"));
        SUMMA_TEST_ASSERT_EQ_STR("..c", faces_of(env, 0u));
        SUMMA_TEST_ASSERT_EQ_STR("c", faces_of(env, 1u));
        SUMMA_TEST_ASSERT_EQ_STR("ct", faces_of(env, 2u));
        SUMMA_TEST_ASSERT_EQ_STR(".", faces_of(env, 3u));

        /* It cannot touch the editor it is drawing for, and an error turns it off instead of repeating. */
        SUMMA_TEST_ASSERT(eval_is(env,
                                  "(begin (define calls 0) (bred/define-highlighter! \"Pct\" (lambda (line state)"
                                  " (set! calls (+ calls 1)) (bred/kill-buffer!) '())))",
                                  "#t"));
        SUMMA_TEST_ASSERT_EQ_STR(".", faces_of(env, 3u));
        SUMMA_TEST_ASSERT(eval_is(env, "(list calls (bred/buffer-text))", "(1 \"ab%\nc\n%d\ne\")"));
        SUMMA_TEST_SCOPED_VALUE(OwnedStr, log, bred_buffer_to_string(&env->ed.buffers[1], nullptr), free_str) {
            SUMMA_TEST_ASSERT(log && strstr(log, "Highlighter of Pct turned off: ") != nullptr);
        }
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/message! \"natives work again\")", "\"natives work again\""));
    }
}

/* ── Extensions ─── */

static void write_file(const char* path, const char* text) {
    FILE* f = fopen(path, "wb");
    if (!f || fwrite(text, 1u, strlen(text), f) != strlen(text) || fclose(f) != 0)
        exit(1);
}

static void test_extension_owns_faces_and_highlighters(void) {
    char path[128];
    char expr[256];
    snprintf(path, sizeof(path), "/tmp/bred_face_ext_%d.scm", (int)getpid());
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval_is(env, TOY, "#t"));
        SUMMA_TEST_ASSERT(eval_is(env,
                                  "(begin (bred/define-face! 'shared #:fg '(1 1 1)) (bred/set-buffer-text! \"if me\")"
                                  " (bred/put-text-property! 1 3 1 5 'face 'shared))",
                                  "#t"));
        write_file(path,
                   "(bred/define-face! 'shared #:fg '(2 2 2))\n(bred/define-face! 'own #:fg '(3 3 3))\n"
                   "(bred/define-highlighter! \"Toy\" '((\"i\" own)))\n");
        snprintf(expr, sizeof(expr), "(bred/load-extension! \"%s\")", path);
        SUMMA_TEST_ASSERT(eval_is(env, expr, "#t"));
        SUMMA_TEST_ASSERT_EQ_STR("o....", faces_of(env, 0u));
        SCOPED_FRAME(dl, env) {
            SUMMA_TEST_ASSERT(text_has_color(dl, "me", km_color_rgb(2, 2, 2)));
            SUMMA_TEST_ASSERT(text_has_color(dl, "i", km_color_rgb(3, 3, 3)));
        }
        /* A failed reload changes nothing. */
        write_file(path,
                   "(bred/define-face! 'shared #:fg '(9 9 9))\n(bred/define-highlighter! \"Toy\" '())\n(car 1)\n");
        char* const slash = strrchr(path, '/');
        snprintf(expr, sizeof(expr), "(bred/reload-extension! \"%.*s\")", (int)strlen(slash + 1) - 4, slash + 1);
        char out[256];
        SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(&env->ed, expr, out, sizeof(out)));
        SUMMA_TEST_ASSERT_EQ_STR("o....", faces_of(env, 0u));
        SCOPED_FRAME(dl, env) {
            SUMMA_TEST_ASSERT(text_has_color(dl, "me", km_color_rgb(2, 2, 2)));
        }
        /* Unloading uncovers what the extension replaced. */
        snprintf(expr, sizeof(expr), "(bred/unload-extension! \"%.*s\")", (int)strlen(slash + 1) - 4, slash + 1);
        SUMMA_TEST_ASSERT(eval_is(env, expr, "#t"));
        SUMMA_TEST_ASSERT_EQ_STR("kk...", faces_of(env, 0u));
        SCOPED_FRAME(dl, env) {
            SUMMA_TEST_ASSERT(text_has_color(dl, "me", km_color_rgb(1, 1, 1)));
        }
    }
    remove(path);
}

static void test_highlighter_words(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(
            eval_is(env,
                    "(begin (bred/define-mode! \"W\") (bred/set-buffer-mode! \"W\")"
                    " (bred/define-highlighter! \"W\""
                    "  '((\"[a-z!?-]+\" default #:words ((keyword \"if\" \"define\") (builtin \"set-car!\")))"
                    "    (\"[A-Z]\\\\w*\" type #:words ((constant \"NULL\" \"EOF\")))"
                    "    (\"[0-9]+\" number)))"
                    " (bred/set-buffer-text! \"if iffy define-x set-car! 12 define\\nFoo NULL EOFx EOF\"))",
                    "#t"));
        SUMMA_TEST_ASSERT_EQ_STR("kk...............bbbbbbbb.nn.kkkkkk", faces_of(env, 0u));
        SUMMA_TEST_ASSERT_EQ_STR("ttt.cccc.tttt.ccc", faces_of(env, 1u));

        SUMMA_TEST_ASSERT(
            eval_fails(env,
                       "(bred/define-highlighter! \"W\" '((\"a\" string #:end \"b\" #:words ((keyword \"a\")))))",
                       "#:words"));
        SUMMA_TEST_ASSERT(eval_fails(
            env, "(bred/define-highlighter! \"W\" '((\"(a)\" (string) #:words ((keyword \"a\")))))", "#:words"));
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/define-highlighter! \"W\" '((\"a\" string #:words 3)))", "#:words"));
        SUMMA_TEST_ASSERT(
            eval_fails(env, "(bred/define-highlighter! \"W\" '((\"a\" string #:words ((keyword 3)))))", "#:words"));
        SUMMA_TEST_ASSERT(
            eval_fails(env, "(bred/define-highlighter! \"W\" '((\"a\" string #:words ((nope \"a\")))))", "nope"));
        SUMMA_TEST_ASSERT_EQ_STR("ttt.cccc.tttt.ccc", faces_of(env, 1u));
    }
}

static void test_highlighter_first_line(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval_is(env,
                                  "(begin (bred/define-mode! \"W\") (bred/set-buffer-mode! \"W\")"
                                  " (bred/define-highlighter! \"W\""
                                  "  '((\"^#!.*\" preproc #:first-line #t) (\"#.*\" comment)"
                                  "    (\"\\\"\" string #:end \"\\\"\")))"
                                  " (bred/set-buffer-text! \"#!/bin/sh\\n#!x\\n\\\"a\\nb\\\"\\n#!y\"))",
                                  "#t"));
        SUMMA_TEST_ASSERT_EQ_STR("ppppppppp", faces_of(env, 0u));
        SUMMA_TEST_ASSERT_EQ_STR("ccc", faces_of(env, 1u));
        SUMMA_TEST_ASSERT_EQ_STR("ss", faces_of(env, 2u));
        SUMMA_TEST_ASSERT_EQ_STR("ss", faces_of(env, 3u));
        SUMMA_TEST_ASSERT_EQ_STR("ccc", faces_of(env, 4u)); /* past the first line even after a region closed */
        BredBuffer* buf = active(env);
        SUMMA_TEST_ASSERT(bred_buffer_replace_range(buf, 0u, 0u, 0u, 0u, "\n", 1u, true));
        SUMMA_TEST_ASSERT_EQ_STR("ccccccccc", faces_of(env, 1u));
        SUMMA_TEST_ASSERT(bred_buffer_undo(buf));
        SUMMA_TEST_ASSERT_EQ_STR("ppppppppp", faces_of(env, 0u));
        SUMMA_TEST_ASSERT_EQ_STR("ccc", faces_of(env, 1u));
    }
}

static const char* const EMBED = "(begin (bred/define-mode! \"Yamlish\")"
                                 " (bred/define-highlighter! \"Yamlish\" '((\"^\\\\w+:\" keyword)"
                                 "   (\"\\\"\" string #:end \"\\\"\") (\"^---\" type)))"
                                 " (bred/define-mode! \"Yamlish Kid\" #:parent \"Yamlish\")"
                                 " (bred/define-mode! \"Md\") (bred/set-buffer-mode! \"Md\")"
                                 " (bred/define-highlighter! \"Md\""
                                 "  '((\"^---[ \\t\\r]*$\" preproc #:end \"^(---|\\\\.\\\\.\\\\.)[ \\t\\r]*$\""
                                 "     #:inner \"Yamlish Kid\" #:first-line #t)"
                                 "    (\"^```.*\" comment #:end \"^```.*\" #:inner ((\".+\" string)))"
                                 "    (\"\\\\*\\\\w+\\\\*\" type)))"
                                 " (bred/set-buffer-text! \"---\\nkey: \\\"multi\\nline\\\" x\\n---\\n*em* key:\\n"
                                 "```c\\nint *x*\\n\\n```\\n*em*\\n---\\nkey:\"))";

static void test_highlighter_inner(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval_is(env, EMBED, "#t"));
        static const char* const WANT[] = {
            "ppp",
            "kkkk.ssssss",
            "sssss..",
            "ppp",
            "tttt.....",
            "cccc",
            "sssssss",
            "",
            "ccc",
            "tttt",
            "...",
            "....",
        };
        for (size_t i = 0; i < sizeof(WANT) / sizeof(WANT[0]); ++i)
            SUMMA_TEST_ASSERT_EQ_STR(WANT[i], faces_of(env, i));
        SUMMA_TEST_ASSERT(bred_mode_highlighter(&env->ed.modes, active(env)->mode) ==
                          bred_buffer_highlighter(active(env)));

        /* Opening the inner string recolors the frontmatter below it. */
        BredBuffer* buf = active(env);
        SUMMA_TEST_ASSERT(bred_buffer_replace_range(buf, 2u, 4u, 2u, 5u, "", 0u, true));
        SUMMA_TEST_ASSERT_EQ_STR("ssssss", faces_of(env, 2u));
        SUMMA_TEST_ASSERT_EQ_STR("ppp", faces_of(env, 3u));
        SUMMA_TEST_ASSERT(bred_buffer_undo(buf));
        SUMMA_TEST_ASSERT_EQ_STR("sssss..", faces_of(env, 2u));

        /* A mode without a highlighter leaves the body plain. */
        SUMMA_TEST_ASSERT(eval_is(env,
                                  "(bred/define-highlighter! \"Md\" '((\"^---$\" preproc #:end \"^---$\""
                                  " #:inner \"Fundamental\")))",
                                  "#t"));
        SUMMA_TEST_ASSERT_EQ_STR("ppp", faces_of(env, 0u));
        SUMMA_TEST_ASSERT_EQ_STR("...........", faces_of(env, 1u));
        SUMMA_TEST_ASSERT_EQ_STR("ppp", faces_of(env, 3u));

        /* One level only: a mode embedding itself sees its own inner regions as plain ones. */
        SUMMA_TEST_ASSERT(
            eval_is(env,
                    "(begin (bred/define-highlighter! \"Md\" '((\"<\" keyword #:end \">\" #:inner \"Md\")))"
                    " (bred/set-buffer-text! \"<a<b>c>\"))",
                    "#t"));
        SUMMA_TEST_ASSERT_EQ_STR("k.kkk..", faces_of(env, 0u));

        /* #:escape with #:inner: an escape match inside the region cannot end it, here a quoted > in a tag. A quote
         * left open runs to the end of the line, and an inner region still open from the line before counts as an
         * escape match up to its end. */
        SUMMA_TEST_ASSERT(eval_is(env,
                                  "(begin (bred/define-highlighter! \"Md\" '((\"<\" keyword #:end \">\""
                                  " #:escape \"\\\"[^\\\"]*\\\"?\" #:inner ((\"\\\"\" string #:end \"\\\"\")))))"
                                  " (bred/set-buffer-text! \"<a \\\"x>y\\\" b>c\\n<b \\\"open>\\nz>w\\nq\\\" r>t\"))",
                                  "#t"));
        SUMMA_TEST_ASSERT_EQ_STR("k..sssss..k.", faces_of(env, 0u));
        SUMMA_TEST_ASSERT_EQ_STR("k..ssssss", faces_of(env, 1u));
        SUMMA_TEST_ASSERT_EQ_STR("sss", faces_of(env, 2u)); /* still in the quote from the line before */
        SUMMA_TEST_ASSERT_EQ_STR("ss..k.", faces_of(env, 3u));
        SUMMA_TEST_ASSERT(
            eval_is(env,
                    "(begin (bred/define-highlighter! \"Md\" '((\"<\" keyword #:end \">\" #:inner \"Md\")))"
                    " (bred/set-buffer-text! \"<a<b>c>\"))",
                    "#t"));

        SUMMA_TEST_ASSERT(
            eval_fails(env, "(bred/define-highlighter! \"Md\" '((\"a\" string #:inner \"Md\")))", "#:inner"));
        SUMMA_TEST_ASSERT(
            eval_fails(env,
                       "(bred/define-highlighter! \"Md\" '((\"a\" string #:end \"b\" #:nested #t #:inner \"Md\")))",
                       "#:inner"));
        SUMMA_TEST_ASSERT(
            eval_fails(env, "(bred/define-highlighter! \"Md\" '((\"a\" string #:end \"b\" #:inner 3)))", "#:inner"));
        SUMMA_TEST_ASSERT(eval_fails(env,
                                     "(bred/define-highlighter! \"Md\" '((\"a\" string #:end \"b\""
                                     " #:inner ((\"x\" type #:end \"y\" #:inner ((\"z\" string)))))))",
                                     "#:inner"));
        SUMMA_TEST_ASSERT(
            eval_fails(env,
                       "(bred/define-highlighter! \"Md\" '((\"a\" string #:end \"b\" #:inner ((\"(\" string)))))",
                       "rule 1"));
        SUMMA_TEST_ASSERT_EQ_STR("k.kkk..", faces_of(env, 0u));
    }
}

static void test_mode_line_comment(void) {
    char path[128];
    char expr[256];
    snprintf(path, sizeof(path), "/tmp/bred_face_cmt_%d.scm", (int)getpid());
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval_is(env,
                                  "(begin (bred/define-mode! \"Cmt\" #:comment \"-- \")"
                                  " (bred/define-mode! \"Cmt Kid\" #:parent \"Cmt\")"
                                  " (bred/define-mode! \"Plain\") (bred/set-buffer-mode! \"Cmt Kid\")"
                                  " (bred/mode-comment-prefix))",
                                  "\"-- \""));
        BredMajorMode kid = BRED_MODE_NONE;
        SUMMA_TEST_ASSERT(bred_mode_find(&env->ed.modes, "Cmt Kid", &kid));
        SUMMA_TEST_ASSERT_EQ_STR("-- ", bred_modes_line_comment(&env->ed.modes, kid));
        SUMMA_TEST_ASSERT_EQ_STR("// ", bred_modes_line_comment(&env->ed.modes, BRED_MODE_RUST));
        SUMMA_TEST_ASSERT(
            eval_is(env, "(begin (bred/set-buffer-mode! \"Plain\") (bred/mode-comment-prefix))", "\"; \""));
        SUMMA_TEST_ASSERT(
            eval_is(env,
                    "(begin (bred/define-mode! \"Rust\" #:comment \"## \") (bred/set-buffer-mode! \"Rust\")"
                    " (bred/mode-comment-prefix))",
                    "\"## \""));
        SUMMA_TEST_ASSERT(eval_fails(env, "(bred/define-mode! \"Cmt\" #:comment 3)", "#:comment"));

        /* comment-dwim uses it. */
        SUMMA_TEST_ASSERT(
            eval_is(env, "(begin (bred/set-buffer-mode! \"Cmt Kid\") (bred/set-buffer-text! \"x\"))", "#t"));
        SUMMA_TEST_ASSERT(bred_editor_exec_command(&env->ed, "comment-dwim"));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/buffer-text)", "\"-- x\""));

        /* It survives a failed reload, and unloading uncovers the one it shadowed. */
        write_file(path, "(bred/define-mode! \"Cmt\" #:comment \"!! \")\n");
        snprintf(expr, sizeof(expr), "(bred/load-extension! \"%s\")", path);
        SUMMA_TEST_ASSERT(eval_is(env, expr, "#t"));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/mode-comment-prefix)", "\"!! \""));
        write_file(path, "(bred/define-mode! \"Cmt\" #:comment \"?? \")\n(car 1)\n");
        char* const slash = strrchr(path, '/');
        snprintf(expr, sizeof(expr), "(bred/reload-extension! \"%.*s\")", (int)strlen(slash + 1) - 4, slash + 1);
        char out[256];
        SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(&env->ed, expr, out, sizeof(out)));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/mode-comment-prefix)", "\"!! \""));
        snprintf(expr, sizeof(expr), "(bred/unload-extension! \"%.*s\")", (int)strlen(slash + 1) - 4, slash + 1);
        SUMMA_TEST_ASSERT(eval_is(env, expr, "#t"));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/mode-comment-prefix)", "\"-- \""));
    }
    remove(path);
}

int main(int argc, char** argv) {
    summa_test_begin("bred_face", argc, argv);
    SUMMA_TEST_RUN(test_faces_define_inherit_and_draw);
    SUMMA_TEST_RUN(test_faces_italic_draws_slanted);
    SUMMA_TEST_RUN(test_faces_follow_the_theme);
    SUMMA_TEST_RUN(test_properties_get_put_remove);
    SUMMA_TEST_RUN(test_properties_follow_edits_and_undo);
    SUMMA_TEST_RUN(test_properties_random_edits);
    SUMMA_TEST_RUN(test_read_only_property);
    SUMMA_TEST_RUN(test_invisible_property);
    SUMMA_TEST_RUN(test_overlays);
    SUMMA_TEST_RUN(test_highlighter_rules_across_lines);
    SUMMA_TEST_RUN(test_highlighter_rehighlights_incrementally);
    SUMMA_TEST_RUN(test_highlighter_modes_and_errors);
    SUMMA_TEST_RUN(test_highlighter_procedure);
    SUMMA_TEST_RUN(test_extension_owns_faces_and_highlighters);
    SUMMA_TEST_RUN(test_highlighter_words);
    SUMMA_TEST_RUN(test_highlighter_first_line);
    SUMMA_TEST_RUN(test_highlighter_inner);
    SUMMA_TEST_RUN(test_mode_line_comment);
    return summa_test_end();
}
