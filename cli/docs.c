/* swan agent docs: the reference, from the comments in the project's headers.
 * AGENTS.md in the swan repository says how those are written. */
#include "cli.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MOST_FOUND = 12, MOST_ICONS = 60 };

struct topic {
    const char *name, *title, *text;
};

/* A documented declaration, or some members of sw_s that share a comment. */
struct entry {
    const char *topic;
    struct list names;
    const char *call;  /* how it is written */
    const char *text;  /* its comment */
    const char *code;  /* of a type, else NULL */
    const char *brief; /* the comment's first sentence */
    int score;
};

static struct topic topics[64];
static int topic_count;
static struct entry *entries;
static int entry_count, entry_room;
static char *overview, *everything;

static bool letter(char c) {
    return isalnum((unsigned char)c) || c == '_';
}

/* The first place of a whole word, or NULL. */
static const char *find_word(const char *text, const char *word) {
    size_t len = strlen(word);

    for (const char *at = text; len && (at = strstr(at, word)); at++) {
        if ((at == text || !letter(at[-1])) && !letter(at[len])) {
            return at;
        }
    }
    return NULL;
}

/* At the start of a word, so that ring finds rings and radial_ring, but not
 * string. */
static bool mentions(const char *text, const char *word) {
    for (const char *at = text; at && (at = strcasestr(at, word)); at++) {
        if (at == text || !isalnum((unsigned char)at[-1])) {
            return true;
        }
    }
    return false;
}

/* With one space for each run of them, and none at the ends. */
static char *one_line(const char *s, size_t len) {
    char *line = mem_new(len + 1);
    size_t used = 0;

    for (size_t i = 0; i < len; i++) {
        if (!isspace((unsigned char)s[i]) && s[i] != '\\') {
            line[used++] = s[i];
        } else if (used && line[used - 1] != ' ') {
            line[used++] = ' ';
        }
    }
    while (used && line[used - 1] == ' ') {
        used--;
    }
    line[used] = '\0';
    return line;
}

static const char *comment_end(const char *at) {
    const char *end = strstr(at + 2, "*/");

    return end ? end + 2 : at + strlen(at);
}

/* A comment's text, without its stars. */
static char *comment_text(const char *at, const char *end) {
    char *text = mem_new((size_t)(end - at) + 1);
    size_t used = 0;

    at += 3;
    end -= 2;
    while (at < end) {
        const char *line = at, *stop = memchr(at, '\n', (size_t)(end - at));
        stop = stop ? stop : end;
        while (line < stop && (*line == ' ' || *line == '\t')) {
            line++;
        }
        if (line < stop && *line == '*') {
            line++;
        }
        if (line < stop && *line == ' ') {
            line++;
        }
        memcpy(text + used, line, (size_t)(stop - line));
        used += (size_t)(stop - line);
        text[used++] = '\n';
        at = stop + 1;
    }
    while (used && isspace((unsigned char)text[used - 1])) {
        used--;
    }
    text[used] = '\0';
    return text;
}

static char *first_sentence(const char *text) {
    size_t end = 0;

    for (; text[end]; end++) {
        const char *next = text + end + 1;
        if (!strncmp(text + end, "\n\n", 2)) {
            break;
        }
        if (strchr(".?!", text[end]) && (!*next || isspace(*next))) {
            end++;
            break;
        }
    }
    char *line = one_line(text, end);
    size_t len = strlen(line);
    if (len && line[len - 1] == ':') {
        line[len - 1] = '.';
    }
    return line;
}

static struct entry *new_entry(const char *topic, const char *text) {
    if (entry_count == entry_room) {
        struct entry *old = entries;
        entry_room = entry_room ? entry_room * 2 : 256;
        entries = mem_new((size_t)entry_room * sizeof *entries);
        if (old) {
            memcpy(entries, old, (size_t)entry_count * sizeof *entries);
        }
    }
    struct entry *e = &entries[entry_count++];
    *e = (struct entry){ .topic = topic,
                         .text = text,
                         .brief = first_sentence(text) };
    return e;
}

/* Past a preprocessor line, with those that it continues on. */
static const char *line_end(const char *at) {
    while (*at && !(*at == '\n' && at[-1] != '\\')) {
        at++;
    }
    return at;
}

