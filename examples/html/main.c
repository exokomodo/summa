#define SUMMA_HTML_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_HTML_SCHEME_IMPLEMENTATION
#include <summa/html/html_scheme.h>

#include <stdio.h>

/* A component is just a procedure that returns a tree. */
static const char* const PAGE =
    "(import (scheme base) (summa html))\n"
    "(define (task name done)\n"
    "  `(li (label (input (@ (type \"checkbox\") (checked ,done))) \" \" ,name)))\n"
    "(define (page title tasks)\n"
    "  `((doctype)\n"
    "    (html (@ (lang \"en\"))\n"
    "      (head (meta (@ (charset \"utf-8\")))\n"
    "            (title ,title)\n"
    "            (style \"ul > li { list-style: none }\"))\n"
    "      (body\n"
    "        (h1.title#top ,title)\n"
    "        (ul ,@(map (lambda (t) (task (car t) (cdr t))) tasks))\n"
    "        ,(and (null? tasks) '(p \"Nothing to do.\"))\n"
    "        (p.note (@ (style ((color . \"gray\")))) ,(length tasks) \" tasks\")))))\n"
    "(html-write (page \"Tasks & <chores>\" '((\"Write HTML\" . #t) (\"Read R7RS\" . #f))))\n"
    "(newline)\n";

int main(void) {
    const SummaSchemeEnvironment env    = summa_scheme_environment_make_global();
    SummaSchemeValue             result = summa_make_scheme_unspecified();
    int                          status = 1;
    if (summa_html_scheme_register(env)) {
        const SummaSchemeError err = summa_scheme_eval_cstr(env, PAGE, &result);
        if (err.had) {
            fprintf(stderr, "html: %s\n", err.message);
        } else {
            status = 0;
        }
    }
    summa_scheme_value_free(&result);
    summa_scheme_environment_release(env);
    summa_scheme_collect_cycles();
    return status;
}
