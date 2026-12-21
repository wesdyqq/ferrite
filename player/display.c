#include "player.h"
#include "core/utf8.h"
#include "core/resident.h"
#include "fonts/fonts.h"
#include "gfx/frame_diff.h"
#include "gfx/text.h"
#include "hal/display.h"
#include "hal/clock.h"
#include "hal/system.h"
#include "mono.inc"
#include <string.h>

enum {
    STRIP = 10, BLACK = 0, WHITE = 0xffff, LINE = 0x2945,
    GREEN = 0x57f4, AMBER = 0xfe48, RED = 0xfa49, AX = 10, AY = 28
};
// Share one transfer buffer between 40-row batches, marquees and the
// complete waveform. Retain one subpixel height per column on pause.
enum { BATCH_ROWS = 40, WAVE_TOP = 25, WAVE_H = 38 };
// HIGH_RAM is shared with the USB overlay. While it owns that window the
// board calls only draw_message(), which has an independent strip below.
static Color stage[320 * BATCH_ROWS]
#ifdef __arm__
    __attribute__((section(".high_ram.lcd")))
#endif
    ;
_Static_assert(WAVE_WIDTH == 320 && BATCH_ROWS >= WAVE_H && BATCH_ROWS >= 30, "LCD scratch");
static Color *pixels;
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
    default: break;
    }
    static const uint8_t latin[]={196,214,220,223,228,246,252,193,201,205,211,218,209,225,233,237,243,250,241};
    if (cp<256) for (unsigned i=0;i<sizeof latin;++i)
        if (latin[i]==cp) return 164+i;
    return -1;
}

static int scroll_x;
static bool scrolling;
static void text(Canvas *c, int x, int y, int end, int w, Color color, const char *s)
{
    // board_resident_load zeroes the table if the eMMC read fails.
    if (w==12 && !*(const volatile uint8_t *)&mono12[sizeof mono12-1]) w=10;
    int h = w*2, top = c->bounds.y;
    if (top >= y+h || top+STRIP <= y) return;
    const uint8_t *font = w == 8 ? mono8 : w == 10 ? mono10 : mono12;
    int left = x;
    x -= scroll_x;
    while (*s && x < end) {
        const char *start = s;
        unsigned cp = utf8_next(&s);
        int index = glyph(cp);
        int advance=index<0 ? 16 : w;
        if (!scrolling && x+advance+(*s ? w : 0)>end) {
            index=161;
            advance=w;
            s="";
        }
        if (x+advance<=left) { x+=advance; continue; }
        const uint16_t *jp=index<0 ? language_glyph(cp) : NULL;
        if (index < 0 && cp >= 128 && !jp) {
            // Keep the engine's international glyph packs for non-atlas tags.
            char single[5] = {0};
            for (int i = 0; i < 4 && start+i < s; ++i) single[i] = start[i];
            Canvas clipped = canvas_clipped(c, (Rect){left,y,end-left,h});
            text_draw(&clipped, (TextStyle){&FONT_INTER_REGULAR_16, color},
                      (Point){x, y+h/2+6}, single);
            x += advance;
            continue;
        }
        if (index < 0) index = '?'-32;
        int inset=jp ? (h-16)/2 : 0;
        for (int yy = y > top ? y : top; yy < y+h && yy < top+STRIP; ++yy) {
            if (jp && (yy<y+inset || yy>=y+inset+16)) continue;
            unsigned bits;
            if (jp) bits=jp[yy-y-inset];
            else {
                unsigned bit=(index*h+yy-y)*w;
                const uint8_t *p=font+(bit>>3);
                bits=((p[0] | p[1]<<8) >> (bit&7)) & ((1u<<w)-1);
            }
            Color *p = pixels+(yy-top)*320;
            while (bits) {
                int px = x+__builtin_ctz(bits);
                if (px >= left && px < end) p[px] = color;
                bits &= bits-1;
            }
        }
        x += advance;
    }
}

typedef struct Scroll {
    const char *s;
    int x,y,w,end,travel,offset;
    Color ink,bg;
} Scroll;
static Scroll lines[4];
static unsigned line_count;
static uint32_t render_age;
void clear_scroll(void) { line_count = 0; }

