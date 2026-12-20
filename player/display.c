#include "player.h"
#include "core/utf8.h"
#include "fonts/fonts.h"
#include "gfx/frame_diff.h"
#include "gfx/text.h"
#include "hal/display.h"
#include "hal/clock.h"
#include "hal/system.h"
#include "mono.inc"

enum {
    STRIP = 10, BLACK = 0, WHITE = 0xffff, LINE = 0x2945,
    GREEN = 0x57f4, AMBER = 0xfe48, RED = 0xfa49, AX = 10, AY = 28
};
static Color pixels[320 * STRIP];
static FrameDiff diff;
static uint32_t rows[170];
static const uint8_t bayer[4][4] = {
    {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}
};

void invalidate_panel(void) { frame_diff_init(&diff, rows, 170); }

static void box(Canvas *c, int x, int y, int w, int h, Color fill)
{
    canvas_fill_rect(c, (Rect){x, y, w, h}, fill);
}

static int glyph(unsigned cp)
{
    if (cp >= 32 && cp <= 126) return cp-32;
    if (cp >= 0x410 && cp <= 0x44f) return 95+cp-0x410;
    switch (cp) {
    case 0x401: return 159;
    case 0x451: return 160;
    case 0x2026: return 161;
    case 0xb1: return 162;
    case 0x2013: case 0x2014: return 163;
    default: return -1;
    }
}

static void text(Canvas *c, int x, int y, int end, int w, Color color, const char *s)
{
    int h = w*2, top = c->bounds.y;
    if (top >= y+h || top+STRIP <= y) return;
    const uint16_t *font = w == 8 ? mono8 : w == 10 ? mono10 : mono12;
    while (*s && x+w <= end) {
        const char *start = s;
        unsigned cp = utf8_next(&s);
        int index = glyph(cp);
        if (*s && x+2*w > end) { index = 161; s = ""; }
        if (index < 0 && cp >= 128 && x+16 <= end) {
            // Keep the engine's international glyph packs for non-atlas tags.
            char single[5] = {0};
            for (int i = 0; i < 4 && start+i < s; ++i) single[i] = start[i];
            text_draw(c, (TextStyle){&FONT_INTER_REGULAR_16, color},
                      (Point){x, y+h/2+6}, single);
            x += 2*w;
            continue;
        }
        if (index < 0) index = '?'-32;
        for (int yy = y > top ? y : top; yy < y+h && yy < top+STRIP; ++yy) {
            unsigned bits = font[index*h+yy-y];
            Color *p = pixels+(yy-top)*320+x;
            while (bits) {
                p[__builtin_ctz(bits)] = color;
                bits &= bits-1;
            }
        }
        x += w;
    }
}

static char *number(char *p, unsigned value)
{
    if (value >= 10) p = number(p, value / 10);
    *p++ = '0' + value % 10;
    *p = 0;
    return p;
}

static void right(Canvas *c, int x, int y, Color color, const char *s)
{
    int width = 0;
    for (const char *p = s; *p; ++p) width += 8;
    text(c, x-width, y, x, 8, color, s);
}

static void battery(Canvas *c, const View *v)
{
    if (c->bounds.y >= 28) return;
    Color color = v->battery.charging ? GREEN : v->battery.known && v->battery.percent < 16 ? RED : WHITE;
    char pct[8] = "--";
    if (v->battery.known) {
        char *end = number(pct, v->battery.percent);
        *end++ = '%';
        *end = 0;
    }
    right(c, 281, 6, color, pct);
    box(c, 287, 9, 21, 1, color);
    box(c, 287, 18, 21, 1, color);
    box(c, 287, 10, 1, 8, color);
    box(c, 307, 10, 1, 8, color);
    box(c, 309, 12, 2, 4, color);
    if (v->battery.known) box(c, 289, 11, v->battery.percent*17/100, 6, color);
}

