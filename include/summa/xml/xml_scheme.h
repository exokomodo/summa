#ifndef SUMMA_XML_SCHEME_H
#define SUMMA_XML_SCHEME_H

/*
 * summa/xml/xml_scheme.h — (summa xml) SXML R7RS Scheme bindings for summa/xml.
 * Single-file STB-style C23 header. Zero external dependencies.
 *
 * Define SUMMA_XML_SCHEME_IMPLEMENTATION in one translation unit before
 * including this header.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/xml/xml.h>

/* Registers XML/SXML procedures into `env`. */
bool summa_xml_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_XML_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_XML_SCHEME_IMPLEMENTATION
#ifndef SUMMA_XML_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_XML_SCHEME_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static _Thread_local char SUMMA_XML_SCM__ERR[384];

static bool summa_xml_scm__eq_ci(const char* a, const char* b) {
    if (!a || !b)
        return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static bool summa_xml_scm__key_matches(const SummaSchemeValue* k, const char* target) {
    if (!k || !target)
        return false;
    if (k->type == SummaSchemeSymbolType && k->value.symbol.value)
        return summa_xml_scm__eq_ci(k->value.symbol.value->value, target);
    if (k->type == SummaSchemeStringType && k->value.string.value && k->value.string.value->value)
        return summa_xml_scm__eq_ci(k->value.string.value->value, target);
    return false;
}

static const SummaSchemeValue* summa_xml_scm__entry_val(const SummaSchemeValue* entry, SummaSchemeValue* storage) {
    if (!entry || entry->type != SummaSchemePairType || !entry->value.pair)
        return nullptr;
    const SummaSchemeValue* cdr = &entry->value.pair->cdr;
    if (cdr->type == SummaSchemePairType && cdr->value.pair && cdr->value.pair->cdr.type == SummaSchemeNullType) {
        *storage = cdr->value.pair->car;
        return storage;
    }
    *storage = *cdr;
    return storage;
}

static SummaSchemeValue summa_xml_scm__node_to_sxml(const SummaXmlNode* node) {
    if (node->kind == SUMMA_XML_TEXT || node->kind == SUMMA_XML_CDATA) {
        return (SummaSchemeValue){
            .type               = SummaSchemeStringType,
            .value.string.value = summa_scheme_string_make_n(node->text ? node->text : "", node->text_len),
        };
    }
    if (node->kind != SUMMA_XML_ELEMENT)
        return summa_make_scheme_null();

    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t i = node->child_count; i > 0u; --i) {
        const SummaXmlNode* ch = node->children[i - 1u];
        if (ch->kind == SUMMA_XML_ELEMENT || ch->kind == SUMMA_XML_TEXT || ch->kind == SUMMA_XML_CDATA)
            list = summa_scheme_pair_make(summa_xml_scm__node_to_sxml(ch), list);
    }
    if (node->attr_count > 0u) {
        SummaSchemeValue attrs = summa_make_scheme_null();
        for (size_t i = node->attr_count; i > 0u; --i) {
            SummaSchemeValue pair = summa_scheme_list_from_array(
                (SummaSchemeValue[2]){
                    summa_make_scheme_symbol(node->attrs[i - 1u].name),
                    summa_make_scheme_string(node->attrs[i - 1u].value),
                },
                2u);
            attrs = summa_scheme_pair_make(pair, attrs);
        }
        attrs = summa_scheme_pair_make(summa_make_scheme_symbol("@"), attrs);
        list  = summa_scheme_pair_make(attrs, list);
    }
    return summa_scheme_pair_make(summa_make_scheme_symbol(node->name), list);
}