// 24 px/s with a half-second quadratic ramp at each edge, and a
// reading pause at both ends. Drive position by time, not frame count.
static int offset_at(int distance, uint32_t age)
{
    unsigned ramp = distance < 12 ? distance*40 : 500;
    unsigned duration = distance*1000/24+ramp;
    unsigned half = duration+1250;
    unsigned t = age%(2*half);
    bool reverse = t>=half;
    if (reverse) t-=half;
    t = t<1250 ? 0 : t-1250;
    if (t > duration/2) { t = duration-t; reverse = !reverse; }
    unsigned pos = t < ramp ? 12*t*t/(1000*ramp) : 24*(t-ramp/2)/1000;
    return reverse ? distance-(int)pos : (int)pos;
}

static int label_width(const char *s,int w)
{
    int width=0;
    for (const char *p=s; *p;) width += glyph(utf8_next(&p))<0 ? 16 : w;
    return width;
}

static void marquee(Canvas *c,int x,int y,int end,int w,Color ink,Color bg,const char *s)
{
    if (c->bounds.y >= y+2*w || c->bounds.y+STRIP <= y) return;
    int width=label_width(s,w);
    if (FERRITE_MOTION && width>end-x) {
        int d = width-(end-x);
        scrolling = true;
        scroll_x = offset_at(d,render_age);
        if (y>=c->bounds.y && line_count<4)
            lines[line_count++] = (Scroll){s,x,y,w,end,d,scroll_x,ink,bg};
    }
    text(c,x,y,end,w,ink,s);
    scrolling=false;
    scroll_x=0;
}

static void centered(Canvas *c,int y,int w,Color ink,const char *s)
{
    if (c->bounds.y >= y+2*w || c->bounds.y+STRIP <= y) return;
    int width=label_width(s,w);
    if (width > 300) marquee(c,10,y,310,w,ink,BLACK,s);
    else text(c,160-width/2,y,310,w,ink,s);
}

void draw_scroll(const View *v,uint32_t now)
{
    bool changed=false;
    for (unsigned i=0; i<line_count; ++i) {
        Scroll *l=lines+i;
        int off=offset_at(l->travel,now-v->since);
        if (off==l->offset) continue;
        l->offset=scroll_x=off;
        scrolling=true;
        int width=l->end-l->x, height=l->w*2;
        for (int j=0; j<height; j+=STRIP) {
            pixels=stage+320*j;
            Canvas c=canvas_make(pixels,(Rect){0,l->y+j,320,STRIP});
            canvas_clear(&c,l->bg);
            text(&c,l->x,l->y,l->end,l->w,l->ink,l->s);
        }
        scroll_x=0;
        scrolling=false;
        for (int j=0; j<height; ++j) {
            memmove(stage+j*width,stage+320*j+l->x,width*sizeof(Color));
            rows[l->y+j]=0;
        }
        hal_audio_service();
        hal_display_write(l->x,l->y,width,height,stage);
        changed=true;
    }
    if (changed) hal_display_present();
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
    } else if (kind == 4) {
        for (int i=0; i<7; ++i) {
            int n=i<3 ? i+1 : 7-i;
            box(c,x+7-n,y+2*i,2*n,2,ink);
        }
        box(c,x,y+5,15,2,ink);
        box(c,x+3,y+10,2,4,ink);
        box(c,x+10,y+10,2,4,ink);
    } else if (kind == 5) {
        for (int i=0; i<3; ++i) {
            box(c,x,y+2+i*5,15,1,ink);
            box(c,x+(i==1?9:3),y+i*5,3,5,ink);
        }
    } else {
        box(c, x+4, y+2, 9, 2, ink);
        box(c, x+4, y+3, 2, 9, ink);
        box(c, x+11, y+3, 2, 8, ink);
        box(c, x+1, y+10, 5, 3, ink);
        box(c, x+8, y+9, 5, 3, ink);
    }
}

// Selection is already committed by act(). Only the LCD follows this tween.
// Retain the outgoing edges of a five-row window during accelerated repeats.
enum { EDGE=2, SLIDE_MS=100 };
static struct {
    Row cache[ROWS+2*EDGE];
    enum Screen screen;
    unsigned first, count, listing;
    int from, target, offset, bar, shift;
    uint32_t start;
    bool valid, moving;
} slide;

