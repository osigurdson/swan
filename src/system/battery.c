#include "paths.h"
#include "swan-system.h"
#include <dirent.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

struct sys_charge {
    /* Micro watts and hours, or for some drivers micro amps and hours.
     * 0 if it isn't there. */
    double power, energy, energy_full;
    double current, charge, charge_full, voltage;
};

static void sys_rate(struct swansys_battery_info *b, struct sys_charge c) {
    double volts = c.voltage / 1e6;
    double power = fabs(c.power ? c.power : c.current * volts);
    double now = c.energy, full = c.energy_full;
    if (!full) {
        now = c.charge * volts;
        full = c.charge_full * volts;
    }
    b->minutes = -1;
    if (power < 1000) /* a milliwatt, so it isn't in use */
        return;
    b->watts = (float)(power / 1e6);
    double left = b->charging ? full - now : now;
    double minutes = 60 * left / power;
    if ((b->charging || b->discharging) && full && minutes >= 0 &&
        minutes < INT_MAX)
        b->minutes = (int)minutes;
}

bool swansys_read_battery(struct swansys_battery_info *battery) {
    *battery = (struct swansys_battery_info){ .percent = -1, .minutes = -1 };
    DIR *dir = opendir(SWAN_POWER_ROOT);
    if (!dir)
        return false;
    struct dirent *entry;
    bool plugged = false;
    while ((entry = readdir(dir))) {
        if (entry->d_name[0] == '.')
            continue;
        char path[512], line[512];
        snprintf(path, sizeof path, SWAN_POWER_ROOT "/%s/uevent",
                 entry->d_name);
        FILE *f = fopen(path, "r");
        if (!f)
            continue;
        bool is_battery = false, device = false;
        bool is_supply = false, online = false;
        struct swansys_battery_info b = { .percent = -1 };
        struct sys_charge c = { 0 };
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\n")] = 0;
            if (!strcmp(line, "POWER_SUPPLY_TYPE=Battery"))
                is_battery = true;
            if (!strcmp(line, "POWER_SUPPLY_TYPE=Mains") ||
                !strcmp(line, "POWER_SUPPLY_TYPE=USB") ||
                !strcmp(line, "POWER_SUPPLY_TYPE=Wireless"))
                is_supply = true;
            if (!strncmp(line, "POWER_SUPPLY_ONLINE=", 20))
                online = line[20] != '0';
            if (!strcmp(line, "POWER_SUPPLY_SCOPE=Device") ||
                !strcmp(line, "POWER_SUPPLY_PRESENT=0"))
                device = true;
            if (!strcmp(line, "POWER_SUPPLY_STATUS=Charging"))
                b.charging = true;
            if (!strcmp(line, "POWER_SUPPLY_STATUS=Full"))
                b.full = true;
            if (!strcmp(line, "POWER_SUPPLY_STATUS=Discharging"))
                b.discharging = true;
            sscanf(line, "POWER_SUPPLY_CAPACITY=%d", &b.percent);
            sscanf(line, "POWER_SUPPLY_POWER_NOW=%lf", &c.power);
            sscanf(line, "POWER_SUPPLY_ENERGY_NOW=%lf", &c.energy);
            sscanf(line, "POWER_SUPPLY_ENERGY_FULL=%lf", &c.energy_full);
            sscanf(line, "POWER_SUPPLY_CURRENT_NOW=%lf", &c.current);
            sscanf(line, "POWER_SUPPLY_CHARGE_NOW=%lf", &c.charge);
            sscanf(line, "POWER_SUPPLY_CHARGE_FULL=%lf", &c.charge_full);
            sscanf(line, "POWER_SUPPLY_VOLTAGE_NOW=%lf", &c.voltage);
        }
        fclose(f);
        /* Keep looking after the battery: its charger may come later. */
        plugged |= is_supply && online && !device;
        if (battery->percent < 0 && is_battery && !device && b.percent >= 0 &&
            b.percent <= 100) {
            sys_rate(&b, c);
            *battery = b;
        }
    }
    closedir(dir);
    battery->plugged = plugged;
    return battery->percent >= 0;
}
