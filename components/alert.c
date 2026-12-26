/* swc_alert, made only of what swan.h gives every app. */
#include "swan.h"
#include "misuse.h"

void swc_alert_with(sw_ui *ui, const char *text, const sw_style *styles,
		    int count)
{
	if (!text)
		component_misuse(
			"swc_alert: text is NULL; pass a string, such as \"\"");

	sw_style style = sw__array(styles, count);
	sw_look look = sw_look_of(ui, style);
	int pad = look.sm ? 10 : look.lg ? 16 : 12;
	sw_style type = look.text_px ? sw_s.text.px((float)look.text_px) :
			look.sm	     ? sw_s.text.xs :
			look.lg	     ? sw_s.text.base :
				       sw_s.text.sm;
	sw_style weight = look.bold ? sw_s.font.bold : type;
	sw_style where = look.centre ? sw_s.text.center :
			 look.right  ? sw_s.text.right :
				       sw_s.text.left;
	sw_rect r = sw_space(ui,
			     sw_text_size(ui, text, type, weight).w + 2 * pad,
			     look.sm ? 28 :
			     look.lg ? 48 :
				       40,
			     sw_s.w_auto, style, sw_s.bg.transparent);
	uint32_t bg = look.has_bg ? look.bg : sw_argb(ui, sw_c.base_300);
	uint32_t ink = look.has_text ? look.text :
		       look.has_bg   ? look.bg_content :
				       sw_argb(ui, sw_c.base_content);
	int radius = look.radius >= 0 ? look.radius : look.theme_radius;

	if (look.outline) {
		ink = look.has_bg ? look.bg : look.content;
		sw_border_argb(ui, r, radius, ink, look.surface);
	} else {
		sw_fill_argb(ui, r, radius, bg);
	}
	sw_rect inside = { pad, 0, r.w - 2 * pad, r.h };
	sw_text_in_argb(ui, inside, text, ink, type, weight, where);
	sw_space_end(ui);
}
