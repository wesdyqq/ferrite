#include "player.h"
#include "app/startup.h"
#include "core/resident.h"
#include "core/low_battery.h"
#include "core/i18n.h"
#include "core/volume_path.h"
#include "core/hash.h"
#include "engine/card_files.h"
#include "hal/clock.h"
#include "hal/display.h"
#include "hal/input.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "settings/settings.h"
#include <stddef.h>
#include <string.h>
#ifdef __arm__
#include "emmc.h"
#endif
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
static bool booting, halting, final_frame;
bool ferrite_usb_blocked(void);
bool ferrite_usb_blocked(void) { return parked || halting; }
static bool media_interrupted;
static uint32_t sequence_start, next_frame;
static unsigned frame_phase;
static uint32_t scope_start, scope_last, scope_frames;
static bool restored, fav_queue, to_last, wrapping, locating;
static unsigned album_first, album_count;
static uint32_t listened_at, listened_pos, changed_at, random_seed;
static bool saving, counting;
static unsigned fav_page, fav_cursor, random_count, queue_mode, settings_index;
static struct { uint32_t hash, at; } places[16];
static uint32_t last_input, last_active, notice_time, last_second, last_battery;
static HalAudioJack jack;
static LowBattery battery_guard;

typedef struct Scan {
    HalDir dir;
    bool open;
    unsigned index;
} Scan;
static Scan browser, queue;
static HalDirEntry entry;
static Row ahead;
static bool prefetched;
static int direction;
static char earlier[PATH_BYTES];
static unsigned earlier_index;
static unsigned fav_remaining, fav_next;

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
    if (s == &queue) fav_remaining = 0;
    if (s == &browser) prefetched=false;
    if (s->open) hal_dir_close(&s->dir);
    s->open = false;
}

static bool begin(Scan *s, const char *path)
{
    close_scan(s);
    s->index = 0;
    s->open = hal_dir_open(&s->dir, path);
    if (!s->open) say(i18n_text(UI_BAD_FOLDER));
    return s->open;
}

static void sources(void)
{
    close_scan(&browser);
    depth = page = view.first = view.selected = 0;
    view.screen = SOURCES;
    view.count = 5;
    view.eq_focus = EQ_PRESET;
    view.scanning = view.more = false;
    for (unsigned i=0; i<view.count; ++i) {
        view.rows[i].folder=true;
        copy(view.rows[i].name,i18n_text(UI_INTERNAL+i));
    }
    dirty = true;
}

static void list(unsigned at)
{
    bool scrolling=view.screen==FILES;
    to_last = at == UINT32_MAX;
    if (to_last) at = 0;
    page = view.first = (view.screen==FILES && page && at==page-1) ? at :
                        at>=ROWS ? at+1-ROWS : 0;
    view.selected = at-page;
    view.screen = FILES;
    view.folder = depth == 1 ? (folder[1] ? i18n_text(UI_INTERNAL) : "microSD") : base(folder);
    view.count = 0;
    view.more = false;
    view.scanning = begin(&browser, folder);
    if (scrolling && view.scanning) dirty=false;
    else dirty=true;
}

static void remember_cursor(void)
{
    uint32_t h = hash_update(HASH_START,folder,length(folder));
    places[h%16].hash = h;
    places[h%16].at = page + view.selected;
}

static void favorites(unsigned at)
{
    unsigned n = favorite_count();
    if (at >= n) at = n ? n-1 : 0;
    fav_cursor = at;
    if (at<fav_page) fav_page=at;
    if (at>=fav_page+ROWS) fav_page=at+1-ROWS;
    view.first=fav_page;
    view.screen = FAVORITES;
    view.folder = i18n_text(UI_FAVORITES);
    view.count = n-fav_page > ROWS ? ROWS : n-fav_page;
    view.selected = at-fav_page;
    view.more = fav_page+view.count < n;
    view.scanning = false;
    for (unsigned i=0; i<view.count; ++i) {
        view.rows[i].folder = false;
        copy(view.rows[i].name,base(favorite(fav_page+i)));
    }
    dirty = true;
}

