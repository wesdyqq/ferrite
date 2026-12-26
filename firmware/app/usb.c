#include "player.h"
#include "hal/clock.h"
#include "hal/input.h"

// Indices in the pinned board's USB_CHOICES. MTP is not a Ferrite mode.
enum { STORAGE=0, DAC=1, CHARGE=3 };
static const int modes[]={STORAGE,DAC,CHARGE};
static bool choosing;
static unsigned selected;

bool usb_choosing(void) { return choosing; }

void app_choice_show(const char *title,const StringId *options,int count,int current)
{
    (void)title;
    (void)options;
    (void)count;
    selected=current==DAC ? 1 : 0;
    choosing=true;
    hal_input_drop_presses();
    app_wake();
    draw_usb(selected);
}

int app_choice_step(void)
{
    // board_main delegates the entire foreground pass to the picker.
    // Continue queue advancement, jack handling and Bluetooth while deciding.
    app_step();
    HalKeyTransition t;
    while (hal_input_next_transition(&t)) {
        if (!t.pressed) continue;
        if (t.key==KEY_PLAY) return modes[selected];
        if (t.key==KEY_BACK || t.key==KEY_POWER) return CHARGE;
        if (t.key==KEY_VOLUME_UP || t.key==KEY_VOLUME_DOWN) {
            selected=cursor(selected,3,t.key==KEY_VOLUME_UP);
            draw_usb(selected);
        }
    }
    return -1;
}

void app_choice_close(void)
{
    choosing=false;
    hal_input_drop_presses();
    app_wake();
}

void app_remember_dac_volume(uint8_t level)
{
    prefs.dac_level_plus_one=level+1;
    settings_changed();
}

static bool back_down;
static uint32_t back_since;

uint32_t app_dac_keys_start(void)
{
    back_down=false;
    hal_input_drop_presses();
    return display_ms(prefs.timer);
}

AppDacKey app_dac_next_key(void)
{
    HalKeyTransition t;
    while (hal_input_next_transition(&t)) {
        if (t.key==KEY_BACK) {
            if (t.pressed) { back_down=true; back_since=t.time_ms; }
            else if (back_down) {
                back_down=false;
                return long_press(KEY_BACK,t.time_ms-back_since) ? APP_DAC_KEY_LEAVE : APP_DAC_KEY_PREVIOUS;
            }
        } else if (t.pressed) {
            switch (t.key) {
            case KEY_VOLUME_UP: return APP_DAC_KEY_VOLUME_UP;
            case KEY_VOLUME_DOWN: return APP_DAC_KEY_VOLUME_DOWN;
            case KEY_PLAY: return APP_DAC_KEY_PLAY_PAUSE;
            case KEY_MENU: return APP_DAC_KEY_NEXT;
            case KEY_POWER: return APP_DAC_KEY_SCREEN;
            default: break;
            }
        }
    }
    if (back_down && long_press(KEY_BACK,hal_clock_milliseconds()-back_since)) {
        back_down=false;
        return APP_DAC_KEY_LEAVE;
    }
    return APP_DAC_KEY_NONE;
}

void app_dac_keys_stop(void)
{
    back_down=false;
    hal_input_drop_presses();
    keys_reset();
}
