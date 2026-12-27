#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <summa/scheme/scheme.h>
#include <summa/scheme/scheme.h> /* verify include guard */
#define SUMMA_SCHEME_IMPLEMENTATION
#include <summa/scheme/scheme.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SCOPED_GLOBAL_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(   \
        SummaSchemeEnvironment, var, summa_scheme_environment_make_global(), summa_scheme_environment_free)

#define SCOPED_SPANS(var)    \
    SUMMA_TEST_SCOPED_VALUE( \
        SummaSchemeSourceTable, var, summa_scheme_source_table_make(), summa_scheme_source_table_free)

typedef SummaSchemeDebugContext* SummaSchemeDbgCtxPtr;

#define SCOPED_DBG(var, spans) \
    SUMMA_TEST_SCOPED_VALUE(   \
        SummaSchemeDbgCtxPtr, var, summa_scheme_debug_context_make(spans), summa_scheme_debug_context_free)

static void test_dbg_value_size_invariant_and_spans(void) {
    static_assert(sizeof(SummaSchemeValue) == 16, "SummaSchemeValue must remain 16 bytes");

    SCOPED_GLOBAL_ENV(env)
    SCOPED_SPANS(spans) {
        const char* src = "(+ (* 2 3)\n   (- 10 4)) 'foo\n(list 1 2)";
        const char* cur = src;

        SummaSchemeValue       form1 = {};
        const SummaSchemeError e1    = summa_scheme_read_with_spans(env, src, cur, "math.scm", spans, &cur, &form1);
        SUMMA_TEST_ASSERT(!e1.had);
        SUMMA_TEST_ASSERT_EQ(SummaSchemePairType, form1.type);

        SummaSchemeSourceSpan sp1 = {};
        SUMMA_TEST_ASSERT(summa_scheme_source_table_get(spans, form1.value.pair, &sp1));
        SUMMA_TEST_ASSERT_EQ_STR("math.scm", sp1.file);
        SUMMA_TEST_ASSERT_EQ(1u, sp1.start_line);
        SUMMA_TEST_ASSERT_EQ(1u, sp1.start_col);
        SUMMA_TEST_ASSERT_EQ(2u, sp1.end_line);
        SUMMA_TEST_ASSERT_EQ(13u, sp1.end_col);
        SUMMA_TEST_ASSERT_EQ(0u, sp1.byte_start);
        SUMMA_TEST_ASSERT_EQ(23u, sp1.byte_end);
        SUMMA_TEST_ASSERT(!sp1.is_expanded);

        /* First subform (* 2 3) at line 1 col 4..11 */
        const SummaSchemeValue mul_form = form1.value.pair->cdr.value.pair->car;
        SummaSchemeSourceSpan  mul_sp   = {};
        SUMMA_TEST_ASSERT(summa_scheme_source_table_get(spans, mul_form.value.pair, &mul_sp));
        SUMMA_TEST_ASSERT_EQ(1u, mul_sp.start_line);
        SUMMA_TEST_ASSERT_EQ(4u, mul_sp.start_col);
        SUMMA_TEST_ASSERT_EQ(1u, mul_sp.end_line);
        SUMMA_TEST_ASSERT_EQ(11u, mul_sp.end_col);

        /* Second subform (- 10 4) at line 2 col 4..12 */
        const SummaSchemeValue sub_form = form1.value.pair->cdr.value.pair->cdr.value.pair->car;
        SummaSchemeSourceSpan  sub_sp   = {};
        SUMMA_TEST_ASSERT(summa_scheme_source_table_get(spans, sub_form.value.pair, &sub_sp));
        SUMMA_TEST_ASSERT_EQ(2u, sub_sp.start_line);
        SUMMA_TEST_ASSERT_EQ(4u, sub_sp.start_col);
        SUMMA_TEST_ASSERT_EQ(2u, sub_sp.end_line);
        SUMMA_TEST_ASSERT_EQ(12u, sub_sp.end_col);

        /* Quoted form 'foo at line 2 col 14..18 (keep all forms alive so slab pointers remain distinct) */
        SummaSchemeValue       form2 = {};
        const SummaSchemeError e2    = summa_scheme_read_with_spans(env, src, cur, "math.scm", spans, &cur, &form2);
        SUMMA_TEST_ASSERT(!e2.had);
        SummaSchemeSourceSpan sp2 = {};
        SUMMA_TEST_ASSERT(summa_scheme_source_table_get(spans, form2.value.pair, &sp2));
        SUMMA_TEST_ASSERT_EQ(2u, sp2.start_line);
        SUMMA_TEST_ASSERT_EQ(14u, sp2.start_col);
        SUMMA_TEST_ASSERT_EQ(2u, sp2.end_line);
        SUMMA_TEST_ASSERT_EQ(18u, sp2.end_col);

        /* Third form (list 1 2) at line 3 col 1..11 */
        SummaSchemeValue       form3 = {};
        const SummaSchemeError e3    = summa_scheme_read_with_spans(env, src, cur, "math.scm", spans, &cur, &form3);
        SUMMA_TEST_ASSERT(!e3.had);
        SummaSchemeSourceSpan sp3 = {};
        SUMMA_TEST_ASSERT(summa_scheme_source_table_get(spans, form3.value.pair, &sp3));
        SUMMA_TEST_ASSERT_EQ(3u, sp3.start_line);
        SUMMA_TEST_ASSERT_EQ(1u, sp3.start_col);
        SUMMA_TEST_ASSERT_EQ(3u, sp3.end_line);
        SUMMA_TEST_ASSERT_EQ(11u, sp3.end_col);

        SUMMA_TEST_ASSERT(summa_scheme_source_table_count(spans) >= 5u);
        summa_scheme_value_free(&form1);
        summa_scheme_value_free(&form2);
        summa_scheme_value_free(&form3);
    }
}

