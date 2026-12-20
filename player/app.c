#include "player.h"
#include "app/startup.h"
#include "core/resident.h"
#include "core/low_battery.h"
#include "core/i18n.h"
#include "core/volume_path.h"
#include "engine/card_files.h"
#include "hal/clock.h"
#include "hal/display.h"
#include "hal/input.h"
#include "hal/language.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "settings/settings.h"
#include <stddef.h>
#ifndef __arm__
#include <stdio.h>
#include <stdlib.h>
#endif

enum { DEPTH = 24, BATCH = 12 };
static View view;
static FrameStats stats;
static char folder[PATH_BYTES], track[PATH_BYTES], queue_folder[PATH_BYTES];
static unsigned depth, page, parent[DEPTH], track_index, token;
static enum Screen previous_screen;
static bool dirty, dark, armed, usb_notice, parked, startup_failed;
static bool booting, halting, russian;
static uint32_t sequence_start, next_frame;
static unsigned frame_phase, reveal;
static enum Screen shown;
static uint32_t last_input, last_active, notice_time, last_second, last_battery;
static HalAudioJack jack;
static LowBattery battery_guard;
static struct { bool down, fired; uint32_t start; } keys[KEY_COUNT];

typedef struct Scan {
    HalDir dir;
    bool open;
    unsigned index;
} Scan;
static Scan browser, queue;
static HalDirEntry entry;
static int direction;
static char earlier[PATH_BYTES];
static unsigned earlier_index;

static unsigned length(const char *p)
{
    unsigned n = 0;
    while (p[n]) ++n;
    return n;
}

static const char *base(const char *path)
{
    const char *name = path;
    for (; *path; ++path) if (*path == '/') name = path + 1;
    return name;
}

static void copy(char *dst, const char *src)
{
    while ((*dst++ = *src++)) {}
}

static bool path_join(char *out, const char *dir, const char *name)
{
    unsigned n = length(dir);
    bool slash = n && dir[n-1] != '/';
    if (n + slash + length(name) >= PATH_BYTES) return false;
    if (out != dir) copy(out, dir);
    if (slash) out[n++] = '/';
    copy(out + n, name);
    return true;
}

static bool music(const char *name)
{
    const char *ext = NULL;
    for (; *name; ++name) if (*name == '.') ext = name + 1;
    if (!ext) return false;
    const char *const types[] = {"flac","mp3","wav","ogg","opus","m4a","qoa"};
    for (unsigned i = 0; i < sizeof types / sizeof *types; ++i) {
        const char *s = ext, *t = types[i];
        while (*s && *t && (*s | 32) == *t) { ++s; ++t; }
        if (!*s && !*t) return true;
    }
    return false;
}

static void say(const char *msg)
{
    view.notice = msg;
    notice_time = hal_clock_milliseconds();
    dirty = true;
}

static void close_scan(Scan *s)
{
    if (s->open) hal_dir_close(&s->dir);
    s->open = false;
}

static bool begin(Scan *s, const char *path)
{
    close_scan(s);
    s->index = 0;
    s->open = hal_dir_open(&s->dir, path);
    if (!s->open) say("Не удалось открыть папку");
    return s->open;
}

static void sources(void)
{
    close_scan(&browser);
    depth = page = view.selected = 0;
    view.screen = SOURCES;
    view.count = 2;
    view.scanning = view.more = false;
    view.rows[0] = (Row){true, "Встроенная память"};
    view.rows[1] = (Row){true, "Карта microSD"};
    dirty = true;
}

static void list(unsigned at)
{
    page = at - at % ROWS;
    view.selected = at % ROWS;
    view.screen = FILES;
    view.folder = depth == 1 ? (folder[1] ? "Встроенная память" : "microSD") : base(folder);
    view.count = 0;
    view.more = false;
    view.scanning = begin(&browser, folder);
    dirty = true;
}