static SummaXmlNode* summa_xml_scm__sxml_to_node(const SummaSchemeValue* val, size_t depth) {
    if (!val || depth > 256u)
        return nullptr;
    if (val->type == SummaSchemeStringType && val->value.string.value) {
        return summa_xml_node_new_text(val->value.string.value->value ? val->value.string.value->value : "",
                                       val->value.string.value->length);
    }
    if (val->type != SummaSchemePairType || !val->value.pair)
        return nullptr;

    const SummaSchemeValue* tag = &val->value.pair->car;
    const char*             t   = nullptr;
    if (tag->type == SummaSchemeSymbolType && tag->value.symbol.value)
        t = tag->value.symbol.value->value;
    else if (tag->type == SummaSchemeStringType && tag->value.string.value)
        t = tag->value.string.value->value;
    if (!t || !*t)
        return nullptr;

    SummaXmlNode* elem = summa_xml_node_new_element(t);
    if (!elem)
        return nullptr;

    SummaSchemeValue cur = val->value.pair->cdr;
    if (cur.type == SummaSchemePairType && cur.value.pair && cur.value.pair->car.type == SummaSchemePairType &&
        cur.value.pair->car.value.pair) {
        const SummaSchemeValue* maybe_at = &cur.value.pair->car;
        if (maybe_at->value.pair->car.type == SummaSchemeSymbolType && maybe_at->value.pair->car.value.symbol.value &&
            strcmp(maybe_at->value.pair->car.value.symbol.value->value, "@") == 0) {
            SummaSchemeValue ac = maybe_at->value.pair->cdr;
            while (ac.type == SummaSchemePairType && ac.value.pair) {
                const SummaSchemeValue* ae         = &ac.value.pair->car;
                SummaSchemeValue        av_storage = {0};
                const SummaSchemeValue* av         = summa_xml_scm__entry_val(ae, &av_storage);
                if (ae->type == SummaSchemePairType && av && av->type == SummaSchemeStringType &&
                    av->value.string.value && av->value.string.value->value) {
                    const char* an = nullptr;
                    if (ae->value.pair->car.type == SummaSchemeSymbolType && ae->value.pair->car.value.symbol.value)
                        an = ae->value.pair->car.value.symbol.value->value;
                    else if (ae->value.pair->car.type == SummaSchemeStringType &&
                             ae->value.pair->car.value.string.value)
                        an = ae->value.pair->car.value.string.value->value;
                    if (an && !summa_xml_node_set_attr(elem, an, av->value.string.value->value)) {
                        summa_xml_node_free(elem);
                        return nullptr;
                    }
                }
                ac = ac.value.pair->cdr;
            }
            cur = cur.value.pair->cdr;
        }
    }

    while (cur.type == SummaSchemePairType && cur.value.pair) {
        SummaXmlNode* ch = summa_xml_scm__sxml_to_node(&cur.value.pair->car, depth + 1u);
        if (!ch || !summa_xml_node_append_child(elem, ch)) {
            summa_xml_node_free(ch);
            summa_xml_node_free(elem);
            return nullptr;
        }
        cur = cur.value.pair->cdr;
    }
    return elem;
}

static SummaSchemeError summa_xml_scm__native_parse([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    [[maybe_unused]] void*                        userdata,
                                                    SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("xml-parse - expects 1 string argument");
    }
    SummaString         s   = args->value[0].value.string.value;
    SummaXmlParseResult res = summa_xml_parse(s->value ? s->value : "", s->length, nullptr);
    if (res.status != SUMMA_XML_OK) {
        snprintf(SUMMA_XML_SCM__ERR,
                 sizeof(SUMMA_XML_SCM__ERR),
                 "xml-parse - line %zu col %zu: %s",
                 res.error_line,
                 res.error_col,
                 res.error_msg[0] ? res.error_msg : summa_xml_status_str(res.status));
        return summa_make_error(SUMMA_XML_SCM__ERR);
    }
    *out = summa_xml_scm__node_to_sxml(res.doc.root);
    summa_xml_doc_free(&res.doc);
    return summa_success();
}

