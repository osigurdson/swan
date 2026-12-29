#include "backlight.h"
#include <dlfcn.h>
#include <stdint.h>

#ifndef SWAN_SYSTEMD_LIBRARY
#define SWAN_SYSTEMD_LIBRARY "libsystemd.so.0"
#endif

/* sd-bus, from the library. Loaded here, so that apps don't link it. */
static struct {
    void *bus; /* kept open for the next change */
    int (*open)(void **bus);
    int (*call)(void *bus, void **slot, const char *destination,
                const char *path, const char *interface, const char *member,
                void *callback, void *data, const char *types, ...);
    int (*flush)(void *bus);
    void *(*close)(void *bus);
} logind;

static bool logind_open(void) {
    const struct {
        const char *name;
        void *to;
    } symbols[] = {
        { "sd_bus_open_system", &logind.open },
        { "sd_bus_call_method_async", &logind.call },
        { "sd_bus_flush", &logind.flush },
        { "sd_bus_close_unref", &logind.close },
    };
    if (logind.bus)
        return true;
    if (!logind.close) { /* the last one to be loaded */
        void *library = dlopen(SWAN_SYSTEMD_LIBRARY, RTLD_NOW | RTLD_LOCAL);
        if (!library)
            return false;
        for (size_t i = 0; i < sizeof symbols / sizeof *symbols; i++) {
            void *symbol = dlsym(library, symbols[i].name);
            if (!symbol) {
                dlclose(library);
                return false;
            }
            /* C has no cast from an object to a function. */
            memcpy(symbols[i].to, &symbol, sizeof symbol);
        }
    }
    if (logind.open(&logind.bus) < 0)
        logind.bus = NULL;
    return logind.bus;
}

bool swansys_set_brightness(float percent) {
    struct sys_backlight b;
    if (!sys_find_backlight(&b))
        return false;
    percent = percent > 1 ? percent < 100 ? percent : 100 : 1;
    uint32_t to = (uint32_t)((float)b.max * percent / 100 + 0.5f);
    /* The file is for root, but logind sets it for whoever is at the screen.
     * The bus may have restarted since the last time, so try again. */
    for (int i = 0; i < 2 && logind_open(); i++) {
        if (logind.call(logind.bus, NULL, "org.freedesktop.login1",
                        "/org/freedesktop/login1/session/auto",
                        "org.freedesktop.login1.Session", "SetBrightness", NULL,
                        NULL, "ssu", "backlight", b.name, to ? to : 1) >= 0 &&
            logind.flush(logind.bus) >= 0)
            return true;
        logind.bus = logind.close(logind.bus);
    }
    return false;
}
