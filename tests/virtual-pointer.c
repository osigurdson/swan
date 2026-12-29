/* A virtual pointer and keyboard in a wlroots compositor, for
 * wayland-pointer.sh and wayland-compose.sh:
 *     virtual-pointer WIDTH HEIGHT to X Y down up wheel NOTCHES
 *         press KEY release KEY tap KEY mods MASK wait MS ...
 * KEY is an evdev code. MASK holds modifiers: 1 is Shift and 4 is Ctrl. The
 * keyboard has a Russian and a US layout, with Russian active, unless
 * KEYBOARD_LAYOUT and KEYBOARD_OPTIONS say otherwise. The protocols are
 * wlr-virtual-pointer-unstable-v1 and virtual-keyboard-unstable-v1, written out
 * here because distributions rarely install them. */
#define _GNU_SOURCE
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

static const struct wl_interface pointer_interface;
static const struct wl_interface *types[] = {
    NULL, NULL, NULL, NULL, NULL, &wl_seat_interface, &pointer_interface
};
static const struct wl_message pointer_requests[] = {
    { "motion", "uff", types },   { "motion_absolute", "uuuuu", types },
    { "button", "uuu", types },   { "axis", "uuf", types },
    { "frame", "", types },       { "axis_source", "u", types },
    { "axis_stop", "uu", types }, { "axis_discrete", "uufi", types },
    { "destroy", "", types },
};
enum { MOTION_ABSOLUTE = 1, BUTTON = 2, AXIS = 3, FRAME = 4 };
static const struct wl_interface pointer_interface = {
    "zwlr_virtual_pointer_v1", 1, 9, pointer_requests, 0, NULL
};
static const struct wl_message manager_requests[] = {
    { "create_virtual_pointer", "?on", types + 5 },
    { "destroy", "", types },
};
static const struct wl_interface manager_interface = {
    "zwlr_virtual_pointer_manager_v1", 1, 2, manager_requests, 0, NULL
};

static const struct wl_interface keyboard_interface;
static const struct wl_interface *keyboard_types[] = {
    NULL, NULL, NULL, NULL, &wl_seat_interface, &keyboard_interface
};
static const struct wl_message keyboard_requests[] = {
    { "keymap", "uhu", keyboard_types },
    { "key", "uuu", keyboard_types },
    { "modifiers", "uuuu", keyboard_types },
    { "destroy", "", keyboard_types },
};
enum { KEYMAP = 0, KEY = 1, MODIFIERS = 2 };
static const struct wl_interface keyboard_interface = {
    "zwp_virtual_keyboard_v1", 1, 4, keyboard_requests, 0, NULL
};
static const struct wl_message keyboard_manager_requests[] = {
    { "create_virtual_keyboard", "on", keyboard_types + 4 },
};
static const struct wl_interface keyboard_manager_interface = {
    "zwp_virtual_keyboard_manager_v1", 1, 1, keyboard_manager_requests, 0, NULL
};

static struct wl_proxy *manager, *keyboard_manager;
static struct wl_seat *seat;

static void global(void *data, struct wl_registry *registry, uint32_t name,
                   const char *interface, uint32_t version) {
    (void)data;
    (void)version;
    if (!strcmp(interface, manager_interface.name))
        manager = wl_registry_bind(registry, name, &manager_interface, 1);
    else if (!strcmp(interface, keyboard_manager_interface.name))
        keyboard_manager =
            wl_registry_bind(registry, name, &keyboard_manager_interface, 1);
    else if (!strcmp(interface, wl_seat_interface.name))
        seat = wl_registry_bind(registry, name, &wl_seat_interface, 1);
}

static void global_remove(void *data, struct wl_registry *registry,
                          uint32_t name) {
    (void)data;
    (void)registry;
    (void)name;
}

static const struct wl_registry_listener listener = { global, global_remove };

static void pause_ms(long ms) {
    struct timespec t = { ms / 1000, ms % 1000 * 1000000 };
    nanosleep(&t, NULL);
}

