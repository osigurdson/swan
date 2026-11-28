/* Built-in themes. Each is a colour per enum swan_color, so a theme is about
 * 90 bytes. "dark" keeps swan's original look; "synthwave" is swan's own.
 * The others use colours from the palettes they're named after, all MIT
 * licensed: Nord, Dracula, Catppuccin (Mocha, and Latte for "latte"),
 * Gruvbox, Solarized, Tokyo Night, Rosé Pine and Everforest.
 *
 * tests/ui-test.c checks every theme's text against its backgrounds for
 * contrast, so a new theme can't ship unreadable. */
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
	{
		.name = "catppuccin",
		.radius = 8,
		.colors = {
			C(PRIMARY, 89b4fa), C(PRIMARY_CONTENT, 1e1e2e),
			C(SECONDARY, cba6f7), C(SECONDARY_CONTENT, 1e1e2e),
			C(ACCENT, 94e2d5), C(ACCENT_CONTENT, 1e1e2e),
			C(NEUTRAL, 45475a), C(NEUTRAL_CONTENT, cdd6f4),
			C(BASE_100, 1e1e2e), C(BASE_200, 313244),
			C(BASE_300, 45475a), C(BASE_CONTENT, cdd6f4),
			C(INFO, 89dceb), C(INFO_CONTENT, 1e1e2e),
			C(SUCCESS, a6e3a1), C(SUCCESS_CONTENT, 1e1e2e),
			C(WARNING, f9e2af), C(WARNING_CONTENT, 1e1e2e),
			C(ERROR, f38ba8), C(ERROR_CONTENT, 1e1e2e),
			C(MUTED, a6adc8),
		},
	},
	{
		.name = "latte",
		.radius = 8,
		.colors = {
			C(PRIMARY, 1e66f5), C(PRIMARY_CONTENT, eff1f5),
			C(SECONDARY, 8839ef), C(SECONDARY_CONTENT, eff1f5),
			C(ACCENT, 179299), C(ACCENT_CONTENT, eff1f5),
			C(NEUTRAL, 5c5f77), C(NEUTRAL_CONTENT, eff1f5),
			C(BASE_100, eff1f5), C(BASE_200, e6e9ef),
			C(BASE_300, ccd0da), C(BASE_CONTENT, 4c4f69),
			C(INFO, 04a5e5), C(INFO_CONTENT, 1e1e2e),
			C(SUCCESS, 40a02b), C(SUCCESS_CONTENT, 1e1e2e),
			C(WARNING, df8e1d), C(WARNING_CONTENT, 1e1e2e),
			C(ERROR, d20f39), C(ERROR_CONTENT, eff1f5),
			C(MUTED, 6c6f85),
		},
	},
	{
		.name = "gruvbox",
		.radius = 2,
		.colors = {
			C(PRIMARY, fe8019), C(PRIMARY_CONTENT, 282828),
			C(SECONDARY, d3869b), C(SECONDARY_CONTENT, 282828),
			C(ACCENT, 8ec07c), C(ACCENT_CONTENT, 282828),
			C(NEUTRAL, 504945), C(NEUTRAL_CONTENT, ebdbb2),
			C(BASE_100, 282828), C(BASE_200, 3c3836),
			C(BASE_300, 504945), C(BASE_CONTENT, ebdbb2),
			C(INFO, 83a598), C(INFO_CONTENT, 282828),
			C(SUCCESS, b8bb26), C(SUCCESS_CONTENT, 282828),
			C(WARNING, fabd2f), C(WARNING_CONTENT, 282828),
			C(ERROR, fb4934), C(ERROR_CONTENT, 282828),
			C(MUTED, a89984),
		},
	},
	{
		.name = "solarized",
		.radius = 4,
		.colors = {
			C(PRIMARY, 268bd2), C(PRIMARY_CONTENT, fdf6e3),
			C(SECONDARY, 6c71c4), C(SECONDARY_CONTENT, fdf6e3),
			C(ACCENT, 2aa198), C(ACCENT_CONTENT, 002b36),
			C(NEUTRAL, 586e75), C(NEUTRAL_CONTENT, fdf6e3),
			C(BASE_100, 002b36), C(BASE_200, 073642),
			C(BASE_300, 0f4654), C(BASE_CONTENT, 93a1a1),
			C(INFO, 2aa198), C(INFO_CONTENT, 002b36),
			C(SUCCESS, 859900), C(SUCCESS_CONTENT, 002b36),
			C(WARNING, b58900), C(WARNING_CONTENT, 002b36),
			C(ERROR, dc322f), C(ERROR_CONTENT, fdf6e3),
			C(MUTED, 839496),
		},
	},
	{
		.name = "tokyo-night",
		.radius = 6,
		.colors = {
			C(PRIMARY, 7aa2f7), C(PRIMARY_CONTENT, 1a1b26),
			C(SECONDARY, bb9af7), C(SECONDARY_CONTENT, 1a1b26),
			C(ACCENT, 73daca), C(ACCENT_CONTENT, 1a1b26),
			C(NEUTRAL, 414868), C(NEUTRAL_CONTENT, c0caf5),
			C(BASE_100, 1a1b26), C(BASE_200, 24283b),
			C(BASE_300, 414868), C(BASE_CONTENT, c0caf5),
			C(INFO, 7dcfff), C(INFO_CONTENT, 1a1b26),
			C(SUCCESS, 9ece6a), C(SUCCESS_CONTENT, 1a1b26),
			C(WARNING, e0af68), C(WARNING_CONTENT, 1a1b26),
			C(ERROR, f7768e), C(ERROR_CONTENT, 1a1b26),
			C(MUTED, a9b1d6),
		},
	},
	{
		.name = "rose-pine",
		.radius = 10,
		.colors = {
			C(PRIMARY, c4a7e7), C(PRIMARY_CONTENT, 191724),
			C(SECONDARY, ebbcba), C(SECONDARY_CONTENT, 191724),
			C(ACCENT, 9ccfd8), C(ACCENT_CONTENT, 191724),
			C(NEUTRAL, 403d52), C(NEUTRAL_CONTENT, e0def4),
			C(BASE_100, 191724), C(BASE_200, 26233a),
			C(BASE_300, 403d52), C(BASE_CONTENT, e0def4),
			C(INFO, 9ccfd8), C(INFO_CONTENT, 191724),
			C(SUCCESS, 9ccfd8), C(SUCCESS_CONTENT, 191724),
			C(WARNING, f6c177), C(WARNING_CONTENT, 191724),
			C(ERROR, eb6f92), C(ERROR_CONTENT, 191724),
			C(MUTED, 908caa),
		},
	},
	{
		.name = "everforest",
		.radius = 6,
		.colors = {
			C(PRIMARY, a7c080), C(PRIMARY_CONTENT, 2d353b),
			C(SECONDARY, d699b6), C(SECONDARY_CONTENT, 2d353b),
			C(ACCENT, 83c092), C(ACCENT_CONTENT, 2d353b),
			C(NEUTRAL, 475258), C(NEUTRAL_CONTENT, d3c6aa),
			C(BASE_100, 2d353b), C(BASE_200, 343f44),
			C(BASE_300, 475258), C(BASE_CONTENT, d3c6aa),
			C(INFO, 7fbbb3), C(INFO_CONTENT, 2d353b),
			C(SUCCESS, a7c080), C(SUCCESS_CONTENT, 2d353b),
			C(WARNING, dbbc7f), C(WARNING_CONTENT, 2d353b),
			C(ERROR, e67e80), C(ERROR_CONTENT, 2d353b),
			C(MUTED, 9da9a0),
		},
	},
	{
		.name = "synthwave",
		.radius = 12,
		.colors = {
			C(PRIMARY, ff3ea5), C(PRIMARY_CONTENT, 1a1033),
			C(SECONDARY, 7b5cff), C(SECONDARY_CONTENT, f0e6ff),
			C(ACCENT, 2de2e6), C(ACCENT_CONTENT, 1a1033),
			C(NEUTRAL, 3a2a63), C(NEUTRAL_CONTENT, f0e6ff),
			C(BASE_100, 1a1033), C(BASE_200, 261a47),
			C(BASE_300, 3a2a63), C(BASE_CONTENT, f0e6ff),
			C(INFO, 4cc9f0), C(INFO_CONTENT, 1a1033),
			C(SUCCESS, 72f1b8), C(SUCCESS_CONTENT, 1a1033),
			C(WARNING, fede5d), C(WARNING_CONTENT, 1a1033),
			C(ERROR, fe4450), C(ERROR_CONTENT, 1a1033),
			C(MUTED, b4a5d6),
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

/* "dark, light, ...", for messages. */
const char *theme_names(void)
{
	static char names[512];

	if (!names[0]) {
		for (size_t i = 0; i < sizeof themes / sizeof themes[0]; i++) {
			if (i) {
				strcat(names, ", ");
			}
			strcat(names, themes[i].name);
		}
	}
	return names;
}
