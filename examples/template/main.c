#define SUMMA_TEMPLATE_IMPLEMENTATION
#include <summa/template/template.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    const char* tpl_src = "<h1>{{title}}</h1>\n"
                          "<ul>\n"
                          "{{#items}}\n"
                          "  <li>{{@index}}: {{. | upper}}</li>\n"
                          "{{/items}}\n"
                          "</ul>\n"
                          "<footer>{{missing | default:\"summa/template\"}}</footer>\n";

    SummaTplValue root  = summa_tpl_map();
    SummaTplValue items = summa_tpl_list();
    (void)summa_tpl_map_set_cstr(&root, "title", summa_tpl_cstr("Hello <Summa>"));
    (void)summa_tpl_list_push(&items, summa_tpl_cstr("zero-dep"));
    (void)summa_tpl_list_push(&items, summa_tpl_cstr("html-safe"));
    (void)summa_tpl_map_set_cstr(&root, "items", items);

    SummaTplBuffer    out = {0};
    SummaTplErrorInfo ei  = {0};
    if (summa_tpl_render_str(tpl_src, strlen(tpl_src), &root, nullptr, nullptr, &out, &ei) != SUMMA_TPL_OK) {
        fprintf(stderr, "template error (%zu:%zu): %s\n", ei.line, ei.col, ei.message);
        summa_tpl_value_free(&root);
        summa_tpl_buffer_free(&out);
        return 1;
    }

    printf("%s", out.data);
    summa_tpl_buffer_free(&out);
    summa_tpl_value_free(&root);
    return 0;
}