static void icon(Canvas *c, int x, int y, unsigned kind, Color ink, Color ground)
{
    if (kind == 0) {
        for (int k = 2; k <= 11; k += 3) {
            box(c, x+k, y, 1, 14, ink);
            box(c, x, y+k, 14, 1, ink);
        }
        box(c, x+2, y+2, 10, 10, ink);
        box(c, x+4, y+4, 6, 6, ground);
    } else if (kind == 1) {
        box(c, x+1, y+4, 12, 10, ink);
        box(c, x+5, y, 8, 5, ink);
        for (int k = 0; k < 4; ++k) box(c, x+5-k, y+k, 1, 1, ink);
        for (int k = 6; k < 13; k += 2) box(c, x+k, y+1, 1, 4, ground);
    } else if (kind == 2) {
        box(c, x, y+2, 6, 3, ink);
        box(c, x, y+4, 15, 9, ink);
        box(c, x+1, y+5, 13, 7, ground);
    } else {
        box(c, x+4, y+2, 9, 2, ink);
        box(c, x+4, y+3, 2, 9, ink);
        box(c, x+11, y+3, 2, 8, ink);
        box(c, x+1, y+10, 5, 3, ink);
        box(c, x+8, y+9, 5, 3, ink);
    }
}

static void files(Canvas *c, const View *v)
{
    bool root = v->screen == SOURCES;
    text(c, 10, 2, 242, 12, WHITE, root ? "Ferrite" : v->folder);
    if (root) box(c, 97, 21, 11, 2, WHITE);
    box(c, 10, 29, 300, 1, LINE);
    if (!v->count || v->scanning)
        text(c, 10, 78, 310, 10, WHITE, v->scanning ? "Чтение…" : "Нет музыки");
    else for (unsigned i = 0; i < v->count; ++i) {
        int height = root ? 39 : 22;
        int y = (root ? 48 : 33) + (int)i*height;
        if (y >= c->bounds.y+STRIP || y+height <= c->bounds.y) continue;
        bool selected = i == v->selected;
        Color ink = selected ? BLACK : WHITE, bg = selected ? WHITE : BLACK;
        if (selected) box(c, 8, y, 304, height, WHITE);
        icon(c, 16, y+height/2-7, root ? i : v->rows[i].folder ? 2 : 3, ink, bg);
        text(c, 40, y+height/2-10, 291, 10, ink, v->rows[i].name);
        if (v->rows[i].folder) text(c, 295, y+height/2-10, 306, 10, ink, ">");
    }
    box(c, 10, 146, 300, 1, LINE);
    text(c, 10, 150, 312, 8, v->notice ? AMBER : WHITE,
         v->notice ? v->notice : v->track ? "Меню: к треку" : "± выбор    Play открыть    Back назад");
}

// A 112x112 oscilloscope, stored in the unused cover buffer. Each ridge
// is a different slice of the stereo mix. No synthetic signal on silence.
static int8_t traces[14][ART];
static unsigned head;

void reset_scope(void)
{
    head = 0;
    for (int i = 0; i < 14; ++i)
        for (int x = 0; x < ART; ++x) traces[i][x] = 0;
}

static void trace(void)
{
    head = (head+1) % 14;
    sample_pcm(traces[head]);
    for (int i = 0; i < ART*ART; ++i) media.art[i] = 0;
    for (int k = 0; k < 14; ++k) {
        int last = -1;
        int8_t *wave = traces[(head+1+k) % 14];
        for (int x = 0; x < ART; ++x) {
            int dx = x-56;
            int envelope = 56 - (dx < 0 ? -dx : dx);
            int amp = wave[x];
            int signal = amp*34 / (36 + (amp < 0 ? -amp : amp));
            int y = 24+5*k - ((signal + (k-7)*2)*envelope >> 6);
            if (last == -1) last = y;
            int first = last < y ? last : y;
            int end = last < y ? y : last;
            for (int j = first; j <= end; ++j) media.art[j*ART+x] = WHITE;
            for (int j = 1; j <= 4; ++j)
                media.art[(end+j)*ART+x] = bayer[(end+j)&3][x&3] < 9-2*j ? WHITE : BLACK;
            last = y;
        }
    }
}

void draw_scope(void)
{
    trace();
    for (int y = 0; y < ART; y += 8) {
        hal_audio_service();
        hal_display_write(AX, AY+y, ART, 8, media.art+y*ART);
    }
    // Direct window updates invalidate only intersecting strip hashes.
    for (int y = AY; y < AY+ART; ++y) rows[y] = 0;
    hal_display_present();
}

static char *clock_text(char *dst, unsigned ms)
{
    unsigned sec = ms / 1000;
    char *end = number(dst, sec / 60);
    *end++ = ':';
    *end++ = '0'+sec/10%6;
    return number(end, sec%10);
}

