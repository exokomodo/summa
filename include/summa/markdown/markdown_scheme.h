#ifndef SUMMA_MARKDOWN_SCHEME_H
#define SUMMA_MARKDOWN_SCHEME_H

/*
 * summa/markdown/markdown_scheme.h — (summa markdown) R7RS Scheme bindings.
 *
 * Exposes:
 *   markdown->html, markdown->ansi, markdown->plain, markdown->ast, markdown-toc
 *
 * Zero external dependencies. C23.
 * Define SUMMA_MARKDOWN_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_MARKDOWN_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/markdown/markdown.h>

bool summa_md_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_MARKDOWN_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_MARKDOWN_SCHEME_IMPLEMENTATION
#ifndef SUMMA_MARKDOWN_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_MARKDOWN_SCHEME_IMPLEMENTATION_ONCE

#include <string.h>

static bool summa_md_scm__is_sym(const SummaSchemeValue* v, const char* name) {
    return v && v->type == SummaSchemeSymbolType && v->value.symbol.value &&
           strcmp(v->value.symbol.value->value, name) == 0;
}

static bool summa_md_scm__make_str(const char* s, size_t len, SummaSchemeValue* out) {
    SummaString ss = summa_scheme_string_make_n(s ? s : "", len);
    if (!ss) {
        return false;
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return true;
}

static bool summa_md_scm__push_kv(SummaSchemeValue* alist, const char* key, SummaSchemeValue val) {
    SummaSchemeValue pair = summa_scheme_pair_make(summa_make_scheme_symbol(key), val);
    *alist                = summa_scheme_pair_make(pair, *alist);
    return true;
}

static bool summa_md_scm__parse_opts(const SummaSchemeValue* v,
                                     SummaMdParseOptions*    popts,
                                     SummaMdHtmlOptions*     hopts,
                                     SummaMdAnsiOptions*     aopts) {
    SummaSchemeValue cur = *v;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* kv = &cur.value.pair->car;
        if (kv->type != SummaSchemePairType || !kv->value.pair) {
            return false;
        }
        const SummaSchemeValue* k   = &kv->value.pair->car;
        const SummaSchemeValue* val = &kv->value.pair->cdr;
        if (val->type == SummaSchemeBooleanType) {
            bool b = val->value.boolean.value;
            if (popts && summa_md_scm__is_sym(k, "gfm-tables?")) {
                popts->gfm_tables = b;
            } else if (popts && summa_md_scm__is_sym(k, "gfm-strikethrough?")) {
                popts->gfm_strikethrough = b;
            } else if (popts && summa_md_scm__is_sym(k, "gfm-tasklists?")) {
                popts->gfm_tasklists = b;
            } else if (popts && summa_md_scm__is_sym(k, "gfm-autolinks?")) {
                popts->gfm_autolinks = b;
            } else if (hopts && summa_md_scm__is_sym(k, "safe-urls?")) {
                hopts->safe_urls = b;
            } else if (hopts && summa_md_scm__is_sym(k, "escape-raw-html?")) {
                hopts->escape_raw_html = b;
            } else if (hopts && summa_md_scm__is_sym(k, "hard-breaks?")) {
                hopts->hard_breaks = b;
            } else if (hopts && summa_md_scm__is_sym(k, "heading-ids?")) {
                hopts->heading_ids = b;
            } else if (aopts && summa_md_scm__is_sym(k, "use-color?")) {
                aopts->use_color = b;
            }
        } else if (val->type == SummaSchemeIntegerType && val->value.integer.value >= 0) {
            if (aopts && summa_md_scm__is_sym(k, "wrap-width")) {
                aopts->wrap_width = (size_t)val->value.integer.value;
            }
        }
        cur = cur.value.pair->cdr;
    }
    return cur.type == SummaSchemeNullType;
}

static const char* summa_md_scm__align_str(SummaMdAlign align) {
    switch (align) {
    case SUMMA_MD_ALIGN_LEFT:
        return "left";
    case SUMMA_MD_ALIGN_CENTER:
        return "center";
    case SUMMA_MD_ALIGN_RIGHT:
        return "right";
    default:
        return "none";
    }
}

static bool summa_md_scm__node_to_scheme(const SummaMdNode* node, SummaSchemeValue* out) {
    SummaSchemeValue list = summa_make_scheme_null();
    if (node->child_count > 0u) {
        SummaSchemeValue kids = summa_make_scheme_null();
        for (size_t i = node->child_count; i > 0u; --i) {
            SummaSchemeValue child = summa_make_scheme_unspecified();
            if (!summa_md_scm__node_to_scheme(node->children[i - 1u], &child)) {
                summa_scheme_value_free(&kids);
                return false;
            }
            kids = summa_scheme_pair_make(child, kids);
        }
        summa_md_scm__push_kv(&list, "children", kids);
    }
    if (node->type == SUMMA_MD_TABLE_CELL) {
        summa_md_scm__push_kv(&list, "align", summa_make_scheme_symbol(summa_md_scm__align_str(node->align)));
        summa_md_scm__push_kv(&list, "header?", summa_make_scheme_boolean(node->is_header));
    }
    if (node->type == SUMMA_MD_LIST_ITEM && node->is_task) {
        summa_md_scm__push_kv(&list, "checked?", summa_make_scheme_boolean(node->task_checked));
        summa_md_scm__push_kv(&list, "task?", summa_make_scheme_boolean(true));
    }
    if (node->type == SUMMA_MD_LIST) {
        summa_md_scm__push_kv(&list, "tight?", summa_make_scheme_boolean(node->tight));
        if (node->ordered) {
            summa_md_scm__push_kv(&list, "start", summa_make_scheme_integer(node->level));
        }
        summa_md_scm__push_kv(&list, "ordered?", summa_make_scheme_boolean(node->ordered));
    }
    if (node->type == SUMMA_MD_HEADING) {
        summa_md_scm__push_kv(&list, "level", summa_make_scheme_integer(node->level));
    }
    if (node->title_len > 0u) {
        SummaSchemeValue tv = summa_make_scheme_unspecified();
        if (!summa_md_scm__make_str(node->title, node->title_len, &tv)) {
            summa_scheme_value_free(&list);
            return false;
        }
        summa_md_scm__push_kv(&list, "title", tv);
    }
    if (node->url) {
        SummaSchemeValue uv = summa_make_scheme_unspecified();
        if (!summa_md_scm__make_str(node->url, node->url_len, &uv)) {
            summa_scheme_value_free(&list);
            return false;
        }
        summa_md_scm__push_kv(&list, "url", uv);
    }
    if (node->info_len > 0u) {
        SummaSchemeValue iv = summa_make_scheme_unspecified();
        if (!summa_md_scm__make_str(node->info, node->info_len, &iv)) {
            summa_scheme_value_free(&list);
            return false;
        }
        summa_md_scm__push_kv(&list, "info", iv);
    }
    if (node->text) {
        SummaSchemeValue xv = summa_make_scheme_unspecified();
        if (!summa_md_scm__make_str(node->text, node->text_len, &xv)) {
            summa_scheme_value_free(&list);
            return false;
        }
        summa_md_scm__push_kv(&list, "text", xv);
    }
    summa_md_scm__push_kv(&list, "type", summa_make_scheme_symbol(summa_md_node_type_str(node->type)));
    *out = list;
    return true;
}

static SummaSchemeError summa_md_scm_to_html([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("markdown->html - expects (string [opts])");
    }
    SummaMdParseOptions popts = summa_md_parse_options_default();
    SummaMdHtmlOptions  hopts = summa_md_html_options_default();
    if (args->length == 2u && !summa_md_scm__parse_opts(&args->value[1], &popts, &hopts, nullptr)) {
        return summa_make_error("markdown->html - invalid opts alist");
    }
    SummaString   s   = args->value[0].value.string.value;
    SummaMdBuffer buf = {0};
    SummaMdError  err = summa_md_to_html(s->value, s->length, &popts, &hopts, &buf);
    if (err != SUMMA_MD_OK) {
        return summa_make_error(summa_md_error_str(err));
    }
    bool ok = summa_md_scm__make_str(buf.data ? buf.data : "", buf.len, out);
    summa_md_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("markdown->html - out of memory");
}

static SummaSchemeError summa_md_scm_to_ansi([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("markdown->ansi - expects (string [opts])");
    }
    SummaMdParseOptions popts = summa_md_parse_options_default();
    SummaMdAnsiOptions  aopts = summa_md_ansi_options_default();
    if (args->length == 2u && !summa_md_scm__parse_opts(&args->value[1], &popts, nullptr, &aopts)) {
        return summa_make_error("markdown->ansi - invalid opts alist");
    }
    SummaString   s   = args->value[0].value.string.value;
    SummaMdBuffer buf = {0};
    SummaMdError  err = summa_md_to_ansi(s->value, s->length, &popts, &aopts, &buf);
    if (err != SUMMA_MD_OK) {
        return summa_make_error(summa_md_error_str(err));
    }
    bool ok = summa_md_scm__make_str(buf.data ? buf.data : "", buf.len, out);
    summa_md_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("markdown->ansi - out of memory");
}

static SummaSchemeError summa_md_scm_to_plain([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("markdown->plain - expects (string)");
    }
    SummaString  s   = args->value[0].value.string.value;
    SummaMdNode* doc = nullptr;
    SummaMdError err = summa_md_parse(s->value, s->length, nullptr, &doc);
    if (err != SUMMA_MD_OK) {
        return summa_make_error(summa_md_error_str(err));
    }
    SummaMdBuffer buf = {0};
    err               = summa_md_render_plain(doc, &buf);
    summa_md_node_free(doc);
    if (err != SUMMA_MD_OK) {
        return summa_make_error(summa_md_error_str(err));
    }
    bool ok = summa_md_scm__make_str(buf.data ? buf.data : "", buf.len, out);
    summa_md_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("markdown->plain - out of memory");
}

static SummaSchemeError summa_md_scm_to_ast([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("markdown->ast - expects (string)");
    }
    SummaString  s   = args->value[0].value.string.value;
    SummaMdNode* doc = nullptr;
    SummaMdError err = summa_md_parse(s->value, s->length, nullptr, &doc);
    if (err != SUMMA_MD_OK) {
        return summa_make_error(summa_md_error_str(err));
    }
    bool ok = summa_md_scm__node_to_scheme(doc, out);
    summa_md_node_free(doc);
    return ok ? summa_success() : summa_make_error("markdown->ast - out of memory");
}

static SummaSchemeError summa_md_scm_toc([[maybe_unused]] const SummaSchemeEnvironment env,
                                         const SummaList                               args,
                                         [[maybe_unused]] void*                        userdata,
                                         SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("markdown-toc - expects (string)");
    }
    SummaString  s   = args->value[0].value.string.value;
    SummaMdNode* doc = nullptr;
    SummaMdError err = summa_md_parse(s->value, s->length, nullptr, &doc);
    if (err != SUMMA_MD_OK) {
        return summa_make_error(summa_md_error_str(err));
    }
    SummaMdToc toc = {0};
    err            = summa_md_extract_toc(doc, &toc);
    summa_md_node_free(doc);
    if (err != SUMMA_MD_OK) {
        return summa_make_error(summa_md_error_str(err));
    }
    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t i = toc.count; i > 0u; --i) {
        const SummaMdTocEntry* e  = &toc.entries[i - 1u];
        SummaSchemeValue       tv = summa_make_scheme_unspecified();
        SummaSchemeValue       sv = summa_make_scheme_unspecified();
        if (!summa_md_scm__make_str(e->text, e->text_len, &tv) || !summa_md_scm__make_str(e->slug, e->slug_len, &sv)) {
            summa_scheme_value_free(&tv);
            summa_scheme_value_free(&sv);
            summa_scheme_value_free(&list);
            summa_md_toc_free(&toc);
            return summa_make_error("markdown-toc - out of memory");
        }
        SummaSchemeValue entry = summa_make_scheme_null();
        summa_md_scm__push_kv(&entry, "slug", sv);
        summa_md_scm__push_kv(&entry, "text", tv);
        summa_md_scm__push_kv(&entry, "level", summa_make_scheme_integer(e->level));
        list = summa_scheme_pair_make(entry, list);
    }
    summa_md_toc_free(&toc);
    *out = list;
    return summa_success();
}

bool summa_md_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"markdown->html", summa_md_scm_to_html},
        {"markdown->ansi", summa_md_scm_to_ansi},
        {"markdown->plain", summa_md_scm_to_plain},
        {"markdown->ast", summa_md_scm_to_ast},
        {"markdown-toc", summa_md_scm_toc},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_MARKDOWN_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_MARKDOWN_SCHEME_IMPLEMENTATION */
