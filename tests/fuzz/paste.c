/* make fuzz: text from the clipboard. What is left of it is UTF-8 without
 * control characters. The first byte says if the field has many lines. */
#include "ui.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (!size)
        return -1;
    bool many = data[0] & 1;
    char *text = malloc(size);
    memcpy(text, data + 1, size - 1);
    text[size - 1] = 0;
    char *clean = ui_clean_paste(text, many);
    free(text);
    if (!clean)
        return 0;
    assert(*clean && strlen(clean) < size);
    for (const char *p = clean; *p;) {
        const char *from = p;
        uint32_t c = utf8_next(&p);
        assert(c != 0xfffd || p - from == 3);
        assert((c >= 32 && c != 127) || (many && (c == '\n' || c == '\t')));
    }
    char *again = ui_clean_paste(clean, many);
    assert(again && !strcmp(again, clean));
    free(again);
    free(clean);
    return 0;
}