static bool start_track(const char *path, unsigned index, bool show)
{
    if (startup_failed) { say("Перезагрузите плеер"); return false; }
    if (++token == 0) ++token;
    armed = false;
    if (view.sound.state == HAL_AUDIO_PLAYING) hal_audio_pause();
    read_media(path);
    reset_scope();
    if (!hal_audio_play(path, 0, token)) {
        media.cover = false;
        media.title[0] = media.artist[0] = 0;
        media.duration = media.color = 0;
        say("Не удалось прочитать трек");
        return false;
    }
    if (track != path) copy(track, path);
    track_index = index;
    view.track = base(track);
    if (show && view.screen != PLAYING) {
        previous_screen = view.screen;
        view.screen = PLAYING;
    }
#ifndef __arm__
    if (getenv("FERRITE_TRACE")) printf("track index=%u path=%s\n", index, path);
#endif
    view.notice = NULL;
    armed = dirty = true;
    return true;
}

static void skip(int step)
{
    if (!*track) return;
    close_scan(&queue);
    if (step < 0 && view.sound.position_ms > 3000) {
        hal_audio_seek(0);
        return;
    }
    direction = step;
    earlier[0] = 0;
    begin(&queue, queue_folder);
}

// Scan only a bounded number of directory entries per pass. Audio service
// and input keep running even when skipping to a distant page.
static void scan(Scan *s)
{
    if (!s->open) return;
    for (unsigned i = 0; i < BATCH; ++i) {
        bool end = !hal_dir_next(&s->dir, &entry);
        if (!end && (entry.hidden || entry.name[0] == '.' || entry.name[0] == ':' ||
                     length(entry.name) >= PATH_BYTES ||
                     (!entry.directory && !music(entry.name)))) continue;
        unsigned index = s->index++;
        if (s == &browser) {
            if (end || index == page + ROWS) {
                close_scan(s);
                view.more = !end;
                view.scanning = false;
                if (view.selected >= view.count) view.selected = 0;
                dirty = true;
                return;
            }
            if (index >= page) {
                Row *row = &view.rows[view.count++];
                row->folder = entry.directory;
                copy(row->name, entry.name);
            }
        } else {
            unsigned action = end ? 3 : queue_action(index, track_index, direction > 0,
                                                     entry.directory);
            if (action == 3) {
                close_scan(s);
                if (direction < 0 && *earlier) start_track(earlier, earlier_index, false);
                else if (direction < 0) hal_audio_seek(0);
                else say("Конец папки");
                return;
            }
            if (!action) continue;
            if (!path_join(earlier, queue_folder, entry.name)) continue;
            earlier_index = index;
            if (action == 2) {
                // Continue past an unreadable file on the next bounded pass.
                if (!start_track(earlier, index, false)) return;
                close_scan(s);
                return;
            }
        }
    }
}

static void open_row(void)
{
    if (view.scanning || !view.count) return;
    Row *row = &view.rows[view.selected];
    if (row->folder) {
        if (depth == DEPTH) { say("Слишком много вложенных папок"); return; }
        if (!depth) copy(folder, view.selected ? "/" : "/" VOLUME_INTERNAL_NAME);
        else if (!path_join(folder, folder, row->name)) { say("Слишком длинный путь"); return; }
        parent[depth++] = page + view.selected;
        list(0);
    } else {
        char path[PATH_BYTES];
        if (!path_join(path, folder, row->name)) { say("Слишком длинный путь"); return; }
        close_scan(&queue);
        if (start_track(path, page + view.selected, true)) copy(queue_folder, folder);
    }
}

static void back(void)
{
    if (view.screen == PLAYING) view.screen = previous_screen;
    else if (depth == 1) {
        sources();
        view.selected = parent[0];
    } else if (depth > 1) {
        unsigned n = (unsigned)(base(folder) - folder);
        folder[n == 1 ? 1 : n-1] = 0;
        list(parent[--depth]);
    } else if (*track) {
        previous_screen = view.screen;
        view.screen = PLAYING;
    }
    dirty = true;
}