typedef struct {
    int    stop_count;
    char   forms[16][128];
    char   results[16][64];
    size_t max_stack;
    bool   saw_inner_stack;
} StepSeqState;

static SummaSchemeStepMode step_seq_hook(SummaSchemeDebugContext* ctx, const SummaSchemeDebugEvent* ev, void* ud) {
    StepSeqState* st = ud;
    int           i  = st->stop_count++;
    if (i < 16) {
        if (ev->form) {
            (void)summa_scheme_format_value(ev->form, st->forms[i], sizeof(st->forms[i]), false);
        }
        SummaSchemeValue lr = {};
        if (summa_scheme_debug_last_result(ctx, &lr)) {
            (void)summa_scheme_format_value(&lr, st->results[i], sizeof(st->results[i]), false);
            summa_scheme_value_free(&lr);
        }
    }
    if (i == 0) {
        return SUMMA_SCHEME_STEP_INTO; /* (+ (* 2 3) (- 10 4)) -> (* 2 3) */
    }
    if (i == 1) {
        return SUMMA_SCHEME_STEP_OVER; /* (* 2 3) -> (- 10 4), result 6 */
    }
    if (i == 2) {
        return SUMMA_SCHEME_STEP_OVER; /* (- 10 4) -> AFTER (+ ...), result 12 */
    }
    return SUMMA_SCHEME_STEP_CONTINUE;
}

static SummaSchemeStepMode stack_step_hook(SummaSchemeDebugContext* ctx, const SummaSchemeDebugEvent* ev, void* ud) {
    StepSeqState*         st = ud;
    SummaSchemeDebugFrame frames[8];
    size_t                nf = summa_scheme_debug_get_stack(ctx, frames, 8u);
    if (nf > st->max_stack) {
        st->max_stack = nf;
    }
    if (nf >= 3u && strcmp(frames[0].name, "inner") == 0 && strcmp(frames[1].name, "outer") == 0 &&
        strcmp(frames[2].name, "<top-level>") == 0) {
        st->saw_inner_stack = true;
    }
    int i = st->stop_count++;
    if (i == 0) {
        /* At (outer 5), step into body */
        return SUMMA_SCHEME_STEP_INTO;
    }
    if (i == 1) {
        /* At (+ (inner x) 1), step into */
        return SUMMA_SCHEME_STEP_INTO;
    }
    if (i == 2) {
        /* At (inner x), step into inner body */
        return SUMMA_SCHEME_STEP_INTO;
    }
    if (ev->call_depth >= 2u) {
        /* Step out from inside inner back to outer */
        return SUMMA_SCHEME_STEP_OUT;
    }
    return SUMMA_SCHEME_STEP_CONTINUE;
}