static SummaSchemeError summa_xml_scm__native_stringify([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        [[maybe_unused]] void*                        userdata,
                                                        SummaSchemeValue*                             out) {
    if (!args || args->length < 1u || args->length > 2u)
        return summa_make_error("xml-stringify - expects (sxml [opts])");
    SummaXmlWriteOptions opts = summa_xml_write_options_default();
    if (args->length == 2u && args->value[1].type == SummaSchemePairType) {
        SummaSchemeValue cur = args->value[1];
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            const SummaSchemeValue* entry = &cur.value.pair->car;
            SummaSchemeValue        tmp   = {0};
            const SummaSchemeValue* v     = summa_xml_scm__entry_val(entry, &tmp);
            if (entry->type == SummaSchemePairType && v) {
                const SummaSchemeValue* k  = &entry->value.pair->car;
                int64_t                 iv = 0;
                if (summa_xml_scm__key_matches(k, "pretty?"))
                    opts.pretty = summa_scheme_truthy(v);
                else if (summa_xml_scm__key_matches(k, "indent") && summa_scheme_number_to_i64(v, &iv) && iv > 0)
                    opts.indent_spaces = (int)iv;
                else if (summa_xml_scm__key_matches(k, "declaration?"))
                    opts.include_declaration = summa_scheme_truthy(v);
                else if (summa_xml_scm__key_matches(k, "canonical?"))
                    opts.canonical = summa_scheme_truthy(v);
            }
            cur = cur.value.pair->cdr;
        }
    }

    SummaXmlNode* root = summa_xml_scm__sxml_to_node(&args->value[0], 0u);
    if (!root)
        return summa_make_error("xml-stringify - invalid SXML element");
    SummaXmlDoc doc = {.version = nullptr, .encoding = nullptr, .root = root};
    char*       str = nullptr;
    size_t      len = 0u;
    bool        ok  = summa_xml_write_doc(&doc, &opts, &str, &len);
    summa_xml_node_free(root);
    if (!ok)
        return summa_make_error("xml-stringify - serialization failed");
    *out =
        (SummaSchemeValue){.type = SummaSchemeStringType, .value.string.value = summa_scheme_string_make_n(str, len)};
    free(str);
    return summa_success();
}

