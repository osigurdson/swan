/* Compiling apps, and explaining errors. */
#include "cli.h"
#include <regex.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

const char DEBUG_CFLAGS[] = "-std=c11 -O0 -g -Wall -Wextra";
const char SANITIZE[] = "-fsanitize=address,undefined -fno-omit-frame-pointer";
static const char RELEASE_CFLAGS[] =
    "-std=c11 -O2 -Wall -Wextra -ffunction-sections -fdata-sections "
    "-fno-asynchronous-unwind-tables -s";
static const char NO_WAYLAND[] = "pkg-config can't find libwayland-client or "
                                 "libxkbcommon. Run: swan doctor";

char *compile_log;

const char *compiler(void) {
    const char *cc = getenv("CC");

    return cc && *cc ? cc : "cc";
}

/* CC may be a command with arguments. */
void add_compiler(struct list *args) {
    add_words(args, compiler());
}

const char *compiler_version(void) {
    static char version[512]; /* it outlives mem_release */
    struct list args = { 0 };
    char *out;

    if (!*version) {
        add_compiler(&args);
        add(&args, "--version");
        run(&args, RUN_OUTPUT, &out);
        snprintf(version, sizeof version, "%s: %s", compiler(), out);
    }
    return version;
}

/* Stop at the first compile error: one problem at a time is easier to read. */
static const char *error_limit(void) {
    return strcasestr(compiler_version(), "clang") ? "-ferror-limit=1"
                                                   : "-fmax-errors=1";
}

/* pkg-config's answer, or what it says is wrong. */
bool package_flags(const char *what, const struct list *packages, char **out) {
    struct list args = { 0 };

    add_each(&args, "pkg-config", what, NULL);
    add_list(&args, packages);
    return run(&args, RUN_BOTH, out) == 0;
}

/* The pkg-config packages named in the sources on swan-pkg: lines, such as
 *     swan-pkg: libpulse-simple
 * in a comment, so a UI can use a system library without a Makefile. */
struct list source_packages(const struct list *sources) {
    struct list packages = { 0 };

    for (int i = 0; i < sources->count; i++) {
        const char *at = read_file(sources->at[i], NULL);
        const char *mark = "swan-pkg:";
        char *line;
        if (!at || !strstr(at, mark)) {
            continue;
        }
        while ((line = next_line(&at))) {
            const char *named = NULL, *next = line;
            while ((next = strstr(next, mark))) {
                next += strlen(mark);
                named = next;
            }
            if (named) {
                named += strspn(named, " \t\r\v\f");
                add_words(&packages,
                          text_copy(named, strspn(named, "ABCDEFGHIJKLMNOPQRST"
                                                         "UVWXYZabcdefghijklmn"
                                                         "opqrstuvwxyz01234567"
                                                         "89_.+ -")));
            }
        }
    }
    return packages;
}

/* Errors. */

static const char *part_of(const char *line, regmatch_t part) {
    return text_copy(line + part.rm_so, (size_t)(part.rm_eo - part.rm_so));
}

static void explain_missing(const char *name, const char *where) {
    where = pretty(where);
    if (starts(name, "sw_") || starts(name, "swan_")) {
        const char *header =
            starts(name, "sw_sys_") ? "swan-system.h" : "swan.h";
        error("%s: %s isn't in swan %s.", where, name,
              lib_info(project.lib ? project.lib : "", "version"));
        say("  Check the spelling against %s: %s", header,
            pretty(fmt("%s/%s", project.inc, header)));
    } else {
        error("%s: %s is used but never defined.", where, name);
        say("  Check the spelling, or that the file defining it is part of the "
            "build.");
    }
}

/* Linker errors in swan's terms. False if there was nothing it could explain.
 */
