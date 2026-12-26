#include "platform.h"
#include "ui.h"

#include "lvgl/lvgl.h"

int main(void)
{
    static scanner_t scanner;
    lv_init();
    lv_group_set_default(lv_group_create()); /* widgets reachable with the Tab key */
    if (!platform_create_window("Lemonade Manager", 1280, 860)) return 1;

    scanner_open(&scanner, SCANNER_BEACON_PORT); /* the UI shows any error */
    lv_lock();
    ui_create(&scanner);
    lv_unlock();

    while (lv_display_get_next(NULL) != NULL) {
        uint32_t wait = lv_timer_handler();
        scanner_sleep_ms(LV_CLAMP(1, wait, 20));
    }
    scanner_close(&scanner);
    return 0;
}