bool list_moving(void) { return slide.moving; }

static void position_list(const View *v,uint32_t now)
{
    bool entries=v->screen==FILES || v->screen==FAVORITES;
    int height=v->screen==SOURCES ? 27 : 22;
    int delta=(int)v->first-(int)slide.first;
    int target=(int)(v->selected-(entries ? 0 : v->first))*height;
    bool reset=!slide.valid || slide.screen!=v->screen || slide.listing!=v->listing || !FERRITE_MOTION ||
               delta < -EDGE || delta > EDGE;
    if (entries && (reset || delta || slide.count!=v->count)) {
        Row *cache=slide.cache;
        if (reset) memset(cache,0,sizeof slide.cache);
        else if (delta>0) memmove(cache,cache+delta,sizeof slide.cache-delta*sizeof(Row));
        else if (delta<0) memmove(cache-delta,cache,sizeof slide.cache+delta*(int)sizeof(Row));
        memcpy(cache+EDGE,v->rows,v->count*sizeof(Row));
    }
    if (reset) {
        slide.target=slide.bar=target;
        slide.shift=0;
        slide.moving=false;
    } else if (target!=slide.target || delta) {
        slide.from=slide.bar;
        slide.offset=slide.shift+delta*height;
        slide.target=target;
        slide.start=now;
        slide.moving=true;
    }
    slide.first=v->first;
    slide.count=v->count;
    slide.listing=v->listing;
    slide.screen=v->screen;
    slide.valid=true;
    if (slide.moving) {
        uint32_t age=now-slide.start;
        slide.moving=age<SLIDE_MS;
        int t=slide.moving ? (int)age*256/SLIDE_MS : 256;
        // Same smoothstep as the EQ spline. Retarget from the last LCD frame.
        int m=t*t*(768-2*t)>>16;
        slide.bar=(slide.from*(256-m)+target*m+128)>>8;
        slide.shift=(slide.offset*(256-m)+128)>>8;
    }
}