/* A header's declarations, without comments and macros. */
static char *declarations(const char *at) {
    char *code = mem_new(strlen(at) + 1);
    size_t used = 0;

    while (*at) {
        if (starts(at, "/*")) {
            at = comment_end(at);
        } else if (*at == '#') {
            at = line_end(at);
        } else {
            code[used++] = *at++;
        }
    }
    code[used] = '\0';
    return code;
}

/* C without its comments, and with "{}" for what is in braces. */
static char *outline(const char *at, const char *end) {
    char *code = mem_new((size_t)(end - at) + 1);
    size_t used = 0;
    int depth = 0;

    while (at < end) {
        if (starts(at, "/*")) {
            at = comment_end(at);
            continue;
        }
        depth -= *at == '}';
        if (!depth) {
            code[used++] = *at;
        }
        depth += *at == '{';
        at++;
    }
    code[used] = '\0';
    return one_line(code, used);
}

/* The word that ends here, or NULL. */
static char *word_before(const char *text, const char *end) {
    while (end > text && !letter(end[-1])) {
        end--;
    }
    const char *start = end;
    while (start > text && letter(start[-1])) {
        start--;
    }
    return start < end ? text_copy(start, (size_t)(end - start)) : NULL;
}

/* What a declaration declares. */
static char *declared(const char *code) {
    const char *open = strchr(code, '('), *pointer = strstr(code, "(*");
    const char *end = code + strcspn(code, "=");

    if (starts(code, "typedef") && pointer) {
        return word_before(code, strchr(pointer, ')'));
    }
    if (open && open < end) {
        return word_before(code, open);
    }
    /* After the name there can be attributes. */
    for (;;) {
        char *word = word_before(code, end);
        if (!word || ((starts(word, "sw_") || starts(word, "SW_")) &&
                      !starts(word, "SW__"))) {
            return word;
        }
        while (end > code && !letter(end[-1])) {
            end--;
        }
        end -= strlen(word);
    }
}

/* How a macro is called, from the function behind it: its last two arguments
 * are the styles, and swan gives the site. */
static const char *macro_call(const char *name, const char *args) {
    static const char *const behind[] = { "_at", "_with", "_begin_at",
                                          "_begin" };
    const char *found = NULL;
    size_t which = 0;

    for (; !found && which < sizeof behind / sizeof *behind; which++) {
        found = find_word(everything, fmt("%s%s", name, behind[which]));
    }
    if (strcmp(args, "(...)") || !found) {
        return fmt("%s%s", name, args);
    }
    const char *start = found, *open = strchr(found, '(');
    while (start > everything && start[-1] != '\n') {
        start--;
    }
    const char *close = strstr(open, ");");
    char *type = one_line(start, (size_t)(found - start));
    char *list = one_line(open + 1, (size_t)(close - open - 1));
    char *site = strstr(list, "const char *site, ");
    char *styles = strstr(list, ", const sw_style *");
    if (site == list) {
        list += strlen("const char *site, ");
    }
    if (styles) {
        *styles = '\0';
        /* sw_text_in has no use for the one of sw_text_in_argb. */
        if (ends(list, ", const uint32_t *argb")) {
            *strrchr(list, ',') = '\0';
        }
    }
    return fmt("%s%s%s(%s%s)", type, ends(type, "*") ? "" : " ", name, list,
               styles ? ", styles..." : "");
}

static void read_macro(const char *topic, const char *text, const char *at) {
    size_t len = strspn(at, " \t") + strlen("define");
    const char *name = at + len + strspn(at + len, " \t"), *end = name;

    while (letter(*end)) {
        end++;
    }
    const char *args = *end == '(' ? text_copy(end, strcspn(end, ")") + 1) : "";
    struct entry *e = new_entry(topic, text);
    add(&e->names, text_copy(name, (size_t)(end - name)));
    e->call = macro_call(e->names.at[0], args);
}

/* The colours stand for themselves in the code of a style. */
static char *with_roles(const char *code) {
    const char *roles = strstr(code, "SW__ROLES");

    return roles ? fmt("%.*sprimary, ... /* the names in sw_c */%s",
                       (int)(roles - code), code, roles + 9)
                 : text_copy(code, strlen(code));
}

