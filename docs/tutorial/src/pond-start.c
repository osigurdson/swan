#include "swan.h"

SW_SHADER(pond,
    float4 main(SwanFragment f) {
        return float4(f.theme.primary, 1);
    }
);

static void draw(sw_ui *ui, void *data) {
    (void)data;
    sw_shader(ui, pond, sw_s.flex_1);
}

int main(void) {
    sw_app app = {
        .name = "pond",
        .width = 320,
        .height = 240,
        .draw = draw,
    };

    return sw_run(&app);
}