static void blank(void)
{
    hal_display_set_power(false);
    hal_audio_allow_slow_clock(true);
    dark = true;
}

void app_wake(void)
{
    booting = halting = false;
    reveal = 0;
    shown = view.screen;
    next_frame = hal_clock_milliseconds();
    last_active = last_input = hal_clock_milliseconds();
    hal_audio_allow_slow_clock(false);
    invalidate_panel();
    if (dark) hal_display_set_power(true);
    dark = parked = usb_notice = false;
    dirty = true;
}

void app_release_audio(void)
{
    if (browser.open) sources();
    close_scan(&queue);
    hal_audio_pause();
    armed = false;
}

static void power_down(void)
{
#ifndef __arm__
    if (getenv("FERRITE_TRACE")) printf("power down at %u ms\n", hal_clock_milliseconds());
#endif
    app_release_audio();
    blank();
    if (hal_power_battery().usb_power) parked = true;
    else hal_power_off();
}

static void act(enum Command cmd)
{
    last_active = last_input = hal_clock_milliseconds();
    dirty = true;
    view.notice = NULL;
    switch (cmd) {
    case BLANK: blank(); break;
    case SHUTDOWN:
        if (!FERRITE_MOTION) { power_down(); break; }
        app_release_audio();
        halting = true;
        sequence_start = next_frame = last_input;
        break;
    case BACK: back(); break;
    case SWITCH:
        if (view.screen == PLAYING) back();
        else if (*track) { previous_screen = view.screen; view.screen = PLAYING; }
        else say("Сначала выберите трек");
        break;
    case OPEN: open_row(); break;
    case PAUSE:
        close_scan(&queue);
        if (view.sound.state == HAL_AUDIO_PLAYING) hal_audio_pause();
        else if (view.sound.state == HAL_AUDIO_PAUSED) { hal_audio_resume(); armed = true; }
        else if (*track) start_track(track, track_index, false);
        break;
    case LOUDER: case QUIETER:
        view.level = volume(view.level, cmd == LOUDER);
        hal_audio_set_volume(view.level);
        break;
    case NEXT: case PREVIOUS: skip(cmd == NEXT ? 1 : -1); break;
    case REWIND: case FORWARD:
        if (*track) hal_audio_seek(seek_target(view.sound.position_ms, cmd == FORWARD));
        break;
    case UP: case DOWN:
        if (view.scanning || !view.count) break;
        switch (view.screen == SOURCES ? 1 :
                page_action(view.selected, view.count, cmd == DOWN, page != 0, view.more)) {
        case 1: view.selected = cursor(view.selected, view.count, cmd == DOWN); break;
        case 2: list(page - 1); break;
        case 3: list(page + ROWS); break;
        }
        break;
    default: break;
    }
}

static void input(uint32_t now)
{
    HalKeyTransition t;
    while (hal_input_next_transition(&t)) {
        unsigned k = t.key;
        if (k >= KEY_COUNT) continue;
        if (t.pressed) {
            if (booting) { booting = false; invalidate_panel(); dirty = true; }
            keys[k].down = true;
            keys[k].start = t.time_ms;
            keys[k].fired = false;
            if (dark) { app_wake(); keys[k].fired = true; }
        } else if (keys[k].down) {
            keys[k].down = false;
            if (!keys[k].fired)
                act(command(view.screen, k, long_press(k, t.time_ms - keys[k].start)));
        }
    }
    for (unsigned k = 0; k < KEY_COUNT; ++k) {
        uint32_t delta = now - keys[k].start;
        if (keys[k].down && !keys[k].fired && long_press(k, delta)) {
            keys[k].fired = true;
            act(command(view.screen, k, 1));
        }
    }
}

