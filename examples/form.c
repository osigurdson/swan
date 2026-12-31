/* A form: text fields, choices, and errors that show once you try to save.
 * Tab goes to the next field, and Enter saves. */
#include "swan.h"
#include <stdio.h>
#include <string.h>

enum { PERSONAL, WORK };

struct contact {
    char name[64], email[96], note[256];
    int kind;
    bool favourite;
};

struct form {
    struct contact now;
    bool tried;     /* to save: from then on, errors are shown */
    char saved[96]; /* what to say after saving, or "" */
};

static bool has_text(const char *s) {
    return s[strspn(s, " \n")] != 0;
}

/* Only what is surely wrong: something, an @, and something. */
static bool is_email(const char *s) {
    const char *at = strchr(s, '@');
    return at && at > s && at[1] && !strchr(s, ' ');
}

/* The label, the field and its error, if there is one to show. */
static void draw_field(sw_ui *ui, struct form *f, const char *label, char *text,
                       size_t size, const char *error, bool first) {
    sw_div(ui, sw_s.gap(1)) {
        sw_label(ui, label, sw_s.font.bold);
        if (sw_input(ui, text, size, sw_s.w_full,
                     first ? sw_s.autofocus : SW_STYLE()))
            f->saved[0] = 0;
        if (f->tried && error)
            sw_label(ui, error, sw_s.text.error, sw_s.text.xs);
    }
}

static void save(struct form *f, bool valid) {
    f->tried = !valid;
    if (!valid)
        return;
    /* Here an app would store f->now. */
    snprintf(f->saved, sizeof f->saved, "Saved %s", f->now.name);
    f->now = (struct contact){ 0 };
}

static void draw(sw_ui *ui, void *data) {
    struct form *f = data;
    struct contact *c = &f->now;
    const char *no_name = has_text(c->name) ? NULL : "Enter a name";
    const char *no_email =
        is_email(c->email) ? NULL : "Enter an address, such as ada@example.org";
    bool enter = false;

    sw_label(ui, "New contact", sw_s.text.xl, sw_s.font.bold);
    /* What scrolls in a small window. The button stays in sight. */
    sw_div(ui, sw_s.flex_1, sw_s.overflow_y_auto, sw_s.gap(3)) {
        draw_field(ui, f, "Name", c->name, sizeof c->name, no_name, true);
        enter |= sw_input_submitted(ui);
        draw_field(ui, f, "Email", c->email, sizeof c->email, no_email, false);
        enter |= sw_input_submitted(ui);
        sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.gap(4)) {
            sw_radio(ui, "Personal", &c->kind, PERSONAL);
            sw_radio(ui, "Work", &c->kind, WORK);
            sw_spacer(ui);
            sw_toggle(ui, "Favourite", &c->favourite);
        }
        sw_div(ui, sw_s.gap(1)) {
            sw_label(ui, "Note", sw_s.font.bold);
            sw_textarea(ui, c->note, sizeof c->note, sw_s.w_full, sw_s.h(16));
        }
    }
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_label(ui, f->saved, sw_s.text.success, sw_s.truncate, sw_s.flex_1);
        if (sw_btn(ui, "Save", sw_s.primary) || enter)
            save(f, !no_name && !no_email);
    }
}

int main(void) {
    struct form form = { 0 };

    return sw_run(&(sw_app){ .name = "form",
                             .width = 380,
                             .height = 400,
                             .max_width = 560,
                             .state = &form,
                             .draw = draw });
}
