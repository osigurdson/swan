/* The desktop's theme, for apps that don't choose their own: found in the
 * folders below, and read again when it changes.
 *
 * A theme is current/theme/colors.toml, and its name is current/theme.name.
 * Switching puts another folder in the place of current/theme, so what is
 * watched is current as well as the folder in it. */
#define _GNU_SOURCE
#include "ui.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <unistd.h>

/* The first that has a theme wins. To follow something else, add its folder. */
static const struct {
	const char *xdg; /* a variable that says where base is, or NULL */
	const char *base; /* in the home folder */
	const char *current;
} theme_sources[] = {
	{ "XDG_STATE_HOME", ".local/state", "swan/current" },
	/* Omarchy doesn't look at XDG_STATE_HOME. */
	{ NULL, ".local/state", "omarchy/current" },
	{ NULL, ".config", "omarchy/current" }, /* before Omarchy 4 */
};
enum { THEME_SOURCES = sizeof theme_sources / sizeof theme_sources[0] };

/* The current folder of a source, or false if there is no home folder. */
static bool theme_folder(int source, char *path, size_t size)
{
	const char *xdg = theme_sources[source].xdg;
	const char *dir = xdg ? getenv(xdg) : NULL;
	const char *home = getenv("HOME");
	int len;

	if (dir && *dir == '/')
		len = snprintf(path, size, "%s/%s", dir,
			       theme_sources[source].current);
	else if (home && *home == '/')
		len = snprintf(path, size, "%s/%s/%s", home,
			       theme_sources[source].base,
			       theme_sources[source].current);
	else
		return false;
	/* Leave room for the names in it. */
	return len > 0 && (size_t)len + 32 < size;
}

static bool theme_watch(int fd, const char *folder)
{
	return inotify_add_watch(fd, folder,
				 IN_ONLYDIR | IN_CREATE | IN_DELETE |
					 IN_MOVED_FROM | IN_MOVED_TO |
					 IN_CLOSE_WRITE | IN_DELETE_SELF |
					 IN_MOVE_SELF) >= 0;
}

/* Watch a folder, or while there is none, the nearest one that it will be made
 * in. */
static void theme_watch_nearest(int fd, const char *folder)
{
	if (theme_watch(fd, folder))
		return;
	char parent[PATH_MAX];
	snprintf(parent, sizeof parent, "%s", folder);
	char *slash = strrchr(parent, '/');
	if (!slash || !slash[1])
		return;
	slash[slash == parent] = 0;
	theme_watch_nearest(fd, parent);
	/* It may have been made since the first try. */
	theme_watch(fd, folder);
}

static void theme_read_name(const char *folder, char *name, size_t size)
{
	char path[PATH_MAX + 16];
	snprintf(path, sizeof path, "%s/theme.name", folder);
	FILE *f = fopen(path, "r");
	if (!f || !fgets(name, (int)size, f))
		*name = 0;
	name[strcspn(name, "\r\n")] = 0;
	if (f)
		fclose(f);
}

static bool theme_becomes(struct system_theme *s, int source,
			  const sw_theme *theme, const char *name)
{
	bool same = s->theme.radius == theme->radius &&
		    memcmp(s->theme.colors, theme->colors,
			   sizeof theme->colors) == 0 &&
		    strcmp(s->name, name) == 0;
	s->source = source;
	s->theme = *theme;
	snprintf(s->name, sizeof s->name, "%s", name);
	s->theme.name = s->name[0] ? s->name : NULL;
	return !same;
}

void system_theme_open(struct system_theme *s)
{
	*s = (struct system_theme){ .fd = -1, .source = -1 };
	system_theme_reload(s);
}

void system_theme_close(struct system_theme *s)
{
	if (s->fd >= 0)
		close(s->fd);
	s->fd = -1;
}

/* Everything is watched afresh each time, before it is read. So no change is
 * missed, and it doesn't matter which folders were replaced. */
bool system_theme_reload(struct system_theme *s)
{
	/* Without it, as when the user has too many, the theme just stays. */
	system_theme_close(s);
	s->fd = inotify_init1(IN_CLOEXEC);

	for (int i = 0; i < THEME_SOURCES; i++) {
		char folder[PATH_MAX], path[PATH_MAX + 32], why[160];
		if (!theme_folder(i, folder, sizeof folder))
			continue;
		if (s->fd >= 0) {
			theme_watch_nearest(s->fd, folder);
			snprintf(path, sizeof path, "%s/theme", folder);
			theme_watch(s->fd, path);
		}
		snprintf(path, sizeof path, "%s/theme/colors.toml", folder);
		sw_theme theme;
		enum palette_status status =
			sw__palette_read(&theme, path, why, sizeof why);
		if (status == PALETTE_READ) {
			char name[sizeof s->name];
			theme_read_name(folder, name, sizeof name);
			return theme_becomes(s, i, &theme, name);
		}
		if (status == PALETTE_BROKEN) {
			fprintf(stderr, "swan: %s: %s\n", path, why);
			if (s->source == i)
				return false; /* keep the last good one */
		}
	}
	return theme_becomes(s, -1, theme_find("dark"), "dark");
}