static void list_rows(Canvas *c,const View *v)
{
    bool root = v->screen == SOURCES;
    bool picker=v->screen==LANGUAGE_MENU;
    bool choice=v->screen==ART_MODE || v->screen==DISPLAY_TIMER;
    bool entries=v->screen==FILES || v->screen==FAVORITES;
    int height=root ? 27 : 22, first=root ? 34 : 33, top=c->bounds.y;
    if (top<30) {
        marquee(c,10,2,242,12,WHITE,BLACK,root ? "Ferrite" : v->folder);
        if (root) box(c,97,21,11,2,WHITE);
        box(c,10,29,300,1,LINE);
        return;
    }
    if (!v->count || v->scanning)
        text(c,10,78,310,10,WHITE,i18n_text(v->scanning ? UI_READING :
             v->screen==FAVORITES ? UI_NO_FAVORITES : UI_NO_MUSIC));
    else if (top<150) {
        for (int j=entries ? -EDGE : 0; j<(entries ? ROWS+EDGE : (int)v->count); ++j) {
            int y=first+(j-(entries ? 0 : (int)v->first))*height+slide.shift;
            if (y>=top+STRIP || y+height<=top || y>=143 || y+height<=first) continue;
            int ty=y+height/2-10;
            if (entries || root) {
                const Row *row=root ? v->rows+j : slide.cache+EDGE+j;
                if (!*row->name || (j>=(int)v->count && slide.shift>=0)) continue;
                icon(c,16,ty+3,root ? (j<2?j:j+2) : v->screen==FAVORITES ? 4 :
                     row->folder ? 2 : 3,WHITE,BLACK);
                if (!slide.moving && j==(int)v->selected)
                    marquee(c,40,ty,290,10,WHITE,BLACK,row->name);
                else text(c,40,ty,290,10,WHITE,row->name);
                if (row->folder) text(c,295,ty,306,10,WHITE,">");
            } else if (v->screen==BLUETOOTH) {
                const char *name=bt_row(j);
                if (j>=2) text(c,16,ty,36,10,WHITE,bt_linked(j) ? "*" :
                               j<2+prefs.bt_count ? "-" : "+");
                int left=j<2 ? 16 : 40;
                if (!slide.moving && j==(int)v->selected)
                    marquee(c,left,ty,304,10,WHITE,BLACK,name);
                else text(c,left,ty,304,10,WHITE,name);
            } else if (v->screen==USB_PICKER) {
                text(c,16,ty,304,10,WHITE,i18n_text(UI_USB_FILES+j));
            } else if (choice) {
                text(c,16,ty,304,10,WHITE,i18n_text((v->screen==ART_MODE ? UI_COVER : UI_15S)+j));
            } else {
                char n[]={'0','1'+j,0};
                text(c,16,ty+2,34,8,WHITE,picker ? language_codes[j] : n);
                text(c,40,ty,290,10,WHITE,picker ? language_names[j] : i18n_text(UI_EQ+j));
                if (!picker || j==prefs.language) text(c,295,ty,306,10,WHITE,picker ? "*" : ">");
            }
        }
        if (top==30) box(c,0,30,320,first-30,BLACK);
        if (top==140) box(c,0,143,320,7,BLACK);
        // Invert the actual pixels: glyphs stay legible across both edges.
        for (int y=top; y<top+STRIP; ++y)
            if (y>=first+slide.bar && y<first+slide.bar+height)
                for (int x=8;x<312;++x) pixels[(y-top)*320+x]^=WHITE;
        if (!slide.moving && line_count && lines[line_count-1].y>=first) {
            lines[line_count-1].ink=BLACK;
            lines[line_count-1].bg=WHITE;
        }
    }
    box(c,10,146,300,1,LINE);
    text(c,10,150,312,8,v->notice ? AMBER : WHITE,
         v->notice ? v->notice : v->screen==BLUETOOTH ? bt_hint(v->selected) :
         i18n_text(v->screen==USB_PICKER ? UI_USB_HINT : choice ? UI_CHANGE_HINT : picker ? UI_PICK :
                                            root && v->track ? UI_NAV_TRACK : UI_NAV));
}

static unsigned wave_rate;

static void trace(void)
{
    if (!FERRITE_MOTION) return;
    WaveSample pcm[WAVE_SAMPLES];
    sample_pcm(pcm,wave_rate);
    advance_wave(pcm,hal_clock_milliseconds());
}

static Color gray(int coverage)
{
    unsigned n=coverage*31/16;
    return (n<<11) | (n<<6) | n;
}

// Identical rasterization for an individual strip or a live LCD transfer.
static void wave_rows(Color *dst,int top,int height)
{
    if (top>=WAVE_TOP+WAVE_H || top+height<=WAVE_TOP) return;
    const int base=(WAVE_TOP+WAVE_H/2)*16;
    int last=base-wave[0];
    for (int x=0; x<WAVE_WIDTH; ++x) {
        int now=base-wave[x];
        int lo=now<last ? now : last, hi=now>last ? now : last;
        for (int y=lo/16; y<=(hi+15)/16; ++y) {
            if (y<top || y>=top+height) continue;
            int gap=y*16<lo ? lo-y*16 : y*16>hi ? y*16-hi : 0;
            dst[(y-top)*WAVE_WIDTH+x]=gap ? gray(16-gap) : WHITE;
        }
        last=now;
    }
}

