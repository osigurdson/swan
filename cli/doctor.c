/* swan doctor: what is there, what is missing, and how to get it. */
#include "cli.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum distro { OTHER, ARCH, DEBIAN, FEDORA };

/* What a check can miss: its packages, and in words for other distributions. */
static const struct need {
    const char *what, *packages[4], *words;
} NEEDS[] = {
    { "cc",
      { "", "base-devel", "build-essential", "gcc libasan libubsan" },
      "a C compiler, such as gcc, with the C library's headers" },
    /* Fedora has these apart from gcc. */
    { "sanitizers",
      { "", "base-devel", "build-essential", "libasan libubsan" },
      "the compiler's libraries for its address and undefined sanitizers" },
    { "make", { "", "base-devel", "build-essential", "make" }, "make" },
    { "objcopy",
      { "", "base-devel", "build-essential", "binutils" },
      "objcopy, from binutils" },
    { "pkg-config",
      { "", "pkgconf", "pkg-config", "pkgconf-pkg-config" },
      "pkg-config, or pkgconf" },
    { "xkbcommon",
      { "", "libxkbcommon", "libxkbcommon-dev", "libxkbcommon-devel" },
      "libxkbcommon, with its headers" },
    { "wayland-client",
      { "", "wayland", "libwayland-dev", "wayland-devel" },
      "libwayland-client, with its headers" },
    { "wayland-scanner",
      { "", "wayland", "libwayland-bin", "wayland-devel" },
      "wayland-scanner" },
    { "wayland-protocols",
      { "", "wayland-protocols", "wayland-protocols",
        "wayland-protocols-devel" },
      "wayland-protocols" },
    { "slangc", { "", "shader-slang", "", "" }, "slangc" },
    { "vulkan",
      { "", "vulkan-headers vulkan-icd-loader", "libvulkan-dev",
        "vulkan-headers vulkan-loader-devel" },
      "the Vulkan headers and loader" },
    { "python3", { "", "python", "python3", "python3" }, "python3" },
};

static struct doctor {
    enum distro distro;
    int problems;
    struct list packages, optional; /* or in words */
} doctor;

static enum distro find_distro(void) {
    const char *at = read_file("/etc/os-release", NULL);
    struct list ids = { 0 };
    char *line;

    if (!at) {
        at = read_file("/usr/lib/os-release", NULL);
    }
    while ((line = next_line(&at))) {
        if (starts(line, "ID=") || starts(line, "ID_LIKE=")) {
            char *value = strchr(line, '=') + 1;
            for (char *c = value; *c; c++) {
                *c = *c == '"' || *c == '\'' ? ' ' : *c;
            }
            add_words(&ids, value);
        }
    }
    return has(&ids, "arch")                            ? ARCH
           : has(&ids, "debian") || has(&ids, "ubuntu") ? DEBIAN
           : has(&ids, "fedora") || has(&ids, "rhel")   ? FEDORA
                                                        : OTHER;
}

static const char *package_for(const char *what) {
    for (size_t i = 0; i < sizeof NEEDS / sizeof *NEEDS; i++) {
        if (!strcmp(NEEDS[i].what, what)) {
            return doctor.distro == OTHER ? NEEDS[i].words
                                          : NEEDS[i].packages[doctor.distro];
        }
    }
    return "";
}

/* The checks. */

static void check_ok(const char *text) {
    say("  %s✓%s %s", colors.green, colors.reset, text);
}

static void check_missing(const char *what, const char *text) {
    const char *package = package_for(what);

    say("  %s✗%s %s", colors.red, colors.reset, text);
    doctor.problems++;
    if (*package && !has(&doctor.packages, package)) {
        add(&doctor.packages, package);
    }
}

static void check_optional(const char *what, const char *text) {
    const char *package = package_for(what);

    say("  %s-%s %s", colors.yellow, colors.reset, text);
    if (*package && !has(&doctor.optional, package)) {
        add(&doctor.optional, package);
    }
}

typedef void (*missing_fn)(const char *what, const char *text);

static char *first_line(const char *text) {
    char *line = next_line(&text);

    return line ? line : fmt("%s", "");
}

/* Compiles and links a small program. Says what the compiler did. */
static bool can_compile(const struct list *compiler, const char *flags,
                        char **out) {
    struct list args = { 0 };
    char folder[] = "/tmp/swan-doctor.XXXXXX";

    *out = "";
    if (!mkdtemp(folder)) {
        return true; /* can't tell */
    }
    add_list(&args, compiler);
    add_words(&args, flags);
    add_each(&args, "-x", "c", "-o", fmt("%s/program", folder), "-", NULL);
    int status = run_with(&args,
                          "#include <stdio.h>\n"
                          "int main(void) { return puts(\"\") < 0; }\n",
                          RUN_BOTH, out);
    remove_tree(folder);
    return status == 0;
}

/* A compiler that is there may still lack the C library's headers, or a linker.
 */