static ECHO_STARTUP_CODE void init(void)
{
    const uint8_t *pack;
    uint32_t size;
    russian = hal_language_pack(LANGUAGE_RUSSIAN, &pack, &size) && i18n_attach(pack, size);
    if (!russian) i18n_detach();
    hal_power_confirm_start(false);
    hal_system_set_power_savings(HAL_SAVINGS_DEFAULT);
    hal_system_set_usb_mode(HAL_USB_MODE_STORAGE);
    hal_system_set_usb_prompt(false);
    hal_display_set_brightness(6);
    hal_audio_set_gain(HAL_AUDIO_GAIN_LOW);
    hal_audio_set_balance(12);
    hal_audio_set_output(HAL_AUDIO_OUTPUT_AUTO);
    hal_audio_set_volume(10);
}

ECHO_STARTUP_ENTRY const AppStartup APP_STARTUP = {.magic = APP_STARTUP_MAGIC, .start = init};
const AppStartup *app_startup_borrow(void) { return hal_system_load_startup(); }
void app_startup_return(void) { hal_system_release_startup(); }

void app_start(void)
{
    boot_record(0, hal_system_clock_mhz());
    boot_record(1, hal_display_panel_id());
    close_scan(&browser);
    close_scan(&queue);
    const AppStartup *boot = app_startup_borrow();
    startup_failed = !boot || boot->magic != APP_STARTUP_MAGIC || !boot->start;
    boot_record(2, !startup_failed);
    if (!startup_failed) boot->start();
    boot_record(3, russian && !startup_failed);
    app_startup_return();
    track[0] = 0;
    russian = russian && !startup_failed;
    armed = false;
    view = (View){.level = 10, .battery = hal_power_battery()};
    jack = hal_audio_jack();
    low_battery_init(&battery_guard);
    sources();
    if (startup_failed) say("Ошибка запуска. Перезагрузите плеер");
    for (unsigned i = 0; i < KEY_COUNT; ++i) keys[i].down = false;
    hal_input_drop_presses();
    dark = true;
    app_wake();
}

// Deadlines follow the clock, not the number of frames actually rendered.
static bool frame_due(uint32_t now)
{
    uint32_t late = now - next_frame;
    if (late >= 0x80000000u) return false;
    if (late > 16) next_frame = now;
    frame_phase = (frame_phase+1)%3;
    next_frame += frame_phase ? 17 : 16;
    return true;
}