/* Members of sw_s: "sw_style p, q;", "sw_style (*w)(float n);" or a group. */
static void read_styles(const char *topic, const char *text, const char *at,
                        const char *end) {
    struct entry *e = new_entry(topic, text);
    char *code = outline(at, end), *call = "";
    bool group = false;

    for (const char *c = code; *c; c++) {
        const char *name = NULL, *args = "";
        if (starts(c, "(*")) {
            size_t len = strcspn(c + 2, ")");
            name = text_copy(c + 2, len);
            c += 2 + len + 1;
            len = strcspn(c, ")") + 1;
            args = text_copy(c, len);
            c += len;
        } else if (*c == ',' || *c == ';') {
            name = word_before(code, c);
            if (c > code && c[-1] == '}') {
                name = NULL;
            }
        }
        if (!name) {
            continue;
        }
        add(&e->names, fmt("sw_s.%s", name));
        call = fmt("%s%ssw_s.%s%s", call, *call ? ", " : "", name, args);
        if (*c != ',' && *c != ';') {
            c--;
        }
    }
    group = strchr(code, '{') != NULL;
    /* A union only gives its members a second name. */
    if (!e->names.count && group) {
        for (const char *c = at; c < end; c++) {
            if ((*c == ';' || *c == ',') && c[-1] != '}') {
                char *name = word_before(at, c);
                add(&e->names, fmt("sw_s.%s", name));
                call = fmt("%s%ssw_s.%s", call, *call ? ", " : "", name);
            }
        }
        group = false;
    }
    e->call = call;
    if (group) {
        /* As if it weren't in sw_s. */
        struct list lines = { 0 };
        const char *rest = with_roles(text_copy(at, (size_t)(end - at)));
        char *line;
        while ((line = next_line(&rest))) {
            add(&lines, starts(line, "    ") ? line + 4 : line);
        }
        e->code = join(&lines, "\n");
    }
}

/* Past a declaration, or with all, past those up to the next comment or empty
 * line. */
static const char *declaration_end(const char *at, bool all) {
    int depth = 0;

    for (; *at; at++) {
        if (starts(at, "/*")) {
            at = comment_end(at) - 1;
            continue;
        }
        depth += (*at == '{') - (*at == '}');
        if (*at != ';' || depth) {
            continue;
        }
        const char *next = at + 1;
        if (starts(next, " /**<")) {
            next = comment_end(next + 1);
        }
        const char *more = next + strspn(next, " \t\n");
        if (!all || starts(next, "\n\n") || starts(more, "/*") ||
            *more == '}') {
            return next;
        }
    }
    return at;
}

static void read_header(const char *path) {
    const char *at = read_file(path, NULL), *topic = NULL, *text = NULL;
    bool styles = false;

    everything = declarations(at);
    while (*(at += strspn(at, " \t\n"))) {
        if (starts(at, "/*")) {
            const char *end = comment_end(at);
            char *comment = starts(at, "/**") ? comment_text(at, end) : NULL;
            at = end;
            if (!comment) {
                continue;
            }
            if (starts(comment, "@cond")) {
                at = strstr(at, "@endcond");
                at = at ? comment_end(at - 2) : end + strlen(end);
            } else if (starts(comment, "@file")) {
                overview =
                    overview ? overview : comment + strcspn(comment, "\n") + 1;
            } else if (starts(comment, "@}")) {
                topic = NULL;
            } else if (starts(comment, "@defgroup ") ||
                       starts(comment, "@addtogroup ")) {
                char *name = strchr(comment, ' ') + 1;
                char *title = name + strcspn(name, " \n");
                char *body = strchr(comment, '\n'), *open;
                if (*title) {
                    *title++ = '\0';
                }
                if (body) {
                    *body++ = '\0';
                }
                if ((open = body ? strstr(body, "@{") : NULL)) {
                    *open = '\0';
                    topic = name;
                }
                if (starts(comment, "@defgroup") &&
                    topic_count < (int)(sizeof topics / sizeof *topics)) {
                    topics[topic_count++] =
                        (struct topic){ name, title,
                                        body ? no_end(body + strspn(body, "\n"))
                                             : "" };
                }
            } else {
                text = comment;
            }
            continue;
        }
        if (*at == '#') {
            const char *word = at + 1 + strspn(at + 1, " \t");
            const char *end = line_end(at);
            if (starts(word, "define")) {
                if (text && topic) {
                    read_macro(topic, text, word);
                }
                text = NULL;
            }
            at = end;
            continue;
        }
        if (styles && *at == '}') {
            styles = false;
            at = declaration_end(at + 1, false);
            continue;
        }
        if (starts(at, "struct sw__styles {")) {
            styles = true;
            text = NULL;
            at = strchr(at, '{') + 1;
            continue;
        }
        const char *end = declaration_end(at, styles);
        if (text && topic && styles) {
            read_styles(topic, text, at, end);
        } else if (text && topic) {
            struct entry *e = new_entry(topic, text);
            const char *code = outline(at, end), *name = declared(code);
            add(&e->names, name ? name : "");
            if (starts(code, "static") || starts(code, "typedef struct sw_") ||
                starts(code, "struct")) {
                /* A type is known by its name, and sw_c by its comment. */
                e->call = e->names.at[0];
            }
            if (strchr(code, '{') && !starts(code, "static")) {
                e->code = with_roles(text_copy(at, (size_t)(end - at)));
                e->call = e->names.at[0];
            } else if (!e->call) {
                e->call = text_copy(code, strcspn(code, ";"));
            }
        }
        text = NULL;
        at = end;
    }
}

