/* A cafe dashboard. The header adds sample orders. The sidebar filters
 * the queue. Each row advances one order until it leaves the queue. */
#include "swan.h"
#include <stdio.h>

enum stage { NEW, BREWING, READY, STAGES };
static const char *const labels[] = { "New", "Brewing", "Ready" };
static const char *const actions[] = { "Start", "Mark ready", "Serve" };
static const enum swan_color colors[] = { SWAN_INFO, SWAN_WARNING,
					  SWAN_SUCCESS };

struct order {
	unsigned number;
	const char *drink;
	enum stage stage;
};

enum { CAPACITY = 32 };
struct cafe {
	struct order orders[CAPACITY];
	int count;
	unsigned next, served;
	unsigned view; /* reset scrolling on a new filter or order */
	int filter; /* -1 shows every open order */
};

static void add_order(struct cafe *cafe, enum stage stage)
{
	static const char *const menu[] = { "Flat white", "Espresso",
					    "Iced latte", "Cappuccino",
					    "Americano",  "Mocha",
					    "Chai latte", "Cold brew" };
	unsigned n = cafe->next++;
	cafe->orders[cafe->count++] =
		(struct order){ .number = n,
				.drink = menu[n % (sizeof menu / sizeof *menu)],
				.stage = stage };
}

static void header(struct swan_ui *ui, struct cafe *cafe)
{
	swan_row(ui, SWAN_PX(3), SWAN_PY(2), SWAN_ITEMS_CENTER,
		 SWAN_BG(SWAN_BASE_200), SWAN_ROUNDED_LG) {
		swan_label(ui, "Parkside Coffee", SWAN_TEXT_XL, SWAN_FONT_BOLD);
		swan_spacer(ui);
		if (swan_button(ui, "+ Add sample order", SWAN_BG(SWAN_PRIMARY),
				SWAN_DISABLED(cafe->count == CAPACITY))) {
			add_order(cafe, NEW);
			cafe->filter = -1;
			cafe->view++;
		}
	}
}

static void sidebar(struct swan_ui *ui, struct cafe *cafe)
{
	int counts[STAGES] = { 0 };
	for (int i = 0; i < cafe->count; i++)
		counts[cafe->orders[i].stage]++;

	swan_col(ui, SWAN_W(38), SWAN_P(2), SWAN_GAP(1), SWAN_BG(SWAN_BASE_200),
		 SWAN_ROUNDED_LG) {
		swan_label(ui, "Orders", SWAN_P(2), SWAN_FONT_BOLD);
		for (int i = -1; i < STAGES; i++) {
			char text[32];
			snprintf(text, sizeof text, "%-8s %2d",
				 i < 0 ? "All" : labels[i],
				 i < 0 ? cafe->count : counts[i]);
			if (swan_button(ui, text, SWAN_TEXT_LEFT,
					cafe->filter == i ?
						SWAN_BG(SWAN_PRIMARY) :
						SWAN_GHOST)) {
				cafe->filter = i;
				cafe->view++;
			}
		}
	}
}

static bool order_row(struct swan_ui *ui, const struct order *order)
{
	char number[24];
	snprintf(number, sizeof number, "#%u", order->number);
	enum stage stage = order->stage;
	bool clicked = false;
	swan_row(ui, SWAN_ITEMS_CENTER, SWAN_PX(3), SWAN_PY(2),
		 SWAN_BG(SWAN_BASE_200), SWAN_ROUNDED_LG) {
		swan_label(ui, number, SWAN_TEXT(SWAN_MUTED));
		swan_label(ui, order->drink, SWAN_FONT_BOLD);
		swan_spacer(ui);
		swan_label(ui, labels[stage], SWAN_TEXT(colors[stage]));
		clicked = swan_button(ui, actions[stage], SWAN_SM, SWAN_W(26),
				      SWAN_OUTLINE);
	}
	return clicked;
}

/* Keep each button attached to its ticket when rows move. Changing the
 * filter gives the list a fresh scroll position. */
static void queue(struct swan_ui *ui, struct cafe *cafe)
{
	int selected = -1;
	bool empty = true;
	swan_key(ui, cafe->view)
	{
		swan_col(ui, SWAN_FLEX_1, SWAN_OVERFLOW_Y_AUTO) {
			for (int i = cafe->count - 1; i >= 0; i--) {
				const struct order *order = &cafe->orders[i];
				if (cafe->filter >= 0 &&
				    cafe->filter != (int)order->stage)
					continue;
				empty = false;
				swan_key(ui, order->number)
				{
					if (order_row(ui, order))
						selected = i;
				}
			}
			if (empty)
				swan_label(ui, "No orders in this view",
					   SWAN_P(4), SWAN_TEXT_CENTER,
					   SWAN_TEXT(SWAN_MUTED));
		}
	}
	if (selected < 0)
		return;
	if (cafe->orders[selected].stage != READY) {
		cafe->orders[selected].stage++;
		return;
	}
	for (int i = selected + 1; i < cafe->count; i++)
		cafe->orders[i - 1] = cafe->orders[i];
	cafe->count--;
	cafe->served++;
}

static void footer(struct swan_ui *ui, const struct cafe *cafe)
{
	char status[64];
	snprintf(status, sizeof status, "%d open  /  %u served", cafe->count,
		 cafe->served);
	swan_row(ui, SWAN_PX(2), SWAN_ITEMS_CENTER) {
		swan_label(ui, status, SWAN_TEXT(SWAN_MUTED));
		swan_spacer(ui);
		swan_label(ui, "Theme", SWAN_TEXT(SWAN_MUTED), SWAN_TEXT_XS);
		if (swan_button(ui, swan_theme_name(ui), SWAN_SM, SWAN_GHOST))
			swan_next_theme(ui);
	}
}

static void draw(struct swan_ui *ui, void *data)
{
	struct cafe *cafe = data;
	header(ui, cafe);
	swan_row(ui, SWAN_FLEX_1) {
		sidebar(ui, cafe);
		queue(ui, cafe);
	}
	footer(ui, cafe);
}

int main(void)
{
	struct cafe cafe = { .next = 104, .filter = -1 };
	add_order(&cafe, READY);
	add_order(&cafe, READY);
	add_order(&cafe, BREWING);
	add_order(&cafe, BREWING);
	add_order(&cafe, NEW);
	add_order(&cafe, NEW);
	return swan_run(&(struct swan_app){
		.name = "dashboard",
		.width = 640,
		.height = 384,
		.state = &cafe,
		.draw = draw,
	});
}