static void playing(Canvas *c, const View *v)
{
    static const char *const codecs[] = {"", "FLAC", "MP3", "WAV", "ALAC", "AAC", "Opus", "QOA", "Vorbis"};
    HalAudioFormat f = v->sound.format;
    bool play = v->sound.state == HAL_AUDIO_PLAYING, pause = v->sound.state == HAL_AUDIO_PAUSED;
    if (c->bounds.y < 24) {
        if (play) {
            for (int i = 0; i < 9; ++i) box(c, 11+i, 8+i*2/3, 1, 12-2*(i*2/3), GREEN);
        } else if (pause) {
            box(c, 11, 8, 3, 12, AMBER);
            box(c, 17, 8, 3, 12, AMBER);
        } else box(c, 11, 9, 10, 10, WHITE);
        text(c, 29, 6, 200, 8, WHITE, play ? "Воспроизведение" : pause ? "Пауза" : "Стоп");
    }
    for (int y = c->bounds.y; y < c->bounds.y+STRIP; ++y) {
        if (y < AY || y >= AY+ART) continue;
        Color *p = pixels+(y-c->bounds.y)*320+AX;
        for (int x = 0; x < ART; ++x) p[x] = media.art[(y-AY)*ART+x];
    }
    const char *title = *media.title ? media.title : v->track;
    if (c->bounds.y < 84) {
        const char *split = title;
        int n = 0;
        for (; *split && n < 17; ++n) utf8_next(&split);
        if (n <= 15) text(c, 134, 32, 314, 12, WHITE, title);
        else {
            char first[69];
            unsigned len = (unsigned)(split-title);
            for (unsigned j = 0; j < len; ++j) first[j] = title[j];
            first[len] = 0;
            text(c, 134, 26, 314, 10, WHITE, first);
            text(c, 134, 45, 314, 10, WHITE, split);
        }
        if (*media.artist || *media.title)
            text(c, 134, n <= 15 ? 59 : 65, 312, 8, WHITE, *media.artist ? media.artist : v->track);
    }
    if (f.sample_rate && (unsigned)f.codec < sizeof codecs / sizeof *codecs) {
        char fmt[18];
        char *end = number(fmt, f.sample_rate);
        *end++ = ' '; *end++ = 'H'; *end++ = 'z'; *end = 0;
        text(c, 134, 84, 191, 8, WHITE, codecs[f.codec]);
        right(c, 310, 84, WHITE, fmt);
    }
    char volume_text[8];
    number(volume_text, v->level);
    text(c, 134, 113, 160, 8, WHITE, "VOL");
    for (int i = 0; i < 50; ++i)
        box(c, 168+2*i, 116, 1, 10, i < (int)v->level ? WHITE : 0x632c);
    right(c, 310, 113, WHITE, volume_text);
    box(c, 10, 146, 300, 1, LINE);
    if (v->notice) text(c, 10, 150, 312, 8, AMBER, v->notice);
    else {
        char elapsed[16], duration[16];
        clock_text(elapsed, v->sound.position_ms);
        text(c, 10, 150, 95, 8, WHITE, elapsed);
        if (media.duration) {
            clock_text(duration, media.duration);
            right(c, 310, 150, WHITE, duration);
            uint32_t pos = v->sound.position_ms < media.duration ? v->sound.position_ms : media.duration;
            box(c, 10, 145, (uint64_t)pos*300/media.duration, 2, WHITE);
        } else right(c, 310, 150, WHITE, "± громкость");
    }
}

static void flush(Canvas *c)
{
    Rect changed;
    if (frame_diff_changed(&diff, c->bounds, pixels, &changed))
        hal_display_write(0, changed.y, 320, changed.height, pixels+320*(changed.y-c->bounds.y));
}

void draw_slice(const View *v, int from, int to)
{
    bool track = v->screen == PLAYING;
    if (from == 0 && track && !media.cover && v->sound.state == HAL_AUDIO_PLAYING) trace();
    for (int y = from; y < to; y += STRIP) {
        Canvas c = canvas_make(pixels, (Rect){0, y, 320, STRIP});
        canvas_clear(&c, track && media.cover ? media.color : BLACK);
        battery(&c, v);
        if (track) playing(&c, v);
        else files(&c, v);
        hal_audio_service();
        flush(&c);
    }
    hal_display_present();
}