static void check_compiler(void) {
    struct list words = { 0 }, version = { 0 };
    char *out;

    add_compiler(&words);
    if (!have(words.count ? words.at[0] : "")) {
        check_missing("cc", fmt("C compiler: %s not found", compiler()));
        return;
    }
    if (!can_compile(&words, "", &out)) {
        check_missing("cc",
                      fmt("C compiler: %s can't compile a small program: %s",
                          compiler(), first_line(out)));
        return;
    }
    add_list(&version, &words);
    add(&version, "--version");
    run(&version, RUN_OUTPUT, &out);
    check_ok(fmt("C compiler: %s", first_line(out)));

    if (can_compile(&words, SANITIZE, &out)) {
        check_ok("the sanitizers, for debug builds");
    } else if (doctor.distro == OTHER || strstr(compiler(), "clang")) {
        /* There may be none to install, as with musl. */
        check_optional("", "sanitizers: not found; debug builds need them, or "
                           "--no-sanitize");
    } else {
        check_missing("sanitizers",
                      "sanitizers: not found; debug builds need them");
    }
}

/* A package's version, or NULL. */
static char *package_version(const char *name) {
    struct list args = { 0 };
    char *out;

    add_each(&args, "pkg-config", "--modversion", name, NULL);
    return run(&args, RUN_OUTPUT, &out) ? NULL : no_end(out);
}

/* What every build needs: a compiler, pkg-config and libwayland-client. */
static void check_basics(void) {
    static const char *const libraries[] = { "xkbcommon", "wayland-client" };
    bool can_ask = have("pkg-config");

    check_compiler();
    if (can_ask) {
        check_ok("pkg-config");
    } else {
        check_missing("pkg-config", "pkg-config: not found");
    }
    for (int i = 0; i < 2; i++) {
        const char *name = libraries[i];
        const char *version = can_ask ? package_version(name) : NULL;
        if (version) {
            check_ok(fmt("lib%s %s", name, version));
        } else {
            check_missing(name,
                          fmt("lib%s: %s", name,
                              can_ask ? "not found by pkg-config"
                                      : "can't check without pkg-config"));
        }
    }
}

static bool have_vulkan_headers(const char *flags) {
    struct list args = { 0 };

    add_compiler(&args);
    add_words(&args, flags);
    add_each(&args, "-E", "-x", "c", "-", NULL);
    return run_with(&args, "#include <vulkan/vulkan.h>\n", RUN_BOTH, NULL) == 0;
}

/* The first thing that swan build lacks for a shader, or NULL. */
const char *missing_for_shaders(void) {
    if (!have("slangc")) {
        return "slangc";
    }
    if (!have("python3")) {
        return "python3";
    }
    return have_vulkan_headers(getenv("CFLAGS")) ? NULL : "Vulkan's headers";
}

/* What SW_SHADER needs. */
static void check_gpu(missing_fn missing) {
    struct list vulkan = { 0 };
    char *flags;

    if (have("slangc")) {
        check_ok("slangc, the shader compiler");
    } else {
        missing("slangc", "slangc: not found; it compiles shaders. Without a "
                          "package: "
                          "https://github.com/shader-slang/slang/releases");
    }
    const char *version = package_version("vulkan");
    add(&vulkan, "vulkan");
    bool found = version && package_flags("--cflags", &vulkan, &flags);
    if (found && have_vulkan_headers(flags)) {
        check_ok(fmt("Vulkan %s", version));
    } else {
        missing("vulkan", "Vulkan: headers or loader not found");
    }
    if (have("python3")) {
        check_ok("python3, which turns SW_SHADER blocks into C");
    } else {
        missing("python3",
                "python3: not found; it turns SW_SHADER blocks into C");
    }
}

/* Does the project use shaders? Its own swan.c doesn't count, and apps that can
 * do without them only if optional. */
bool uses_gpu(bool optional) {
    struct list files = names_in(project.root, ".c");
    bool uses = is_dir(in_root("swan-gpu"));

    for (int i = 0; !uses && i < files.count; i++) {
        const char *file = in_root(files.at[i]);
        uses = strcmp(files.at[i], "swan.c") && file_has(file, "SW_SHADER") &&
               (optional || !file_has(file, OPTIONAL_SHADERS));
    }
    return uses;
}

/* swan init runs the basic checks, and only speaks up if something is missing.
 */
void basics_check(bool gpu) {
    char *report;

    doctor = (struct doctor){ .distro = find_distro() };
    say_into(&report);
    check_basics();
    if (gpu) {
        check_gpu(check_missing);
    }
    say_into(NULL);
    if (doctor.problems) {
        show(report);
        warn("something swan needs is missing; builds will fail until it's "
             "installed. Details: swan doctor");
    }
}

