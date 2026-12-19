/* An app layout: header, side panel, content and footer.
 *
 *   +------------------------------------------+
 *   | header                                    |
 *   +----------+-------------------------------+
 *   | sidebar  | content                        |
 *   |          |                                |
 *   +----------+-------------------------------+
 *   | footer                                    |
 *   +------------------------------------------+
 */
#include "swan.h"
#include <stdio.h>
#include <string.h>

enum page { OVERVIEW, SETTINGS, ABOUT, PAGES };

static const char *const page_names[PAGES] = { "Overview", "Settings",
					       "About" };

struct app {
	enum page page;
	bool notifications;
	int saves;
};

/* A small card with a name and a big number. */
static void stat(struct swan_ui *ui, const char *name, const char *value)
{
	swan_col(ui, SWAN_FLEX_1, SWAN_P(3), SWAN_GAP(1),
		 SWAN_BG(SWAN_BASE_200), SWAN_ROUNDED_LG) {
		swan_label(ui, name, SWAN_TEXT(SWAN_MUTED), SWAN_TEXT_XS);
		swan_label(ui, value, SWAN_TEXT_LG, SWAN_FONT_BOLD);
	}
}

/* A settings line: a name on the left, an on/off button on the right. */
static bool setting(struct swan_ui *ui, const char *name, bool on)
{
	bool clicked = false;

	swan_row(ui, SWAN_P(3), SWAN_ITEMS_CENTER, SWAN_JUSTIFY_BETWEEN,
		 SWAN_BG(SWAN_BASE_200), SWAN_ROUNDED_LG) {
		swan_label(ui, name);
		clicked =
			swan_button(ui, on ? "On" : "Off", SWAN_SM,
				    SWAN_BG(on ? SWAN_SUCCESS : SWAN_NEUTRAL));
	}
	return clicked;
}

/* A settings block with a button for each built-in theme, four to a row. */
static void theme_picker(struct swan_ui *ui)
{
	swan_row(ui, SWAN_P(3), SWAN_BG(SWAN_BASE_200), SWAN_ROUNDED_LG) {
		swan_label(ui, "Theme", SWAN_FLEX_1);
		swan_col(ui, SWAN_GAP(1)) {
			for (int row = 0; swan_theme_at(row * 4); row++) {
				swan_row(ui, SWAN_GAP(1)) {
					for (int i = row * 4; i < row * 4 + 4;
					     i++) {
						const char *name =
							swan_theme_at(i);
						if (!name) {
							break;
						}
						bool current =
							strcmp(name,
							       swan_theme_name(
								       ui)) ==
							0;
						if (swan_button(
							    ui, name, SWAN_SM,
							    SWAN_W(24),
							    current ?
								    SWAN_BG(SWAN_PRIMARY) :
								    SWAN_GHOST)) {
							swan_set_theme(ui,
								       name);
						}
					}
				}
			}
		}
	}
}

static void header(struct swan_ui *ui, struct app *app)
{
	swan_row(ui, SWAN_PX(3), SWAN_PY(2), SWAN_ITEMS_CENTER,
		 SWAN_BG(SWAN_BASE_200), SWAN_ROUNDED_LG) {
		swan_label(ui, "Dashboard", SWAN_TEXT_LG, SWAN_FONT_BOLD);
		swan_spacer(ui);
		if (swan_button(ui, "Save", SWAN_BG(SWAN_PRIMARY), SWAN_SM)) {
			app->saves++;
		}
	}
}

static void sidebar(struct swan_ui *ui, struct app *app)
{
	swan_col(ui, SWAN_W(35), SWAN_P(2), SWAN_GAP(1), SWAN_BG(SWAN_BASE_200),
		 SWAN_ROUNDED_LG) {
		for (int i = 0; i < PAGES; i++) {
			bool active = app->page == (enum page)i;
			if (swan_button(ui, page_names[i],
					active ? SWAN_BG(SWAN_PRIMARY) :
						 SWAN_GHOST)) {
				app->page = (enum page)i;
			}
		}
	}
}

static void content(struct swan_ui *ui, struct app *app)
{
	swan_col(ui, SWAN_FLEX_1, SWAN_P(2), SWAN_GAP(3)) {
		swan_label(ui, page_names[app->page], SWAN_TEXT_2XL,
			   SWAN_FONT_BOLD);

		switch (app->page) {
		case OVERVIEW: {
			char saves[16];
			snprintf(saves, sizeof saves, "%d", app->saves);
			swan_row(ui) {
				stat(ui, "Uptime", "3d 4h");
				stat(ui, "Load", "0.42");
				stat(ui, "Saves", saves);
			}
			swan_label(ui, "Disk", SWAN_TEXT(SWAN_MUTED));
			swan_progress(ui, 64, SWAN_W_FULL);
			swan_label(ui, "Memory", SWAN_TEXT(SWAN_MUTED));
			swan_progress(ui, 91, SWAN_W_FULL,
				      SWAN_BG(SWAN_WARNING));
			break;
		}
		case SETTINGS:
			if (setting(ui, "Notifications", app->notifications)) {
				app->notifications = !app->notifications;
			}
			theme_picker(ui);
			break;
		case ABOUT:
			swan_label(ui, "A swan layout example.");
			swan_label(ui, "Header, side panel, content, footer.",
				   SWAN_TEXT(SWAN_MUTED));
			break;
		default:
			break;
		}
	}
}

static void footer(struct swan_ui *ui, struct app *app)
{
	char status[32];

	snprintf(status, sizeof status, "%d saved", app->saves);
	swan_row(ui, SWAN_PX(3), SWAN_ITEMS_CENTER) {
		swan_label(ui, status, SWAN_TEXT(SWAN_MUTED), SWAN_TEXT_XS);
		swan_spacer(ui);
		swan_label(ui, "v0.1", SWAN_TEXT(SWAN_MUTED), SWAN_TEXT_XS);
	}
}

static void draw(struct swan_ui *ui, void *data)
{
	struct app *app = data;

	header(ui, app);
	swan_row(ui, SWAN_GROW(1)) { /* fills the height between */
		sidebar(ui, app);
		content(ui, app);
	}
	footer(ui, app);
}

int main(void)
{
	struct app app = { .page = OVERVIEW, .notifications = true };
	struct swan_app swan = {
		.name = "dashboard",
		.width = 640,
		.height = 400,
		.state = &app,
		.draw = draw,
	};

	return swan_run(&swan);
}