/* Lines of at most 100 columns, unless one word is longer. */
static void print_wrapped(const char *text, int indent) {
    int column = indent;

    printf("%*s", indent, "");
    while (*text) {
        int len = (int)strcspn(text, " ");
        if (column > indent && column + 1 + len > 100) {
            printf("\n%*s", indent, "");
            column = indent;
        } else if (column > indent) {
            putchar(' ');
            column++;
        }
        printf("%.*s", len, text);
        column += len;
        text += len + (text[len] == ' ');
    }
    putchar('\n');
}

static void print_short(const struct entry *e) {
    printf("%s\n", e->call);
    print_wrapped(e->brief, 4);
}

static void print_full(const struct entry *e) {
    printf("%s\n\n%s\n", e->call, e->text);
    if (e->code) {
        printf("\n%s\n", e->code);
    }
}

static const struct topic *find_topic(const char *name) {
    for (int i = 0; i < topic_count; i++) {
        if (!strcasecmp(topics[i].name, name)) {
            return &topics[i];
        }
    }
    return NULL;
}

static void print_calls(const char *topic) {
    for (int i = 0; i < entry_count; i++) {
        if (!strcmp(entries[i].topic, topic)) {
            print_short(&entries[i]);
        }
    }
}

static void print_topic(const struct topic *topic) {
    printf("%s: %s\n\n", topic->name, topic->title);
    if (*topic->text) {
        printf("%s\n\n", topic->text);
    }
    print_calls(topic->name);
}

/* Its name, with or without sw_ or sw_s., or else a field or a constant in it.
 * sw_s.text.lg is in sw_s.text. Returns how many it printed. */
static int print_name(const char *asked, bool print) {
    char *name = text_copy(asked, strcspn(asked, "("));
    int found = 0;

    if (starts(name, "sw_s.")) {
        name[5 + strcspn(name + 5, ".")] = '\0';
    } else if (starts(name, "sw_c.")) {
        name[4] = '\0';
    }
    const char *forms[] = { name, fmt("sw_%s", name), fmt("sw_s.%s", name) };
    for (size_t f = 0; f < 3 && !found; f++) {
        for (int i = 0; i < entry_count; i++) {
            if (has(&entries[i].names, forms[f])) {
                if (print) {
                    fputs(found ? "\n" : "", stdout);
                    print_full(&entries[i]);
                }
                found++;
            }
        }
    }
    bool field = !found && strchr(name, '_');
    for (int i = 0; i < entry_count && field; i++) {
        /* Only what looks like a name: a word such as "time" is a search. */
        if (entries[i].code && find_word(entries[i].code, name)) {
            if (print) {
                fputs(found ? "\n" : "", stdout);
                print_full(&entries[i]);
            }
            found++;
        }
    }
    return found;
}

/* How many of the words are in an entry or a topic, and with weight, how much
 * they are what it is about. */
static int score(const char *name, const char *brief, const char *text,
                 const char *code, const struct list *words, int *matched) {
    int sum = 0;

    *matched = 0;
    for (int i = 0; i < words->count; i++) {
        const char *word = words->at[i];
        int here = (mentions(name, word) ? 4 : 0) +
                   (mentions(brief, word) ? 3 : 0) +
                   (mentions(text, word) || mentions(code, word));
        *matched += here > 0;
        sum += here;
    }
    return sum;
}

