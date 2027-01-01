/* The swan command: what its files share.
 *
 *   main.c      the commands and their help
 *   util.c      memory, text, files and messages
 *   process.c   running other programs, signals and locks
 *   project.c   the project folder, and which version of swan it uses
 *   library.c   whether the compiled library fits, and the host for --watch
 *   build.c     compiling apps, and explaining errors
 *   run.c       swan run, agent and build
 *   docs.c      swan agent docs
 *   watch.c     swan run --watch
 *   install.c   swan install
 *   init.c      swan init, and own.c the --project part of it
 *   doctor.c    swan doctor
 *
 * It is short-lived, so nothing is freed one by one: see mem_new. */
#ifndef SWAN_CLI_H
#define SWAN_CLI_H

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdnoreturn.h>
#include <sys/types.h>

#define PRINTF(at) __attribute__((format(printf, at, at + 1)))

/* util.c: memory. It all goes at the end, or back to a mark in swan run
 * --watch. */
void *mem_new(size_t size);
void *mem_mark(void);
void mem_release(void *mark);

/* Text. Every result is new memory. */
char *fmt(const char *format, ...) PRINTF(1);
char *text_copy(const char *s, size_t len);
bool starts(const char *s, const char *with);
bool ends(const char *s, const char *with);
/* Without what tr -d ' \t\r\n' removes. */
char *no_space(const char *s);
/* Without the empty lines at the end, as $(...) in a shell. */
char *no_end(char *s);
const char *base_name(const char *path);
char *dir_name(const char *path);
/* The next line of a text, without its newline, or NULL. */
char *next_line(const char **at);

/* A list of strings, with a NULL after the last, so it can be an argv. */
struct list {
    char **at;
    int count, room;
};
void add(struct list *list, const char *s);
void add_list(struct list *list, const struct list *more);
/* What the shell does with $CFLAGS: split at spaces, tabs and newlines. */
void add_words(struct list *list, const char *s);
/* Several, up to a NULL. */
void add_each(struct list *list, ...) __attribute__((sentinel));
char *join(const struct list *list, const char *between);
bool has(const struct list *list, const char *s);
void sort(struct list *list);

/* Files. Those that make something end swan with a message if they can't. */
bool exists(const char *path);
bool is_file(const char *path);
bool is_dir(const char *path);
bool newer(const char *a, const char *b);
char *read_file(const char *path, size_t *len);
bool file_has(const char *path, const char *text);
bool same_files(const char *a, const char *b);
/* The names in a folder that end with this, sorted. No hidden ones. */
struct list names_in(const char *dir, const char *end);
void make_dirs(const char *path);
/* Through a file beside it, so that path is never half written. */
void write_file(const char *path, const char *text);
void append_file(const char *path, const char *text);
void copy_file(const char *from, const char *to);
void move_file(const char *from, const char *to);
void remove_tree(const char *path);
long file_size(const char *path);

/* The checksum of the cksum command, and its line for a file, or NULL. */
uint32_t checksum(const char *data, size_t len);
char *checksum_line(const char *path);

/* Messages, on stderr. */
extern struct colors {
    const char *dim, *red, *yellow, *green, *bold, *reset;
} colors;
void colors_init(void);
void say(const char *format, ...) PRINTF(1);
void note(const char *format, ...) PRINTF(1);
void warn(const char *format, ...) PRINTF(1);
void error(const char *format, ...) PRINTF(1);
/* As it is, such as a compiler's output. */
void show(const char *text);
/* Into *text from here on, or with NULL to stderr again. */
void say_into(char **text);
noreturn void die(const char *format, ...) PRINTF(1);
/* A path with the home folder shown as ~. */
const char *pretty(const char *path);

/* process.c */
enum run {
    RUN_SHOWN,  /* its output is ours */
    RUN_ASIDE,  /* the same, but its stdout is our stderr */
    RUN_BOTH,   /* stdout and stderr go into *output */
    RUN_OUTPUT, /* only stdout does */
};
/* Runs a program to its end. The exit status is the shell's: 127 if there is no
 * such program, 128 and more for a signal. output may be NULL, to drop it. */
int run(const struct list *args, enum run how, char **output);
/* The same, with something to read. */
int run_with(const struct list *args, const char *input, enum run how,
             char **output);
/* Becomes the program. */
noreturn void become(const struct list *args);
/* Starts one that goes on beside swan, and stops with it. */
pid_t start_beside(const struct list *args);
bool have(const char *tool);

/* From here on, signals only arrive where swan waits, and it stops what it
 * started. */
