#define _POSIX_C_SOURCE 200809L
#include "fake-libs.h"
#include "swan-system.h"
#include <assert.h>
#include <dlfcn.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#if __has_include(<pulse/pulseaudio.h>)
#include <pulse/pulseaudio.h>
#define SAME(ours, a, theirs, b)                                               \
    _Static_assert(offsetof(struct ours, a) == offsetof(theirs, b) &&          \
                       sizeof((struct ours *)0)->a == sizeof((theirs *)0)->b,  \
                   #b)
SAME(pulse_sink, name, pa_sink_info, name);
SAME(pulse_sink, volume, pa_sink_info, volume);
SAME(pulse_sink, volume.values, pa_sink_info, volume.values);
SAME(pulse_sink, mute, pa_sink_info, mute);
SAME(pulse_sink, active_port, pa_sink_info, active_port);
SAME(pulse_port, name, pa_sink_port_info, name);
SAME(pulse_server, default_sink, pa_server_info, default_sink_name);
#define EQUAL(ours, theirs)                                                    \
    _Static_assert((int)(ours) == (int)(theirs), #theirs)
EQUAL(PULSE_CHANNELS, PA_CHANNELS_MAX);
EQUAL(PULSE_NORM, PA_VOLUME_NORM);
EQUAL(PULSE_NOAUTOSPAWN, PA_CONTEXT_NOAUTOSPAWN);
EQUAL(PULSE_READY, PA_CONTEXT_READY);
EQUAL(PULSE_FAILED, PA_CONTEXT_FAILED);
EQUAL(PULSE_TERMINATED, PA_CONTEXT_TERMINATED);
EQUAL(PULSE_MASK_SINK, PA_SUBSCRIPTION_MASK_SINK);
EQUAL(PULSE_MASK_SERVER, PA_SUBSCRIPTION_MASK_SERVER);
EQUAL(PULSE_EVENT_FACILITY, PA_SUBSCRIPTION_EVENT_FACILITY_MASK);
EQUAL(PULSE_EVENT_SINK, PA_SUBSCRIPTION_EVENT_SINK);
#endif

static void put(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    assert(f);
    assert(fputs(text, f) >= 0);
    assert(!fclose(f));
}

static void cpu_test(void) {
    struct swansys_cpu cpu = { 0 }, cores[3] = { 0 };
    put("proc/stat",
        "cpu 10 0 0 90 0 0 0 0 10\ncpu0 10 0 0 90\ncpu2 0 0 0 20\n");
    assert(swansys_read_cpu(&cpu) && !cpu.ready && cpu.total == 100);
    assert(swansys_read_cores(NULL, 0) == 3);
    assert(swansys_read_cores(cores, 3) == 3 && !cores[1].total);
    put("proc/stat", "cpu 15 0 0 100 5 0 0 0 15\ncpu0 20 0 0 90\n");
    assert(swansys_read_cpu(&cpu) && cpu.ready && cpu.percent == 25);
    assert(swansys_read_cores(cores, 3) == 1 && cores[0].percent == 100 &&
           !cores[2].total);
    assert(swansys_read_cpu(&cpu) && !cpu.ready);
    put("proc/stat", "cpu 1 0 0 2\n");
    assert(swansys_read_cpu(&cpu) && !cpu.ready);
    put("proc/stat", "invalid\n");
    assert(!swansys_read_cpu(&cpu) && !cpu.total);
}

static void process_test(void) {
    struct swansys_processes t = { 0 };
    assert(!mkdir("proc/42", 0700));
    put("proc/42/stat",
        "42 (a ) b) R 1 2 3 4 5 6 7 8 9 10 20 3 0 0 0 0 0 0 123 0 7\n");
    assert(swansys_read_processes(&t) && t.count == 1);
    assert(t.items->cpu == -1 && t.items->ticks == 23 && t.items->start == 123);
    assert(!strcmp(t.items->name, "a ) b") &&
           t.items->rss_kib ==
               (unsigned long long)sysconf(_SC_PAGESIZE) * 7 / 1024);
    assert(!swansys_read_pss(t.items));
    put("proc/42/smaps_rollup", "Rss: 20 kB\nPss: 12 kB\n");
    assert(swansys_read_pss(t.items) && t.items->pss_kib == 12);
    t.sampled -= 10;
    assert(swansys_read_processes(&t) && t.items->cpu == 0 &&
           t.items->has_pss && t.items->pss_age == 1);
    put("proc/42/stat",
        "42 (other) S 1 2 3 4 5 6 7 8 9 10 22 3 0 0 0 0 0 0 124 0 8\n");
    assert(swansys_read_processes(&t) && !t.items->has_pss &&
           t.items->pss_age == UINT_MAX && t.items->cpu == -1);
    assert(!unlink("proc/42/stat"));
    assert(swansys_read_processes(&t) && !t.count);
    swansys_free_processes(&t);
    assert(!t.items && !t.spare);
}

static void io_test(void) {
    struct swansys_network net = { 0 };
    assert(!mkdir("proc/net", 0700));
    put("proc/net/dev",
        "Inter-| Receive | Transmit\n  eth0: 100 1 2 3 4 5 6 7 200 0\n");
    assert(swansys_read_network(&net, "eth0") && !net.ready);
    net.sample.time.tv_sec -= 2;
    put("proc/net/dev",
        "eth0: 200 1 2 3 4 5 6 7 400 0\neth1: 300 1 2 3 4 5 6 7 500 0\n");
    assert(swansys_read_network(&net, "eth0") && net.ready);
    assert(net.rx_bytes_per_second > 0 && net.rx_bytes_per_second <= 50 &&
           net.tx_bytes_per_second == 2 * net.rx_bytes_per_second);
    assert(swansys_read_network(&net, "eth1") && !net.ready);
    put("proc/net/dev", "eth1: 1 1 2 3 4 5 6 7 2 0\n");
    assert(swansys_read_network(&net, "eth1") && !net.ready);
    assert(!swansys_read_network(&net, "eth") && !net.sample.name[0]);

    struct swansys_disk_io io = { 0 };
    assert(!mkdir("block", 0700));
    assert(!mkdir("block/sda", 0700));
    put("block/sda/stat", "0 1 2 3 4 5 6 7\n");
    assert(swansys_read_disk_io(&io, "sda") && !io.ready);
    assert(io.sample.in_bytes == 1024 && io.sample.out_bytes == 3072);
    io.sample.time.tv_sec--;
    put("block/sda/stat", "0 1 3 3 4 5 6 7\n");
    assert(swansys_read_disk_io(&io, "sda") && io.ready);
    assert(io.read_bytes_per_second > 0 && !io.write_bytes_per_second);
    assert(!swansys_read_disk_io(&io, "sdb") && !io.ready);
    struct swansys_disk disk;
    assert(swansys_read_disk(&disk, ".") &&
           disk.total_bytes >= disk.used_bytes && disk.percent <= 100);
    assert(!swansys_read_disk(&disk, "missing"));
    float temp;
    put("sensor", "-12500\n");
    assert(swansys_read_temperature(&temp, "sensor") && temp == -12.5f);
    put("sensor", "42bad");
    assert(!swansys_read_temperature(&temp, "sensor"));
    assert(!swansys_read_temperature(&temp, "missing"));
}

static void interface_test(void) {
    char name[16];
    assert(!swansys_default_interface(name, sizeof name) && !name[0]);
    /* No default: only the local network. */
    const char *head =
        "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\tMask\n";
    char routes[1024];
    snprintf(routes, sizeof routes, "%s%s", head,
             "eth0\t0000000A\t00000000\t0001\t0\t0\t1\t00FFFFFF\n");
    put("proc/net/route", routes);
    assert(!swansys_default_interface(name, sizeof name) && !name[0]);
    /* The lowest metric that is up, and neither half of the internet nor a
     * route that refuses. */
    snprintf(routes, sizeof routes, "%s%s", head,
             "wlan0\t00000000\t0100000A\t0003\t0\t0\t600\t00000000\n"
             "eth0\t00000000\t0100000A\t0003\t0\t0\t100\t00000000\n"
             "eth1\t00000000\t0100000A\t0002\t0\t0\t50\t00000000\n"
             "half\t00000000\t0100000A\t0003\t0\t0\t0\t00000080\n"
             "*\t00000000\t00000000\t0201\t0\t0\t10\t00000000\n");
    put("proc/net/route", routes);
    assert(swansys_default_interface(name, sizeof name) &&
           !strcmp(name, "eth0"));
    assert(!swansys_default_interface(name, 3));
    /* Only IPv6. */
    put("proc/net/route", head);
#define ZEROS "00000000000000000000000000000000"
    put("proc/net/ipv6_route",
        "fe800000000000000000000000000000 40 " ZEROS " 00 " ZEROS
        " 00000001 00000001 00000000 00000001     eth1\n" ZEROS " 00 " ZEROS
        " 00 fe800000000000000000000000000001"
        " 00000064 00000001 00000000 00000003     eth2\n" ZEROS " 00 " ZEROS
        " 00 " ZEROS " ffffffff 00000001 00000000 00200200       lo\n");
    assert(swansys_default_interface(name, sizeof name) &&
           !strcmp(name, "eth2"));
}

static void sensor_test(void) {
    char path[64];
    float value;
    assert(!swansys_find_cpu_temperature(path, sizeof path) && !path[0]);
    assert(!mkdir("hwmon", 0700));
    assert(!mkdir("hwmon/hwmon0", 0700));
    put("hwmon/hwmon0/name", "nvme\n");
    put("hwmon/hwmon0/temp1_input", "30000\n");
    assert(!swansys_find_cpu_temperature(path, sizeof path));
    assert(!mkdir("hwmon/hwmon1", 0700));
    put("hwmon/hwmon1/name", "acpitz\n");
    put("hwmon/hwmon1/temp1_input", "40000\n");
    assert(swansys_find_cpu_temperature(path, sizeof path) &&
           !strcmp(path, "hwmon/hwmon1/temp1_input"));
    /* A better sensor, but not until it has a reading. */
    assert(!mkdir("hwmon/hwmon2", 0700));
    put("hwmon/hwmon2/name", "coretemp\n");
    assert(swansys_find_cpu_temperature(path, sizeof path) &&
           !strcmp(path, "hwmon/hwmon1/temp1_input"));
    put("hwmon/hwmon2/temp2_input", "50000\n");
    assert(swansys_find_cpu_temperature(path, sizeof path) &&
           swansys_read_temperature(&value, path) && value == 50);
    put("hwmon/hwmon2/temp1_input", "55000\n");
    assert(swansys_find_cpu_temperature(path, sizeof path) &&
           swansys_read_temperature(&value, path) && value == 55);
    assert(!swansys_find_cpu_temperature(path, 8));

    assert(!swansys_read_brightness(&value));
    assert(!mkdir("backlight", 0700));
    assert(!swansys_read_brightness(&value));
    assert(!mkdir("backlight/panel1", 0700));
    put("backlight/panel1/brightness", "9\n");
    put("backlight/panel1/max_brightness", "9\n");
    assert(!mkdir("backlight/panel0", 0700));
    assert(!swansys_read_brightness(&value));
    put("backlight/panel0/brightness", "300\n");
    put("backlight/panel0/max_brightness", "1200\n");
    assert(swansys_read_brightness(&value) && value == 25);
    put("backlight/panel0/max_brightness", "0\n");
    assert(!swansys_read_brightness(&value));
}

static bool changed(int fd) {
    uint64_t times;
    return read(fd, &times, sizeof times) == sizeof times;
}

/* library is fake-libs.so, copied to where the readers look for the real ones.
 */
static void library_test(const char *library) {
    struct swansys_volume v = { .percent = 5 };
    /* Neither is installed. */
    assert(swansys_open_volume() == -1);
    assert(!swansys_read_volume(&v) && !v.percent);
    swansys_set_volume(50);
    swansys_set_muted(true);
    assert(!swansys_set_brightness(50));

    assert(!symlink(library, "fake.so"));
    void *so = dlopen("./fake.so", RTLD_NOW);
    assert(so);
    struct fake *f = dlsym(so, "fake");
    void (*up)(bool), (*retry)(void), (*event)(int);
    *(void **)&up = dlsym(so, "fake_up");
    *(void **)&retry = dlsym(so, "fake_retry");
    *(void **)&event = dlsym(so, "fake_event");

    /* No sound server yet. */
    int fd = swansys_open_volume();
    assert(fd >= 0 && f->timer_set && f->contexts == 1);
    assert(!swansys_read_volume(&v));
    retry();
    assert(f->timer_set && f->contexts == 2 && f->contexts_freed == 1);
    assert(!changed(fd));

    struct pulse_port port = { .name = "analog-output-speaker" };
    f->sink = (struct pulse_sink){
        .name = "laptop",
        .volume = { 2, { PULSE_NORM / 2, PULSE_NORM / 4 } },
        .active_port = &port,
    };
    up(true);
    retry();
    assert(!f->timer_set && changed(fd) && !changed(fd));
    assert(swansys_read_volume(&v) && v.percent == 50 && !v.muted &&
           !v.headphones);
    /* Someone else changes it, and an event says nothing new. */
    f->sink.volume.values[0] = PULSE_NORM * 6 / 5;
    port.name = "analog-output-headphones";
    event(PULSE_EVENT_SINK);
    assert(changed(fd) && swansys_read_volume(&v) && v.percent == 120 &&
           v.headphones);
    event(PULSE_EVENT_SINK);
    assert(!changed(fd));

    /* The channels keep their balance, and steps add up at once. */
    f->sink.volume.values[0] = PULSE_NORM / 2;
    event(PULSE_EVENT_SINK);
    assert(changed(fd));
    swansys_set_volume(100);
    assert(changed(fd));
    assert(f->sink.volume.values[0] == PULSE_NORM &&
           f->sink.volume.values[1] == PULSE_NORM / 2);
    assert(swansys_read_volume(&v) && v.percent == 100);
    swansys_set_volume(1000);
    assert(f->sink.volume.values[0] == PULSE_NORM);
    swansys_set_volume(-5);
    assert(!f->sink.volume.values[0] && !f->sink.volume.values[1]);
    swansys_set_volume(25);
    assert(f->sink.volume.values[0] == PULSE_NORM / 4 &&
           f->sink.volume.values[1] == PULSE_NORM / 4);
    swansys_set_muted(true);
    assert(f->sink.mute && swansys_read_volume(&v) && v.muted &&
           v.percent == 25);
    event(PULSE_EVENT_SINK);

    /* Another default output, then none. */
    f->sink.name = "tv";
    f->sink.active_port = NULL;
    event(7);
    assert(swansys_read_volume(&v) && !v.headphones);
    changed(fd);
    f->sink.name = NULL;
    event(PULSE_EVENT_SINK);
    assert(changed(fd) && !swansys_read_volume(&v) && !v.percent);
    event(7);
    assert(!swansys_read_volume(&v));

    /* The sound server restarts. */
    f->sink.name = "laptop";
    event(7);
    assert(changed(fd) && swansys_read_volume(&v));
    up(false);
    assert(changed(fd) && !swansys_read_volume(&v) && f->timer_set);
    swansys_set_volume(75);
    retry();
    assert(f->timer_set);
    up(true);
    retry();
    assert(changed(fd) && swansys_read_volume(&v) && v.percent == 25);
    /* A second reader gets the same, and hears about it. */
    assert(swansys_open_volume() == fd && changed(fd));

    /* panel0 has a maximum of 1200. */
    const char *call = "org.freedesktop.login1 "
                       "/org/freedesktop/login1/session/auto "
                       "org.freedesktop.login1.Session.SetBrightness "
                       "backlight panel0 ";
    size_t len = strlen(call);
    assert(!swansys_set_brightness(50) && !f->bus_opened);
    put("backlight/panel0/max_brightness", "1200\n");
    f->no_bus = true;
    assert(!swansys_set_brightness(50));
    f->no_bus = false;
    f->bus_opened = 0;
    assert(swansys_set_brightness(50) && !strncmp(f->call, call, len) &&
           !strcmp(f->call + len, "600"));
    assert(swansys_set_brightness(-3) && !strcmp(f->call + len, "12"));
    assert(swansys_set_brightness(1000) && !strcmp(f->call + len, "1200"));
    assert(f->bus_opened == 1);
    /* The bus restarted. */
    f->bus_lost = 1;
    assert(swansys_set_brightness(25) && !strcmp(f->call + len, "300") &&
           f->bus_opened == 2);
    f->bus_lost = 2;
    assert(!swansys_set_brightness(25));
}

static struct swansys_battery_info battery(const char *status,
                                           const char *fields) {
    struct swansys_battery_info b;
    char text[1024];
    snprintf(text, sizeof text,
             "POWER_SUPPLY_TYPE=Battery\nPOWER_SUPPLY_CAPACITY=50\n"
             "POWER_SUPPLY_STATUS=%s\n%s",
             status, fields);
    put("power/BAT3/uevent", text);
    assert(swansys_read_battery(&b));
    return b;
}

static void battery_time_test(void) {
    const char *energy = "POWER_SUPPLY_POWER_NOW=10000000\n"
                         "POWER_SUPPLY_ENERGY_FULL_DESIGN=99000000\n"
                         "POWER_SUPPLY_ENERGY_FULL=40000000\n"
                         "POWER_SUPPLY_ENERGY_NOW=25000000\n";
    struct swansys_battery_info b = battery("Discharging", energy);
    assert(b.watts == 10 && b.minutes == 150);
    b = battery("Charging", energy);
    assert(b.watts == 10 && b.minutes == 90);
    b = battery("Not charging", energy);
    assert(b.watts == 10 && b.minutes == -1);
    /* Charge and current, which can be negative. */
    const char *charge = "POWER_SUPPLY_CURRENT_NOW=-2000000\n"
                         "POWER_SUPPLY_VOLTAGE_NOW=12000000\n"
                         "POWER_SUPPLY_CHARGE_FULL=4000000\n"
                         "POWER_SUPPLY_CHARGE_NOW=1000000\n";
    b = battery("Discharging", charge);
    assert(b.watts == 24 && b.minutes == 30);
    b = battery("Charging", charge);
    assert(b.watts == 24 && b.minutes == 90);
    b = battery("Discharging", "");
    assert(b.watts == 0 && b.minutes == -1);
    b = battery("Discharging", "POWER_SUPPLY_POWER_NOW=5000000\n");
    assert(b.watts == 5 && b.minutes == -1);
    /* The rate can be 0 just after the charger is unplugged. */
    b = battery("Discharging", "POWER_SUPPLY_POWER_NOW=0\n"
                               "POWER_SUPPLY_ENERGY_FULL=40000000\n"
                               "POWER_SUPPLY_ENERGY_NOW=25000000\n");
    assert(b.watts == 0 && b.minutes == -1);
}

/* The kernel has no stand-in, so only what every machine answers. */
static void wifi_test(void) {
    struct swansys_wifi wifi = { "old", -50 };
    assert(!swansys_read_wifi(&wifi, "lo") && !wifi.ssid[0] && !wifi.dbm);
    assert(!swansys_read_wifi(&wifi, "missing"));
}

int main(int argc, char **argv) {
    assert(argc == 2);
    assert(!mkdir("proc", 0700));
    cpu_test();
    io_test();
    interface_test();
    wifi_test();
    sensor_test();
    library_test(argv[1]);
    process_test();
    struct swansys_memory m;
    put("proc/meminfo", "MemTotal: 100 kB\n");
    assert(!swansys_read_memory(&m));
    put("proc/meminfo", "MemTotal: 100 kB\nMemAvailable: 20 kB\nSwapTotal: 10 "
                        "kB\nSwapFree: 3 kB\n");
    assert(swansys_read_memory(&m) && m.used_kib == 80 && m.percent == 80 &&
           m.swap_used_kib == 7);
    struct swansys_battery_info b;
    assert(!swansys_read_battery(&b) && b.percent == -1);
    assert(!mkdir("power", 0700));
    assert(!mkdir("power/BAT3", 0700));
    put("power/BAT3/uevent", "POWER_SUPPLY_TYPE=Battery\nPOWER_SUPPLY_CAPACITY="
                             "42\nPOWER_SUPPLY_STATUS=Charging\n");
    assert(swansys_read_battery(&b) && b.percent == 42 && b.charging &&
           !b.full);
    put("power/BAT3/uevent", "POWER_SUPPLY_TYPE=Battery\nPOWER_SUPPLY_CAPACITY="
                             "42\nPOWER_SUPPLY_SCOPE=Device\n");
    assert(!swansys_read_battery(&b) && !b.charging && !b.plugged);
    /* Holding at a charge limit, then unplugged. */
    put("power/BAT3/uevent", "POWER_SUPPLY_TYPE=Battery\nPOWER_SUPPLY_CAPACITY="
                             "90\nPOWER_SUPPLY_STATUS=Not charging\n");
    assert(!mkdir("power/AC", 0700));
    put("power/AC/uevent", "POWER_SUPPLY_TYPE=Mains\nPOWER_SUPPLY_ONLINE=1\n");
    assert(swansys_read_battery(&b) && b.percent == 90 && b.plugged &&
           !b.charging && !b.full && !b.discharging);
    put("power/BAT3/uevent", "POWER_SUPPLY_TYPE=Battery\nPOWER_SUPPLY_CAPACITY="
                             "90\nPOWER_SUPPLY_STATUS=Discharging\n");
    put("power/AC/uevent", "POWER_SUPPLY_TYPE=Mains\nPOWER_SUPPLY_ONLINE=0\n");
    assert(swansys_read_battery(&b) && b.discharging && !b.plugged);
    /* A charging mouse doesn't mean the computer is plugged in. */
    put("power/AC/uevent", "POWER_SUPPLY_TYPE=USB\nPOWER_SUPPLY_ONLINE="
                           "1\nPOWER_SUPPLY_SCOPE=Device\n");
    assert(swansys_read_battery(&b) && !b.plugged);
    battery_time_test();
    /* A desktop has external power and no battery. */
    put("power/BAT3/uevent", "");
    put("power/AC/uevent", "POWER_SUPPLY_TYPE=Mains\nPOWER_SUPPLY_ONLINE=1\n");
    assert(!swansys_read_battery(&b) && b.percent == -1 && b.plugged &&
           b.minutes == -1);
    struct swansys_uptime u;
    assert(swansys_read_uptime(&u) && u.cores > 0);
    puts("system tests passed");
}
