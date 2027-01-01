/* Settings: what is loaded, when it is saved, and what else is in the file. */
#define _GNU_SOURCE
#include "io.h"
#include "swan-host.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

struct state {
    bool on;
    int places, format;
    char text[16];
};

static const char *const formats[] = { "STD", "FIX", "SCI" };
static char root[] = "/tmp/swan-keep-test-XXXXXX";
static char file[64]; /* the installed app's */

static void put(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    assert(f && fputs(text, f) >= 0 && fclose(f) == 0);
}

static void is(const char *path, const char *want) {
    char text[4096];
    FILE *f = fopen(path, "r");
    assert(f);
    text[fread(text, 1, sizeof text - 1, f)] = 0;
    fclose(f);
    if (strcmp(text, want) != 0) {
        fprintf(stderr, "%s has:\n%swanted:\n%s", path, text, want);
        abort();
    }
}

/* Most tests make swan complain. Hide that, but not a failed assertion's. */
static void quiet(bool on) {
    static int saved = -1;
    fflush(stderr);
    if (on) {
        int null = open("/dev/null", O_WRONLY);
        saved = dup(2);
        assert(null >= 0 && dup2(null, 2) == 2);
        close(null);
    } else {
        dup2(saved, 2);
        close(saved);
    }
}

static struct state defaults(void) {
    return (struct state){ .places = 3, .text = "hi" };
}

static void keep(sw_io *io, struct state *s) {
    sw_io_keep_bool(io, "on", &s->on);
    sw_io_keep_int(io, "places", &s->places, 0, 11);
    sw_io_keep_choice(io, "format", formats, 3, &s->format);
    sw_io_keep_text(io, "text", s->text, sizeof s->text);
}

/* One run of an app: load, become to, and close. Returns what was loaded. */
static struct state run(const struct state *to) {
    struct io_loop loop = { 0 };
    struct state s = defaults();
    sw_io io = { .loop = &loop, .state = &s };

    quiet(true);
    keep(&io, &s);
    quiet(false);
    struct state loaded = s;
    if (to)
        s = *to;
    quiet(true);
    io_loop_close(&loop);
    quiet(false);
    assert(!loop.keeps);
    return loaded;
}

static void same(struct state a, struct state b) {
    assert(a.on == b.on && a.places == b.places && a.format == b.format &&
           !strcmp(a.text, b.text));
}

static void test_values(void) {
    struct state s = defaults();

    /* Nothing is made until something changes. */
    same(run(NULL), s);
    char config[64];
    snprintf(config, sizeof config, "%s/.config", root);
    assert(access(config, F_OK) != 0);

    s.places = 5;
    run(&s);
    is(file, "places = 5\n");
    s = (struct state){ true, 0, 2, "a\"\\\n\t\x01é😀" };
    run(&s);
    is(file, "places = 0\non = true\nformat = \"SCI\"\n"
             "text = \"a\\\"\\\\\\n\\t\\u0001é😀\"\n");
    same(run(NULL), s);

    /* Back at the default is still the user's choice. */
    s = defaults();
    run(&s);
    is(file, "places = 3\non = false\nformat = \"STD\"\ntext = \"hi\"\n");

    /* What can't be loaded again isn't saved. */
    s.places = 12;
    s.format = -1;
    strcpy(s.text, "\xff");
    run(&s);
    is(file, "places = 3\non = false\nformat = \"STD\"\ntext = \"hi\"\n");

    struct stat st;
    assert(stat(file, &st) == 0 && (st.st_mode & 0777) == 0600);
}

/* Other ways to write a value, and those that don't fit. */
static void test_loading(void) {
    put(file, "  on=true# yes\r\n\tplaces = +7 # seven\n"
              "format = 'FIX'\ntext = \"\\u00e9\\U0001F600\"\n");
    same(run(NULL), (struct state){ true, 7, 1, "é😀" });

    static const char *const bad[] = {
        "places = 12",
        "places = -1",
        "places = 5.5",
        "places = \"5\"",
        "places = true",
        "places = 99999999999999999999",
        "places =",
        "places",
        "on = 1",
        "on = truely",
        "on = \"true\"",
        "format = 1",
        "format = \"ENG\"",
        "format = \"SCI",
        "format = \"SCI\" x",
        "text = \"sixteen letters.\"",
        "text = \"\\q\"",
        "text = \"\\ud800\"",
        "text = \"\\u0000\"",
        "text = \"\\u12\"",
        "text = \"\\",
        "text = \"\xff\"",
        "text = \"\xed\xa0\x80\"",
        "text = \"\"\"a\"\"\"",
        "places =\n5", /* not the next line's */
        "[table]\nplaces = 5",
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        put(file, bad[i]);
        same(run(NULL), defaults());
        is(file, bad[i]);
    }
    put(file, "text = \"fifteen letters\"");
    assert(!strcmp(run(NULL).text, "fifteen letters"));
}