void draw_scope(void)
{
    trace();
    memset(stage,0,WAVE_WIDTH*WAVE_H*sizeof(Color));
    wave_rows(stage,WAVE_TOP,WAVE_H);
    hal_audio_service();
    hal_display_write(0,WAVE_TOP,WAVE_WIDTH,WAVE_H,stage);
    // Direct window updates invalidate only intersecting strip hashes.
    for (int y = WAVE_TOP; y < WAVE_TOP+WAVE_H; ++y) rows[y] = 0;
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

static char *append(char *p, const char *s)
{
    while (*s) *p++=*s++;
    *p=0;
    return p;
}

static void elapsed_text(char *p,unsigned secs)
{
    p=number(p,secs/3600);
    *p++=':';
    if (secs%3600 < 600) *p++='0';
    clock_text(p,secs%3600*1000);
}

// Hand-drawn contours on a 348 x 192 grid, sampled at LCD resolution.
typedef struct Knot { uint16_t x,y; } Knot;
static int contour(const Knot *k,int x)
{
    while (x>k[1].x) ++k;
    return k[0].y+((int)k[1].y-k[0].y)*(x-k[0].x)/(k[1].x-k[0].x);
}
static void eye(Canvas *c,int left,int top)
{
    static const Knot upper[]={{0,174},{93,45},{94,67},{99,88},{108,105},{122,119},
        {140,128},{158,132},{181,131},{206,126},{232,118},{257,107},{282,93},
        {306,74},{323,54},{336,32},{348,0}};
    static const Knot lower[]={{0,174},{22,162},{47,151},{66,146},{83,144},{99,147},
        {112,154},{121,165},{126,177},{128,192},{159,172},{185,158},{208,148},
        {226,143},{242,142},{255,146},{265,156},{272,171},{275,192},{292,162},
        {309,122},{326,72},{348,0}};
    for (int i=0; i<116; ++i) {
        int x=i*3+1, a=contour(upper,x)/3, b=contour(lower,x)/3;
        if (b<=a) continue;
        box(c,left+i,top+a,1,b-a,WHITE);
        for (int j=0; j<5 && j<b-a-1; ++j)
            if (bayer[(b-j)&3][i&3] < 9-2*j) box(c,left+i,top+b-j-1,1,1,BLACK);
    }
}

static bool has_art(void) { return media.cover && prefs.art!=2; }

static void wave_info(Canvas *c,const char *title,const char *codec,HalAudioFormat f,bool lossless)
{
    wave_rows(pixels,c->bounds.y,STRIP);
    int tags=!!*media.artist+!!*media.album;
    centered(c,66+(2-tags)*6,12,WHITE,title);
    int y=90+(2-tags)*7;
    if (*media.artist) {
        centered(c,y,8,WHITE,media.artist);
        y+=16;
    }
    if (*media.album) centered(c,y,8,0xbdf7,media.album);
    if (!f.sample_rate || c->bounds.y < 120 || c->bounds.y >= 142) return;
    char fmt[64];
    char *p=append(fmt,codec);
    if (lossless && f.bits_per_sample)
        p=append(number(append(p,"  "),f.bits_per_sample)," bit");
    p=append(number(append(p,"  "),f.sample_rate)," Hz");
    if (f.bitrate_kbps) append(number(append(p,"  "),f.bitrate_kbps)," kbps");
    // Local strings must never be retained by the scrolling text renderer.
    int width=label_width(fmt,8);
    text(c,width>300 ? 10 : 160-width/2,126,310,8,0xbdf7,fmt);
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
        text(c,29,6,104,8,WHITE,i18n_text(play ? UI_PLAYING : pause ? UI_PAUSED : UI_STOPPED));
        text(c,134,6,245,8,WHITE,i18n_text(UI_NORMAL+prefs.mode));
        if (v->starred) icon(c,104,7,4,AMBER,BLACK);
        else text(c,106,6,122,8,WHITE,"-");
    }
    const char *title = *media.title ? media.title : v->track;
    Color bg=has_art()?media.color:BLACK;
    bool lossless=f.codec==HAL_AUDIO_CODEC_FLAC || f.codec==HAL_AUDIO_CODEC_ALAC ||
                  f.codec==HAL_AUDIO_CODEC_WAV;
    const char *codec=(unsigned)f.codec < sizeof codecs/sizeof *codecs ? codecs[f.codec] : "";
    bool live=prefs.art==2;
    if (live) wave_info(c,title,codec,f,lossless);
    else {
        if (has_art()) {
            for (int y=c->bounds.y; y<c->bounds.y+STRIP; ++y) {
                if (y<AY || y>=AY+ART) continue;
                Color *p=pixels+(y-c->bounds.y)*320+AX;
                memcpy(p,media.art+(y-AY)*ART,ART*sizeof(Color));
            }
        } else eye(c,8,52);
        marquee(c,134,29,314,12,WHITE,bg,title);
        marquee(c,134,56,310,8,WHITE,bg,media.artist);
        marquee(c,134,75,310,8,WHITE,bg,media.album);
        box(c,134,97,176,1,bg ? 0x632c : LINE);
    }
    if (!live && c->bounds.y>=90 && f.sample_rate) {
        char fmt[32];
        append(number(fmt,f.sample_rate)," Hz");
        text(c,134,102,192,8,WHITE,codec);
        right(c,310,102,WHITE,fmt);
        if (lossless && f.bits_per_sample) {
            append(number(fmt,f.bits_per_sample)," bit");
            text(c,134,122,205,8,WHITE,fmt);
        }
        if (f.bitrate_kbps) {
            append(number(fmt,f.bitrate_kbps)," kbps");
            right(c,310,122,WHITE,fmt);
        }
    }
    box(c, 10, 146, 300, 1, bg ? 0x632c : LINE);
    if (v->notice) text(c, 10, 150, 312, 8, AMBER, v->notice);
    else {
        char elapsed[16], duration[16];
        clock_text(elapsed, v->sound.position_ms);
        text(c, 10, 150, 95, 8, WHITE, elapsed);
        char vol[16];
        number(append(vol,"VOL "),v->level);
        text(c,134,150,206,8,WHITE,vol);
        if (media.duration) {
            clock_text(duration, media.duration);
            right(c, 310, 150, WHITE, duration);
            uint32_t pos = v->sound.position_ms < media.duration ? v->sound.position_ms : media.duration;
            box(c, 10, 145, (uint64_t)pos*300/media.duration, 2, WHITE);
        } else right(c, 310, 150, WHITE, "--:--");
    }
}

