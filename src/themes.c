/* Built-in themes. Each is a colour per enum swan_color, so a theme is about
 * 90 bytes. "dark" keeps swan's original look. nord and dracula use colours
 * from those palettes (both MIT licensed). */
#include "ui.h"
#include <string.h>

#define C(name, value) [SWAN_##name] = 0xff##value

static const struct swan_theme themes[] = {
	{
		.name = "dark",
		.radius = 6,
		.colors = {
			C(PRIMARY, 7aa2f7), C(PRIMARY_CONTENT, 16161e),
			C(SECONDARY, bb9af7), C(SECONDARY_CONTENT, 16161e),
			C(ACCENT, 8fbcbb), C(ACCENT_CONTENT, 16161e),
			C(NEUTRAL, 3a3a44), C(NEUTRAL_CONTENT, e0e2e8),
			C(BASE_100, 1e1e22), C(BASE_200, 2a2a30),
			C(BASE_300, 3a3a44), C(BASE_CONTENT, e0e2e8),
			C(INFO, 7dcfff), C(INFO_CONTENT, 16161e),
			C(SUCCESS, a6e3a1), C(SUCCESS_CONTENT, 16161e),
			C(WARNING, e5c07b), C(WARNING_CONTENT, 16161e),
			C(ERROR, e06c75), C(ERROR_CONTENT, 16161e),
			C(MUTED, 9a9ca8),
		},
	},
	{
		.name = "light",
		.radius = 6,
		.colors = {
			C(PRIMARY, 2563eb), C(PRIMARY_CONTENT, ffffff),
			C(SECONDARY, 7c3aed), C(SECONDARY_CONTENT, ffffff),
			C(ACCENT, 0d9488), C(ACCENT_CONTENT, ffffff),
			C(NEUTRAL, 374151), C(NEUTRAL_CONTENT, f9fafb),
			C(BASE_100, ffffff), C(BASE_200, f1f2f5),
			C(BASE_300, e2e4ea), C(BASE_CONTENT, 1f2328),
			C(INFO, 0284c7), C(INFO_CONTENT, ffffff),
			C(SUCCESS, 16a34a), C(SUCCESS_CONTENT, ffffff),
			C(WARNING, d97706), C(WARNING_CONTENT, ffffff),
			C(ERROR, dc2626), C(ERROR_CONTENT, ffffff),
			C(MUTED, 6b7280),
		},
	},
	{
		.name = "nord",
		.radius = 4,
		.colors = {
			C(PRIMARY, 88c0d0), C(PRIMARY_CONTENT, 2e3440),
			C(SECONDARY, 81a1c1), C(SECONDARY_CONTENT, 2e3440),
			C(ACCENT, 8fbcbb), C(ACCENT_CONTENT, 2e3440),
			C(NEUTRAL, 4c566a), C(NEUTRAL_CONTENT, eceff4),
			C(BASE_100, 2e3440), C(BASE_200, 3b4252),
			C(BASE_300, 434c5e), C(BASE_CONTENT, eceff4),
			C(INFO, 5e81ac), C(INFO_CONTENT, eceff4),
			C(SUCCESS, a3be8c), C(SUCCESS_CONTENT, 2e3440),
			C(WARNING, ebcb8b), C(WARNING_CONTENT, 2e3440),
			C(ERROR, bf616a), C(ERROR_CONTENT, eceff4),
			C(MUTED, a3abba),
		},
	},
	{
		.name = "dracula",
		.radius = 8,
		.colors = {
			C(PRIMARY, bd93f9), C(PRIMARY_CONTENT, 282a36),
			C(SECONDARY, ff79c6), C(SECONDARY_CONTENT, 282a36),
			C(ACCENT, 8be9fd), C(ACCENT_CONTENT, 282a36),
			C(NEUTRAL, 44475a), C(NEUTRAL_CONTENT, f8f8f2),
			C(BASE_100, 282a36), C(BASE_200, 343746),
			C(BASE_300, 44475a), C(BASE_CONTENT, f8f8f2),
			C(INFO, 8be9fd), C(INFO_CONTENT, 282a36),
			C(SUCCESS, 50fa7b), C(SUCCESS_CONTENT, 282a36),
			C(WARNING, f1fa8c), C(WARNING_CONTENT, 282a36),
			C(ERROR, ff5555), C(ERROR_CONTENT, 282a36),
			C(MUTED, a0a6c0),
		},
	},
};

const struct swan_theme *theme_find(const char *name)
{
	for (size_t i = 0; i < sizeof themes / sizeof themes[0]; i++) {
		if (strcmp(themes[i].name, name) == 0) {
			return &themes[i];
		}
	}
	return NULL;
}

const struct swan_theme *theme_at(int index)
{
	int count = (int)(sizeof themes / sizeof themes[0]);
	return index >= 0 && index < count ? &themes[index] : NULL;
}

const char *theme_names(void)
{
	return "dark, light, nord, dracula";
}
