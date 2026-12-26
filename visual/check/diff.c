// Differential test: the Rattle visual subsystem against Ferrite 0.5.0's C, on random and
// edge inputs. Prints progress with ETA; exits 1 on the first mismatch.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../../player/visual.h"
#define ECHO_RESIDENT
#include "../../player/mono.inc"

enum { WAVE_WIDTH = 320, WAVE_SAMPLES = 512 };
typedef struct WaveSample { int16_t l,r; } WaveSample;
extern int16_t c_wave[WAVE_WIDTH];
void c_reset_scope(void);
void c_advance_wave(WaveSample *samples, uint32_t now);
int c_band(int i, int field);

static uint64_t seed = 0x9e3779b97f4a7c15u;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (uint32_t)seed; }
static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static double started;
static void progress(const char *what, long done, long total)
{
    double e = now_s() - started;
    if (done == 0) printf("%s 0/%ld 0%%, %.2fs, ETA: пока неизвестно\n", what, total, e);
    else printf("%s %ld/%ld %.0f%%, %.2fs, ETA %.2fs\n", what, done, total, 100.0 * done / total, e,
                e * (total - done) / done);
    fflush(stdout);
}
static int fail(const char *what, long i) { printf("MISMATCH %s at case %ld\n", what, i); return 1; }

// ---- C references, copied from player/display.c 0.5.0.
static void c_fill(uint16_t *px, int top, int rows, int x, int y, int w, int h, uint16_t c)
{
    int x0 = x < 0 ? 0 : x, x1 = x + w > 320 ? 320 : x + w;
    int y0 = y < top ? top : y, y1 = y + h > top + rows ? top + rows : y + h;
    for (int yy = y0; yy < y1; ++yy) for (int xx = x0; xx < x1; ++xx) px[(yy - top) * 320 + xx] = c;
}
static uint16_t gray(int coverage) { unsigned n = coverage * 31 / 16; return (n << 11) | (n << 6) | n; }
static void c_wave_rows(uint16_t *dst, const int16_t *wave, int top, int height)
{
    enum { WAVE_TOP = 25, WAVE_H = 38 };
    if (top >= WAVE_TOP + WAVE_H || top + height <= WAVE_TOP) return;
    const int base = (WAVE_TOP + WAVE_H / 2) * 16;
    int last = base - wave[0];
    for (int x = 0; x < WAVE_WIDTH; ++x) {
        int now = base - wave[x];
        int lo = now < last ? now : last, hi = now > last ? now : last;
        for (int y = lo / 16; y <= (hi + 15) / 16; ++y) {
            if (y < top || y >= top + height) continue;
            int gap = y * 16 < lo ? lo - y * 16 : y * 16 > hi ? y * 16 - hi : 0;
            dst[(y - top) * WAVE_WIDTH + x] = gap ? gray(16 - gap) : 0xffff;
        }
        last = now;
    }
}
static int c_offset_at(int distance, uint32_t age)
{
    unsigned ramp = distance < 12 ? distance * 40 : 500;
    unsigned duration = distance * 1000 / 24 + ramp;
    unsigned half = duration + 1250;
    unsigned t = age % (2 * half);
    int reverse = t >= half;
    if (reverse) t -= half;
    t = t < 1250 ? 0 : t - 1250;
    if (t > duration / 2) { t = duration - t; reverse = !reverse; }
    unsigned pos = t < ramp ? 12 * t * t / (1000 * ramp) : 24 * (t - ramp / 2) / 1000;
    return reverse ? distance - (int)pos : (int)pos;
}
static void c_distances(uint8_t *field)
{
    for (int y = 0; y < 85; ++y) {
        int r = y;
        for (int x = 0; x < 160; ++x) { if ((r + 1) * (r + 1) <= x * x + y * y) ++r; field[y * 160 + x] = r; }
    }
}
static uint32_t c_hash(const uint16_t *row)
{
    uint32_t hash = 2166136261u;
    for (int i = 0; i + 1 < 320; i += 2) { hash ^= (uint32_t)row[i] | (uint32_t)row[i + 1] << 16; hash *= 16777619u; }
    return hash ? hash : 1;
}