static void test_merging(void) {
    struct state s = defaults();

    /* The rest of the file stays, and new lines go above a table. */
    put(file, "# mine\n\nplaces = 4  # four\nlater = [1, 2]\n"
              "places = 6 # six\r\nlast = 1\n\n# about it\n[table]\nplaces = "
              "9\non = 1\n");
    assert(run(NULL).places == 6);
    s.places = 8;
    s.on = true;
    run(&s);
    is(file, "# mine\n\nlater = [1, 2]\nplaces = 8 # six\r\nlast = 1\n"
             "on = true\n\n# about it\n[table]\nplaces = 9\non = 1\n");

    /* A value of another kind goes completely. */
    put(file, "places = [1, 2] # x\ntext = \"a\" \"b\"");
    strcpy(s.text, "c");
    run(&s);
    is(file, "places = 8\ntext = \"c\"\non = true\n");

    /* A stray carriage return is part of one. Left there, it would keep what
     * is saved from being read. */
    put(file, "places = 4\r\x08 x\r\n");
    s = defaults();
    s.places = 7;
    run(&s);
    is(file, "places = 7\r\n");
    same(run(NULL), s);

    put(file, "[table]\nx = 1\n");
    s = defaults();
    s.places = 4;
    run(&s);
    is(file, "places = 4\n[table]\nx = 1\n");

    /* Choices are saved by name. */
    put(file, "format = \"FIX\"\n");
    static const char *const more[] = { "STD", "ENG", "SCI", "FIX" };
    struct io_loop loop = { 0 };
    sw_io io = { .loop = &loop };
    int format = 0;
    sw_io_keep_choice(&io, "format", more, 4, &format);
    assert(format == 3);
    io_loop_close(&loop);

    /* Two windows that change different things. */
    unlink(file);
    struct io_loop loops[2] = { 0 };
    struct state states[2] = { defaults(), defaults() };
    sw_io ios[2] = { { .loop = &loops[0] }, { .loop = &loops[1] } };
    keep(&ios[0], &states[0]);
    keep(&ios[1], &states[1]);
    states[0].places = 5;
    states[1].format = 2;
    io_loop_close(&loops[0]);
    io_loop_close(&loops[1]);
    is(file, "places = 5\nformat = \"SCI\"\n");
}

static void test_files(void) {
    struct state s = defaults();
    char path[128], bad[128], big[70000];
    struct stat st;

    /* A link stays one, and so does the mode of what it leads to. */
    snprintf(path, sizeof path, "%s/dotfile", root);
    put(path, "on = true\n");
    assert(chmod(path, 0644) == 0);
    unlink(file);
    assert(symlink(path, file) == 0);
    s.on = true;
    s.places = 5;
    run(&s);
    is(path, "on = true\nplaces = 5\n");
    assert(lstat(file, &st) == 0 && S_ISLNK(st.st_mode));
    assert(stat(path, &st) == 0 && (st.st_mode & 0777) == 0644);
    unlink(file);

    /* Not text: put aside when there is something to save. */
    snprintf(bad, sizeof bad, "%s.bad", file);
    FILE *f = fopen(file, "w");
    assert(f && fwrite("a\0b", 1, 3, f) == 3 && fclose(f) == 0);
    run(NULL);
    assert(access(bad, F_OK) != 0);
    s = defaults();
    s.places = 5;
    run(&s);
    is(file, "places = 5\n");
    assert(stat(bad, &st) == 0 && st.st_size == 3);
    unlink(bad);
    memset(big, '#', sizeof big);
    big[sizeof big - 1] = 0;
    put(file, big);
    run(&s);
    is(file, "places = 5\n");
    unlink(bad);

    /* One that can't be read is left alone. Root can read them all. */
    if (geteuid() != 0) {
        put(file, "on = true\n");
        assert(chmod(file, 0) == 0);
        run(&s);
        assert(chmod(file, 0600) == 0);
        is(file, "on = true\n");

        snprintf(path, sizeof path, "%s/.config/clock", root);
        assert(chmod(path, 0500) == 0);
        run(&s);
        assert(chmod(path, 0700) == 0);
        is(file, "on = true\n");
    }
    unlink(file);
    assert(mkdir(file, 0700) == 0);
    run(&s);
    assert(rmdir(file) == 0);
}