static SummaSchemeStepMode
step_over_call_hook(SummaSchemeDebugContext* ctx, const SummaSchemeDebugEvent* ev, void* ud) {
    (void)ctx;
    StepSeqState* st = ud;
    int           i  = st->stop_count++;
    if (i < 16 && ev->form) {
        (void)summa_scheme_format_value(ev->form, st->forms[i], sizeof(st->forms[i]), false);
    }
    if (i == 0) {
        return SUMMA_SCHEME_STEP_OVER;
    }
    return SUMMA_SCHEME_STEP_CONTINUE;
}

static void test_dbg_step_into_over_out_and_result(void) {
    SCOPED_GLOBAL_ENV(env)
    SCOPED_SPANS(spans)
    SCOPED_DBG(dbg, spans) {
        StepSeqState st = {};
        summa_scheme_debug_set_hook(dbg, step_seq_hook, &st);
        summa_scheme_debug_set_stop_on_entry(dbg, true);

        SummaSchemeValue       out = {};
        const SummaSchemeError err = summa_scheme_eval_cstr_debug(env, "(+ (* 2 3) (- 10 4))", "expr.scm", dbg, &out);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT_EQ(SummaSchemeIntegerType, out.type);
        SUMMA_TEST_ASSERT_EQ(12, out.value.integer.value);
        summa_scheme_value_free(&out);

        SUMMA_TEST_ASSERT(st.stop_count >= 4);
        SUMMA_TEST_ASSERT_EQ_STR("(+ (* 2 3) (- 10 4))", st.forms[0]);
        SUMMA_TEST_ASSERT_EQ_STR("(* 2 3)", st.forms[1]);
        SUMMA_TEST_ASSERT_EQ_STR("(- 10 4)", st.forms[2]);
        SUMMA_TEST_ASSERT_EQ_STR("6", st.results[2]);
        SUMMA_TEST_ASSERT_EQ_STR("(+ (* 2 3) (- 10 4))", st.forms[3]);
        SUMMA_TEST_ASSERT_EQ_STR("12", st.results[3]);
    }

    SCOPED_GLOBAL_ENV(env)
    SCOPED_SPANS(spans)
    SCOPED_DBG(dbg, spans) {
        const char*  prog = "(define (inner y) (* y 2))\n"
                            "(define (outer x) (+ (inner x) 1))\n"
                            "(outer 5)\n";
        StepSeqState st   = {};
        summa_scheme_debug_set_hook(dbg, stack_step_hook, &st);
        SUMMA_TEST_ASSERT(summa_scheme_debug_add_breakpoint(dbg, "calls.scm", 3u, 0u, nullptr) != 0u);

        SummaSchemeValue       out = {};
        const SummaSchemeError err = summa_scheme_eval_cstr_debug(env, prog, "calls.scm", dbg, &out);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT_EQ(11, out.value.integer.value);
        summa_scheme_value_free(&out);
        SUMMA_TEST_ASSERT(st.saw_inner_stack);
        SUMMA_TEST_ASSERT(st.max_stack >= 3u);
    }

    /* Verify STEP_OVER skips callee body */
    SCOPED_GLOBAL_ENV(env)
    SCOPED_SPANS(spans)
    SCOPED_DBG(dbg, spans) {
        const char*  prog = "(define (helper x) (+ x 10))\n"
                            "(begin (helper 5) 99)\n";
        StepSeqState st   = {};
        summa_scheme_debug_set_hook(dbg, step_over_call_hook, &st);
        SUMMA_TEST_ASSERT(summa_scheme_debug_add_breakpoint(dbg, "skip.scm", 2u, 8u, nullptr) != 0u);

        SummaSchemeValue       out = {};
        const SummaSchemeError err = summa_scheme_eval_cstr_debug(env, prog, "skip.scm", dbg, &out);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT_EQ(99, out.value.integer.value);
        summa_scheme_value_free(&out);
        for (int i = 0; i < st.stop_count; i++) {
            SUMMA_TEST_ASSERT(strcmp(st.forms[i], "(+ x 10)") != 0);
        }
    }
}

typedef struct {
    char   branches[32][48];
    size_t branch_count;
    char   binds[32][48];
    size_t bind_count;
    size_t call_count;
    size_t tail_call_count;
    bool   saw_macro;
    char   macro_orig[128];
    char   macro_expanded[128];
    bool   saw_expanded_span;
    bool   saw_unexpanded_arg_span;
} EventLog;

