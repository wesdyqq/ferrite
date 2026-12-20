#include "player.h"
#include "fonts/fonts.h"
#include "gfx/text.h"
#include "gfx/frame_diff.h"
#include "hal/display.h"

enum {
    STRIP = 10, INK = 0x1083, PAPER = 0xf79c, COPPER = 0xfd48,
    STEEL = 0xa535, RAIL = 0x3187
};
static Color pixels[320 * STRIP];
static FrameDiff diff;
static uint32_t rows[170];

void invalidate_panel(void)
{
    frame_diff_init(&diff, rows, 170);
}
static const Font *const small = &FONT_INTER_REGULAR_12;
static const Font *const bold = &FONT_INTER_SEMIBOLD_16;

static void box(Canvas *c, int x, int y, int w, int h, Color fill)
{
    canvas_fill_rect(c, (Rect){x, y, w, h}, fill);
}

static void label(Canvas *c, int x, int y, int end, const Font *font, Color color,
                  const char *s)
{
    if (y + 6 < c->bounds.y || y - 20 >= c->bounds.y + STRIP) return;
    Canvas clip = canvas_clipped(c, (Rect){x, 0, end - x, 170});
    text_draw(&clip, (TextStyle){font, color}, (Point){x, y}, s);
}

static void right(Canvas *c, int x, int y, Color color, const char *s)
{
    label(c, x - text_width(small, s), y, x + 1, small, color, s);
}

static char *number(char *p, unsigned value)
{
    if (value >= 10) p = number(p, value / 10);
    *p++ = '0' + value % 10;
    *p = 0;
    return p;
}

static void header(Canvas *c, const View *v)
{
    if (c->bounds.y > 30) return;
    const char *title = v->screen == SOURCES ? "Ferrite" :
                        v->screen == PLAYING ? "Сейчас играет" : v->folder;
    for (int i = 0; i < 3; ++i) box(c, 11 + i * 5, 9 + i * 3, 3, 14 - i * 3, COPPER);
    label(c, 33, 22, 251, bold, PAPER, title);
    if (v->battery.known) {
        char text[8];
        char *end = number(text, v->battery.percent);
        *end++ = '%';
        *end = 0;
        right(c, 309, 21, v->battery.charging ? COPPER : STEEL, text);
    }
    box(c, 10, 30, 300, 1, RAIL);
}

static void files(Canvas *c, const View *v)
{
    if (v->scanning || !v->count) {
        label(c, 12, 88, 309, bold, STEEL, v->scanning ? "Чтение…" : "Нет музыки");
        return;
    }
    for (unsigned i = 0; i < v->count; ++i) {
        int y = 35 + (int)i * 22;
        if (y >= c->bounds.y + STRIP || y + 22 <= c->bounds.y) continue;
        bool selected = i == v->selected;
        Color ink = selected ? INK : PAPER;
        if (selected) box(c, 7, y, 306, 22, COPPER);
        if (v->rows[i].folder) {
            box(c, 14, y+7, 12, 9, ink);
            box(c, 14, y+5, 6, 2, ink);
            label(c, 294, y+16, 310, bold, ink, "›");
        } else {
            box(c, 17, y+6, 3, 10, ink);
            box(c, 22, y+8, 3, 6, ink);
        }
        label(c, 34, y+16, 293, selected ? bold : &FONT_INTER_REGULAR_16, ink,
              v->rows[i].name);
    }
}

static void playing(Canvas *c, const View *v)
{
    const char *const codecs[] = {"", "FLAC", "MP3", "WAV", "ALAC", "AAC", "Opus", "QOA", "Vorbis"};
    HalAudioFormat f = v->sound.format;
    unsigned sec = v->sound.position_ms / 1000;
    char text[24];
    char *end = number(text, sec / 60);
    *end++ = ':';
    *end++ = '0' + sec / 10 % 6;
    number(end, sec % 10);
    label(c, 11, 55, 190, bold, COPPER, v->sound.state == HAL_AUDIO_PLAYING ?
          "Воспроизведение" : v->sound.state == HAL_AUDIO_PAUSED ? "Пауза" : "Стоп");
    right(c, 309, 55, PAPER, text);
    label(c, 11, 82, 309, bold, PAPER, v->track);
    if ((unsigned)f.codec < sizeof codecs / sizeof *codecs && f.sample_rate) {
        label(c, 11, 103, 85, small, STEEL, codecs[f.codec]);
        end = number(text, f.sample_rate);
        *end++ = ' '; *end++ = 'H'; *end++ = 'z'; *end = 0;
        label(c, 90, 103, 232, small, STEEL, text);
    }
    for (unsigned i = 0; i < 50; ++i)
        box(c, 11 + 5*i, 120, 3, i % 5 == 0 ? 13 : 9, i < v->level ? COPPER : RAIL);
    number(text, v->level);
    right(c, 309, 131, PAPER, text);
}

static void render(const View *v, const char *title, const char *message)
{
    for (int y = 0; y < 170; y += STRIP) {
        Canvas c = canvas_make(pixels, (Rect){0, y, 320, STRIP});
        canvas_clear(&c, INK);
        if (!v) {
            label(&c, 12, 67, 309, bold, COPPER, title);
            label(&c, 12, 98, 309, small, PAPER, message);
        } else {
            header(&c, v);
            if (v->screen == PLAYING) playing(&c, v);
            else files(&c, v);
            const char *hint = v->notice ? v->notice :
                v->screen == PLAYING ? "± громкость    Удержание ± трек" :
                v->track ? "Меню: к треку" : "Выбор: Play    Назад: Back";
            label(&c, 11, 163, 310, small, v->notice ? COPPER : STEEL, hint);
        }
        if (v) hal_audio_service();
        Rect changed;
        if (frame_diff_changed(&diff, c.bounds, pixels, &changed))
            hal_display_write(0, changed.y, 320, changed.height, pixels + 320 * (changed.y - y));
    }
    hal_display_present();
}

void draw_view(const View *v) { render(v, NULL, NULL); }
void draw_message(const char *title, const char *message)
{
    invalidate_panel();
    render(NULL, title, message);
}
