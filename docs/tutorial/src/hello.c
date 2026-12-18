#include "swan.h"

static void draw(struct swan_ui *ui, void *data) {
  (void)data;
  swan_label(ui, "Hello, Swan!");
}

int main(void) {
  struct swan_app app = {
      .draw = draw,
  };
  return swan_run(&app);
}
