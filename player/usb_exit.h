// Part of the USB overlay. WRITE(10) is synchronous at the end of each batch.
// SYNCHRONIZE CACHE alone does not surrender ownership of a mounted LUN.
static bool exit_requested;
static uint8_t last_mask;

static void request_exit(void)
{
    exit_requested = true;
    last_mask = 0xff;
    light_screen();
}

static bool safe_to_leave(void)
{
    return msc_finished(&msc) && msc.phase == MSC_PHASE_COMMAND &&
           msc.batch_bytes == 0 && !usb_reply_pending(&port);
}

static void exit_hint(void)
{
    if (!exit_requested || msc.phase != MSC_PHASE_COMMAND || usb_reply_pending(&port)) return;
    uint8_t left = msc_left_mounted(&msc);
    if (left == last_mask || !left) return;
    last_mask = left;
    app_show_notice(msc.stats.write_failures ? "USB / Ошибка записи" : "USB / Выход",
                    left == 3 ? "Извлеките оба диска на ПК" :
                    left == 2 ? "Извлеките microSD на ПК" : "Извлеките ECHO MINI на ПК");
}

static void check_writes(void)
{
    if (msc.stats.write_failures || msc.stats.writes_after_eject) {
        app_show_notice("USB / Ошибка записи", "Проверьте файлы на ПК. Нажмите Back");
        board_wait_for_key();
    }
}
