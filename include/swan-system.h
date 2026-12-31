/** @file
 * Optional readers of Linux metrics, for apps built with swan. */
#ifndef SWAN_SYSTEM_H
#define SWAN_SYSTEM_H
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <time.h>

/** @defgroup system Linux metrics: CPU, memory, network, battery, volume
 *
 * Also temperature, disks, brightness and processes. Include swan-system.h for
 * these. They are synchronous readers, except that
 * the volume has a thread of its own. Zero-initialize state and reuse it across
 * calls. All percentages are 0..100 unless noted. Memory sizes are in KiB.
 * @{ */

/** How busy a CPU is. */
struct sw_sys_cpu {
    float percent;
    bool ready; /**< false until two comparable readings */
    unsigned long long busy, total;
};
/** Read how busy all of the CPU is, since the last call. */
bool sw_sys_read_cpu(struct sw_sys_cpu *cpu);

/** Read how busy each core is, since the last call. Indexed by logical CPU
 * number. Returns required capacity, or 0 on error. Pass NULL, 0 to size.
 * Absent CPUs have zero counters and ready=false. */
size_t sw_sys_read_cores(struct sw_sys_cpu *cores, size_t capacity);

/** Memory and swap. */
struct sw_sys_memory {
    unsigned long long total_kib, available_kib, used_kib, swap_total_kib,
        swap_used_kib;
    float percent;
};
/** Read how much memory and swap is used. */
bool sw_sys_read_memory(struct sw_sys_memory *memory);

/** The last reading of a network or disk, from which the next one's rates
 * follow. */
struct sw_sys_io_sample {
    char name[256];
    struct timespec time;
    unsigned long long in_bytes, out_bytes;
};
/** How fast a network interface receives and sends. */
struct sw_sys_network {
    double rx_bytes_per_second, tx_bytes_per_second;
    bool ready;
    struct sw_sys_io_sample sample;
};
/** Read how fast an interface receives and sends, since the last call. Rates
 * use monotonic elapsed time. Keep a separate zero-initialized struct per
 * device. A new name or decreasing counter resets ready. */
bool sw_sys_read_network(struct sw_sys_network *network,
                         const char *interface_name);

/** The interface that the default route uses, such as "wlan0". False when
 * offline, with an empty name. 16 bytes are enough. It changes as cables and
 * networks come and go, so ask again each time. */
bool sw_sys_default_interface(char *name, size_t size);

/** A Wi-Fi network and its signal. */
struct sw_sys_wifi {
    char ssid[33]; /**< the network's name, as it is sent: usually UTF-8 */
    int dbm;       /**< signal: -50 is strong and -80 weak; 0 if unknown */
};
/** Read which Wi-Fi network an interface is on. False if the interface has no
 * Wi-Fi, or isn't connected. */
bool sw_sys_read_wifi(struct sw_sys_wifi *wifi, const char *interface_name);

/** How fast a disk reads and writes. */
struct sw_sys_disk_io {
    double read_bytes_per_second, write_bytes_per_second;
    bool ready;
    struct sw_sys_io_sample sample;
};
/** Read how fast a disk reads and writes, since the last call. device is a
 * Linux block device name, such as "nvme0n1". Otherwise as sw_sys_read_network.
 */
bool sw_sys_read_disk_io(struct sw_sys_disk_io *io, const char *device);

/** The space on a filesystem. */
struct sw_sys_disk {
    unsigned long long total_bytes, used_bytes, available_bytes;
    float percent; /**< used / (used + available), excluding reserved space */
};
/** Read how full a filesystem is, from any path on it. Remote mounts can block.
 */
bool sw_sys_read_disk(struct sw_sys_disk *disk, const char *path);

/** Read a temperature. path is a millidegree sensor, such as
 * /sys/class/hwmon/hwmon2/temp1_input. */
bool sw_sys_read_temperature(float *celsius, const char *path);
/** Find the CPU's sensor and give its path, for sw_sys_read_temperature. False
 * if there is none. Look once, in start. Don't save it, as the number in it can
 * differ after a restart. */
bool sw_sys_find_cpu_temperature(char *path, size_t size);

/** Read the brightness of a laptop's screen. False if there is no backlight, as
 * on a desktop. sw_io_watch_devices(io, "backlight", fn) tells of changes. */