static void test_places(void) {
    struct state s = defaults();
    char path[128];

    s.places = 5;
    snprintf(path, sizeof path, "%s/other.toml", root);
    setenv("SWAN_PREFS_FILE", path, 1);
    run(&s);
    is(path, "places = 5\n");
    assert(access(file, F_OK) != 0);

    /* A screenshot reads that one, but never writes. */
    setenv("SWAN_SHOT", "shot.png", 1);
    s.places = 6;
    assert(run(&s).places == 5);
    is(path, "places = 5\n");
    unsetenv("SWAN_PREFS_FILE");
    put(file, "places = 7\n");
    assert(run(&s).places == 3);
    is(file, "places = 7\n");
    unsetenv("SWAN_SHOT");

    /* Empty, for none. */
    setenv("SWAN_PREFS_FILE", "", 1);
    assert(run(&s).places == 3);
    is(file, "places = 7\n");
    unsetenv("SWAN_PREFS_FILE");
    unlink(path);

    setenv("XDG_CONFIG_HOME", "relative", 1);
    assert(run(NULL).places == 7);
    snprintf(path, sizeof path, "%s/xdg", root);
    setenv("XDG_CONFIG_HOME", path, 1);
    assert(run(&s).places == 3);
    snprintf(path, sizeof path, "%s/xdg/clock/clock.toml", root);
    is(path, "places = 6\n");
    unsetenv("XDG_CONFIG_HOME");

    unsetenv("HOME");
    assert(run(&s).places == 3);
    setenv("HOME", root, 1);
}

/* This program again, as an app: load the places, print and change them. */
static int app(const char *to) {
    struct io_loop loop = { 0 };
    struct state s = defaults();
    sw_io io = { .loop = &loop };

    keep(&io, &s);
    printf("%d\n", s.places);
    s.places = atoi(to);
    io_loop_close(&loop);
    return 0;
}

