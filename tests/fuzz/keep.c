/* make fuzz: settings files. Whatever is in one, a setting saved to it is
 * there when it is read again, and the others are as they were. The first byte
 * says which of them are saved. */
#include "../../src/core/keep.c"
#include <assert.h>

enum { COUNT = 4, CAPACITY = 32 };

struct values {
    bool on;
    int places, format;
    char text[CAPACITY];
};

/* Read one setting, as keep_load does. */
static void load(struct keep *k, const char *text) {
    const char *at = text, *value = NULL;
    struct keep_line line;

    while (keep_next(&at, &line)) {
        if (keep_is(&line, k->name))
            value = line.value;
    }
    if (value)
        keep_parse(k, value);
}

static char *merge(struct io_loop *loop, const char *text) {
    char *merged = NULL;
    size_t len;
    FILE *f = open_memstream(&merged, &len);

    assert(f);
    keep_merge(loop, f, text);
    assert(fclose(f) == 0);
    return merged;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static char *formats[] = { "STD", "FIX", "a \"b\"" };
    static char saved[] = "\\ \"q\"\t\n\x01\x7f # \xc3\xa9";
    const struct values start = { .places = 3, .text = "hi" };
    struct values before = start, after = start;
    struct keep keeps[COUNT] = {
        { .kind = KEEP_BOOL, .name = "on", .max = 1, .number = 1 },
        { .kind = KEEP_INT, .name = "places", .max = 11, .number = 9 },
        { .kind = KEEP_TEXT,
          .name = "text",
          .capacity = CAPACITY,
          .text = saved },
        { .kind = KEEP_CHOICE,
          .name = "format",
          .choices = formats,
          .max = 2,
          .number = 2 },
    };
    struct io_loop loop = { .keeps = keeps };

    if (!size || size > KEEP_MAX_BYTES || memchr(data + 1, 0, size - 1))
        return -1;
    /* No longer than it has to be, so that reading past its end is noticed. */
    char *text = malloc(size);
    memcpy(text, data + 1, size - 1);
    text[size - 1] = 0;

    void *to[][COUNT] = {
        { &before.on, &before.places, before.text, &before.format },
        { &after.on, &after.places, after.text, &after.format },
    };
    for (int i = 0; i < COUNT; i++) {
        keeps[i].next = i + 1 < COUNT ? &keeps[i + 1] : NULL;
        keeps[i].changed = data[0] >> i & 1;
        keeps[i].value = to[0][i];
        load(&keeps[i], text);
    }
    char *merged = merge(&loop, text);
    for (int i = 0; i < COUNT; i++) {
        keeps[i].value = to[1][i];
        load(&keeps[i], merged);
    }
    assert(after.on == (keeps[0].changed ? true : before.on));
    assert(after.places == (keeps[1].changed ? 9 : before.places));
    assert(!strcmp(after.text, keeps[2].changed ? saved : before.text));
    assert(after.format == (keeps[3].changed ? 2 : before.format));

    /* There is nothing left to change. */
    char *again = merge(&loop, merged);
    assert(!strcmp(again, merged));
    free(again);
    free(merged);
    free(text);
    return 0;
}