static const enum Screen sections[] = {EQUALIZER,BRIGHTNESS,ART_MODE,LANGUAGE_MENU,DISPLAY_TIMER,FETCH,LISTENING,BLUETOOTH};
static void settings(enum Screen screen)
{
    view.screen = screen;
    view.first = 0;
    view.eq_focus = EQ_PRESET;
    view.scanning = view.more = false;
    view.selected = screen == SETTINGS ? settings_index : 0;
    view.count = screen == EQUALIZER ? BANDS : 0;
    if (screen == SETTINGS) {
        view.count = sizeof sections/sizeof *sections;
        if (view.selected>=ROWS) view.first=view.selected+1-ROWS;
        view.folder = i18n_text(UI_SETTINGS);
    } else if (screen == LANGUAGE_MENU) {
        view.selected = prefs.language;
        view.count = UI_LANGS;
        view.folder = i18n_text(UI_LANGUAGE);
    } else if (screen == DISPLAY_TIMER) {
        view.selected = (prefs.timer+1)%TIMERS;
        view.count = TIMERS;
        view.folder = i18n_text(UI_TIMER);
    } else if (screen == ART_MODE) {
        view.selected = prefs.art-1;
        view.count = 2;
        view.folder = i18n_text(UI_ART);
    } else if (screen == BLUETOOTH) {
        view.folder = i18n_text(UI_BT);
        view.count = bt_count();
    } else if (screen == FETCH) {
        view.card_mib = hal_storage_capacity_bytes() >> 20;
#ifdef __arm__
        EmmcInfo info;
        view.internal_mib = emmc_start(&info) ? info.sector_count >> 11 : 0;
#endif
    }
    dirty = true;
}

// The engine's clock follows consumed PCM, excluding prefill and pauses.
// On EOF the engine may have already dropped the last segment.
static void account(HalAudioStatus sound)
{
    uint32_t now = hal_clock_milliseconds();
    if (counting) {
        uint32_t delta = sound.position_ms - listened_pos;
        if (sound.state == HAL_AUDIO_STOPPED && !sound.position_ms && !sound.failed) {
            delta = now-listened_at;
            if (media.duration && listened_pos < media.duration && delta > media.duration-listened_pos)
                delta = media.duration-listened_pos;
        }
        if (delta > now-listened_at+100) delta = 0;
        uint32_t ms = delta + prefs.remainder_ms;
        prefs.listened_s += ms/1000;
        prefs.remainder_ms = ms%1000;
    }
    listened_pos = sound.position_ms;
    listened_at = now;
    counting = sound.state == HAL_AUDIO_PLAYING;
}

static void change(void)
{
    saving = true;
    changed_at = hal_clock_milliseconds();
}

void settings_changed(void) { change(); }

static void checkpoint(void)
{
    if (startup_failed || usb_notice) return;
    if (view.track) {
        copy(prefs.path,track);
        prefs.position = view.sound.state == HAL_AUDIO_STOPPED ? 0 : view.sound.position_ms;
        prefs.fav_queue = fav_queue;
        if (view.sound.format.sample_rate) prefs.format = view.sound.format;
    }
    prefs.level = view.level;
    saving = false;
#ifndef __arm__
    if (getenv("FERRITE_TRACE"))
        printf("save pos=%u listened=%u level=%u brightness=%u eq=%d art=%u mode=%u stars=%u preset=%u\n",
               prefs.position,prefs.listened_s*1000+prefs.remainder_ms,prefs.level,
               prefs.brightness,prefs.eq[0],prefs.art,prefs.mode,favorite_count(),prefs.preset);
#endif
    if (!state_save()) say(i18n_text(UI_BAD_SAVE));
}

static void parent_path(const char *path)
{
    unsigned n = base(path)-path;
    copy(queue_folder,path);
    queue_folder[n>1 ? n-1 : n] = 0;
}

static void restore(void)
{
    if (!prefs.path[0] || startup_failed || view.track) return;
    read_media(prefs.path);
    if (!media.bytes || media.bytes != prefs.bytes) {
        cancel_media();
        say(i18n_text(UI_MISSING));
        return;
    }
    if (media.duration && prefs.position >= media.duration) prefs.position = 0;
    copy(track,prefs.path);
    int fav = favorite_find(track);
    fav_queue = prefs.fav_queue && fav >= 0;
    track_index = fav_queue ? (unsigned)fav : 0;
    parent_path(track);
    previous_screen = SOURCES;
    view.track = base(track);
    view.starred = fav >= 0;
    view.screen = PLAYING;
    view.sound = (HalAudioStatus){.state=HAL_AUDIO_PAUSED, .position_ms=prefs.position,
                                  .format=prefs.format};
    view.since = hal_clock_milliseconds();
    restored = dirty = true;
    reset_scope();
#ifndef __arm__
    if (getenv("FERRITE_TRACE")) printf("restored paused pos=%u stars=%u\n",prefs.position,favorite_count());
#endif
}

