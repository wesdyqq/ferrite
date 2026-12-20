#pragma once

#include "app/app.h"
#include "hal/audio.h"
#include "hal/power.h"

enum { ROWS = 5, PATH_BYTES = 256 };
enum Screen { SOURCES, FILES, PLAYING };
enum Command {
    NONE, BLANK, SHUTDOWN, BACK, SWITCH, OPEN, PAUSE, RESERVED,
    LOUDER, QUIETER, NEXT, PREVIOUS, REWIND, FORWARD, UP, DOWN
};

// Scalar ABI shared by the ARM and simulator builds of player.rt.
uint32_t command(uint32_t screen, uint32_t key, uint32_t held);
uint32_t volume(uint32_t level, uint32_t up);
uint32_t cursor(uint32_t index, uint32_t count, uint32_t down);
uint32_t seek_target(uint32_t position, uint32_t forward);
uint32_t idle_action(uint32_t since_key, uint32_t inactive, uint32_t usb);
uint32_t long_press(uint32_t key, uint32_t elapsed);
uint32_t page_action(uint32_t index, uint32_t count, uint32_t down, uint32_t before, uint32_t after);
uint32_t queue_action(uint32_t index, uint32_t current, uint32_t forward, uint32_t directory);
uint32_t playback_end(uint32_t armed, uint32_t state, uint32_t failed, uint32_t pending);

typedef struct Row {
    bool folder;
    char name[PATH_BYTES];
} Row;

typedef struct View {
    enum Screen screen;
    Row rows[ROWS];
    unsigned count, selected, level;
    bool scanning, more;
    const char *folder, *track, *notice;
    HalAudioStatus sound;
    HalBattery battery;
} View;

void draw_view(const View *view);
void invalidate_panel(void);
void draw_message(const char *title, const char *message);