static bool explain_link_errors(const char *log) {
    bool explained = false;

    if (strstr(log, "multiple definition of `main'")) {
        error("more than one file has a main() function.");
        say("  Run one of them, e.g.: swan run %s",
            base_name(project.sources.at[0]));
        explained = true;
    } else if (strstr(log, "undefined reference to `main'")) {
        struct list files = { 0 };
        for (int i = 0; i < project.sources.count; i++) {
            add(&files, base_name(project.sources.at[i]));
        }
        error("there's no main() function in: %s", join(&files, " "));
        explained = true;
    }
    if (strstr(log, "undefined reference to `wl_")) {
        error(
            "libwayland-client wasn't linked. Check it's installed with: swan "
            "doctor");
        explained = true;
    }
    /* GNU ld: "path/bar.c:12:(.text+0x1f): undefined reference to `name'". Each
     * name once, at its first place, by name. */
    regex_t pattern;
    if (regcomp(&pattern,
                "^(.*):\\(\\.[^)]*\\): undefined reference to "
                "`([A-Za-z_][A-Za-z0-9_]*)'",
                REG_EXTENDED)) {
        return explained;
    }
    struct list seen = { 0 }, missing = { 0 };
    char *line;
    while ((line = next_line(&log))) {
        regmatch_t part[3];
        if (regexec(&pattern, line, 3, part, 0)) {
            continue;
        }
        const char *name = part_of(line, part[2]);
        if (strcmp(name, "main") && !starts(name, "wl_") && !has(&seen, name)) {
            add(&seen, name);
            add(&missing, fmt("%s %s", name, part_of(line, part[1])));
        }
    }
    regfree(&pattern);
    sort(&missing);
    for (int i = 0; i < missing.count; i++) {
        char *space = strchr(missing.at[i], ' ');
        *space = 0;
        explain_missing(missing.at[i], space + 1);
    }
    return explained || missing.count;
}

/* The parts of a build. */

static char *temp_in_build(const char *name) {
    char *path = in_root(fmt(".build/%s.%d", name, getpid()));

    temp_add(path);
    return path;
}

/* The library without the tables for tracing a crash, which only debug builds
 * need. */
static const char *release_library(void) {
    static char *library;
    struct list args = { 0 };

    if (library) {
        return library;
    }
    char *temp = temp_in_build("swan-release.o");
    add_each(&args, "objcopy", "-g", "-R", ".eh_frame", "-R", ".rela.eh_frame",
             project.archive, temp, NULL);
    if (run(&args, RUN_BOTH, NULL) == 0) {
        library = in_root(".build/swan-release.o");
        move_file(temp, library);
    } else {
        library = project.archive;
        unlink(temp);
    }
    temp_done(temp);
    return library;
}

/* The flag for compact pointer tables where they work, or nothing: they need
 * glibc 2.36 and a linker that knows them. */
static const char *compact_pointers(void) {
    static const char flag[] = "-Wl,-z,pack-relative-relocs";
    static const char *found;
    struct list args = { 0 };

    if (found) {
        return found;
    }
    char *temp = temp_in_build("relr");
    add_compiler(&args);
    add_words(&args, getenv("CFLAGS"));
    add_each(&args, flag, "-Wl,--fatal-warnings", "-x", "c", "-o", temp, "-",
             NULL);
    add_words(&args, getenv("LDFLAGS"));
    int status = run_with(&args,
                          "#include <features.h>\n"
                          "#if !__GLIBC_PREREQ(2, 36)\n#error\n#endif\n"
                          "int main(void) { return 0; }\n",
                          RUN_BOTH, NULL);
    found = status ? "" : flag;
    unlink(temp);
    temp_done(temp);
    return found;
}

/* The Vulkan code behind SW_SHADER, compiled once for each kind of build with
 * its flags. NULL if that failed. */