static struct wl_proxy *open_keyboard(void) {
    struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    const char *layout = getenv("KEYBOARD_LAYOUT");
    struct xkb_rule_names names = { .layout = layout ? layout : "ru,us",
                                    .options = getenv("KEYBOARD_OPTIONS") };
    struct xkb_keymap *map =
        xkb_keymap_new_from_names(context, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
    char *text =
        map ? xkb_keymap_get_as_string(map, XKB_KEYMAP_FORMAT_TEXT_V1) : NULL;
    int fd = memfd_create("keymap", MFD_CLOEXEC);
    size_t size = text ? strlen(text) + 1 : 0;
    if (!size || fd < 0 || write(fd, text, size) != (ssize_t)size)
        return NULL;
    struct wl_proxy *k = wl_proxy_marshal_constructor(
        keyboard_manager, 0, &keyboard_interface, seat, NULL);
    wl_proxy_marshal(k, KEYMAP, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd,
                     (uint32_t)size);
    close(fd);
    free(text);
    xkb_keymap_unref(map);
    xkb_context_unref(context);
    return k;
}

int main(int argc, char **argv) {
    struct wl_display *display = wl_display_connect(NULL);
    if (!display || argc < 3)
        return 2;
    wl_registry_add_listener(wl_display_get_registry(display), &listener, NULL);
    wl_display_roundtrip(display);
    if (!manager) {
        fprintf(stderr, "no virtual pointer support\n");
        return 2;
    }
    struct wl_proxy *p = wl_proxy_marshal_constructor(
        manager, 0, &pointer_interface, NULL, NULL);
    uint32_t w = (uint32_t)atoi(argv[1]), h = (uint32_t)atoi(argv[2]);
    uint32_t time = 0;
    struct wl_proxy *k = keyboard_manager && seat ? open_keyboard() : NULL;
    wl_display_roundtrip(display);
    pause_ms(300); /* for the app to see the new pointer */
    for (int i = 3; i < argc; i++) {
        const char *op = argv[i];
        if (!strcmp(op, "to") && i + 2 < argc) {
            wl_proxy_marshal(p, MOTION_ABSOLUTE, ++time,
                             (uint32_t)atoi(argv[i + 1]),
                             (uint32_t)atoi(argv[i + 2]), w, h);
            i += 2;
        } else if (!strcmp(op, "down") || !strcmp(op, "up")) {
            wl_proxy_marshal(p, BUTTON, ++time, BTN_LEFT,
                             (uint32_t)!strcmp(op, "down"));
        } else if (!strcmp(op, "wheel") && i + 1 < argc) {
            wl_proxy_marshal(p, AXIS, ++time, 0,
                             wl_fixed_from_double(15 * atof(argv[++i])));
        } else if (k && i + 1 < argc &&
                   (!strcmp(op, "press") || !strcmp(op, "release"))) {
            wl_proxy_marshal(k, KEY, ++time, (uint32_t)atoi(argv[++i]),
                             (uint32_t)!strcmp(op, "press"));
            continue;
        } else if (k && i + 1 < argc && !strcmp(op, "tap")) {
            uint32_t key = (uint32_t)atoi(argv[++i]);
            wl_proxy_marshal(k, KEY, ++time, key, 1);
            wl_proxy_marshal(k, KEY, ++time, key, 0);
            continue;
        } else if (k && i + 1 < argc && !strcmp(op, "mods")) {
            wl_proxy_marshal(k, MODIFIERS, (uint32_t)atoi(argv[++i]), 0, 0, 0);
            continue;
        } else if (!strcmp(op, "wait") && i + 1 < argc) {
            wl_display_roundtrip(display);
            pause_ms(atoi(argv[++i]));
            continue;
        } else {
            fprintf(stderr, "what is %s?\n", op);
            return 2;
        }
        wl_proxy_marshal(p, FRAME);
    }
    wl_display_roundtrip(display);
    pause_ms(200);
    wl_display_disconnect(display);
    return 0;
}
