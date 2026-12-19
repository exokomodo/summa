#define SUMMA_XML_IMPLEMENTATION
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/xml/xml.h>

int main(void) {
    const char*         src = "<project z=\"c23\" a=\"summa\"><module name=\"xml\">zero-dep</module></project>";
    SummaXmlParseResult pr  = summa_xml_parse(src, strlen(src), nullptr);
    if (pr.status != SUMMA_XML_OK) {
        fprintf(stderr, "parse error: %s\n", pr.error_msg);
        return 1;
    }

    SummaXmlNode* note = summa_xml_node_new_element("note");
    (void)summa_xml_node_append_child(note, summa_xml_node_new_text("canonical", 9u));
    (void)summa_xml_node_append_child(pr.doc.root, note);

    const SummaXmlNode* mod = summa_xml_find_path(pr.doc.root, "module");
    char*               txt = summa_xml_node_text_content(mod, nullptr);
    printf("module=%s text=%s\n", mod ? summa_xml_node_attr(mod, "name") : "", txt ? txt : "");
    free(txt);

    SummaXmlWriteOptions opts  = {.canonical = true};
    char*                canon = nullptr;
    if (summa_xml_write_doc(&pr.doc, &opts, &canon, nullptr)) {
        printf("canonical=%s\n", canon);
        free(canon);
    }
    summa_xml_doc_free(&pr.doc);
    return 0;
}