static const char *shader_runtime(const char *kind, const struct list *flags,
                                  const struct list *includes) {
    static const char *const parts[] = { "shader-runtime.c", "shader-runtime.h",
                                         "shader-present.h" };
    char *object = in_root(fmt(".build/shader-runtime-%s.o", kind));
    char *key_file = fmt("%s.key", object);
    const char *cflags = getenv("CFLAGS");
    char *key = fmt("%s %s %s %s\n", compiler(), join(flags, " "),
                    cflags ? cflags : "", join(includes, " "));
    char *line = checksum_line(fmt("%s/swan.h", project.inc));

    for (size_t i = 0; line; i++) {
        key = fmt("%s%s\n", key, line);
        if (i == sizeof parts / sizeof *parts) {
            break;
        }
        line = checksum_line(fmt("%s/templates/%s", project.lib, parts[i]));
    }
    const char *old = read_file(key_file, NULL);
    if (is_file(object) && old && !strcmp(old, key)) {
        return object;
    }
    unlink(key_file);

    struct list args = { 0 };
    char *temp = temp_in_build("shader-runtime");
    add_compiler(&args);
    for (int i = 0; i < flags->count; i++) {
        if (strcmp(flags->at[i], "-s")) {
            add(&args, flags->at[i]);
        }
    }
    if (*colors.reset) {
        add(&args, "-fdiagnostics-color=always");
    }
    add_words(&args, cflags);
    add_list(&args, includes);
    add_each(&args, "-DSWAN_SHADER_RUNTIME_OBJECT", "-c", "-o", temp,
             fmt("%s/templates/shader-runtime.c", project.lib), NULL);
    char *log;
    int status = run(&args, RUN_BOTH, &log);
    show(log);
    if (status) {
        unlink(temp);
        object = NULL;
    } else {
        move_file(temp, object);
        write_file(key_file, key);
    }
    temp_done(temp);
    return object;
}

/* Turns SW_SHADER blocks into C, and adds what builds them. Only shader apps
 * compile the Vulkan runtime. The scanner can find that every marker was inside
 * a comment, and make an empty file. */
static bool add_shaders(struct list *args, const char *kind,
                        const struct list *flags, const struct list *includes,
                        const char *generated) {
    const char *lib = project.lib ? project.lib : "";
    struct list script = { 0 };

    add_each(&script, "python3", fmt("%s/templates/shaders.py", lib), generated,
             NULL);
    add_list(&script, &project.sources);
    int status = run(&script, RUN_BOTH, &compile_log);
    show(compile_log);
    if (status) {
        return false;
    }
    if (file_size(generated) <= 0) {
        return true;
    }
    if (is_file(fmt("%s/templates/shader-runtime.c", lib))) {
        const char *runtime = shader_runtime(kind, flags, includes);
        if (!runtime) {
            return false;
        }
        add_each(args, "-DSWAN_SHADER_RUNTIME_OBJECT", runtime, NULL);
    }
    add_each(args, fmt("-I%s/templates", lib), generated, NULL);
    return true;
}

struct list image_files(const struct list *sources) {
    struct list files = { 0 };
    regex_t pattern;
    regmatch_t part[2];

    if (regcomp(&pattern,
                "SW_IMAGE[[:space:]]*\\([[:space:]]*[A-Za-z0-9_]+[[:space:]]*,"
                "[[:space:]]*\"([^\"\n]+)\"",
                REG_EXTENDED)) {
        return files;
    }
    for (int i = 0; i < sources->count; i++) {
        const char *at = read_file(sources->at[i], NULL);
        while (at && (at = strstr(at, "SW_IMAGE")) &&
               !regexec(&pattern, at, 2, part, 0)) {
            add(&files, part_of(at, part[1]));
            at += part[0].rm_eo;
        }
    }
    regfree(&pattern);
    return files;
}

/* SW_IMAGE looks where the compiler runs, and the app with --watch where that
 * does. From a folder inside the project, both have to be told that the
 * pictures are in the project's. */
static void add_image_folder(struct list *flags, bool hot) {
    struct list files = image_files(&project.sources);
    struct stat here, root;

    if (!files.count || stat(".", &here) < 0 || stat(project.root, &root) < 0 ||
        (here.st_dev == root.st_dev && here.st_ino == root.st_ino)) {
        return;
    }
    for (int i = 0; i < files.count; i++) {
        if (*files.at[i] == '/') {
            return; /* the folder would go before this one too */
        }
    }
    /* In the assembler's string it is a string in a string. */
    char *folder = fmt("%s/", project.root);
    for (int i = hot ? 1 : 0; i < 2; i++) {
        char *text = mem_new(2 * strlen(folder) + 1), *to = text;
        for (const char *from = folder; *from; from++) {
            if (*from == '"' || *from == '\\') {
                *to++ = '\\';
            }
            *to++ = *from;
        }
        folder = text;
    }
    add(flags, fmt("-DSW_IMAGE_FOLDER=\"%s\"", folder));
}

