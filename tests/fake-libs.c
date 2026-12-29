/* Stands in for libpulse and libsystemd in system-test.c, which decides what
 * the sound server says. Everything happens at once, on the caller's thread. */
#include "fake-libs.h"
#include "../src/system/pulse.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

struct fake fake;

/* A context is fake.contexts + n for the nth one. */
static struct {
    void (*on_state)(void *, void *);
    void (*on_event)(void *, int, uint32_t, void *);
    void (*timer)(void *, void *, const void *, void *);
    int state, subscribed;
    void *context;
} pulse;

static void set_state(int state) {
    pulse.state = state;
    pulse.on_state(pulse.context, NULL);
}

void fake_up(bool up) {
    fake.up = up;
    if (!up)
        set_state(PULSE_FAILED);
}

void fake_retry(void) {
    assert(fake.timer_set);
    fake.timer_set = false;
    pulse.timer(NULL, &pulse, NULL, NULL);
}

void fake_event(int type) {
    if (pulse.subscribed & (type ? PULSE_MASK_SERVER : PULSE_MASK_SINK))
        pulse.on_event(pulse.context, type, 0, NULL);
}

void *pa_threaded_mainloop_new(void) {
    return &pulse;
}
void pa_threaded_mainloop_free(void *loop) {
    (void)loop;
}
int pa_threaded_mainloop_start(void *loop) {
    (void)loop;
    return 0;
}
void pa_threaded_mainloop_lock(void *loop) {
    (void)loop;
    assert(!fake.locked);
    fake.locked = true;
}
void pa_threaded_mainloop_unlock(void *loop) {
    (void)loop;
    assert(fake.locked);
    fake.locked = false;
}
void *pa_threaded_mainloop_get_api(void *loop) {
    return loop;
}
void *pa_context_new(void *api, const char *name) {
    assert(api && *name);
    fake.contexts++;
    return pulse.context = (char *)&fake + fake.contexts;
}
void pa_context_unref(void *context) {
    assert(context != pulse.context);
    fake.contexts_freed++;
}
void pa_context_set_state_callback(void *c, void (*fn)(void *, void *),
                                   void *data) {
    (void)c;
    (void)data;
    pulse.on_state = fn;
}
int pa_context_connect(void *c, const char *server, int flags, const void *s) {
    assert(c && !server && flags == PULSE_NOAUTOSPAWN && !s);
    pulse.subscribed = 0;
    set_state(fake.up ? PULSE_READY : PULSE_FAILED);
    return fake.up ? 0 : -1;
}
int pa_context_get_state(void *c) {
    (void)c;
    return pulse.state;
}
void pa_context_set_subscribe_callback(
    void *c, void (*fn)(void *, int, uint32_t, void *), void *data) {
    (void)c;
    (void)data;
    pulse.on_event = fn;
}
void *pa_context_subscribe(void *c, int mask, void *fn, void *data) {
    (void)c;
    (void)fn;
    (void)data;
    pulse.subscribed = mask;
    return &pulse;
}
void *pa_context_get_server_info(void *c,
                                 void (*fn)(void *, const struct pulse_server *,
                                            void *),
                                 void *data) {
    fn(c, &(struct pulse_server){ .default_sink = fake.sink.name }, data);
    return &pulse;
}
void *pa_context_get_sink_info_by_name(
    void *c, const char *name,
    void (*fn)(void *, const struct pulse_sink *, int, void *), void *data) {
    if (!fake.sink.name || strcmp(name, fake.sink.name)) {
        fn(c, NULL, -1, data);
        return &pulse;
    }
    fn(c, &fake.sink, 0, data);
    fn(c, NULL, 1, data);
    return &pulse;
}
void *pa_context_set_sink_volume_by_name(void *c, const char *name,
                                         const struct pulse_volume *volume,
                                         void *fn, void *data) {
    (void)c;
    (void)fn;
    (void)data;
    assert(fake.locked && !strcmp(name, fake.sink.name));
    fake.sink.volume = *volume;
    return &pulse;
}
void *pa_context_set_sink_mute_by_name(void *c, const char *name, int mute,
                                       void *fn, void *data) {
    (void)c;
    (void)fn;
    (void)data;
    assert(fake.locked && !strcmp(name, fake.sink.name));
    fake.sink.mute = mute;
    return NULL; /* as when the connection has just gone */
}
void pa_operation_unref(void *operation) {
    assert(operation == &pulse);
}
uint64_t pa_rtclock_now(void) {
    return 1;
}
void *pa_context_rttime_new(void *c, uint64_t when,
                            void (*fn)(void *, void *, const void *, void *),
                            void *data) {
    assert(c && when > 1000000 && !data && !pulse.timer);
    pulse.timer = fn;
    fake.timer_set = true;
    return &pulse;
}
void pa_context_rttime_restart(void *c, void *timer, uint64_t when) {
    assert(c && timer == &pulse && when > 1000000);
    fake.timer_set = true;
}

int sd_bus_open_system(void **bus) {
    fake.bus_opened++;
    *bus = fake.no_bus ? NULL : &fake;
    return fake.no_bus ? -2 : 1;
}
int sd_bus_call_method_async(void *bus, void **slot, const char *destination,
                             const char *path, const char *interface,
                             const char *member, void *callback, void *data,
                             const char *types, ...) {
    va_list args;
    assert(bus == &fake && !slot && !callback && !data);
    assert(!strcmp(types, "ssu"));
    va_start(args, types);
    const char *subsystem = va_arg(args, const char *);
    const char *name = va_arg(args, const char *);
    snprintf(fake.call, sizeof fake.call, "%s %s %s.%s %s %s %u", destination,
             path, interface, member, subsystem, name, va_arg(args, uint32_t));
    va_end(args);
    return 0;
}
int sd_bus_flush(void *bus) {
    assert(bus == &fake);
    if (!fake.bus_lost)
        return 0;
    fake.bus_lost--;
    return -104;
}
void *sd_bus_close_unref(void *bus) {
    assert(bus == &fake);
    return NULL;
}