static int shell(const char *command) {
    int status = system(command);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

/* An app in its project folder keeps them there, however it is started. */
static void test_project(void) {
    char self[256];
    ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
    assert(n > 0);
    self[n] = 0;
    setenv("SELF", self, 1);
    unlink(file);
    assert(
        shell(
            "set -e; cd \"$HOME\"; mkdir -p proj/.build bin\n"
            "echo 0.1 >proj/.swan-version\n"
            "cp \"$SELF\" proj/myapp; cp \"$SELF\" proj/.build/myapp\n"
            "cp \"$SELF\" bin/myapp\n"
            "[ $(proj/.build/myapp app 5 2>err) = 3 ]; [ ! -s err ]\n"
            "[ $(proj/myapp app 6 2>err) = 5 ]\n"
            "grep -q 'using saved settings from "
            ".*/proj/.build/myapp.prefs.toml' err\n"
            "[ $(cd / && \"$HOME/proj/.build/myapp\" app 7 2>/dev/null) = 6 ]\n"
            "[ ! -e .config/myapp/myapp.toml ]\n"
            "[ $(bin/myapp app 8 2>err) = 3 ]\n"
            "[ $(bin/myapp app 8 2>err) = 8 ]; [ ! -s err ]\n"
            "grep -qx 'places = 8' .config/myapp/myapp.toml\n"
            "grep -qx 'places = 7' proj/.build/myapp.prefs.toml\n"
            "mv proj/.swan-version proj/.swan-local\n"
            "[ $(proj/myapp app 7 2>err) = 7 ]\n") == 0);
}

/* exit() saves, but not in a child of the app. */
static void test_exit(void) {
    unlink(file);
    fflush(NULL);
    pid_t pid = fork();
    if (!pid) {
        static struct io_loop loop;
        static struct state s;
        s = defaults();
        sw_io io = { .loop = &loop, .state = &s };
        keep(&io, &s);
        s.places = 9;
        /* A child of the app's isn't the app. */
        pid_t child = fork();
        if (!child)
            exit(0);
        waitpid(child, NULL, 0);
        if (access(file, F_OK) == 0)
            _exit(1);
        exit(0);
    }
    int status;
    assert(waitpid(pid, &status, 0) == pid && status == 0);
    is(file, "places = 9\n");
}

/* A mistake in the app stops it. */
static void test_misuse(void) {
    for (int i = 0; i < 7; i++) {
        pid_t pid = fork();
        if (!pid) {
            struct io_loop loop = { 0 };
            sw_io io = { .loop = &loop };
            int n = 3;
            char full[2] = { 'a', 'b' };
            assert(freopen("/dev/null", "w", stderr));
            switch (i) {
            case 0:
                sw_io_keep_int(&io, "n", &n, 0, 2);
                break;
            case 1:
                sw_io_keep_int(&io, "a b", &n, 0, 5);
                break;
            case 2:
                sw_io_keep_int(&io, "", &n, 0, 5);
                break;
            case 3:
                sw_io_keep_choice(&io, "n", formats, 3, &n);
                break;
            case 4:
                sw_io_keep_text(&io, "n", full, 2);
                break;
            case 5: {
                /* From an enum whose values have gaps. */
                static const char *const gaps[] = { [0] = "a", [3] = "b" };
                sw_io_keep_choice(&io, "n", gaps, 4, &n);
                break;
            }
            case 6:
                sw_io_keep_int(&io, "n", &n, 0, 5);
                sw_io_keep_int(&io, "n", &n, 0, 5);
                break;
            }
            _exit(0);
        }
        int status;
        assert(waitpid(pid, &status, 0) == pid);
        /* With a message, and not by a bad pointer. */
        assert(WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT);
    }
}

static void turn(struct io_loop *loop, int fd, int ms) {
    bool ready;
    int64_t end = io_now() + ms;

    do {
        assert(io_wait(loop, fd, end > io_now() ? end - io_now() : 0, &ready) ==
               0);
        io_dispatch(loop);
    } while (io_now() < end);
}

/* Saved a while after a change, and by io alone when a module closes. */
static void test_loop(void) {
    struct io_loop loop = { 0 };
    int fds[2];

    int error = io_loop_open(&loop);
    if (error) {
        printf("keep-test: no io_uring here (%s); skipped the loop\n",
               strerror(-error));
        return;
    }
    assert(pipe(fds) == 0);
    unlink(file);
    sw_io io = { .loop = &loop };
    struct state s = defaults();
    keep(&io, &s);
    turn(&loop, fds[0], 0);
    assert(!loop.keep_at);
    s.places = 5;
    turn(&loop, fds[0], 0);
    int64_t at = loop.keep_at;
    assert(at);
    turn(&loop, fds[0], 100);
    s.places = 6; /* a drag doesn't put it off */
    turn(&loop, fds[0], 0);
    assert(loop.keep_at == at && access(file, F_OK) != 0);
    turn(&loop, fds[0], (int)(at - io_now()) + 50);
    is(file, "places = 6\n");
    assert(!loop.keep_at);

    /* Another window is saving: later, but not never. */
    char dir[128];
    snprintf(dir, sizeof dir, "%s/.config/clock", root);
    int lock = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    assert(lock >= 0 && flock(lock, LOCK_EX) == 0);
    s.places = 7;
    turn(&loop, fds[0], 550);
    is(file, "places = 6\n");
    assert(loop.keep_at);
    close(lock);
    turn(&loop, fds[0], 550);
    is(file, "places = 7\n");

    /* As under swan run --watch, where a module's memory goes with it. */
    int more = 1;
    sw_io *scope = sw_io_open(&io, NULL, NULL, NULL);
    int *module = malloc(sizeof *module);
    char *name = strdup("module");
    assert(scope && module && name);
    *module = 1;
    sw_io_keep_int(scope, name, module, 0, 9);
    free(name);
    *module = 2;
    sw_io_close(scope);
    free(module);
    is(file, "places = 7\nmodule = 2\n");
    turn(&loop, fds[0], 0);
    scope = sw_io_open(&io, NULL, NULL, NULL);
    assert(scope);
    sw_io_keep_int(scope, "module", &more, 0, 9);
    assert(more == 2);
    io_loop_close(&loop);
    close(fds[0]);
    close(fds[1]);
}

int main(int argc, char **argv) {
    if (argc == 3 && !strcmp(argv[1], "app"))
        return app(argv[2]);
    assert(mkdtemp(root));
    setenv("HOME", root, 1);
    unsetenv("XDG_CONFIG_HOME");
    unsetenv("SWAN_SHOT");
    unsetenv("SWAN_PREFS_FILE");
    program_invocation_short_name = "clock";
    snprintf(file, sizeof file, "%s/.config/clock/clock.toml", root);
    test_values();
    test_loading();
    test_merging();
    test_files();
    test_places();
    test_project();
    test_exit();
    test_misuse();
    test_loop();
    assert(shell("rm -r \"$HOME\"") == 0);
    puts("keep-test: ok");
    return 0;
}
