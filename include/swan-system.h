#ifndef SWAN_SYSTEM_H
#define SWAN_SYSTEM_H
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <time.h>

/* Synchronous Linux readers, except that the volume has a thread of its own.
 * Zero-initialize state and reuse it across calls.
 * All percentages are 0..100 unless noted. Memory sizes are in KiB. */
struct swansys_cpu {
    float percent;
    bool ready; /* false until two comparable readings */
    unsigned long long busy, total;
};
bool swansys_read_cpu(struct swansys_cpu *cpu);

/* Indexed by logical CPU number. Returns required capacity, or 0 on error.
 * Pass NULL, 0 to size. Absent CPUs have zero counters and ready=false. */
size_t swansys_read_cores(struct swansys_cpu *cores, size_t capacity);

struct swansys_memory {
    unsigned long long total_kib, available_kib, used_kib, swap_total_kib,
        swap_used_kib;
    float percent;
};
bool swansys_read_memory(struct swansys_memory *memory);

/* Rates use monotonic elapsed time. Keep a separate zero-initialized
 * snapshot per device. A new name or decreasing counter resets ready. */
struct swansys_io_sample {
    char name[256];
    struct timespec time;
    unsigned long long in_bytes, out_bytes;
};
struct swansys_network {
    double rx_bytes_per_second, tx_bytes_per_second;
    bool ready;
    struct swansys_io_sample sample;
};
bool swansys_read_network(struct swansys_network *network,
                          const char *interface_name);

/* The interface that the default route uses, such as "wlan0". False when
 * offline, with an empty name. 16 bytes are enough. It changes as cables and
 * networks come and go, so ask again each time. */
bool swansys_default_interface(char *name, size_t size);

struct swansys_wifi {
    char ssid[33]; /* the network's name, as it is sent: usually UTF-8 */
    int dbm;       /* signal: -50 is strong and -80 weak; 0 if unknown */
};
/* False if the interface has no Wi-Fi, or isn't connected. */
bool swansys_read_wifi(struct swansys_wifi *wifi, const char *interface_name);

struct swansys_disk_io {
    double read_bytes_per_second, write_bytes_per_second;
    bool ready;
    struct swansys_io_sample sample;
};
/* Linux block device name, e.g. "nvme0n1". */
bool swansys_read_disk_io(struct swansys_disk_io *io, const char *device);

struct swansys_disk {
    unsigned long long total_bytes, used_bytes, available_bytes;
    float percent; /* used / (used + available), excluding reserved space */
};
/* Any path on the filesystem. Remote mounts can block. */
bool swansys_read_disk(struct swansys_disk *disk, const char *path);

/* Path to a millidegree sensor, e.g. /sys/class/hwmon/hwmon2/temp1_input. */
bool swansys_read_temperature(float *celsius, const char *path);
/* Find the CPU's sensor and give its path, for swansys_read_temperature. False
 * if there is none. Look once, in start. Don't save it, as the number in it can
 * differ after a restart. */
bool swansys_find_cpu_temperature(char *path, size_t size);

/* The brightness of a laptop's screen. False if there is no backlight, as on a
 * desktop. sw_watch_devices(io, "backlight", fn) tells of changes. */
bool swansys_read_brightness(float *percent);
/* Ask systemd to change it, without waiting for an answer. At least 1, as 0
 * turns some screens off. False if it couldn't ask. */
bool swansys_set_brightness(float percent);

struct swansys_battery_info {
    int percent; /* -1 if unavailable */
    /* All false when plugged in but holding, such as at a charge limit. */
    bool charging, full, discharging;
    bool plugged; /* external power is connected, battery or not */
    float watts;  /* going in or out of the battery; 0 if unknown */
    /* Until empty, or full while charging, at this rate. -1 if unknown, or
     * if it is doing neither. */
    int minutes;
};
/* First readable system battery. False without one, but plugged is still set.
 */
bool swansys_read_battery(struct swansys_battery_info *battery);

/* The volume of the default output, from PulseAudio or PipeWire. Open it once,
 * in start, and read it each time the descriptor says that it changed:
 *
 *     static bool volume_changed(sw_io *io, void *data, ptrdiff_t n)
 *     {
 *       struct state *s = data;
 *       if (n <= 0)
 *         return false;
 *       swansys_read_volume(&s->volume);
 *       sw_read(io, s->sound, &s->news, sizeof s->news, volume_changed);
 *       return true;
 *     }
 *
 *     s->sound = swansys_open_volume();
 *     if (s->sound >= 0)
 *       sw_read(io, s->sound, &s->news, sizeof s->news, volume_changed);
 *
 * news is a uint64_t: the descriptor is an eventfd, and several changes come
 * as one. It stays open until the program ends, so don't close it. */
struct swansys_volume {
    int percent; /* of the loudest channel; over 100 is amplified */
    bool muted;
    bool headphones; /* as far as the names of the output tell */
};
/* -1 if libpulse isn't installed. It is only loaded here, so apps don't link
 * it. A sound server can start later, or restart. */
int swansys_open_volume(void);
/* As last heard, without waiting. False if there is no output, or not yet: the
 * first change comes a moment after opening. */
bool swansys_read_volume(struct swansys_volume *volume);
/* From 0 to 100. Channels keep their balance. swansys_read_volume gives it at
 * once, so several steps in a row add up. */
void swansys_set_volume(int percent);
void swansys_set_muted(bool muted);

struct swansys_host {
    char hostname[256];
    char kernel[256]; /* sysname and release */
};
bool swansys_read_host(struct swansys_host *host);

struct swansys_uptime {
    long seconds;
    double load[3]; /* 1, 5 and 15 minute averages */
    int cores;
};
bool swansys_read_uptime(struct swansys_uptime *uptime);

struct swansys_process {
    char pid[16], name[64]; /* decimal PID and escaped command name */
    double cpu; /* percent of one CPU, -1 until sampled, can exceed 100 */
    unsigned long long rss_kib;
    unsigned long pss_kib;
    bool has_pss;
    unsigned pss_age; /* table reads since last attempt, UINT_MAX if never */
    unsigned long long ticks, start;
};
struct swansys_processes {
    /* Sortable, valid until next read or free. */
    struct swansys_process *items;
    size_t count;
    /* Private storage. Do not copy a live table. */
    struct swansys_process *spare;
    size_t capacity, spare_capacity;
    clock_t sampled;
};
/* Skips inaccessible or vanished processes. False for an incomplete scan. */
bool swansys_read_processes(struct swansys_processes *table);
/* Optional, expensive. Updates has_pss, pss_kib and pss_age for one row. */
bool swansys_read_pss(struct swansys_process *process);
void swansys_free_processes(struct swansys_processes *table);
#endif