void signals_open(void);
/* Readable when a signal came. signals_take ends swan if it was one to stop. */
extern int signals_fd;
void signals_take(void);
extern bool quitting;
/* Ends swan, after on_quit and removing the files that temp_add named. */
extern void (*on_quit)(void);
noreturn void quit(int status);
void temp_add(const char *path);
void temp_done(const char *path);

/* Waits for other swans that hold it. Without a place for the file there is no
 * lock. */
int lock_take(const char *path);
void lock_drop(int lock);

/* project.c */
extern struct places {
    char *data, *cache, *bin, *prefs, *icons, *apps;
} places;
void places_init(void);

/* The project in use. */
extern struct project {
    char *root;
    char *lib;     /* a version's folder: swan.h, lib, templates and more */
    char *inc;     /* the folder with swan.h */
    char *archive; /* the library, compiled */
    char *linked;  /* the checkout in .swan-local, or NULL */
    bool own;      /* the library is the project's, from swan init --project */
    struct list sources; /* the app's files, its UI first */
    const char *command; /* such as "run" or "agent shot" */
    enum tool {
        TOOL_NONE,
        TOOL_SHOT,
        TOOL_INSPECT,
        TOOL_CHECK,
        TOOL_DOCS
    } tool;
    const char *name; /* -o, or NULL */
} project;

struct version {
    char *number, *folder;
};
struct versions {
    struct version *at;
    int count;
};
/* Newest first. */
struct versions installed_versions(void);
char *newest_version(void);
char *compatible_version(const char *pin);
bool version_ge(const char *a, const char *b);
char *lib_info(const char *lib, const char *key);
noreturn void not_installed(void);

void find_root(void);
char *working_dir(void);
/* The path of a file in the project. */
char *in_root(const char *name);
char *read_pin(void);
char *linked_path(void);
bool is_checkout(const char *path);
char *checkout_desc(const char *path);
/* target is dist, or release-dist for the library as releases have it. */
bool build_dist(const char *checkout, const char *target);
/* The library of a --project folder: swan.o, or swan.c from before swan came
 * compiled. NULL in other folders. */
const char *own_library(void);
bool build_project_swan(void);
void resolve_lib(bool quiet);

struct list root_uis(void);
/* The names of those apps, for messages. */
char *ui_names(const struct list *uis);
/* From names on the command line. */
void collect_sources(const struct list *names);
const char *starter_name(void);
const char *ui_name(const char *source);
const char *app_name(void);
/* Adds a line to .gitignore, once. */
void ignore(const char *line);

/* library.c */
bool explain_library(void);
char *watch_host(bool sanitize, bool args);
bool prepare(const char *lib, char **log);

/* build.c */
extern const char DEBUG_CFLAGS[], SANITIZE[];
const char *compiler(void);
/* With what it says about itself, so that another version of it is another one.
 */
const char *compiler_version(void);
void add_compiler(struct list *args);
enum mode { MODE_DEBUG, MODE_PLAIN_DEBUG, MODE_RELEASE };
/* Builds project.sources. With hot, a module for the host in that folder. */
bool compile(enum mode mode, const char *out, const char *hot);
/* What the last compile printed, for the hot host. NULL if it didn't get that
 * far. */
extern char *compile_log;
struct list source_packages(const struct list *sources);
bool package_flags(const char *what, const struct list *packages, char **out);
void write_compile_db(void);
/* The files in the SW_IMAGE lines of these sources. */
struct list image_files(const struct list *sources);

/* The commands. args are those after its name. */
void help(const char *command);
void cmd_run(const struct list *args);
void cmd_build(const struct list *args);
void cmd_install(const struct list *args);
void cmd_init(const struct list *args);
void cmd_doctor(void);
void cmd_docs(const struct list *args);
struct build_args {
    bool debug;
    struct list files;
};
struct build_args parse_build_args(const struct list *args);
long size_kb(const char *path);

/* watch.c: whether the app can be reloaded in its window, and the loop. */
bool hot_app(void);
void watch_open(void);
noreturn void watch(enum mode mode, bool hot, const struct list *app_args);

/* init.c, for own.c. */
struct init {
    const char *example;
    bool own, gpu, no_git, no_agents;
    char *created, *removed, *old;
};
extern const char DEFAULT_CLANGD[];
void init_own(struct init *init);
/* The files that --project copies into swan-gpu. */
extern const char *const GPU_FILES[];
/* Its files of the library, and where a version has them. */
extern const char *const LIBRARY_FILES[][2];
char *moved_makefile(void);

/* doctor.c */
void basics_check(bool gpu);
/* In a comment of an app that is as good without its shaders. */
#define OPTIONAL_SHADERS "swan-shaders: optional"
bool uses_gpu(bool optional);
const char *missing_for_shaders(void);

#endif