void draw_view(const View *v) { draw_slice(v, 0, 170); }

void draw_message(const char *title, const char *message)
{
    invalidate_panel();
    for (int y = 0; y < 170; y += STRIP) {
        Canvas c = canvas_make(pixels, (Rect){0, y, 320, STRIP});
        canvas_clear(&c, BLACK);
        text(&c, 10, 51, 310, 12, WHITE, title);
        box(&c, 10, 82, 300, 1, LINE);
        text(&c, 10, 92, 310, 8, WHITE, message);
        flush(&c);
    }
    hal_display_present();
}

// On cold start there is no artwork yet. Reuse its memory for a quadrant
// of the distance field, built by walking the integer circle boundaries.
static void distances(uint8_t *field)
{
    for (int y = 0; y < 85; ++y) {
        int r = y;
        for (int x = 0; x < 160; ++x) {
            if ((r+1)*(r+1) <= x*x+y*y) ++r;
            field[y*160+x] = r;
        }
    }
}

static char boot_log[4][32];

void boot_record(unsigned step, uint32_t value)
{
    char *p = boot_log[step];
    *p++ = '[';
    p = number(p, hal_clock_milliseconds());
    *p++ = ']';
    *p++ = ' ';
    const char *label = step == 0 ? "cpu " : step == 1 ? "lcd " :
                        step == 2 ? (value ? "startup ok" : "startup failed") :
                        value ? "i18n ru" : "i18n fallback";
    while (*label) *p++ = *label++;
    if (!step) {
        p = number(p, value);
        *p++ = 'M'; *p++ = 'H'; *p++ = 'z';
    } else if (step == 1) {
        *p++ = '0'; *p++ = 'x';
        for (int shift = 24; shift >= 0; shift -= 4)
            *p++ = "0123456789ABCDEF"[(value >> shift)&15];
    }
    *p = 0;
}

void draw_boot(uint32_t age)
{
    uint8_t *field = (uint8_t *)media.art;
    if (!age) distances(field);
    uint8_t light[184] = {0};
    int front = 18+age*230/BOOT_MS;
    for (int i = 0; i < 4; ++i) {
        int radius = front-i*37;
        for (int k = 0; k < 25; ++k)
            if (radius-k >= 0 && radius-k < 184) light[radius-k] = k < 2 ? 16 : 1+(24-k)*(24-k)/35;
    }
    for (int y = 0; y < 170; y += STRIP) {
        Canvas c = canvas_make(pixels, (Rect){0, y, 320, STRIP});
        for (int j = y; j < y+STRIP; ++j) {
            uint8_t *row = field+(j < 85 ? 84-j : j-85)*160;
            Color *dst = pixels+(j-y)*320;
            for (int x = 0; x < 160; ++x) {
                unsigned value = light[row[x]];
                dst[160+x] = value > bayer[j&3][x&3] ? WHITE : BLACK;
                dst[159-x] = value > bayer[j&3][3-(x&3)] ? WHITE : BLACK;
            }
        }
        box(&c, 6, 6, 96, 26, BLACK);
        text(&c, 10, 7, 103, 12, WHITE, "Ferrite");
        for (unsigned i = 0; i < 4 && age >= i*100; ++i) {
            int line = 94+17*i, width = 8;
            for (const char *s = boot_log[i]; *s; ++s) width += 8;
            box(&c, 6, line, width, 16, BLACK);
            text(&c, 10, line, 310, 8, WHITE, boot_log[i]);
        }
        flush(&c);
    }
    hal_display_present();
}

void draw_halt(uint32_t age)
{
    int span = 150-(int)age*150/HALT_MS;
    for (int y = 0; y < 170; y += STRIP) {
        Canvas c = canvas_make(pixels, (Rect){0, y, 320, STRIP});
        canvas_clear(&c, BLACK);
        box(&c, 160-span, 95, span*2, 1, WHITE);
        if (span > 42) text(&c, 160-span, 68, 160+span, 10, WHITE, "> halt");
        box(&c, span > 42 ? 225-span : 155, 70, 9, 16, WHITE);
        flush(&c);
    }
    hal_display_present();
}