static void event_log_cb(SummaSchemeDebugContext* ctx, const SummaSchemeDebugEvent* ev, void* ud) {
    EventLog* log = ud;
    (void)ctx;
    switch (ev->kind) {
    case SUMMA_SCHEME_DBG_BRANCH:
        if (log->branch_count < 32u && ev->label) {
            snprintf(log->branches[log->branch_count++], sizeof(log->branches[0]), "%.47s", ev->label);
        }
        break;
    case SUMMA_SCHEME_DBG_BIND:
        if (log->bind_count < 32u && ev->label) {
            snprintf(log->binds[log->bind_count++], sizeof(log->binds[0]), "%.47s", ev->label);
        }
        break;
    case SUMMA_SCHEME_DBG_CALL:
        log->call_count++;
        break;
    case SUMMA_SCHEME_DBG_TAIL_CALL:
        log->tail_call_count++;
        break;
    case SUMMA_SCHEME_DBG_MACRO_EXPAND:
        log->saw_macro = true;
        if (ev->form) {
            (void)summa_scheme_format_value(ev->form, log->macro_orig, sizeof(log->macro_orig), false);
        }
        if (ev->value) {
            (void)summa_scheme_format_value(ev->value, log->macro_expanded, sizeof(log->macro_expanded), false);
        }
        break;
    case SUMMA_SCHEME_DBG_BEFORE_FORM:
        if (ev->has_span && ev->span.is_expanded) {
            log->saw_expanded_span = true;
        }
        if (ev->has_span && !ev->span.is_expanded && ev->span.start_line == 4u && ev->span.start_col == 9u) {
            log->saw_unexpanded_arg_span = true;
        }
        break;
    case SUMMA_SCHEME_DBG_AFTER_FORM:
        break;
    }
}

static bool log_has_str(char arr[32][48], size_t n, const char* needle) {
    for (size_t i = 0; i < n; i++) {
        if (strcmp(arr[i], needle) == 0) {
            return true;
        }
    }
    return false;
}

static void test_dbg_branch_events(void) {
    SCOPED_GLOBAL_ENV(env)
    SCOPED_SPANS(spans)
    SCOPED_DBG(dbg, spans) {
        EventLog log = {};
        summa_scheme_debug_set_event_callback(dbg, event_log_cb, &log);
        const char*            prog = "(if #t 1 2)\n"
                                      "(if #f 1 2)\n"
                                      "(if #f 1)\n"
                                      "(when #t 1)\n"
                                      "(unless #t 1)\n"
                                      "(cond (#f 1) (#t 2))\n"
                                      "(cond (#f 1) (else 3))\n"
                                      "(case 'b ((a) 1) ((b) 2))\n"
                                      "(case 'z ((a) 1) (else 3))\n"
                                      "(and #f 42)\n"
                                      "(and #t 42)\n"
                                      "(or #t 42)\n"
                                      "(or #f 42)\n";
        SummaSchemeValue       out  = {};
        const SummaSchemeError err  = summa_scheme_eval_cstr_debug(env, prog, "branches.scm", dbg, &out);
        SUMMA_TEST_ASSERT(!err.had);
        summa_scheme_value_free(&out);

        SUMMA_TEST_ASSERT(log_has_str(log.branches, log.branch_count, "if:then"));
        SUMMA_TEST_ASSERT(log_has_str(log.branches, log.branch_count, "if:else"));
        SUMMA_TEST_ASSERT(log_has_str(log.branches, log.branch_count, "if:none"));
        SUMMA_TEST_ASSERT(log_has_str(log.branches, log.branch_count, "when:taken"));
        SUMMA_TEST_ASSERT(log_has_str(log.branches, log.branch_count, "unless:skipped"));
        SUMMA_TEST_ASSERT(log_has_str(log.branches, log.branch_count, "cond:#1"));
        SUMMA_TEST_ASSERT(log_has_str(log.branches, log.branch_count, "cond:else"));
        SUMMA_TEST_ASSERT(log_has_str(log.branches, log.branch_count, "case:#1"));
        SUMMA_TEST_ASSERT(log_has_str(log.branches, log.branch_count, "case:else"));
        SUMMA_TEST_ASSERT(log_has_str(log.branches, log.branch_count, "and:short-circuit"));
        SUMMA_TEST_ASSERT(log_has_str(log.branches, log.branch_count, "and:next"));
        SUMMA_TEST_ASSERT(log_has_str(log.branches, log.branch_count, "or:short-circuit"));
        SUMMA_TEST_ASSERT(log_has_str(log.branches, log.branch_count, "or:next"));
    }
}

