#define _GNU_SOURCE
#include "pulse.h"
#include "swan-system.h"
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/eventfd.h>
#include <unistd.h>

enum { PULSE_RETRY = 3 * 1000 * 1000 }; /* microseconds */

/* libpulse has a thread that talks to the sound server and runs the pulse_on
 * functions. Its lock covers all of this, and is only held for moments. */
static struct {
    bool open;
    int fd; /* an eventfd: readable after a change */
    void *loop, *context, *retry;
    char sink[256];             /* the default output */
    struct pulse_volume volume; /* for each of its channels */
    bool present;
    struct swansys_volume shown;

    /* From the library. Its objects are only ever passed back to it. */
    void *(*loop_new)(void);
    void (*loop_free)(void *loop);
    int (*loop_start)(void *loop);
    void (*lock)(void *loop);
    void (*unlock)(void *loop);
    void *(*loop_api)(void *loop);
    void *(*context_new)(void *api, const char *name);
    void (*context_unref)(void *context);
    int (*connect)(void *context, const char *server, int flags,
                   const void *spawn);
    int (*state)(void *context);
    void (*on_state)(void *context, void (*fn)(void *context, void *data),
                     void *data);
    void (*on_event)(void *context,
                     void (*fn)(void *context, int type, uint32_t index,
                                void *data),
                     void *data);
    void *(*subscribe)(void *context, int mask, void *fn, void *data);
    void *(*get_server)(void *context,
                        void (*fn)(void *context,
                                   const struct pulse_server *server,
                                   void *data),
                        void *data);
    void *(*get_sink)(void *context, const char *name,
                      void (*fn)(void *context, const struct pulse_sink *sink,
                                 int end, void *data),
                      void *data);
    void *(*set_volume)(void *context, const char *name,
                        const struct pulse_volume *volume, void *fn,
                        void *data);
    void *(*set_mute)(void *context, const char *name, int mute, void *fn,
                      void *data);
    void (*operation_unref)(void *operation);
    uint64_t (*now)(void);
    void *(*timer_new)(void *context, uint64_t when,
                       void (*fn)(void *api, void *timer, const void *when,
                                  void *data),
                       void *data);
    void (*timer_restart)(void *context, void *timer, uint64_t when);
} pulse;

static bool pulse_load(void) {
    const struct {
        const char *name;
        void *to;
    } symbols[] = {
        { "pa_threaded_mainloop_new", &pulse.loop_new },
        { "pa_threaded_mainloop_free", &pulse.loop_free },
        { "pa_threaded_mainloop_start", &pulse.loop_start },
        { "pa_threaded_mainloop_lock", &pulse.lock },
        { "pa_threaded_mainloop_unlock", &pulse.unlock },
        { "pa_threaded_mainloop_get_api", &pulse.loop_api },
        { "pa_context_new", &pulse.context_new },
        { "pa_context_unref", &pulse.context_unref },
        { "pa_context_connect", &pulse.connect },
        { "pa_context_get_state", &pulse.state },
        { "pa_context_set_state_callback", &pulse.on_state },
        { "pa_context_set_subscribe_callback", &pulse.on_event },
        { "pa_context_subscribe", &pulse.subscribe },
        { "pa_context_get_server_info", &pulse.get_server },
        { "pa_context_get_sink_info_by_name", &pulse.get_sink },
        { "pa_context_set_sink_volume_by_name", &pulse.set_volume },
        { "pa_context_set_sink_mute_by_name", &pulse.set_mute },
        { "pa_operation_unref", &pulse.operation_unref },
        { "pa_rtclock_now", &pulse.now },
        { "pa_context_rttime_new", &pulse.timer_new },
        { "pa_context_rttime_restart", &pulse.timer_restart },
    };
    void *library = dlopen(SWAN_PULSE_LIBRARY, RTLD_NOW | RTLD_LOCAL);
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
    return true;
}

static void pulse_tell(void) {
    uint64_t one = 1;
    while (write(pulse.fd, &one, sizeof one) < 0 && errno == EINTR) {
    }
}

static void pulse_show(bool present, struct swansys_volume shown) {
    if (present == pulse.present && shown.percent == pulse.shown.percent &&
        shown.muted == pulse.shown.muted &&
        shown.headphones == pulse.shown.headphones)
        return;
    pulse.present = present;
    pulse.shown = shown;
    pulse_tell();
}

static void pulse_done(void *operation) {
    if (operation)
        pulse.operation_unref(operation);
}

static uint32_t pulse_loudest(const struct pulse_volume *v) {
    uint32_t most = 0;
    for (int i = 0; i < v->channels && i < PULSE_CHANNELS; i++)
        most = v->values[i] > most ? v->values[i] : most;
    return most;
}

static void pulse_on_sink(void *context, const struct pulse_sink *sink, int end,
                          void *data) {
    (void)data;
    if (context != pulse.context)
        return;
    if (end < 0) /* it has gone, and a new default hasn't come yet */
        pulse_show(false, (struct swansys_volume){ 0 });
    if (end || !sink)
        return;
    const char *port = sink->active_port ? sink->active_port->name : "";
    pulse.volume = sink->volume;
    pulse_show(true, (struct swansys_volume){
                         .percent = (int)((pulse_loudest(&sink->volume) *
                                               UINT64_C(100) +
                                           PULSE_NORM / 2) /
                                          PULSE_NORM),
                         .muted = sink->mute,
                         .headphones = strcasestr(port, "headphone") ||
                                       strcasestr(port, "headset") ||
                                       strcasestr(sink->name, "headphone"),
                     });
}