static SummaSchemeError summa_xml_scm__native_valid([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    [[maybe_unused]] void*                        userdata,
                                                    SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaString         s   = args->value[0].value.string.value;
    SummaXmlParseResult res = summa_xml_parse(s->value ? s->value : "", s->length, nullptr);
    bool                ok  = (res.status == SUMMA_XML_OK);
    summa_xml_doc_free(&res.doc);
    *out = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError summa_xml_scm__native_attr([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[0].type != SummaSchemePairType || !args->value[0].value.pair) {
        return summa_make_error("xml-attr - expects (sxml name)");
    }
    const char* name = nullptr;
    if (args->value[1].type == SummaSchemeSymbolType && args->value[1].value.symbol.value)
        name = args->value[1].value.symbol.value->value;
    else if (args->value[1].type == SummaSchemeStringType && args->value[1].value.string.value)
        name = args->value[1].value.string.value->value;
    if (!name)
        return summa_make_error("xml-attr - name must be a symbol or string");

    SummaSchemeValue cur = args->value[0].value.pair->cdr;
    if (cur.type == SummaSchemePairType && cur.value.pair && cur.value.pair->car.type == SummaSchemePairType &&
        cur.value.pair->car.value.pair && cur.value.pair->car.value.pair->car.type == SummaSchemeSymbolType &&
        cur.value.pair->car.value.pair->car.value.symbol.value &&
        strcmp(cur.value.pair->car.value.pair->car.value.symbol.value->value, "@") == 0) {
        SummaSchemeValue ac = cur.value.pair->car.value.pair->cdr;
        while (ac.type == SummaSchemePairType && ac.value.pair) {
            const SummaSchemeValue* ae = &ac.value.pair->car;
            if (ae->type == SummaSchemePairType && summa_xml_scm__key_matches(&ae->value.pair->car, name)) {
                SummaSchemeValue        tmp = {0};
                const SummaSchemeValue* av  = summa_xml_scm__entry_val(ae, &tmp);
                if (av && av->type == SummaSchemeStringType && av->value.string.value) {
                    *out = (SummaSchemeValue){
                        .type               = SummaSchemeStringType,
                        .value.string.value = summa_scheme_string_make_n(
                            av->value.string.value->value ? av->value.string.value->value : "",
                            av->value.string.value->length),
                    };
                    return summa_success();
                }
            }
            ac = ac.value.pair->cdr;
        }
    }
    *out = summa_make_scheme_boolean(false);
    return summa_success();
}

static SummaSchemeError summa_xml_scm__native_children([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       [[maybe_unused]] void*                        userdata,
                                                       SummaSchemeValue*                             out) {
    if (!args || args->length < 1u || args->length > 2u || args->value[0].type != SummaSchemePairType ||
        !args->value[0].value.pair) {
        return summa_make_error("xml-children - expects (sxml [tag])");
    }
    const char* filter = nullptr;
    if (args->length == 2u) {
        if (args->value[1].type == SummaSchemeSymbolType && args->value[1].value.symbol.value)
            filter = args->value[1].value.symbol.value->value;
        else if (args->value[1].type == SummaSchemeStringType && args->value[1].value.string.value)
            filter = args->value[1].value.string.value->value;
        else
            return summa_make_error("xml-children - tag filter must be a symbol or string");
    }

    SummaSchemeValue cur = args->value[0].value.pair->cdr;
    if (cur.type == SummaSchemePairType && cur.value.pair && cur.value.pair->car.type == SummaSchemePairType &&
        cur.value.pair->car.value.pair && cur.value.pair->car.value.pair->car.type == SummaSchemeSymbolType &&
        cur.value.pair->car.value.pair->car.value.symbol.value &&
        strcmp(cur.value.pair->car.value.pair->car.value.symbol.value->value, "@") == 0) {
        cur = cur.value.pair->cdr;
    }

    if (!filter) {
        SummaSchemeValue copy = summa_make_scheme_null();
        (void)summa_scheme_value_copy(&copy, &cur);
        *out = copy;
        return summa_success();
    }

    SummaSchemeValue matched[256];
    size_t           count = 0u;
    while (cur.type == SummaSchemePairType && cur.value.pair && count < 256u) {
        const SummaSchemeValue* ch = &cur.value.pair->car;
        if (ch->type == SummaSchemePairType && ch->value.pair &&
            summa_xml_scm__key_matches(&ch->value.pair->car, filter)) {
            SummaSchemeValue cp = summa_make_scheme_null();
            (void)summa_scheme_value_copy(&cp, ch);
            matched[count++] = cp;
        }
        cur = cur.value.pair->cdr;
    }
    *out = summa_scheme_list_from_array(matched, count);
    return summa_success();
}

static SummaSchemeError summa_xml_scm__native_text([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("xml-text - expects (sxml)");
    SummaXmlNode* node = summa_xml_scm__sxml_to_node(&args->value[0], 0u);
    if (!node)
        return summa_make_error("xml-text - invalid SXML node");
    size_t len = 0u;
    char*  txt = summa_xml_node_text_content(node, &len);
    summa_xml_node_free(node);
    if (!txt)
        return summa_make_error("xml-text - out of memory");
    *out =
        (SummaSchemeValue){.type = SummaSchemeStringType, .value.string.value = summa_scheme_string_make_n(txt, len)};
    free(txt);
    return summa_success();
}

bool summa_xml_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"xml-parse", summa_xml_scm__native_parse},
        {"xml-stringify", summa_xml_scm__native_stringify},
        {"xml-valid?", summa_xml_scm__native_valid},
        {"xml-attr", summa_xml_scm__native_attr},
        {"xml-children", summa_xml_scm__native_children},
        {"xml-text", summa_xml_scm__native_text},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }
    return true;
}

#endif /* SUMMA_XML_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_XML_SCHEME_IMPLEMENTATION */