typedef struct {
    bool    checked_closure;
    bool    saw_local_x;
    bool    saw_capture_n;
    bool    watch_ok;
    int64_t watch_val;
    int64_t caller_watch_val;
} ClosureInspectState;

static SummaSchemeStepMode
closure_inspect_hook(SummaSchemeDebugContext* ctx, const SummaSchemeDebugEvent* ev, void* ud) {
    ClosureInspectState*  st = ud;
    SummaSchemeDebugFrame frames[8];
    size_t                nf = summa_scheme_debug_get_stack(ctx, frames, 8u);
    if (nf >= 2u && !st->checked_closure) {
        SummaSchemeDebugBinding binds[32];
        size_t nb = summa_scheme_debug_collect_bindings(ctx, frames[0].env, frames[0].proc, false, binds, 32u);
        for (size_t i = 0; i < nb; i++) {
            if (strcmp(binds[i].name, "x") == 0 && !binds[i].is_capture) {
                st->saw_local_x = true;
            }
            if (strcmp(binds[i].name, "n") == 0 && binds[i].is_capture) {
                st->saw_capture_n = true;
            }
        }
        SummaSchemeValue wv = {};
        if (!summa_scheme_debug_eval_in_env(ctx, ev->env, "(+ x n)", &wv).had && wv.type == SummaSchemeIntegerType) {
            st->watch_ok  = true;
            st->watch_val = wv.value.integer.value;
        }
        summa_scheme_value_free(&wv);

        /* Also evaluate watch in caller frame */
        if (nf >= 2u) {
            SummaSchemeValue cv = {};
            if (!summa_scheme_debug_eval_in_env(ctx, frames[1].env, "caller-v", &cv).had &&
                cv.type == SummaSchemeIntegerType) {
                st->caller_watch_val = cv.value.integer.value;
            }
            summa_scheme_value_free(&cv);
        }
        st->checked_closure = true;
    }
    return SUMMA_SCHEME_STEP_CONTINUE;
}

static void test_dbg_bind_events_closures_and_watch_eval(void) {
    SCOPED_GLOBAL_ENV(env)
    SCOPED_SPANS(spans)
    SCOPED_DBG(dbg, spans) {
        EventLog            log = {};
        ClosureInspectState st  = {};
        summa_scheme_debug_set_event_callback(dbg, event_log_cb, &log);
        summa_scheme_debug_set_hook(dbg, closure_inspect_hook, &st);

        const char* prog = "(define caller-v 100)\n"
                           "(define (make-adder n) (lambda (x) (+ x n)))\n"
                           "(define add5 (make-adder 5))\n"
                           "(let ((a 1)) (set! a 2) a)\n"
                           "(let* ((b 3) (c (+ b 1))) c)\n"
                           "(letrec ((even-fn (lambda (k) (if (= k 0) #t (odd-fn (- k 1)))))\n"
                           "         (odd-fn (lambda (k) (if (= k 0) #f (even-fn (- k 1))))))\n"
                           "  (even-fn 2))\n"
                           "(add5 7)\n";
        /* Break at (+ x n) on line 2 col 36 */
        SUMMA_TEST_ASSERT(summa_scheme_debug_add_breakpoint(dbg, "closure.scm", 2u, 36u, nullptr) != 0u);

        SummaSchemeValue       out = {};
        const SummaSchemeError err = summa_scheme_eval_cstr_debug(env, prog, "closure.scm", dbg, &out);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT_EQ(12, out.value.integer.value);
        summa_scheme_value_free(&out);

        SUMMA_TEST_ASSERT(log_has_str(log.binds, log.bind_count, "caller-v"));
        SUMMA_TEST_ASSERT(log_has_str(log.binds, log.bind_count, "make-adder"));
        SUMMA_TEST_ASSERT(log_has_str(log.binds, log.bind_count, "a"));
        SUMMA_TEST_ASSERT(log_has_str(log.binds, log.bind_count, "b"));
        SUMMA_TEST_ASSERT(log_has_str(log.binds, log.bind_count, "c"));
        SUMMA_TEST_ASSERT(log_has_str(log.binds, log.bind_count, "even-fn"));
        SUMMA_TEST_ASSERT(log_has_str(log.binds, log.bind_count, "odd-fn"));

        SUMMA_TEST_ASSERT(st.checked_closure);
        SUMMA_TEST_ASSERT(st.saw_local_x);
        SUMMA_TEST_ASSERT(st.saw_capture_n);
        SUMMA_TEST_ASSERT(st.watch_ok);
        SUMMA_TEST_ASSERT_EQ(12, st.watch_val);
        SUMMA_TEST_ASSERT_EQ(100, st.caller_watch_val);
    }
}