void app_step(void)
{
    uint32_t now = hal_clock_milliseconds();
    hal_audio_service();
    if (!halting) input(now);
    now = hal_clock_milliseconds();
    if ((booting || halting) && !usb_notice) {
        uint32_t age = now - sequence_start;
        unsigned action = motion_step(age, halting ? HALT_MS : BOOT_MS, frame_due(now), 0);
        if (action == 1) {
            if (halting) draw_halt(age);
            else draw_boot(age);
        }
        if (action != 2) return;
        if (halting) { halting = false; power_down(); return; }
        booting = false;
        invalidate_panel();
        dirty = true;
    }
    if (parked) {
        if (!hal_power_battery().usb_power) hal_power_off();
        return;
    }
    HalAudioJack plugged = hal_audio_jack();
    if (jack != HAL_AUDIO_JACK_NONE && plugged == HAL_AUDIO_JACK_NONE) {
        close_scan(&queue);
        armed = false;
        hal_audio_pause();
    }
    jack = plugged;
    scan(&browser);
    scan(&queue);
    HalAudioStatus status = hal_audio_status();
#ifndef __arm__
    if ((status.token != view.sound.token || status.state != view.sound.state ||
         status.failed != view.sound.failed) && getenv("FERRITE_TRACE"))
        printf("audio token=%u state=%d rate=%u failed=%d\n", status.token,
               status.state, status.format.sample_rate, status.failed);
#endif
    if (status.state != view.sound.state) dirty = true;
    view.sound = status;
    unsigned end = playback_end(armed, status.state, status.failed, queue.open);
    if (end) {
        armed = false;
        if (end == 2) say("Ошибка воспроизведения");
        else skip(1);
    }
    now = hal_clock_milliseconds();
    if (now - last_battery >= 250) {
        last_battery = now;
        HalBattery battery = hal_power_battery();
        if (battery.percent != view.battery.percent || battery.charging != view.battery.charging)
            dirty = true;
        view.battery = battery;
        if (low_battery_update(&battery_guard, (LowBatteryReading){
                battery.known, battery.millivolts, battery.usb_power}, now)) {
            power_down();
            return;
        }
    }
    if (view.notice && now - notice_time > 2400 && now - notice_time < 0x80000000u) {
        view.notice = NULL;
        dirty = true;
    }
    if (status.state == HAL_AUDIO_PLAYING || queue.open) last_active = now;
    unsigned idle = idle_action(now - last_input, now - last_active, view.battery.usb_power);
    if (idle == 2) { power_down(); return; }
    if (idle && !dark) blank();
    if (dark || usb_notice) { dirty = false; return; }
    // Reveal the new screen once, top to bottom. A fresh key command always
    // wins over the remaining slices, including a reversal mid-transition.
    bool changed = shown != view.screen;
    shown = view.screen;
    if (reveal && dirty) reveal = 0;
    else if (changed && FERRITE_MOTION && dirty) {
        reveal = 1;
        sequence_start = next_frame = now;
    }
    if (reveal) {
        if (frame_due(now)) {
            unsigned age = now-sequence_start;
            unsigned limit = age >= 125 ? 170 : 10*(4 + 13*age/125);
            draw_slice(&view, reveal-1, limit);
            reveal = limit == 170 ? 0 : limit+1;
            dirty = false;
        }
        return;
    }
    if (view.screen == PLAYING && last_second != status.position_ms / 1000) dirty = true;
    if (FERRITE_MOTION && view.screen == PLAYING && !media.cover &&
        status.state == HAL_AUDIO_PLAYING && frame_due(now)) {
#ifdef __arm__
        uint32_t buffered = hal_audio_stats().buffered_ms;
#else
        uint32_t buffered = 100;
#endif
        if (!dirty && motion_step(0, 0, 1, buffered)) draw_scope();
    }
    if (dirty) {
        last_second = status.position_ms / 1000;
        uint32_t start = hal_clock_microseconds();
        draw_view(&view);
        frame_stats_record(&stats, hal_clock_microseconds() - start);
        dirty = false;
    }
}

void app_stop(void) { close_scan(&browser); app_release_audio(); }
void app_show_splash(void)
{
    sequence_start = next_frame = hal_clock_milliseconds();
    booting = FERRITE_MOTION;
    if (booting) draw_boot(0);
    else draw_view(&view);
    dirty = false;
}
void app_show_notice(const char *title, const char *message)
{
    hal_display_set_power(true);
    usb_notice = true;
    draw_message(title, message);
}
const FrameStats *app_frame_stats(void) { return &stats; }
const char *app_screen_title(void) { return view.screen == PLAYING ? "Playing" : "Files"; }
int app_screen_depth(void) { return (int)depth; }
bool app_idle(void) { return !browser.open && !queue.open && !dirty; }
bool app_charging(void) { return parked; }

// Storage-only USB. No settings database, artwork cache or index files.
const CardFile INTERFACE_CARD_FILES[1] = {{0}};
const uint32_t INTERFACE_CARD_FILE_COUNT = 0;
void app_request_rescan(void) { sources(); }
void app_request_rescan_if_music_changed(void) { sources(); }
struct ListenHistory *app_history_to_export(void) { return NULL; }
void app_choice_show(const char *title, const StringId *options, int count, int current)
{ (void)title; (void)options; (void)count; (void)current; }
int app_choice_step(void) { return 0; }
void app_choice_close(void) {}
void app_remember_dac_volume(uint8_t level) { (void)level; }
uint32_t app_dac_keys_start(void) { return 0; }
AppDacKey app_dac_next_key(void) { return APP_DAC_KEY_LEAVE; }
void app_dac_keys_stop(void) {}
