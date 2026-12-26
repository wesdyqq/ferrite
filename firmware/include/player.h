#pragma once

#include "app/app.h"
#include "core/i18n.h"
#include "hal/audio.h"
#include "hal/bluetooth.h"
#include "hal/power.h"

enum { ROWS = 5, PATH_BYTES = 256 };
enum Screen { SOURCES, FILES, PLAYING, FAVORITES, SETTINGS, EQUALIZER, BRIGHTNESS, ART_MODE, FETCH, LISTENING, LANGUAGE_MENU, DISPLAY_TIMER, BLUETOOTH, USB_PICKER, ALBUMS };
enum { TIMERS=5 };
enum { UI_RU, UI_EN, UI_DE, UI_JA, UI_ES, UI_LANGS };
extern const char *const language_names[UI_LANGS];
extern const char *const language_codes[UI_LANGS];
bool load_language(unsigned id);
const uint16_t *language_glyph(unsigned cp);
const uint16_t *language_atlas(size_t *count);
enum Command {
    NONE, BLANK, SHUTDOWN, BACK, MAIN_MENU, OPEN, PAUSE, VOLUME_MENU,
    LOUDER, QUIETER, NEXT, PREVIOUS, REWIND, FORWARD, UP, DOWN, MODE, STAR, CLOSE_VOLUME
};
enum { BANDS = 5, MODE_COUNT = 4, FAVORITE_LIMIT = 128, BT_SAVED = 4 };
enum Preset { CUSTOM, FLAT, POP, BASS, JAZZ, CLASSICAL, PRESET_COUNT };
enum EqFocus { EQ_PRESET, EQ_BAND, EQ_GAIN };
typedef struct Preferences {
    uint32_t position, bytes, listened_s, remainder_ms;
    HalAudioFormat format;
    char path[PATH_BYTES];
    int8_t eq[BANDS];
    uint8_t level, brightness, mode, art, fav_queue;
    // First zero-filled byte of the old journal's pad: 0.3.0 means CUSTOM.
    _Alignas(4) uint8_t preset;
    uint8_t language; // 0.3.x reserved byte, zero selects Russian
    uint8_t timer;    // 0.3.x reserved byte, zero selects 30 seconds
    // Extension in the zero-filled tail of the same 512-byte A/B record.
    _Alignas(4) uint8_t bt_on;
    uint8_t bt_count, dac_level_plus_one;
    HalBluetoothDevice paired[BT_SAVED];
} Preferences;
extern Preferences prefs;
extern const uint16_t frequencies[BANDS];
const int8_t *eq_gains(void);
void state_load(void);
bool state_save(void);
void apply_eq(void);
int favorite_find(const char *path);
unsigned favorite_count(void);
const char *favorite(unsigned i);
StringId favorite_toggle(const char *path);
void keys_reset(void);
void keys_step(uint32_t now);
void play_pressed(void);
unsigned key_context(void);
void act(enum Command cmd);
uint32_t repeat_ms(uint32_t context, uint32_t elapsed);
uint32_t tap_action(uint32_t same, uint32_t gap);
uint32_t expire_key(uint32_t pending, uint32_t overlay, uint32_t busy, uint32_t elapsed);
uint32_t advance_mode(uint32_t mode, uint32_t automatic);

// Scalar ABI shared by the ARM and simulator builds of player.rt.
uint32_t command(uint32_t screen, uint32_t key, uint32_t held);
uint32_t volume(uint32_t level, uint32_t up);
uint32_t cursor(uint32_t index, uint32_t count, uint32_t down);
uint32_t seek_target(uint32_t position, uint32_t forward);
uint32_t idle_action(uint32_t since_key, uint32_t inactive, uint32_t usb, uint32_t timeout);
uint32_t display_ms(uint32_t timer);
uint32_t long_press(uint32_t key, uint32_t elapsed);
uint32_t page_action(uint32_t index, uint32_t count, uint32_t down, uint32_t before, uint32_t after);
uint32_t queue_action(uint32_t index, uint32_t current, uint32_t forward, uint32_t directory);
uint32_t playback_end(uint32_t armed, uint32_t state, uint32_t failed, uint32_t pending);
uint32_t motion_step(uint32_t age, uint32_t duration, uint32_t due, uint32_t buffered);

typedef struct Row {
    bool folder;
    char name[PATH_BYTES];
} Row;

typedef struct View {
    enum Screen screen;
    Row rows[ROWS];
    unsigned count, selected, level;
    bool scanning, more, volume_menu, starred, artists;
    enum EqFocus eq_focus;
    uint32_t since, card_mib, internal_mib, scope_fps, peak_us;
    const char *folder, *track, *notice;
    HalAudioStatus sound;
    HalBattery battery;
    unsigned first, listing;
} View;

typedef struct {
    char title[80],artist[64];
    uint32_t count,first,cover;
} Album;
const Album *album_info(int relative);
const uint16_t *album_pixels(int relative);
bool album_step(View *v);
unsigned album_total(bool tracks);
void album_background(void);
bool media_busy(void);
void album_close(void);
void album_refresh(void);
void album_abort(void);
bool music(const char *name);
unsigned album_progress(void);
bool album_error(void);
void album_focus(unsigned index);
bool album_path(unsigned index,char *path);
void album_motion(int direction,uint32_t now);
bool album_moving(void);

enum { ART = 112, BOOT_MS = 800, HALT_MS = 420, WAVE_WIDTH = 320, WAVE_SAMPLES = 512 };
typedef struct Media {
    char title[PATH_BYTES], artist[PATH_BYTES], album[PATH_BYTES];
    uint32_t duration, bytes;
    uint16_t color;
    bool cover;
    _Alignas(4) uint16_t art[ART * ART];
} Media;
extern Media media;
void read_media(const char *path);
bool cancel_media(void);
bool media_step(bool playing,bool visible);
// The two channels become the real and imaginary inputs of one transform.
typedef struct WaveSample { int16_t l,r; } WaveSample;
void sample_pcm(WaveSample *samples, unsigned rate);
extern int16_t wave[WAVE_WIDTH];
void advance_wave(WaveSample *samples, uint32_t now);
void draw_view(const View *view);
bool list_moving(void);
void draw_scope(void);
void draw_scroll(const View *view, uint32_t now);
void clear_scroll(void);
void boot_record(const char *event, uint32_t value);
#define BOOT_LOG(event) boot_record(event,UINT32_MAX)
void draw_boot(uint32_t age);
void draw_halt(uint32_t age);
void reset_scope(void);
void invalidate_panel(void);
void draw_message(const char *title, const char *message);
void draw_usb(unsigned selected);
bool usb_choosing(void);
void bt_start(void);
void bt_suspend(void);
void bt_wake(void);
void bt_leave(void);
void bt_select(unsigned index);
bool bt_forget(unsigned index);
bool bt_step(uint32_t now);
void bt_route(HalAudioStatus *sound,HalAudioJack jack,uint32_t now);
void bt_cancel_hold(void);
unsigned bt_count(void);
const char *bt_row(unsigned index);
const char *bt_hint(unsigned index);
bool bt_linked(unsigned index);
void settings_changed(void);