typedef struct {
    bool     saw_tail_frame;
    uint32_t max_tail_count;
    size_t   max_stack_depth;
} TailState;

static SummaSchemeStepMode tail_bp_hook(SummaSchemeDebugContext* ctx, const SummaSchemeDebugEvent* ev, void* ud) {
    TailState* st = ud;
    (void)ev;
    SummaSchemeDebugFrame frames[16];
    size_t                nf = summa_scheme_debug_get_stack(ctx, frames, 16u);
    if (nf > st->max_stack_depth) {
        st->max_stack_depth = nf;
    }
    if (nf >= 1u && frames[0].is_tail) {
        st->saw_tail_frame = true;
        if (frames[0].tail_count > st->max_tail_count) {
            st->max_tail_count = frames[0].tail_count;
        }
    }
    return SUMMA_SCHEME_STEP_CONTINUE;
}

static void test_dbg_tail_call_chain(void) {
    SCOPED_GLOBAL_ENV(env)
    SCOPED_SPANS(spans)
    SCOPED_DBG(dbg, spans) {
        EventLog  log = {};
        TailState tst = {};
        summa_scheme_debug_set_event_callback(dbg, event_log_cb, &log);
        summa_scheme_debug_set_hook(dbg, tail_bp_hook, &tst);

        const char* prog = "(define (countdown n)\n"
                           "  (if (= n 0)\n"
                           "      'done\n"
                           "      (countdown (- n 1))))\n"
                           "(countdown 5000)\n";
        /* Hit only when n == 0 to inspect accumulated tail_count */
        SUMMA_TEST_ASSERT(summa_scheme_debug_add_breakpoint(dbg, "tail.scm", 2u, 0u, "(= n 0)") != 0u);

        SummaSchemeValue       out = {};
        const SummaSchemeError err = summa_scheme_eval_cstr_debug(env, prog, "tail.scm", dbg, &out);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT_EQ(SummaSchemeSymbolType, out.type);
        SUMMA_TEST_ASSERT_EQ_STR("done", out.value.symbol.value->value);
        summa_scheme_value_free(&out);

        SUMMA_TEST_ASSERT(log.tail_call_count >= 5000u);
        SUMMA_TEST_ASSERT(tst.saw_tail_frame);
        SUMMA_TEST_ASSERT(tst.max_tail_count >= 5000u);
        SUMMA_TEST_ASSERT(tst.max_stack_depth <= 3u);
    }
}

static void test_dbg_macro_expansion_spans(void) {
    SCOPED_GLOBAL_ENV(env)
    SCOPED_SPANS(spans)
    SCOPED_DBG(dbg, spans) {
        EventLog log = {};
        summa_scheme_debug_set_event_callback(dbg, event_log_cb, &log);

        const char*            prog = "(define-syntax my-add\n"
                                      "  (syntax-rules ()\n"
                                      "    ((my-add a b) (+ a b))))\n"
                                      "(my-add (* 2 3) 4)\n";
        SummaSchemeValue       out  = {};
        const SummaSchemeError err  = summa_scheme_eval_cstr_debug(env, prog, "mac.scm", dbg, &out);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT_EQ(10, out.value.integer.value);
        summa_scheme_value_free(&out);

        SUMMA_TEST_ASSERT(log.saw_macro);
        SUMMA_TEST_ASSERT(log.saw_expanded_span);
        SUMMA_TEST_ASSERT(log.saw_unexpanded_arg_span);

        const char* orig = nullptr;
        const char* exp  = nullptr;
        SUMMA_TEST_ASSERT(summa_scheme_debug_last_macro(dbg, &orig, &exp));
        SUMMA_TEST_ASSERT(strstr(orig, "my-add") != nullptr);
        SUMMA_TEST_ASSERT(strstr(exp, "+") != nullptr);
    }
}