static int by_score(const void *a, const void *b) {
    const struct entry *x = *(struct entry *const *)a;
    const struct entry *y = *(struct entry *const *)b;

    return x->score != y->score ? y->score - x->score : (x > y) - (x < y);
}

/* Fewer results than this may not be what was meant. */
enum { FEW = 4 };

/* Prints what has all of the words, or with some, what has any of them. */
static bool search(const char *topic, const struct list *words, bool some) {
    struct entry **found = mem_new(((size_t)entry_count + 1) * sizeof *found);
    int *near = mem_new(((size_t)topic_count + 1) * sizeof *near);
    const struct topic *only = NULL;
    int count = 0, about = 0, near_count = 0, matched;

    for (int i = 0; i < entry_count; i++) {
        struct entry *e = &entries[i];
        if (topic && strcmp(e->topic, topic)) {
            continue;
        }
        e->score = score(e->call, e->brief, e->text, e->code, words, &matched);
        if (matched == words->count || (some && matched)) {
            e->score += 100 * matched;
            found[count++] = e;
        }
    }
    for (int i = 0; i < topic_count && !topic; i++) {
        score(topics[i].name, topics[i].title, NULL, NULL, words, &matched);
        if (matched == words->count) {
            only = &topics[i];
            printf("topic %s\n", topics[i].name);
            print_wrapped(topics[i].title, 4);
            about++;
        } else if (matched) {
            near[near_count++] = i;
        }
    }
    if (some && count) {
        printf("Nothing has all of these words. With some of them:\n\n");
    }
    /* With few that have all of the words, a topic about one of them can be
     * the better place to look. */
    for (int i = 0; i < near_count && !about && (some || count < FEW); i++) {
        if (some || count) {
            printf("topic %s\n", topics[near[i]].name);
            print_wrapped(topics[near[i]].title, 4);
        }
    }
    if (about == 1 && !count) {
        print_calls(only->name);
    }
    qsort(found, (size_t)count, sizeof *found, by_score);
    for (int i = 0; i < count && i < MOST_FOUND; i++) {
        print_short(found[i]);
    }
    if (count > MOST_FOUND) {
        printf("\n%d more mention it. Add a word to find fewer.\n",
               count - MOST_FOUND);
    }
    return count + about > 0;
}

/* Words that say nothing about what is looked for, unless there are no others.
 */
static struct list without_filler(const struct list *words) {
    static const char *const filler[] = { "the", "and",  "for",  "with", "how",
                                          "use", "from", "into", "that" };
    struct list kept = { 0 };

    for (int i = 0; i < words->count; i++) {
        bool drop = strlen(words->at[i]) < 3;
        for (size_t f = 0; f < sizeof filler / sizeof *filler; f++) {
            drop = drop || !strcasecmp(words->at[i], filler[f]);
        }
        if (!drop) {
            add(&kept, words->at[i]);
        }
    }
    return kept.count ? kept : *words;
}

/* Names in swan-icons.h that have any of these words. */
static struct list find_icons(const struct list *words) {
    const char *at = read_file(fmt("%s/swan-icons.h", project.inc), NULL);
    struct list found = { 0 };
    char *line;

    while ((line = next_line(&at))) {
        if (!starts(line, "#define sw_icon_")) {
            continue;
        }
        char *name = text_copy(line + 8, strcspn(line + 8, " "));
        for (int i = 0; i < words->count; i++) {
            const char *word = words->at[i];
            if (strcasestr(name + 8,
                           starts(word, "sw_icon_") ? word + 8 : word)) {
                add(&found, name);
                break;
            }
        }
    }
    return found;
}

/* The exact name of one: there is nothing more to say about it. */
static bool is_icon(const char *name) {
    struct list words = { 0 };

    if (!starts(name, "sw_icon_")) {
        return false;
    }
    add(&words, name);
    struct list found = find_icons(&words);
    for (int i = 0; i < found.count; i++) {
        if (!strcmp(found.at[i], name)) {
            return true;
        }
    }
    return false;
}

static bool search_icons(const struct list *words) {
    struct list found = find_icons(words);

    if (!found.count) {
        return false;
    }
    int all = found.count;
    if (all > MOST_ICONS) {
        found.count = MOST_ICONS;
    }
    print_wrapped(join(&found, " "), 0);
    if (all > MOST_ICONS) {
        printf("\nand %d more\n", all - MOST_ICONS);
    }
    return true;
}