int main(void)
{
    started = now_s();
    long total = 0, done = 0;
    const long RECTS = 200000, WAVES = 3000, MARQ = 2000000, ROWS = 20000;
    total = RECTS + WAVES + MARQ + ROWS + 1;
    progress("all", 0, total);

    static uint16_t a[320 * 40], b[320 * 40];
    for (long i = 0; i < RECTS; ++i, ++done) {
        for (int k = 0; k < 320 * 10; ++k) a[k] = b[k] = rnd();
        int top = (int)(rnd() % 200) - 20, x = (int)(rnd() % 400) - 40, y = (int)(rnd() % 220) - 20;
        int w = (int)(rnd() % 340) - 10, h = (int)(rnd() % 60) - 5;
        uint16_t c = rnd();
        if (i % 1000 == 0) { x = rnd(); y = rnd(); w = rnd(); h = rnd(); top = rnd(); }
        if (i % 1000 == 0) { /* hostile extremes: C itself overflows, Rattle must stay in bounds */
            rt_fill_rect(a, 3200, top, 10, x, y, w, h, c);
            continue;
        }
        c_fill(b, top, 10, x, y, w, h, c);
        rt_fill_rect(a, 3200, top, 10, x, y, w, h, c);
        if (memcmp(a, b, 6400)) return fail("fill_rect", i);
    }
    progress("all", done, total);

    // Visualizer: identical spectrum, smoothing and curve on the same PCM and clock.
    c_reset_scope();
    static int32_t state[16];
    static int16_t mine[1024];
    static int16_t wave[320];
    memset(state, 0, sizeof state);
    memset(wave, 0, sizeof wave);
    uint32_t clock = 1000, last = 1000;
    int peak = 0; long active = 0;
    extern uint32_t clock_ms_set(uint32_t);
    for (long i = 0; i < WAVES; ++i, ++done) {
        WaveSample pcm[512];
        int kind = i % 5;
        double f1 = 20 + rnd() % 15000, f2 = 20 + rnd() % 15000;
        int amp = kind == 0 ? 0 : kind == 1 ? 32767 : (int)(rnd() % 32768);
        for (int k = 0; k < 512; ++k) {
            int l, r;
            if (kind == 4) { l = (int16_t)rnd(); r = (int16_t)rnd(); }
            else {
                long double s1 = __builtin_sinl(6.283185307 * f1 * k / 44100), s2 = __builtin_sinl(6.283185307 * f2 * k / 44100);
                l = (int)(amp * s1); r = (int)(amp * (kind == 3 ? -s1 : s2));
                if (kind == 1) { l = k & 1 ? 32767 : -32768; r = k & 2 ? 32767 : -32768; }
            }
            pcm[k] = (WaveSample){(int16_t)l, (int16_t)r};
            mine[2 * k] = pcm[k].l; mine[2 * k + 1] = pcm[k].r;
        }
        clock += 1 + rnd() % (i % 7 == 0 ? 400 : 30);
        clock_ms_set(clock);
        c_advance_wave(pcm, clock);
        rt_advance(mine, 1024, state, 16, wave, 320, clock - last);
        last = clock;
        for (int k = 0; k < 8; ++k)
            if (state[2 * k] != c_band(k, 0) || state[2 * k + 1] != c_band(k, 1)) return fail("bands", i);
        if (memcmp(wave, c_wave, sizeof wave)) return fail("wave curve", i);
        for (int k = 0; k < 320; ++k) { int v = wave[k] < 0 ? -wave[k] : wave[k]; if (v > peak) peak = v; }
        for (int k = 0; k < 8; ++k) if (state[2 * k]) ++active;
        if (i % 1000 == 999) progress("all", done, total);
        for (int top = 0; top < 170; top += 10) {
            for (int k = 0; k < 3200; ++k) a[k] = b[k] = 0;
            c_wave_rows(b, wave, top, 10);
            rt_wave_rows(a, 3200, top, 10, wave, 320, 25, 38);
            if (memcmp(a, b, 6400)) return fail("wave rows", i);
        }
    }

    for (long i = 0; i < MARQ; ++i, ++done) {
        int d = (int)(rnd() % 2000);
        uint32_t age = i < MARQ / 2 ? rnd() % 200000 : rnd() % 4000000;
        if (rt_marquee_offset(d, age) != c_offset_at(d, age)) return fail("marquee", i);
    }
    progress("all", done, total);

    static uint32_t hashes[170];
    for (int k = 0; k < 170; ++k) hashes[k] = 0;
    for (long i = 0; i < ROWS; ++i, ++done) {
        int y = (rnd() % 17) * 10;
        for (int k = 0; k < 3200; ++k) a[k] = rnd() % 3 ? 0 : rnd();
        uint32_t expect_first = 64, expect_last = 0;
        for (int r = 0; r < 10; ++r) {
            uint32_t hh = c_hash(a + r * 320);
            if (hashes[y + r] != hh) { if (expect_first == 64) expect_first = r; expect_last = r; }
        }
        uint32_t want = expect_first == 64 ? 0 : expect_first * 65536 + expect_last - expect_first + 1;
        uint32_t got = rt_changed_rows(hashes, 170, y, a, 3200, 10);
        if (got != want) return fail("changed_rows", i);
        for (int r = 0; r < 10; ++r) if (hashes[y + r] != c_hash(a + r * 320)) return fail("hash", i);
    }

    static uint8_t f1[85 * 160], f2[85 * 160];
    c_distances(f1);
    rt_distances(f2, sizeof f2);
    if (memcmp(f1, f2, sizeof f1)) return fail("distances", 0);
    uint16_t src[1600];
    for (unsigned i=0;i<1600;i++) src[i]=i+1;
    uint16_t cover[112*112];
    for (unsigned i=0;i<112*112;i++) cover[i]=i+1;
    for (unsigned t=0;t<=4;t++) {
        memset(a,0,3200*sizeof *a);
        rt_tile(a,1600,cover,112*112,t);
        for (unsigned i=0;i<1600;i++) {
            unsigned x=i%40,y=i/40;
            bool inside=t==4 || t==2*(y/20)+x/20;
            if (t!=4) { x=(x%20)*2; y=(y%20)*2; }
            if (a[i]!=(inside ? cover[y*112/40*112+x*112/40] : 0))
                return fail("cover tile",t);
        }
    }
    for (int size=2;size<=80;size++) {
        for (int y=1-size;y<10;y++) {
            memset(a,0,3200*sizeof *a);
            rt_sleeve(a,3200,src,1600,0,y,size);
            for (int p=0;p<3200;p++) {
                int x=p%320-54+size/2,r=p/320-y;
                unsigned step=(40u<<16)/size;
                int expected=x>=0 && x<size && r>=0 && r<size ?
                    src[40*(r*40/size)+((x*step)>>16)] : 0;
                if (a[p]!=expected) return fail("sleeve",size);
            }
        }
    }
    uint8_t absent[1]={0};
    uint32_t pending[8];
    uint16_t ref[3200]={0};
    for (int width=8;width<=12;width+=2) {
        memset(a,0,3200*sizeof *a);
        rt_text(a,3200,0,0,0,320,width,65535,(const uint8_t *)"ABC",3,
                mono8,sizeof mono8,absent,1,absent,1,NULL,0,0,false,pending,8);
        if (width==8) memcpy(ref,a,sizeof ref);
        else if (memcmp(ref,a,sizeof ref)) return fail("resident fallback",width);
    }
    // At every millisecond there is a new wavefront within 37 px of
    // the centre, even when the oldest ring is off screen.
    for (unsigned age=0;age<=1200;age++) {
        uint8_t light[184];
        rt_boot_light(light,sizeof light,age,1200);
        unsigned radius=(18+age*230/1200)%37;
        if (light[radius]!=16) return fail("continuous boot waves",age);
    }
    ++done;
    progress("all", done, total);
    printf("visualizer coverage: peak |wave| = %d/16 px, nonzero band heights = %ld\n", peak, active);
    if (peak < 64 || active < 1000) return fail("coverage", 0);
    printf("OK: fill_rect, visualizer (bands, curve, rows), marquee, frame diff, boot field\n");
    return 0;
}