typedef struct {
    int      hit_count;
    int64_t  hit_i[4];
    uint32_t hit_col[4];
} BpState;

static SummaSchemeStepMode bp_hook(SummaSchemeDebugContext* ctx, const SummaSchemeDebugEvent* ev, void* ud) {
    BpState* st = ud;
    if (st->hit_count < 4) {
        st->hit_col[st->hit_count] = ev->span.start_col;
        SummaSchemeValue iv        = {};
        if (!summa_scheme_debug_eval_in_env(ctx, ev->env, "i", &iv).had && iv.type == SummaSchemeIntegerType) {
            st->hit_i[st->hit_count] = iv.value.integer.value;
        }
        summa_scheme_value_free(&iv);
    }
    st->hit_count++;
    return SUMMA_SCHEME_STEP_CONTINUE;
}

static void test_dbg_breakpoints_col_and_conditional(void) {
    /* Column-specific breakpoint on multi-form line */
    SCOPED_GLOBAL_ENV(env)
    SCOPED_SPANS(spans)
    SCOPED_DBG(dbg, spans) {
        BpState st = {};
        summa_scheme_debug_set_hook(dbg, bp_hook, &st);
        const char* prog = "(+ (* 2 3) (- 10 4))\n";
        /* Break specifically on (- 10 4) at col 12 */
        SUMMA_TEST_ASSERT(summa_scheme_debug_add_breakpoint(dbg, "col.scm", 1u, 12u, nullptr) != 0u);

        SummaSchemeValue       out = {};
        const SummaSchemeError err = summa_scheme_eval_cstr_debug(env, prog, "col.scm", dbg, &out);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT_EQ(12, out.value.integer.value);
        summa_scheme_value_free(&out);

        SUMMA_TEST_ASSERT_EQ(1, st.hit_count);
        SUMMA_TEST_ASSERT_EQ(12u, st.hit_col[0]);
    }

    /* Conditional breakpoint in loop */
    SCOPED_GLOBAL_ENV(env)
    SCOPED_SPANS(spans)
    SCOPED_DBG(dbg, spans) {
        BpState st = {};
        summa_scheme_debug_set_hook(dbg, bp_hook, &st);
        const char* prog = "(let loop ((i 0))\n"
                           "  (if (= i 10)\n"
                           "      i\n"
                           "      (loop (+ i 1))))\n";
        SUMMA_TEST_ASSERT(summa_scheme_debug_add_breakpoint(dbg, "cond.scm", 2u, 0u, "(= i 7)") != 0u);

        SummaSchemeValue       out = {};
        const SummaSchemeError err = summa_scheme_eval_cstr_debug(env, prog, "cond.scm", dbg, &out);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT_EQ(10, out.value.integer.value);
        summa_scheme_value_free(&out);

        SUMMA_TEST_ASSERT_EQ(1, st.hit_count);
        SUMMA_TEST_ASSERT_EQ(7, st.hit_i[0]);
    }
}

static SummaSchemeStepMode
abort_after_5_hook(SummaSchemeDebugContext* ctx, const SummaSchemeDebugEvent* ev, void* ud) {
    (void)ctx;
    (void)ev;
    int* count = ud;
    (*count)++;
    if (*count >= 5) {
        return SUMMA_SCHEME_STEP_ABORT;
    }
    return SUMMA_SCHEME_STEP_INTO;
}

