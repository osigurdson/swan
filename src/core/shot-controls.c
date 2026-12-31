/* The controls as swan agent's builds call them, from the end of swan.h: each
 * makes the control and notes what it is, which its drawing doesn't say. */
#define _GNU_SOURCE
#include "shot.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *on_off(bool on) {
    return on ? "on" : "off";
}

static const char *shortcuts[32];
static int shortcut_count;

int shot_shortcuts(const char *const **names) {
    *names = shortcuts;
    return shortcut_count;
}

bool sw_shot_shortcut(sw_ui *ui, const char *keys) {
    int most = (int)(sizeof shortcuts / sizeof *shortcuts), i = 0;

    while (keys && i < shortcut_count && strcmp(shortcuts[i], keys))
        i++;
    if (keys && i == shortcut_count && i < most)
        shortcuts[shortcut_count++] = strdup(keys);
    return sw_shortcut(ui, keys);
}

static void note_number(sw_ui *ui, int node, const char *role, int value) {
    char text[16];

    snprintf(text, sizeof text, "%d", value);
    ui_note(ui, node, role, text);
}

bool sw_shot_btn_at(const char *site, sw_ui *ui, const char *text,
                    const sw_style *styles, int count) {
    int node = ui->count;
    bool result = sw_btn_at(site, ui, text, styles, count);
    ui_note(ui, node, "button", "");
    return result;
}

bool sw_shot_range_at(const char *site, sw_ui *ui, int *value,
                      const sw_style *styles, int count) {
    int node = ui->count;
    bool result = sw_range_at(site, ui, value, styles, count);
    note_number(ui, node, "range", *value);
    return result;
}

bool sw_shot_checkbox_at(const char *site, sw_ui *ui, const char *text,
                         bool *on, const sw_style *styles, int count) {
    int node = ui->count;
    bool result = sw_checkbox_at(site, ui, text, on, styles, count);
    ui_note(ui, node, "checkbox", on_off(*on));
    return result;
}

bool sw_shot_radio_at(const char *site, sw_ui *ui, const char *text, int *value,
                      int choice, const sw_style *styles, int count) {
    int node = ui->count;
    bool result = sw_radio_at(site, ui, text, value, choice, styles, count);
    ui_note(ui, node, "radio", on_off(*value == choice));
    return result;
}

bool sw_shot_toggle_at(const char *site, sw_ui *ui, const char *text, bool *on,
                       const sw_style *styles, int count) {
    int node = ui->count;
    bool result = sw_toggle_at(site, ui, text, on, styles, count);
    ui_note(ui, node, "toggle", on_off(*on));
    return result;
}

bool sw_shot_tabs_at(const char *site, sw_ui *ui, const char *const *names,
                     int count, int *current, const sw_style *styles,
                     int style_count) {
    int node = ui->count;
    bool result =
        sw_tabs_at(site, ui, names, count, current, styles, style_count);
    /* The div, and a space for each. */
    for (int i = 0; i < count; i++)
        ui_note(ui, node + 1 + i, "tab", on_off(*current == i));
    return result;
}

bool sw_shot_collapse_at(const char *site, sw_ui *ui, const char *text,
                         bool *open, const sw_style *styles, int count) {
    int node = ui->count;
    bool result = sw_collapse_at(site, ui, text, open, styles, count);
    ui_note(ui, node, "collapse", *open ? "open" : "closed");
    return result;
}

bool sw_shot_stepper_at(const char *site, sw_ui *ui, int *value, int min,
                        int max, int step, const sw_style *styles, int count) {
    int node = ui->count;
    bool result = sw_stepper_at(site, ui, value, min, max, step, styles, count);
    /* The div, and what is in it. */
    ui_note(ui, node + 1, "button", "");
    ui_note(ui, node + 2, "stepper", "");
    ui_note(ui, node + 3, "button", "");
    return result;
}

bool sw_shot_pad_at(const char *site, sw_ui *ui, float *x, float *y,
                    const sw_style *styles, int count) {
    int node = ui->count;
    char text[24];
    bool result = sw_pad_at(site, ui, x, y, styles, count);
    snprintf(text, sizeof text, "%.2f, %.2f", (double)*x, (double)*y);
    ui_note(ui, node, "pad", text);
    return result;
}