bool sw_sys_read_brightness(float *percent);
/** Ask systemd to change the brightness, without waiting for an answer. At
 * least 1, as 0 turns some screens off. False if it couldn't ask. */
bool sw_sys_set_brightness(float percent);

/** The battery, and whether external power is connected. */
struct sw_sys_battery_info {
    int percent; /**< -1 if unavailable */
    /** All false when plugged in but holding, such as at a charge limit. */
    bool charging, full, discharging;
    bool plugged; /**< external power is connected, battery or not */
    float watts;  /**< going in or out of the battery; 0 if unknown */
    /** Until empty, or full while charging, at this rate. -1 if unknown, or
     * if it is doing neither. */
    int minutes;
};
/** Read the first readable system battery. False without one, but plugged is
 * still set.
 */
bool sw_sys_read_battery(struct sw_sys_battery_info *battery);

/** Follow the volume of the default output, from PulseAudio or PipeWire. Open
 * it once, in start, and read it each time the descriptor says that it changed:
 *
 *     static bool volume_changed(sw_io *io, void *data, ptrdiff_t n)
 *     {
 *       struct state *s = data;
 *       if (n <= 0)
 *         return false;
 *       sw_sys_read_volume(&s->volume);
 *       sw_io_read(io, s->sound, &s->news, sizeof s->news, volume_changed);
 *       return true;
 *     }
 *
 *     s->sound = sw_sys_open_volume();
 *     if (s->sound >= 0)
 *       sw_io_read(io, s->sound, &s->news, sizeof s->news, volume_changed);
 *
 * news is a uint64_t: the descriptor is an eventfd, and several changes come
 * as one. It stays open until the program ends, so don't close it.
 *
 * -1 if libpulse isn't installed. It is only loaded here, so apps don't link
 * it. A sound server can start later, or restart. */
int sw_sys_open_volume(void);
/** The volume of the default output. */
struct sw_sys_volume {
    int percent; /**< of the loudest channel; over 100 is amplified */
    bool muted;
    bool headphones; /**< as far as the names of the output tell */
};
/** Read the volume as last heard, without waiting. False if there is no output,
 * or not yet: the first change comes a moment after opening. */
bool sw_sys_read_volume(struct sw_sys_volume *volume);
/** Set the volume, from 0 to 100. Channels keep their balance.
 * sw_sys_read_volume gives it at once, so several steps in a row add up. */
void sw_sys_set_volume(int percent);
/** Mute or unmute the default output. */
void sw_sys_set_muted(bool muted);

/** The computer's name and kernel. */
struct sw_sys_host {
    char hostname[256];
    char kernel[256]; /**< sysname and release */
};
/** Read the computer's name and kernel. */
bool sw_sys_read_host(struct sw_sys_host *host);

/** How long the computer has been on, and its load. */
struct sw_sys_uptime {
    long seconds;
    double load[3]; /**< 1, 5 and 15 minute averages */
    int cores;
};
/** Read how long the computer has been on, and its load. */
bool sw_sys_read_uptime(struct sw_sys_uptime *uptime);

/** A process. */
struct sw_sys_process {
    char pid[16], name[64]; /**< decimal PID and escaped command name */
    double cpu; /**< percent of one CPU, -1 until sampled, can exceed 100 */
    unsigned long long rss_kib;
    unsigned long pss_kib;
    bool has_pss;
    unsigned pss_age; /**< table reads since last attempt, UINT_MAX if never */
    unsigned long long ticks, start;
};
/** All processes. */
struct sw_sys_processes {
    /** Sortable, valid until next read or free. */
    struct sw_sys_process *items;
    size_t count;
    /** Private storage. Do not copy a live table. */
    struct sw_sys_process *spare;
    size_t capacity, spare_capacity;
    clock_t sampled;
};
/** Read the table of processes. Skips inaccessible or vanished ones. False for
 * an incomplete scan. */
bool sw_sys_read_processes(struct sw_sys_processes *table);
/** Read the memory of one process more precisely (PSS). Expensive. Updates
 * has_pss, pss_kib and pss_age. */
bool sw_sys_read_pss(struct sw_sys_process *process);
/** Free a table of processes. */
void sw_sys_free_processes(struct sw_sys_processes *table);

/** @} */
#endif