static void fetch(Canvas *c,const View *v)
{
    eye(c,7,50);
    char buf[40];
#ifdef __arm__
    if (v->scope_fps) {
        append(number(append(buf,"PCM "),v->scope_fps)," fps");
        text(c,9,125,124,8,WHITE,buf);
    }
    append(number(append(buf,"UI max "), (v->peak_us+999)/1000)," ms");
    text(c,9,143,128,8,WHITE,buf);
#endif
    for (int i=0;i<9;++i) {
        int y=5+18*i;
        if (y>=c->bounds.y+STRIP || y+16<=c->bounds.y) continue;
        char *p=buf;
        switch (i) {
        case 0: append(p,"Ferrite 0.5.0"); break;
        case 1: append(p,"SNOWSKY Echo Mini"); break;
        case 2: append(p,"RKnanoD / Cortex-M3"); break;
        case 3: append(p,"ARMv7-M / Thumb-2"); break;
        case 4:
#ifdef __arm__
        {
            extern char device_noinit_end[];
            unsigned used=(uintptr_t)device_noinit_end-0x03004000u;
            p=number(append(p,"RAM "), (used+1023)/1024);
            p=number(append(p,"K +"), (0x48000u-used)/1024);
            append(p,"K free");
        }
#else
            append(p,"AP RAM: SDL");
#endif
            break;
        case 5: case 6: {
            unsigned cap=i==5?v->internal_mib:v->card_mib;
            p=append(p,i==5?"eMMC ":"SD   ");
            if (cap) append(number(p,cap)," MiB");
            else append(p,"--");
            break;
        }
        case 7:
            p=append(p,"BAT ");
            if (v->battery.known) p=append(number(p,v->battery.percent),"%");
            else p=append(p,"--");
            append(p,"  FRT050");
            break;
        default: elapsed_text(append(p,"up   "),hal_clock_milliseconds()/1000);
        }
        text(c,134,y,318,8,WHITE,buf);
    }
}