static void test_dbg_callcc_dynamic_wind_and_abort(void) {
    /* call/cc + dynamic-wind under step_into */
    SCOPED_GLOBAL_ENV(env)
    SCOPED_SPANS(spans)
    SCOPED_DBG(dbg, spans) {
        int steps = 0;
        summa_scheme_debug_set_event_callback(dbg, nullptr, nullptr);
        const char* prog = "(let ((log '()))\n"
                           "  (call/cc\n"
                           "    (lambda (exit)\n"
                           "      (dynamic-wind\n"
                           "        (lambda () (set! log (cons 'in log)))\n"
                           "        (lambda () (set! log (cons 'body log)) (exit (reverse log)))\n"
                           "        (lambda () (set! log (cons 'out log))))))\n"
                           "  log)\n";
        summa_scheme_debug_set_step_mode(dbg, SUMMA_SCHEME_STEP_INTO);
        (void)steps;
        SummaSchemeValue       out = {};
        const SummaSchemeError err = summa_scheme_eval_cstr_debug(env, prog, "cc.scm", dbg, &out);
        SUMMA_TEST_ASSERT(!err.had);
        char buf[128] = {};
        SUMMA_TEST_ASSERT(summa_scheme_format_value(&out, buf, sizeof(buf), false));
        SUMMA_TEST_ASSERT_EQ_STR("(out body in)", buf);
        summa_scheme_value_free(&out);
    }

    /* Clean abort from infinite loop */
    SCOPED_GLOBAL_ENV(env)
    SCOPED_SPANS(spans)
    SCOPED_DBG(dbg, spans) {
        int count = 0;
        summa_scheme_debug_set_hook(dbg, abort_after_5_hook, &count);
        summa_scheme_debug_set_stop_on_entry(dbg, true);

        SummaSchemeValue       out = {};
        const SummaSchemeError err = summa_scheme_eval_cstr_debug(env, "(let loop () (loop))", "inf.scm", dbg, &out);
        SUMMA_TEST_ASSERT(err.had);
        SUMMA_TEST_ASSERT(summa_scheme_debug_was_aborted(dbg));
        SUMMA_TEST_ASSERT_EQ(5, count);
        summa_scheme_value_free(&out);
    }
}

static SummaSchemeStepMode
count_pauses_hook(SummaSchemeDebugContext* ctx, const SummaSchemeDebugEvent* event, void* userdata) {
    (void)ctx;
    int* const pauses = userdata;
    *pauses += event->stop_reason == SUMMA_SCHEME_STOP_PAUSE;
    return SUMMA_SCHEME_STEP_CONTINUE;
}

/* Another thread can ask before the evaluation has begun. The request holds for that evaluation only. */
static void test_dbg_requests_before_eval(void) {
    SCOPED_GLOBAL_ENV(env)
    SCOPED_SPANS(spans)
    SCOPED_DBG(dbg, spans) {
        int pauses = 0;
        summa_scheme_debug_set_hook(dbg, count_pauses_hook, &pauses);
        summa_scheme_debug_request_pause(dbg);
        for (int i = 0; i < 2; ++i) {
            SummaSchemeValue out = {};
            SUMMA_TEST_ASSERT(!summa_scheme_eval_cstr_debug(env, "(+ 1 2)", "sum.scm", dbg, &out).had);
            SUMMA_TEST_ASSERT_EQ(1, pauses);
            summa_scheme_value_free(&out);
        }

        summa_scheme_debug_request_abort(dbg);
        for (int i = 0; i < 2; ++i) {
            SummaSchemeValue out = {};
            SUMMA_TEST_ASSERT_EQ(i == 0, summa_scheme_eval_cstr_debug(env, "(+ 1 2)", "sum.scm", dbg, &out).had);
            SUMMA_TEST_ASSERT_EQ(i == 0, summa_scheme_debug_was_aborted(dbg));
            summa_scheme_value_free(&out);
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("scheme_dbg", argc, argv);
    SUMMA_TEST_RUN(test_dbg_value_size_invariant_and_spans);
    SUMMA_TEST_RUN(test_dbg_step_into_over_out_and_result);
    SUMMA_TEST_RUN(test_dbg_branch_events);
    SUMMA_TEST_RUN(test_dbg_bind_events_closures_and_watch_eval);
    SUMMA_TEST_RUN(test_dbg_tail_call_chain);
    SUMMA_TEST_RUN(test_dbg_macro_expansion_spans);
    SUMMA_TEST_RUN(test_dbg_breakpoints_col_and_conditional);
    SUMMA_TEST_RUN(test_dbg_callcc_dynamic_wind_and_abort);
    SUMMA_TEST_RUN(test_dbg_requests_before_eval);
    return summa_test_end();
}