static void add_mode(struct list *flags, enum mode mode, const char *hot) {
    add_words(flags, mode == MODE_RELEASE ? RELEASE_CFLAGS : DEBUG_CFLAGS);
    if (mode == MODE_DEBUG) {
        add_words(flags, SANITIZE);
    }
    if (hot) {
        add_words(flags,
                  "-fPIC -shared -Dsw_run=sw_hot_run -Dswan_run=swan_hot_run "
                  "-Wl,--require-defined=main");
    } else if ((mode != MODE_RELEASE || project.tool) &&
               file_has(fmt("%s/swan.h", project.inc), "sw_run_shot")) {
        /* Input for screenshots and warnings about them, which release builds
         * leave out. */
        add(flags, "-Dsw_run=sw_run_shot");
    }
}

/* Prints warnings, and errors made readable. */
static bool compile_with(enum mode mode, const char *out, const char *hot,
                         const char *generated) {
    static const char *const modes[] = { "debug", "debug-nosan", "release" };
    struct list flags = { 0 }, includes = { 0 }, libs = { 0 }, args = { 0 };
    struct list wayland = { 0 }, inputs = { 0 };
    char *text;

    compile_log = NULL;
    add_mode(&flags, mode, hot);
    add(&includes, fmt("-I%s", project.inc));
    add_each(&wayland, "wayland-client", "xkbcommon", NULL);
    if (!package_flags("--libs", &wayland, &text)) {
        say("%s", no_end(text));
        error("%s", NO_WAYLAND);
        return false;
    }
    if (!hot) {
        add(&libs, mode == MODE_RELEASE ? release_library() : project.archive);
    }
    add_words(&libs, text);
    add(&libs, "-lm");
    if (!hot) {
        add(&libs, "-Wl,--gc-sections");
    }
    if (mode == MODE_RELEASE) {
        add_words(&libs, compact_pointers());
    }
    struct list extra = source_packages(&project.sources);
    if (extra.count) {
        char *extra_libs;
        bool found = package_flags("--cflags", &extra, &text);
        if (found) {
            add_words(&includes, text);
            found = package_flags("--libs", &extra, &extra_libs);
            text = extra_libs;
        }
        if (!found) {
            say("%s", no_end(text));
            error("pkg-config can't find %s, named by swan-pkg: in the source",
                  join(&extra, " "));
            return false;
        }
        add_words(&libs, extra_libs);
    }

    if (hot) {
        add_each(&inputs, "-include", fmt("%s/main.h", hot), NULL);
    }
    add_list(&inputs, &project.sources);
    bool shaders = false, optional = false;
    for (int i = 0; i < project.sources.count; i++) {
        shaders = shaders || file_has(project.sources.at[i], "SW_SHADER");
        optional =
            optional || file_has(project.sources.at[i], OPTIONAL_SHADERS);
    }
    const char *missing = shaders && optional ? missing_for_shaders() : NULL;
    if (missing) {
        note("left out the shaders: %s is missing. To have them: swan doctor",
             missing);
        add(&flags, "-DSW_NO_SHADERS");
        shaders = false;
    }
    if (shaders &&
        !add_shaders(&inputs, fmt("%s-%s", modes[mode], hot ? "hot" : "exe"),
                     &flags, &includes, generated)) {
        return false;
    }

    add_compiler(&args);
    add_list(&args, &flags);
    if (*colors.reset) {
        add(&args, "-fdiagnostics-color=always");
    }
    add(&args, error_limit());
    add_words(&args, getenv("CFLAGS"));
    add_image_folder(&args, hot != NULL);
    add_list(&args, &includes);
    add_each(&args, "-o", out, NULL);
    add_list(&args, &inputs);
    add_list(&args, &libs);
    add_words(&args, getenv("LDFLAGS"));
    int status = run(&args, RUN_BOTH, &compile_log);
    bool built = status == 0;
    /* GCC's word for a linker that failed, and Clang's. */
    bool unlinked = !built && (strstr(compile_log, "collect2") ||
                               strstr(compile_log, "linker command failed"));
    if (!(unlinked && !hot && explain_library()) &&
        (built ||
         !(strstr(compile_log, "undefined reference") ||
           strstr(compile_log, "multiple definition")) ||
         !explain_link_errors(compile_log))) {
        show(compile_log);
    }
    if (status == 127) {
        error("there is no C compiler called %s. Check: swan doctor",
              compiler());
    }
    return built;
}