// Connect the five actual controls. This is a gain editor, not a measured
// frequency response: each knot lands exactly on its selected dB value.
static void equalizer(Canvas *c,const View *v)
{
    enum { LEFT=16, STEP=72, ZERO=71 };
    bool preset=v->eq_focus==EQ_PRESET, editing=v->eq_focus==EQ_GAIN;
    const int8_t *gains=eq_gains();
    if (c->bounds.y < 112 && c->bounds.y+STRIP > 30) {
        for (int x=10; x<310; x+=4) box(c,x,ZERO,1,1,0x632c);
        for (int i=0; i<BANDS-1; ++i) {
            int a=ZERO-gains[i]*3, b=ZERO-gains[i+1]*3;
            if (c->bounds.y>=(a>b?a:b)+2 || c->bounds.y+STRIP<(a<b?a:b)) continue;
            for (int j=0; j<STEP; ++j) {
                int t=j*j*(3*STEP-2*j)*256/(STEP*STEP*STEP);
                int y=(a*(256-t)+b*t+128)/256;
                box(c,LEFT+i*STEP+j,y,1,2,WHITE);
            }
        }
        for (int i=0; i<BANDS; ++i) {
            int x=LEFT+i*STEP, y=ZERO-gains[i]*3;
            if (!preset && i==(int)v->selected) {
                box(c,x-6,y-6,13,13,BLACK);
                box(c,x-4,y-4,9,9,editing ? AMBER : WHITE);
                if (!editing) box(c,x-2,y-2,5,5,BLACK);
            } else box(c,x-2,y-2,5,5,WHITE);
        }
    }
    if (preset) {
        const char *name=i18n_text(UI_CUSTOM+prefs.preset);
        int width=label_width(name,10), x=160-width/2;
        box(c,x-8,115,width+16,24,WHITE);
        text(c,x,117,x+width,10,BLACK,name);
        text(c,90,117,100,10,WHITE,"<");
        text(c,220,117,230,10,WHITE,">");
        return;
    }
    text(c,158,6,242,8,0xbdf7,i18n_text(UI_CUSTOM));
    char hz[16],db[12];
    int gain=gains[v->selected];
    append(number(hz,frequencies[v->selected])," Hz");
    char *p=db;
    if (gain) *p++=gain<0 ? '-' : '+';
    append(number(p,gain<0 ? -gain : gain)," dB");
    int a=label_width(hz,10), b=label_width(db,10), x=(320-a-b-24)/2;
    box(c,editing ? x+a+18 : x-6,115,(editing ? b : a)+12,24,WHITE);
    text(c,x,117,x+a,10,editing ? WHITE : BLACK,hz);
    text(c,x+a+24,117,x+a+b+24,10,editing ? BLACK : WHITE,db);
}

static void options(Canvas *c,const View *v)
{
    if (v->screen==FETCH) { fetch(c,v); return; }
    const char *name = i18n_text(v->volume_menu ? UI_VOLUME : v->screen==EQUALIZER ? UI_EQ :
        v->screen==BRIGHTNESS ? UI_LIGHT : v->screen==ART_MODE ? UI_ART : UI_TIME);
    text(c,10,2,242,12,WHITE,name);
    box(c,10,29,300,1,LINE);
    char buf[32];
    if (v->screen==EQUALIZER) {
        equalizer(c,v);
    } else if (v->screen==LISTENING) {
        elapsed_text(buf,prefs.listened_s);
        text(c,10,69,310,12,WHITE,buf);
        text(c,10,99,310,8,WHITE,i18n_text(UI_UNITS));
    } else {
        unsigned value=v->volume_menu?v->level:prefs.brightness, max=v->volume_menu?50:10;
        number(append(number(buf,value)," / "),max);
        text(c,10,56,310,12,WHITE,buf);
        for (unsigned i=0;i<max;++i) box(c,10+i*300/max,91,300/max-1,22,i<value?WHITE:LINE);
    }
    if (v->volume_menu) return;
    box(c,10,146,300,1,LINE);
    text(c,10,150,310,8,WHITE,i18n_text(
        v->screen==EQUALIZER ? (v->eq_focus==EQ_GAIN ? UI_GAIN_HINT :
            v->eq_focus==EQ_BAND ? UI_BAND_HINT :
            prefs.preset==CUSTOM ? UI_TUNE_HINT : UI_PRESET_HINT) :
        v->screen==LISTENING ? UI_BACK_HINT : UI_CHANGE_HINT));
}

static void flush(Canvas *c)
{
    Rect changed;
    if (frame_diff_changed(&diff, c->bounds, pixels, &changed))
        hal_display_write(0, changed.y, 320, changed.height, pixels+320*(changed.y-c->bounds.y));
}

