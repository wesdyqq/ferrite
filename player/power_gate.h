extern void boot_record(const char *event,uint32_t value);
// Included by the board main translation unit, after clocks and GPIO exist.
static void confirm_cold_start(void)
{
    uint32_t released=0;
    for (;;) {
        uint32_t now=hal_clock_milliseconds();
        if (!board_power_key_down()) {
            if (!usb_vbus_present()) board_power_cut();
            released=now;
        } else if (now-released>=1000) return;
        board_watchdog_kick();
        __asm__ volatile("wfi" ::: "memory");
    }
}

extern bool ferrite_usb_blocked(void);
static void service_usb(void)
{
    if (!ferrite_usb_blocked()) check_usb();
    else if (usb_state == USB_STATE_LISTENING) {
        stop_listening();
        usb_state = USB_STATE_UNPLUGGED;
    }
}

// Called only after updater_install and the result journal have succeeded.
// The USB overlay, startup overlay and old firmware must not be reloaded.
void ferrite_installed(void);
__attribute__((used, externally_visible)) void ferrite_installed(void)
{
    uint32_t released=hal_clock_milliseconds();
    for (;;) {
        board_display_service();
        uint32_t now=hal_clock_milliseconds();
        if (usb_vbus_present() || !board_power_key_down()) released=now;
        else if (now-released>=2000) {
            while (board_power_key_down()) __asm__ volatile("wfi" ::: "memory");
            if (!usb_vbus_present()) hal_power_off();
            released=hal_clock_milliseconds();
        }
        __asm__ volatile("wfi" ::: "memory");
    }
}
