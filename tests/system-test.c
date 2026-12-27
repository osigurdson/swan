#include "swan-system.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void put(const char *path, const char *text)
{
	FILE *f = fopen(path, "w");
	assert(f);
	assert(fputs(text, f) >= 0);
	assert(!fclose(f));
}

static void cpu_test(void)
{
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

static void process_test(void)
{
	struct swansys_processes t = { 0 };
	assert(!mkdir("proc/42", 0700));
	put("proc/42/stat",
	    "42 (a ) b) R 1 2 3 4 5 6 7 8 9 10 20 3 0 0 0 0 0 0 123 0 7\n");
	assert(swansys_read_processes(&t) && t.count == 1);
	assert(t.items->cpu == -1 && t.items->ticks == 23 &&
	       t.items->start == 123);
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

static void io_test(void)
{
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

int main(void)
{
	assert(!mkdir("proc", 0700));
	cpu_test();
	io_test();
	process_test();
	struct swansys_memory m;
	put("proc/meminfo", "MemTotal: 100 kB\n");
	assert(!swansys_read_memory(&m));
	put("proc/meminfo",
	    "MemTotal: 100 kB\nMemAvailable: 20 kB\nSwapTotal: 10 kB\nSwapFree: 3 kB\n");
	assert(swansys_read_memory(&m) && m.used_kib == 80 && m.percent == 80 &&
	       m.swap_used_kib == 7);
	struct swansys_battery_info b;
	assert(!swansys_read_battery(&b) && b.percent == -1);
	assert(!mkdir("power", 0700));
	assert(!mkdir("power/BAT3", 0700));
	put("power/BAT3/uevent",
	    "POWER_SUPPLY_TYPE=Battery\nPOWER_SUPPLY_CAPACITY=42\nPOWER_SUPPLY_STATUS=Charging\n");
	assert(swansys_read_battery(&b) && b.percent == 42 && b.charging &&
	       !b.full);
	put("power/BAT3/uevent",
	    "POWER_SUPPLY_TYPE=Battery\nPOWER_SUPPLY_CAPACITY=42\nPOWER_SUPPLY_SCOPE=Device\n");
	assert(!swansys_read_battery(&b) && !b.charging && !b.plugged);
	/* Holding at a charge limit, then unplugged. */
	put("power/BAT3/uevent",
	    "POWER_SUPPLY_TYPE=Battery\nPOWER_SUPPLY_CAPACITY=90\nPOWER_SUPPLY_STATUS=Not charging\n");
	assert(!mkdir("power/AC", 0700));
	put("power/AC/uevent",
	    "POWER_SUPPLY_TYPE=Mains\nPOWER_SUPPLY_ONLINE=1\n");
	assert(swansys_read_battery(&b) && b.percent == 90 && b.plugged &&
	       !b.charging && !b.full && !b.discharging);
	put("power/BAT3/uevent",
	    "POWER_SUPPLY_TYPE=Battery\nPOWER_SUPPLY_CAPACITY=90\nPOWER_SUPPLY_STATUS=Discharging\n");
	put("power/AC/uevent",
	    "POWER_SUPPLY_TYPE=Mains\nPOWER_SUPPLY_ONLINE=0\n");
	assert(swansys_read_battery(&b) && b.discharging && !b.plugged);
	/* A charging mouse doesn't mean the computer is plugged in. */
	put("power/AC/uevent",
	    "POWER_SUPPLY_TYPE=USB\nPOWER_SUPPLY_ONLINE=1\nPOWER_SUPPLY_SCOPE=Device\n");
	assert(swansys_read_battery(&b) && !b.plugged);
	/* A desktop has external power and no battery. */
	put("power/BAT3/uevent", "");
	put("power/AC/uevent",
	    "POWER_SUPPLY_TYPE=Mains\nPOWER_SUPPLY_ONLINE=1\n");
	assert(!swansys_read_battery(&b) && b.percent == -1 && b.plugged);
	struct swansys_uptime u;
	assert(swansys_read_uptime(&u) && u.cores > 0);
	puts("system tests passed");
}