static void pulse_read_sink(void *context) {
    pulse_done(pulse.get_sink(context, pulse.sink, pulse_on_sink, NULL));
}

static void pulse_on_server(void *context, const struct pulse_server *server,
                            void *data) {
    (void)data;
    if (context != pulse.context || !server)
        return;
    snprintf(pulse.sink, sizeof pulse.sink, "%s",
             server->default_sink ? server->default_sink : "");
    if (pulse.sink[0])
        pulse_read_sink(context);
    else
        pulse_show(false, (struct swansys_volume){ 0 });
}

static void pulse_on_event(void *context, int type, uint32_t index,
                           void *data) {
    (void)index;
    (void)data;
    if ((type & PULSE_EVENT_FACILITY) == PULSE_EVENT_SINK && pulse.sink[0])
        pulse_read_sink(context);
    else
        pulse_done(pulse.get_server(context, pulse_on_server, NULL));
}

static void pulse_connect(void);

static void pulse_on_retry(void *api, void *timer, const void *when,
                           void *data) {
    (void)api;
    (void)timer;
    (void)when;
    (void)data;
    pulse_connect();
}

static void pulse_on_state(void *context, void *data) {
    (void)data;
    int state = pulse.state(context);
    if (context != pulse.context)
        return;
    if (state == PULSE_READY) {
        pulse.on_event(context, pulse_on_event, NULL);
        pulse_done(pulse.subscribe(context, PULSE_MASK_SINK | PULSE_MASK_SERVER,
                                   NULL, NULL));
        pulse_done(pulse.get_server(context, pulse_on_server, NULL));
    } else if (state == PULSE_FAILED || state == PULSE_TERMINATED) {
        /* No sound server, or it went away. Look again soon. */
        uint64_t when = pulse.now() + PULSE_RETRY;
        pulse.sink[0] = 0;
        pulse_show(false, (struct swansys_volume){ 0 });
        if (pulse.retry)
            pulse.timer_restart(context, pulse.retry, when);
        else
            pulse.retry = pulse.timer_new(context, when, pulse_on_retry, NULL);
    }
}

static void pulse_connect(void) {
    void *old = pulse.context;
    pulse.context = pulse.context_new(pulse.loop_api(pulse.loop),
                                      program_invocation_short_name);
    if (old)
        pulse.context_unref(old);
    if (!pulse.context)
        return;
    pulse.on_state(pulse.context, pulse_on_state, NULL);
    /* A failure comes through pulse_on_state too. */
    pulse.connect(pulse.context, NULL, PULSE_NOAUTOSPAWN, NULL);
}

int swansys_open_volume(void) {
    if (pulse.open) {
        pulse_tell(); /* for the new reader */
        return pulse.fd;
    }
    if (!pulse_load())
        return -1;
    pulse.fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (pulse.fd < 0)
        return -1;
    pulse.loop = pulse.loop_new();
    if (pulse.loop) {
        pulse_connect();
        if (pulse.context && pulse.loop_start(pulse.loop) == 0) {
            pulse.open = true;
            return pulse.fd;
        }
        if (pulse.context)
            pulse.context_unref(pulse.context);
        pulse.loop_free(pulse.loop);
        pulse.context = pulse.loop = pulse.retry = NULL;
    }
    close(pulse.fd);
    return -1;
}

bool swansys_read_volume(struct swansys_volume *volume) {
    *volume = (struct swansys_volume){ 0 };
    if (!pulse.open)
        return false;
    pulse.lock(pulse.loop);
    bool present = pulse.present;
    *volume = pulse.shown;
    pulse.unlock(pulse.loop);
    return present;
}

void swansys_set_volume(int percent) {
    if (!pulse.open)
        return;
    percent = percent < 0 ? 0 : percent > 100 ? 100 : percent;
    pulse.lock(pulse.loop);
    if (pulse.present) {
        /* Keep the balance between the channels. */
        uint32_t to = (uint32_t)percent * PULSE_NORM / 100;
        uint32_t from = pulse_loudest(&pulse.volume);
        for (int i = 0; i < PULSE_CHANNELS; i++)
            pulse.volume.values[i] =
                from ? (uint32_t)((uint64_t)pulse.volume.values[i] * to / from)
                     : to;
        pulse_done(pulse.set_volume(pulse.context, pulse.sink, &pulse.volume,
                                    NULL, NULL));
        /* Now, so that several steps in a row add up. */
        struct swansys_volume next = pulse.shown;
        next.percent = percent;
        pulse_show(true, next);
    }
    pulse.unlock(pulse.loop);
}

void swansys_set_muted(bool muted) {
    if (!pulse.open)
        return;
    pulse.lock(pulse.loop);
    if (pulse.present) {
        pulse_done(
            pulse.set_mute(pulse.context, pulse.sink, muted, NULL, NULL));
        struct swansys_volume next = pulse.shown;
        next.muted = muted;
        pulse_show(true, next);
    }
    pulse.unlock(pulse.loop);
}