static bool start_track(const char *path, unsigned index, bool show)
{
    if (startup_failed) { say(i18n_text(UI_RESTART)); return false; }
    if (++token == 0) ++token;
    armed = false;
    if (counting) account(hal_audio_status());
    counting = false;
    bool resume = restored && path == track;
    unsigned start = resume ? view.sound.position_ms : 0;
    if (!hal_audio_play(path, start, token)) {
        say(i18n_text(UI_BAD_TRACK));
        return false;
    }
    if (!resume) {
        cancel_media();
        if (track != path) copy(track,path);
        reset_scope();
        read_media(track);
    }
    restored = false;
    media_interrupted=false;
    prefs.bytes = media.bytes;
    prefs.format = (HalAudioFormat){0};
    view.since = listened_at = hal_clock_milliseconds();
    listened_pos = start;
    counting = true;
    change();
    if (show) {
        fav_queue = view.screen == FAVORITES;
        album_count = 0;
        fav_remaining = 0;
    }
    track_index = index;
    view.track = base(track);
    view.starred = favorite_find(track) >= 0;
    parent_path(track);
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

static uint32_t random_index(unsigned n)
{
    random_seed = random_seed*1664525u+1013904223u;
    return (uint32_t)(((uint64_t)random_seed*n)>>32);
}

static void skip(int step, bool automatic)
{
    if (!*track) return;
    close_scan(&queue);
    queue_mode = advance_mode(prefs.mode,automatic);
    if (queue_mode == 3) {
        start_track(track,track_index,false);
        return;
    }
    direction = step;
    if (album_count) {
        unsigned at=track_index-album_first;
        if (!queue_mode && (step>0 ? at+1>=album_count : !at)) return;
        unsigned next=album_first+(queue_mode==2 ? random_index(album_count) :
                                    cursor(at,album_count,step>0));
        char path[PATH_BYTES];
        if (!album_path(next,path) || !start_track(path,next,false))
            say(i18n_text(UI_BAD_TRACK));
        return;
    }
    if (fav_queue && favorite_count()) {
        unsigned n = favorite_count(), at = track_index;
        if (queue_mode == 2 && step > 0) at = (at + random_index(n>1 ? n-1 : 1))%n;
        fav_remaining = queue_mode ? n : step>0 ? n-at-1 : at;
        fav_next = cursor(at,n,step>0);
        if (!fav_remaining) say(i18n_text(UI_END_STARS));
        return;
    }
    earlier[0] = 0;
    wrapping = false;
    locating = true;
    random_count = 0;
    begin(&queue, queue_folder);
}

// Scan only a bounded number of directory entries per pass. Audio service
// and input keep running even when skipping to a distant page.
static void scan(Scan *s)
{
    if (s == &queue && fav_remaining) {
        // A missing microSD can invalidate a whole list. Yield between opens.
        if (start_track(favorite(fav_next),fav_next,false)) fav_remaining = 0;
        else if (--fav_remaining) fav_next = cursor(fav_next,favorite_count(),direction>0);
        return;
    }
    if (!s->open || (s==&browser && prefetched)) return;
    for (unsigned i = 0; i < BATCH; ++i) {
        bool end = !hal_dir_next(&s->dir, &entry);
        if (!end && (entry.hidden || entry.name[0] == '.' || entry.name[0] == ':' ||
                     length(entry.name) >= PATH_BYTES ||
                     (!entry.directory && !music(entry.name)))) continue;
        unsigned index = s->index++;
        if (s == &browser) {
            if (to_last && !end) {
                if (view.count==ROWS) {
                    memmove(view.rows,view.rows+1,(ROWS-1)*sizeof(Row));
                    --view.count;
                    view.first=++page;
                }
                view.selected = view.count;
            }
            if (end || index == page + ROWS) {
                if (end) close_scan(s);
                else {
                    ahead.folder=entry.directory;
                    copy(ahead.name,entry.name);
                    prefetched=true;
                }
                if (!view.count && page) { list(0); return; }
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
            if (!end && entry.directory) continue;
            if (!end && !strcmp(entry.name,base(track))) {
                locating = false;
                track_index = index;
                if (direction < 0 && *earlier) {
                    close_scan(s);
                    start_track(earlier,earlier_index,false);
                    return;
                }
                if (wrapping) { close_scan(s); start_track(track,index,false); return; }
                else continue;
            }
            if (!end && direction>0 && queue_mode == 2) {
                if (random_index(++random_count)==0 && path_join(earlier,queue_folder,entry.name))
                    earlier_index=index;
                continue;
            }
            unsigned action = end ? 3 : direction<0 ? 1 :
                locating && !wrapping ? 0 : queue_action(index, wrapping ? 0 : track_index, 1, 0);
            if (wrapping && !end) action = 2;
            if (action == 3) {
                close_scan(s);
                if (queue_mode == 2 && direction>0)
                    start_track(*earlier ? earlier : track,*earlier ? earlier_index : track_index,false);
                else if (direction<0 && queue_mode && *earlier) start_track(earlier, earlier_index, false);
                else if (direction>0 && queue_mode && !wrapping) {
                    wrapping = true;
                    begin(s,queue_folder);
                } else if (direction<0) say(i18n_text(UI_START_FOLDER));
                else say(i18n_text(UI_END_FOLDER));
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

static void catalogue(bool artists,unsigned at)
{
    view.screen=ALBUMS;
    view.artists=artists;
    view.selected=at;
    view.count=0;
    view.scanning=true;
    album_motion(0,hal_clock_milliseconds());
}

static void open_row(void)
{
    if (view.screen==ALBUMS) {
        const Album *a=album_info(0);
        char path[PATH_BYTES];
        if (!view.count || view.scanning || !a) return;
        if (view.artists) { catalogue(false,a->first); return; }
        close_scan(&queue);
        if (album_path(a->first,path) && start_track(path,a->first,true)) {
            album_first=a->first;
            album_count=a->count;
        } else say(i18n_text(UI_BAD_TRACK));
        return;
    }
    if (view.screen == BLUETOOTH) {
        bt_select(view.selected);
        return;
    }
    if (view.screen == SETTINGS) {
        settings_index = view.selected;
        settings(sections[settings_index]);
        return;
    }
    if (view.screen == LANGUAGE_MENU) {
        clear_scroll();
        hal_audio_service();
        if (load_language(view.selected)) {
            if (prefs.language!=view.selected) {
                prefs.language=view.selected;
                change();
            }
        } else {
            if (!load_language(prefs.language)) prefs.language=UI_EN;
            say(i18n_text(UI_BAD_LANGUAGE));
        }
        hal_audio_service();
        settings(SETTINGS);
        return;
    }
    if (view.screen == EQUALIZER && prefs.preset == CUSTOM) {
        view.eq_focus = view.eq_focus == EQ_BAND ? EQ_GAIN : EQ_BAND;
        return;
    }
    if (view.screen > SETTINGS) { settings(SETTINGS); return; }
    if (view.scanning || !view.count) return;
    if (view.screen == FAVORITES) {
        close_scan(&queue);
        start_track(favorite(fav_page+view.selected),fav_page+view.selected,true);
        return;
    }
    if (view.screen == SOURCES && view.selected >= 2) {
        if (view.selected == 2) favorites(fav_cursor);
        else if (view.selected==4) catalogue(false,0);
        else settings(SETTINGS);
        return;
    }
    Row *row = &view.rows[view.selected];
    if (row->folder) {
        if (depth == DEPTH) { say(i18n_text(UI_DEPTH)); return; }
        if (!depth) copy(folder, view.selected ? "/" : "/" VOLUME_INTERNAL_NAME);
        else if (!path_join(folder, folder, row->name)) { say(i18n_text(UI_PATH)); return; }
        parent[depth++] = page + view.selected;
        uint32_t h = hash_update(HASH_START,folder,length(folder));
        ++view.listing;
        list(places[h%16].hash == h ? places[h%16].at : 0);
    } else {
        char path[PATH_BYTES];
        if (!path_join(path, folder, row->name)) { say(i18n_text(UI_PATH)); return; }
        close_scan(&queue);
        if (start_track(path, page + view.selected, true)) copy(queue_folder, folder);
    }
}

static void back(void)
{
    if (view.screen == BLUETOOTH) bt_leave();
    if (view.screen == FILES) remember_cursor();
    if (view.screen == PLAYING) {
        view.screen = previous_screen;
        if (view.screen==ALBUMS) album_motion(0,hal_clock_milliseconds());
    }
    else if (view.screen==ALBUMS) { sources(); view.selected=4; }
    else if (view.screen == EQUALIZER && view.eq_focus != EQ_PRESET)
        view.eq_focus = view.eq_focus == EQ_GAIN ? EQ_BAND : EQ_PRESET;
    else if (view.screen > SETTINGS) settings(SETTINGS);
    else if (view.screen == SETTINGS || view.screen == FAVORITES) {
        unsigned index = view.screen == SETTINGS ? 3 : 2;
        sources();
        view.selected = index;
    }
    else if (depth == 1) {
        sources();
        view.selected = parent[0];
    } else if (depth > 1) {
        unsigned n = (unsigned)(base(folder) - folder);
        folder[n == 1 ? 1 : n-1] = 0;
        ++view.listing;
        list(parent[--depth]);
    } else if (*track) {
        previous_screen = view.screen;
        view.screen = PLAYING;
    }
    dirty = true;
}

static void blank(void)
{
#ifndef __arm__
    if (getenv("FERRITE_TRACE")) printf("display off at %u ms\n",hal_clock_milliseconds());
#endif
    view.volume_menu = false;
    hal_display_set_power(false);
    hal_audio_allow_slow_clock(true);
    dark = true;
}

uint32_t ferrite_screen_timeout(void) { return display_ms(prefs.timer); }

void app_wake(void)
{
    if (booting) restore();
    bt_wake();
    if (media_interrupted && view.track) read_media(track);
    media_interrupted=false;
    booting = halting = false;
    view.volume_menu = false;
    keys_reset();
    clear_scroll();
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
    album_close();
    if (view.screen==ALBUMS || (view.screen==PLAYING && previous_screen==ALBUMS))
        view.scanning=true;
    media_interrupted|=cancel_media();
    if (browser.open && view.screen==FILES) sources();
    else close_scan(&browser);
    close_scan(&queue);
    if (!restored) {
        hal_audio_pause();
        HalAudioStatus current = hal_audio_status();
        if (!current.format.sample_rate) current.format = view.sound.format;
        view.sound = current;
    }
    account(view.sound);
    counting = false;
    bt_suspend();
    checkpoint();
    if (view.track && view.sound.state == HAL_AUDIO_PAUSED) restored = true;
    armed = false;
}

static void power_down(void)
{
#ifndef __arm__
    if (getenv("FERRITE_TRACE")) printf("power down at %u ms\n", hal_clock_milliseconds());
#endif
    if (!halting) app_release_audio();
    halting = false;
    blank();
    if (hal_power_battery().usb_power) parked = true;
    else hal_power_off();
}

unsigned key_context(void)
{
    if (view.volume_menu) return 3;
    if (view.screen == PLAYING || (dark && view.track) || (booting && prefs.path[0])) return 2;
    return 0;
}

// A link can complete and reorder the list during the hold. Never forget
// a device that moved under the cursor after the initial press.
static uint8_t pressed_address[HAL_BLUETOOTH_ADDRESS_SIZE];
static bool pressed_saved;

void play_pressed(void)
{
    unsigned i=view.selected-2;
    pressed_saved=!dark && view.screen==BLUETOOTH && i<prefs.bt_count;
    if (pressed_saved) memcpy(pressed_address,prefs.paired[i].address,sizeof pressed_address);
}

void act(enum Command cmd)
{
    if (halting || usb_notice) return;
    if (booting) { booting = false; invalidate_panel(); restore(); }
    if (parked) { if (cmd==SHUTDOWN) app_wake(); return; }
    if (cmd != CLOSE_VOLUME) last_active = last_input = hal_clock_milliseconds();
    if (dark && (cmd == BACK || cmd == MAIN_MENU || cmd == OPEN || cmd == UP || cmd == DOWN)) {
        app_wake();
        if (cmd != MAIN_MENU) return;
    }
    if (cmd != CLOSE_VOLUME) view.since = last_input;
    dirty = true;
    view.notice = NULL;
#ifndef __arm__
    if (getenv("FERRITE_TRACE"))
        printf("cmd=%u dark=%u level=%u screen=%u index=%u mode=%u at=%u\n",cmd,dark,
               view.level,view.screen,view.selected,prefs.mode,view.sound.position_ms);
#endif
    switch (cmd) {
    case BLANK: if (dark) app_wake(); else blank(); break;
    case SHUTDOWN:
        if (!FERRITE_MOTION) { power_down(); break; }
        app_release_audio();
        hal_audio_allow_slow_clock(false);
        invalidate_panel();
        // Writing wakes the controller with PWM still off.
        draw_halt(0);
        if (dark) hal_display_set_power(true);
        dark = final_frame = false;
        halting = true;
        sequence_start = hal_clock_milliseconds();
        next_frame = sequence_start + 17;
        break;
    case BACK: back(); break;
    case MAIN_MENU: {
        enum Screen from = view.screen == PLAYING ? previous_screen : view.screen;
        if (from == FILES && !view.scanning && view.count) remember_cursor();
        if (view.screen == BLUETOOTH) bt_leave();
        if (view.screen == SOURCES) settings(SETTINGS);
        else sources();
        previous_screen = SOURCES;
        break;
    }
    case OPEN: open_row(); break;
    case MODE:
        if (!dark && view.screen==BLUETOOTH && view.selected>=2) {
            unsigned i=view.selected-2;
            if (pressed_saved && i<prefs.bt_count &&
                !memcmp(pressed_address,prefs.paired[i].address,sizeof pressed_address))
                say(i18n_text(bt_forget(view.selected) ? UI_BT_FORGOTTEN : UI_BAD_SAVE));
            break;
        }
        prefs.mode = cursor(prefs.mode,MODE_COUNT,1);
        change();
        say(i18n_text(UI_NORMAL+prefs.mode));
        break;
    case STAR: {
        if (!dark && view.screen==ALBUMS) { catalogue(!view.artists,0); break; }
        char path[PATH_BYTES];
        if (!dark && view.screen == FILES) {
            if (view.scanning || view.selected>=view.count || view.rows[view.selected].folder) {
                say(i18n_text(UI_CHOOSE));
                break;
            }
            if (!path_join(path,folder,view.rows[view.selected].name)) {
                say(i18n_text(UI_PATH));
                break;
            }
        } else if (!dark && view.screen == FAVORITES) {
            if (!view.count) { say(i18n_text(UI_CHOOSE)); break; }
            copy(path,favorite(fav_page+view.selected));
        } else copy(path,track);
        StringId result=favorite_toggle(path);
        say(i18n_text(result));
        if (result!=UI_ADDED && result!=UI_REMOVED) break;
        fav_remaining = 0;
        // A full page can change names while retaining the same count and offset.
        if (view.screen == FAVORITES) ++view.listing;
        int pos = favorite_find(track);
        view.starred = pos >= 0;
        if (fav_queue && pos<0) fav_queue = false;
        if (fav_queue) track_index = pos;
        if (view.screen == FAVORITES) favorites(fav_page+view.selected);
        if (view.screen == PLAYING && previous_screen == FAVORITES) {
            favorites(fav_page+view.selected);
            view.screen = PLAYING;
        }
        change();
        break;
    }
    case PAUSE:
        close_scan(&queue);
        bt_cancel_hold();
        if (restored) start_track(track,track_index,false);
        else if (view.sound.state == HAL_AUDIO_PLAYING) { hal_audio_pause(); change(); }
        else if (view.sound.state == HAL_AUDIO_PAUSED) { hal_audio_resume(); armed = true; }
        else if (*track) start_track(track, track_index, false);
        break;
    case VOLUME_MENU: view.volume_menu = true; break;
    case CLOSE_VOLUME: view.volume_menu = false; break;
    case LOUDER: case QUIETER:
        view.level = volume(view.level, cmd == LOUDER);
        hal_audio_set_volume(view.level);
        change();
        break;
    case NEXT: case PREVIOUS: skip(cmd == NEXT ? 1 : -1,false); break;
    case REWIND: case FORWARD:
        if (*track) {
            unsigned target = seek_target(view.sound.position_ms, cmd == FORWARD);
            if (media.duration && target >= media.duration) target = media.duration-1;
            if (restored || view.sound.state == HAL_AUDIO_STOPPED) {
                view.sound.position_ms = target;
                view.sound.state = HAL_AUDIO_PAUSED;
                restored = true;
            } else {
                account(hal_audio_status());
                counting = false;
                hal_audio_seek(target);
            }
            change();
        }
        break;
    case UP: case DOWN: {
        bool down = cmd == DOWN;
        if (view.screen == BRIGHTNESS) {
            int value = prefs.brightness + (down ? 1 : -1);
            if (value >= 1 && value <= 10) hal_display_set_brightness(prefs.brightness=value);
            change();
            break;
        }
        if (view.screen == ART_MODE || view.screen == DISPLAY_TIMER) {
            view.selected=cursor(view.selected,view.count,down);
            if (view.screen==ART_MODE) prefs.art=view.selected+1;
            else prefs.timer=(view.selected+TIMERS-1)%TIMERS;
            change();
            break;
        }
        if (view.screen == EQUALIZER && view.eq_focus == EQ_PRESET) {
            prefs.preset = cursor(prefs.preset,PRESET_COUNT,down);
            apply_eq();
            change();
            break;
        }
        if (view.screen == EQUALIZER && view.eq_focus == EQ_GAIN) {
            int value = prefs.eq[view.selected]+(down ? 1 : -1);
            if (value >= -12 && value <= 12) {
                prefs.eq[view.selected] = value;
                apply_eq();
                change();
            }
            break;
        }
        if (view.scanning || !view.count) break;
        if (view.screen==ALBUMS) {
            if (view.count>1) {
                album_motion(down ? 1 : -1,last_input);
                view.selected=cursor(view.selected,view.count,down);
                album_focus(view.selected);
            }
            break;
        }
        if (view.screen == FAVORITES) {
            favorites(cursor(fav_page+view.selected,favorite_count(),down));
            break;
        }
        switch (view.screen != FILES ? 1 :
                 page_action(view.selected, view.count, cmd == DOWN, page != 0, view.more)) {
        case 1:
            view.selected = cursor(view.selected, view.count, down);
            if (view.screen==SETTINGS || view.screen==BLUETOOTH) {
                if (view.selected<view.first) view.first=view.selected;
                if (view.selected>=view.first+ROWS) view.first=view.selected+1-ROWS;
            }
            break;
        case 2: list(page - 1); break;
        case 3:
            if (!prefetched) { list(page+ROWS); break; }
            memmove(view.rows,view.rows+1,(ROWS-1)*sizeof(Row));
            view.rows[ROWS-1]=ahead;
            view.first=++page;
            prefetched=view.more=false;
            view.scanning=true;
            dirty=false;
            break;
        case 4: list(0); break;
        case 5: list(UINT32_MAX); break;
        }
        break;
    }
    default: break;
    }
}

// Keep startup-only strings in the checked overlay. boot_record copies them
// while the overlay is mapped, before app_startup_return releases it.
#ifdef ECHO_STARTUP_SECTIONS
#define INIT_TEXT __attribute__((section(".startup.text.messages")))
#else
#define INIT_TEXT
#endif
#define INIT_LOG(label,n) do { static const char msg[] INIT_TEXT=label; boot_record(msg,n); } while (0)
static ECHO_STARTUP_CODE void init(void)
{
    hal_system_set_power_savings(HAL_SAVINGS_DEFAULT);
    INIT_LOG("pm: savings applied",UINT32_MAX);
    hal_system_set_usb_mode(HAL_USB_MODE_STORAGE);
    INIT_LOG("usb: storage default",UINT32_MAX);
    hal_system_set_usb_prompt(true);
    INIT_LOG("usb: host prompt enabled",UINT32_MAX);
    hal_system_set_dac_volume(prefs.dac_level_plus_one ? prefs.dac_level_plus_one-1 : 10);
    INIT_LOG("uac1: volume configured",UINT32_MAX);
    hal_display_set_brightness(prefs.brightness);
    INIT_LOG("pwm: brightness ",prefs.brightness);
    hal_audio_set_gain(HAL_AUDIO_GAIN_LOW);
    INIT_LOG("audio: gain low",UINT32_MAX);
    hal_audio_set_balance(12);
    INIT_LOG("audio: balance center",UINT32_MAX);
    hal_audio_set_output(HAL_AUDIO_OUTPUT_AUTO);
    INIT_LOG("audio: output auto",UINT32_MAX);
    hal_audio_set_volume(prefs.level);
    INIT_LOG("mixer: volume ",prefs.level);
    apply_eq();
    INIT_LOG("eq: preset ",prefs.preset);
}

ECHO_STARTUP_ENTRY const AppStartup APP_STARTUP = {.magic = APP_STARTUP_MAGIC, .start = init};
const AppStartup *app_startup_borrow(void) { return hal_system_load_startup(); }
void app_startup_return(void) { hal_system_release_startup(); }

void app_start(void)
{
    album_count=0;
    boot_record("cpu0: MHz ", hal_system_clock_mhz());
    boot_record("fb0: panel id ", hal_display_panel_id());
    close_scan(&browser);
    close_scan(&queue);
    state_load();
    boot_record("stars: entries ",favorite_count());
    media_interrupted=false;
    restored = counting = saving = fav_queue = false;
    random_seed = hal_clock_microseconds() ^ prefs.listened_s;
    const AppStartup *boot = app_startup_borrow();
    startup_failed = !boot || boot->magic != APP_STARTUP_MAGIC || !boot->start;
    BOOT_LOG(startup_failed ? "init: invalid overlay" : "init: overlay loaded");
    if (!startup_failed) boot->start();
    app_startup_return();
    BOOT_LOG("init: overlay released");
    bt_start();
    BOOT_LOG(prefs.bt_on ? "bt: power requested" : "bt: disabled");
    track[0] = 0;
    bool loaded = load_language(prefs.language);
    if (!loaded) prefs.language=UI_EN;
#ifndef __arm__
    if (getenv("FERRITE_TRACE")) printf("boot language=%s timeout=%u art=%u\n",
        language_codes[prefs.language],display_ms(prefs.timer),prefs.art);
#endif
    BOOT_LOG(loaded ? "i18n: pack loaded" : "i18n: fallback en");
    armed = false;
    view = (View){.level = prefs.level, .battery = hal_power_battery()};
    boot_record("battery: mV ",view.battery.millivolts);
    scope_frames = 0;
    jack = hal_audio_jack();
    boot_record("audio: jack ",jack);
    low_battery_init(&battery_guard);
    BOOT_LOG("pm: battery guard ready");
    sources();
    BOOT_LOG("ui: sources ready");
    if (startup_failed) say(i18n_text(UI_START_FAILED));
    else if (!loaded) say(i18n_text(UI_BAD_LANGUAGE));
    hal_input_drop_presses();
    BOOT_LOG("input: queue cleared");
    dark = true;
    app_wake();
    BOOT_LOG("fb0: backlight on");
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
    if (!halting && !usb_choosing()) keys_step(now);
    now = hal_clock_milliseconds();
    if ((booting || halting) && !usb_notice) {
        uint32_t age = now - sequence_start;
        unsigned action = motion_step(age, halting ? HALT_MS : BOOT_MS, !(halting && final_frame) && frame_due(now), 0);
        if (action == 1) {
            if (halting) draw_halt(age);
            else draw_boot(age);
        }
        if (action != 2) return;
        if (halting) {
            if (!final_frame) {
                draw_halt(HALT_MS);
                final_frame = true;
                next_frame = hal_clock_milliseconds()+17;
            } else if ((int32_t)(now-next_frame) >= 0) power_down();
            return;
        }
        booting = false;
        restore();
        invalidate_panel();
        dirty = true;
    }
    if (parked) {
        if (!hal_power_battery().usb_power) hal_power_off();
        return;
    }
    if (bt_step(now) && view.screen==BLUETOOTH) {
        view.count=bt_count();
        if (view.selected>=view.count) view.selected=view.count-1;
        if (view.first>view.selected) view.first=view.selected;
        if (view.first+ROWS>view.count) view.first=view.count>ROWS ? view.count-ROWS : 0;
        dirty=true;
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
    HalAudioStatus status = restored ? view.sound : hal_audio_status();
    if (!restored && prefs.bt_on) bt_route(&status,plugged,now);
    account(status);
    if (view.track && status.state == HAL_AUDIO_STOPPED && !status.format.sample_rate)
        status.format = view.sound.format;
#ifndef __arm__
    if ((status.token != view.sound.token || status.state != view.sound.state ||
         status.failed != view.sound.failed) && getenv("FERRITE_TRACE"))
        printf("audio token=%u state=%d rate=%u failed=%d\n", status.token,
               status.state, status.format.sample_rate, status.failed);
#endif
    if (status.state != view.sound.state) dirty = true;
    view.sound = status;
    unsigned end = playback_end(armed, status.state, status.failed, queue.open || fav_remaining);
    if (end) {
        armed = false;
        if (end == 2) say(i18n_text(UI_PLAY_FAILED));
        else skip(1,true);
    }
    now = hal_clock_milliseconds();
    if (saving && !counting && !queue.open && !fav_remaining &&
        now-changed_at >= 3000 && now-changed_at < 0x80000000u)
        checkpoint();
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
    if (status.state == HAL_AUDIO_PLAYING || queue.open || fav_remaining) last_active = now;
    if (usb_choosing()) return;
    unsigned idle = idle_action(now-last_input, now-last_active, view.battery.usb_power, ferrite_screen_timeout());
    if (idle == 2) { power_down(); return; }
    if (idle && !dark) blank();
    if (dark || usb_notice) { dirty = false; return; }
    if (view.screen==ALBUMS && !queue.open && !fav_remaining &&
#ifdef __arm__
        (!counting || hal_audio_stats().buffered_ms>=60) &&
#endif
        album_step(&view)) dirty=true;
    if (!dirty && !queue.open && !fav_remaining &&
        media_step(counting,view.screen==PLAYING && prefs.art==1 && !view.volume_menu &&
                            (!counting || status.position_ms))) {
        dirty=view.screen==PLAYING && !view.volume_menu;
        if (restored && media.duration && view.sound.position_ms>=media.duration)
            view.sound.position_ms=0;
        now=hal_clock_milliseconds();
    }
    unsigned tick = view.screen == FETCH ? now/1000 : view.screen == LISTENING ?
                    prefs.listened_s : status.position_ms/1000;
    if ((view.screen == PLAYING || view.screen == FETCH || view.screen == LISTENING) &&
        last_second != tick) dirty = true;
    if (FERRITE_MOTION && !dirty && !view.volume_menu && frame_due(now)) {
#ifdef __arm__
        uint32_t buffered = counting ? hal_audio_stats().buffered_ms : 100;
#else
        uint32_t buffered = 100;
#endif
        if (motion_step(0, 0, 1, buffered)) {
            if (list_moving() && !view.scanning) dirty=true;
            if (view.screen==ALBUMS && album_moving()) dirty=true;
            if (view.screen == PLAYING && counting && prefs.art==2) {
                draw_scope();
                uint32_t completed = hal_clock_milliseconds();
                if (!scope_frames || completed-scope_last > 250) {
                    scope_start = completed;
                    scope_frames = 1;
                } else if (completed-scope_start >= 1000) {
                    uint32_t span = completed-scope_start;
                    view.scope_fps = (scope_frames*1000 + span/2)/span;
                    scope_start = completed;
                    scope_frames = 1;
                } else ++scope_frames;
                scope_last = completed;
            }
            if (!dirty) draw_scroll(&view,now);
        }
    }
    if (dirty && !(view.screen==FILES && view.scanning && list_moving())) {
        last_second = tick;
        uint32_t start = hal_clock_microseconds();
        draw_view(&view);
        uint32_t elapsed = hal_clock_microseconds() - start;
        if (view.peak_us < elapsed) view.peak_us = elapsed;
        frame_stats_record(&stats, elapsed);
        dirty = false;
    }
}

void app_stop(void) { close_scan(&browser); app_release_audio(); }
void app_show_splash(void)
{
    sequence_start = next_frame = hal_clock_milliseconds();
    booting = FERRITE_MOTION;
    if (booting) {
        draw_boot(0);
        next_frame=sequence_start+17;
    }
    else { restore(); draw_view(&view); }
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
bool app_idle(void) { return (!browser.open || prefetched) && !queue.open && !fav_remaining && !dirty; }
bool app_charging(void) { return parked; }

// The storage overlay does not own the Ferrite journals.
const CardFile INTERFACE_CARD_FILES[1] = {{0}};
const uint32_t INTERFACE_CARD_FILE_COUNT = 0;
void app_request_rescan(void) { sources(); }
void app_request_rescan_if_music_changed(void) { sources(); restore(); }
struct ListenHistory *app_history_to_export(void) { return NULL; }