bool compile(enum mode mode, const char *out, const char *hot) {
    /* Built to a new file and then moved into place, so a running copy is
     * untouched. */
    char *temp = fmt("%s.%d.new", out, getpid());
    char *generated = in_root(fmt(".build/shader.%d.c", getpid()));

    make_dirs(in_root(".build"));
    make_dirs(dir_name(out));
    temp_add(temp);
    temp_add(generated);
    bool built = compile_with(mode, temp, hot, generated);
    unlink(generated);
    if (built) {
        move_file(temp, out);
    } else {
        unlink(temp);
    }
    temp_done(temp);
    temp_done(generated);
    if (!hot && compile_log) {
        write_file(in_root(".build/compile.log"), compile_log);
    }
    return built;
}

/* The compile database. */

static char *json(const char *s) {
    char *text = mem_new(6 * strlen(s) + 1), *to = text;

    for (; *s; s++) {
        if ((unsigned char)*s < ' ') {
            to += sprintf(to, "\\u%04x", (unsigned)*s);
            continue;
        }
        if (*s == '"' || *s == '\\') {
            *to++ = '\\';
        }
        *to++ = *s;
    }
    return text;
}

/* As one word of a shell command. */
static char *quoted(const char *s) {
    if (!s[strcspn(s, " \t\n\"'\\$`&;()<>|*?[]#~!{}")]) {
        return fmt("%s", s);
    }
    char *text = mem_new(4 * strlen(s) + 3), *to = text;
    *to++ = '\'';
    for (; *s; s++) {
        if (*s == '\'') {
            to = stpcpy(to, "'\\''");
        } else {
            *to++ = *s;
        }
    }
    *to = '\'';
    return text;
}

/* .build/compile_commands.json, so clangd, pointed there by .clangd, finds
 * swan.h and uses the same flags as the build. It has every UI in the project,
 * not only the one being built. */
void write_compile_db(void) {
    struct list names = names_in(project.root, ".c"), files = { 0 };
    struct list entries = { 0 }, includes = { 0 };
    char *flags;

    for (int i = 0; i < names.count; i++) {
        if (strcmp(names.at[i], "swan.c") && is_file(in_root(names.at[i]))) {
            add(&files, in_root(names.at[i]));
        }
    }
    struct list extra = source_packages(&files);
    add(&includes, quoted(fmt("-I%s", project.inc)));
    if (extra.count && package_flags("--cflags", &extra, &flags)) {
        add_words(&includes, flags);
    }
    for (int i = 0; i < files.count; i++) {
        const char *file = files.at[i];
        char *command = fmt("%s %s %s -c %s", compiler(), DEBUG_CFLAGS,
                            join(&includes, " "), quoted(file));
        add(&entries,
            fmt("  {\"directory\": \"%s\", \"file\": \"%s\", \"command\": "
                "\"%s\"}",
                json(project.root), json(file), json(command)));
    }
    make_dirs(in_root(".build"));
    write_file(
        in_root(".build/compile_commands.json"),
        fmt("[%s%s\n]\n", entries.count ? "\n" : "", join(&entries, ",\n")));
}