static void check_versions(void) {
    struct versions all = installed_versions();

    say("Installed versions:");
    for (int i = 0; i < all.count; i++) {
        check_ok(
            fmt("swan %s in %s", all.at[i].number, pretty(all.at[i].folder)));
    }
    if (!all.count) {
        check_missing("", "none. In a clone of the swan repo, run: make "
                          "install");
    }
}

static void check_linked(void) {
    static const char *const tools[] = { "make", "wayland-scanner", "python3",
                                         "objcopy" };
    const char *linked = linked_path();

    if (is_checkout(linked)) {
        check_ok(fmt("linked to local swan at %s (%s)", pretty(linked),
                     checkout_desc(linked)));
    } else {
        check_missing("",
                      fmt("linked to %s, which isn't a swan checkout. Check "
                          "the path in .swan-local.",
                          pretty(linked)));
    }
    say("Building the linked checkout:");
    for (size_t i = 0; i < sizeof tools / sizeof *tools; i++) {
        if (have(tools[i])) {
            check_ok(tools[i]);
        } else {
            check_missing(tools[i], fmt("%s: not found", tools[i]));
        }
    }
    const char *protocols = package_version("wayland-protocols");
    if (protocols) {
        check_ok(fmt("wayland-protocols %s", protocols));
    } else {
        check_missing("wayland-protocols",
                      "wayland-protocols: not found by pkg-config");
    }
}

static void check_pin(void) {
    const char *pin = read_pin(), *found = compatible_version(pin);
    const char *newest = newest_version();

    if (found) {
        check_ok(fmt("pins swan %s; uses %s from %s", pin,
                     lib_info(found, "version"), pretty(found)));
    } else if (newest) {
        check_optional("", fmt("pins swan %s; uses %s, the newest installed",
                               pin, lib_info(newest, "version")));
    } else {
        check_missing("",
                      fmt("pins swan %s, and swan isn't installed. In a clone "
                          "of the swan repo, run: make install",
                          pin));
    }
}

static void check_nice(void) {
    const char *display = getenv("WAYLAND_DISPLAY"), *path = getenv("PATH");

    say("Nice to have:");
    if (display && *display) {
        check_ok(fmt("Wayland session (%s)", display));
    } else {
        check_optional("",
                       "no Wayland session in this terminal: apps build, but "
                       "can't open windows");
    }
    if (path && strstr(fmt(":%s:", path), fmt(":%s:", places.bin))) {
        check_ok(fmt("%s is on PATH, for swan install", pretty(places.bin)));
    } else {
        check_optional("",
                       fmt("%s isn't on PATH, so apps from swan install won't "
                           "be found",
                           pretty(places.bin)));
    }
}

static void advise(void) {
    static const char *const commands[] = {
        [ARCH] = "sudo pacman -S --needed",
        [DEBIAN] = "sudo apt install",
        [FEDORA] = "sudo dnf install",
    };
    const char *command = commands[doctor.distro];

    if (!doctor.problems) {
        /* What an installer couldn't try while something was missing. */
        const char *newest = newest_version();
        char *log;
        if (newest && is_file(fmt("%s/lib/swan.o", newest)) &&
            !prepare(newest, &log)) {
            if (*log) {
                show(log);
                error("apps can't be linked with the swan library in %s",
                      pretty(newest));
            }
            doctor.problems++;
            return;
        }
        say("%sEverything Swan needs is installed. Happy Swaning!%s",
            colors.green, colors.reset);
        if (doctor.optional.count && command) {
            say("Optional: %s %s", command, join(&doctor.optional, " "));
        } else if (doctor.optional.count) {
            say("Optional: %s", join(&doctor.optional, "; "));
        }
    } else if (doctor.packages.count && command) {
        say("%sNot ready.%s Run this to install what's missing:\n", colors.red,
            colors.reset);
        say("    %s%s %s%s", colors.bold, command, join(&doctor.packages, " "),
            colors.reset);
    } else if (doctor.packages.count) {
        say("%sNot ready.%s Install these with your distribution's package "
            "manager. Their names differ between distributions, and the "
            "headers "
            "are often in a package of their own that ends in -dev or "
            "-devel:\n",
            colors.red, colors.reset);
        for (int i = 0; i < doctor.packages.count; i++) {
            say("    %s", doctor.packages.at[i]);
        }
    }
}

void cmd_doctor(void) {
    doctor = (struct doctor){ .distro = find_distro() };
    find_root();
    say("Building apps:");
    check_basics();
    check_versions();

    say("Project %s:", pretty(project.root));
    if (is_file(in_root(".swan-local"))) {
        check_linked();
    } else if (is_file(in_root(".swan-version"))) {
        check_pin();
    } else {
        note("  not a swan project; start one with: swan init");
    }
    if (uses_gpu(false)) {
        say("Shaders (this project uses them):");
        check_gpu(check_missing);
    } else {
        say("Shaders (optional, for SW_SHADER):");
        check_gpu(check_optional);
    }
    check_nice();
    say("%s", "");
    advise();
    if (doctor.problems) {
        quit(1);
    }
}