static void find_headers(void) {
    find_root();
    if (is_file(in_root("swan.c")) && is_file(in_root("swan.h"))) {
        project.inc = project.root;
    } else if (is_file(in_root(".swan-local"))) {
        /* Not its .build/dist, which would have to be made first. */
        project.inc = fmt("%s/include", linked_path());
    } else {
        project.inc = is_file(in_root(".swan-version"))
                          ? compatible_version(read_pin())
                          : NULL;
        project.inc = project.inc ? project.inc : newest_version();
        if (!project.inc) {
            not_installed();
        }
    }
    if (!is_file(fmt("%s/swan.h", project.inc))) {
        die("there is no swan.h in %s", pretty(project.inc));
    }
}

void cmd_docs(const struct list *args) {
    struct list words = { 0 };
    bool named = false, all = true;

    for (int i = 0; i < args->count; i++) {
        const char *arg = args->at[i];
        if (!strcmp(arg, "-h") || !strcmp(arg, "--help")) {
            help(project.command);
            return;
        }
        if (*arg == '-') {
            die("unknown option %s (see: swan help %s)", arg, project.command);
        }
        /* In quotes, several words are one argument. */
        add_words(&words, arg);
    }
    find_headers();
    read_header(fmt("%s/swan.h", project.inc));
    if (!topic_count) {
        die("this Swan library is too old for swan %s. Update it, with swan "
            "init --update, or read %s/swan.h",
            project.command, pretty(project.inc));
    }
    static const char *const more[] = { "swan-system.h", "swan-icons.h" };
    for (int i = 0; i < 2; i++) {
        char *path = fmt("%s/%s", project.inc, more[i]);
        if (is_file(path)) {
            read_header(path);
        }
    }

    if (!words.count) {
        printf("%s\n\nTopics:\n", overview ? overview : "");
        for (int i = 0; i < topic_count; i++) {
            printf("  %-10s%s\n", topics[i].name, topics[i].title);
        }
        printf("\nswan agent docs TOPIC lists its calls, and swan agent docs "
               "NAME has all about\none, such as sw_btn or sw_s.gap. Other "
               "words are searched for.\n");
        return;
    }
    const struct topic *topic = find_topic(words.at[0]);
    /* One name of Swan's, or nothing but names and topics, and it isn't a
     * search. */
    for (int i = 0; i < words.count; i++) {
        const char *word = words.at[i];
        named = named || starts(word, "sw_") || starts(word, "SW_");
        all = all && (find_topic(word) || print_name(word, false));
    }
    if (named || all) {
        int printed = 0;
        struct list missing = { 0 };
        for (int i = 0; i < words.count; i++) {
            const struct topic *each = find_topic(words.at[i]);
            if (!each && is_icon(words.at[i])) {
                printf("%s%s\n    An icon, for sw_icon and sw_s.icon. Include "
                       "swan-icons.h.\n",
                       printed++ ? "\n" : "", words.at[i]);
                continue;
            }
            if (!each && !print_name(words.at[i], false)) {
                add(&missing, words.at[i]);
                continue;
            }
            fputs(printed++ ? "\n" : "", stdout);
            if (each) {
                print_topic(each);
            } else {
                print_name(words.at[i], true);
            }
        }
        if (missing.count) {
            fflush(stdout);
            die("this version of Swan has no %s. To search, leave out the sw_",
                join(&missing, " or "));
        }
        return;
    }
    /* A topic first: only there. */
    if (topic) {
        words.at++;
        words.count--;
        if (!strcmp(topic->name, "icons")) {
            if (!search_icons(&words)) {
                die("no icon has that in its name. Try another word for it");
            }
            return;
        }
    }
    words = without_filler(&words);
    const char *in = topic ? topic->name : NULL;
    bool found = search(in, &words, false) ||
                 (words.count > 1 && search(in, &words, true));
    int icons = topic ? 0 : find_icons(&words).count;
    if (icons && icons <= MOST_ICONS) {
        printf("%sicons with that in their name: %d. See swan agent docs icons "
               "%s\n",
               found ? "\n" : "", icons, join(&words, " "));
    }
    if (!found) {
        die("nothing in Swan's headers mentions %s. See swan agent docs for "
            "the topics",
            join(&words, " or "));
    }
}
