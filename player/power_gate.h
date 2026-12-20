// Included by the board main translation unit, after clocks and GPIO exist.
static void confirm_cold_start(void)
{
    if (hal_power_boot_hold().usb_power) return;
    while (hal_clock_milliseconds()<1000) {
        if (usb_vbus_present()) return;
        if (!board_power_key_down()) board_power_cut();
        __asm__ volatile("wfi" ::: "memory");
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
