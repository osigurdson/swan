#include "swan-system.h"
#include "paths.h"
#include <dirent.h>
#include <string.h>
#include <stdio.h>

bool swansys_read_battery(struct swansys_battery_info *battery)
{
	*battery = (struct swansys_battery_info){ .percent = -1 };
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
		}
		fclose(f);
		/* Keep looking after the battery: its charger may come later. */
		plugged |= is_supply && online && !device;
		if (battery->percent < 0 && is_battery && !device &&
		    b.percent >= 0 && b.percent <= 100)
			*battery = b;
	}
	closedir(dir);
	battery->plugged = plugged;
	return battery->percent >= 0;
}