void draw_view(const View *v)
{
    bool track = v->screen == PLAYING;
    bool list=!v->volume_menu && !track && (v->screen<=SETTINGS || v->screen==LANGUAGE_MENU ||
                     v->screen==ART_MODE || v->screen==DISPLAY_TIMER || v->screen==BLUETOOTH);
    if (list && !v->scanning && v->count) position_list(v,hal_clock_milliseconds());
    else slide.valid=slide.moving=false;
    wave_rate=v->sound.format.sample_rate;
    clear_scroll();
    render_age=hal_clock_milliseconds()-v->since;
    if (track && !has_art() && prefs.art!=1 && !v->volume_menu &&
        v->sound.state == HAL_AUDIO_PLAYING) trace();
    int start=-1,end=0;
    for (int y = 0; y < 170; y += STRIP) {
        pixels=stage+320*(y%BATCH_ROWS);
        Canvas c = canvas_make(pixels, (Rect){0, y, 320, STRIP});
        canvas_clear(&c, track && has_art() && !v->volume_menu ? media.color : BLACK);
        if (v->screen!=FETCH) battery(&c, v);
        if (list) list_rows(&c,v);
        else if (v->volume_menu || v->screen>SETTINGS) options(&c,v);
        else if (track) playing(&c, v);
        Rect r;
        if (frame_diff_changed(&diff,c.bounds,pixels,&r)) {
            if (start<0) start=r.y;
            end=r.y+r.height;
        }
        if ((y+STRIP)%BATCH_ROWS==0 || y+STRIP==170) {
            hal_audio_service();
            if (start>=0) hal_display_write(0,start,320,end-start,stage+320*(start%BATCH_ROWS));
            start=-1;
        }
    }
    hal_display_present();
}

void draw_usb(unsigned selected)
{
    View prompt={.screen=USB_PICKER,.folder="USB",.selected=selected,.count=3};
    clear_scroll();
    slide.valid=false;
    position_list(&prompt,hal_clock_milliseconds());
    pixels=stage;
    invalidate_panel();
    for (int y=0;y<170;y+=STRIP) {
        Canvas c=canvas_make(pixels,(Rect){0,y,320,STRIP});
        canvas_clear(&c,BLACK);
        list_rows(&c,&prompt);
        hal_audio_service();
        flush(&c);
    }
    hal_display_present();
    clear_scroll();
}

void draw_message(const char *title, const char *message)
{
    // The UAC overlay separates the format, counters and battery with middle dots.
    bool dac=!strcmp(title,"USB DAC");
    char status[192];
    const char *line[3]={status,"",""};
    if (dac) {
        unsigned n=0,i=0;
        while (*message && i<sizeof status-1) {
            if (n<2 && message[0]==' ' && (uint8_t)message[1]==0xc2 &&
                (uint8_t)message[2]==0xb7 && message[3]==' ') {
                status[i++]=0;
                line[++n]=status+i;
                message+=4;
            } else status[i++]=*message++;
        }
        status[i]=0;
    }
    static Color notice[320 * STRIP];
    pixels=notice;
    invalidate_panel();
    for (int y = 0; y < 170; y += STRIP) {
        Canvas c = canvas_make(pixels, (Rect){0, y, 320, STRIP});
        canvas_clear(&c, BLACK);
        if (dac) {
            text(&c,10,2,310,12,WHITE,title);
            box(&c,10,29,300,1,LINE);
            for (int i=0;i<3;++i) text(&c,10,43+32*i,310,i ? 8 : 10,WHITE,line[i]);
            box(&c,10,146,300,1,LINE);
            text(&c,10,150,310,8,WHITE,i18n_text(UI_DAC_EXIT));
        } else {
            text(&c, 10, 51, 310, 12, WHITE, title);
            box(&c, 10, 82, 300, 1, LINE);
            text(&c, 10, 92, 310, 8, WHITE, message);
        }
        if (dac) hal_audio_service();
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
                        value ? "i18n " : "i18n fallback";
    while (*label) *p++ = *label++;
    if (step==3 && value) p=append(p,language_codes[prefs.language]);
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
    pixels=stage;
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
    pixels=stage;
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
