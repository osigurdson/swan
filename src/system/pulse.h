#ifndef SWAN_PULSE_H
#define SWAN_PULSE_H
#include <stdint.h>

/* The parts of libpulse.so.0 that volume.c uses, written out so that nobody
 * needs its headers to build swan, nor the library unless they use it.
 * system-test.c compares these with the real headers where they are installed.
 */
#ifndef SWAN_PULSE_LIBRARY
#define SWAN_PULSE_LIBRARY "libpulse.so.0"
#endif

enum {
    PULSE_CHANNELS = 32,
    PULSE_NORM = 0x10000, /* 100% */
    PULSE_NOAUTOSPAWN = 1,
    PULSE_READY = 4,
    PULSE_FAILED = 5,
    PULSE_TERMINATED = 6,
    PULSE_MASK_SINK = 1,
    PULSE_MASK_SERVER = 0x80,
    PULSE_EVENT_FACILITY = 0xf,
    PULSE_EVENT_SINK = 0,
};

struct pulse_format {
    int format;
    uint32_t rate;
    uint8_t channels;
};
struct pulse_channels {
    uint8_t channels;
    int map[PULSE_CHANNELS];
};
struct pulse_volume {
    uint8_t channels;
    uint32_t values[PULSE_CHANNELS];
};
struct pulse_port {
    const char *name, *description;
};
/* These two go on, but only the library makes them. */
struct pulse_sink {
    const char *name;
    uint32_t index;
    const char *description;
    struct pulse_format format;
    struct pulse_channels channels;
    uint32_t owner;
    struct pulse_volume volume;
    int mute;
    uint32_t monitor;
    const char *monitor_name;
    uint64_t latency;
    const char *driver;
    int flags;
    void *properties;
    uint64_t configured_latency;
    uint32_t base_volume;
    int state;
    uint32_t steps, card, port_count;
    struct pulse_port **ports, *active_port;
};
struct pulse_server {
    const char *user, *host, *version, *name;
    struct pulse_format format;
    const char *default_sink;
};
#endif
