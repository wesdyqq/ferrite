#include "player.h"
#include "index.h"
#include "visual.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "hal/clock.h"
#include "image/cover_image.h"
#include "tags_internal.h"
#include <stddef.h>

Media media;
_Static_assert((int)ART == COVER_GRID_SIZE, "cover decoder size");

// Suspend only at parser boundaries, never inside filesystem or audio HAL.
// One job owns one file. Discarding its stack is safe at every yield point.
static HalFile file;
static const char *song;
static bool active, opened, changed, artwork;
static uint32_t slice;
#ifdef __arm__
#define SCRATCH __attribute__((section(".noinit"),aligned(8)))
static uint32_t stack[2304] SCRATCH;
static uint32_t *caller, *worker;
__attribute__((naked,noinline)) static void swap(uint32_t **, uint32_t *)
{
    __asm__ volatile("push {r4-r11,lr}\n"
                     "str sp,[r0]\n"
                     "mov sp,r1\n"
                     "pop {r4-r11,pc}");
}
static void suspend(void) { swap(&worker,caller); }
#else
#include <ucontext.h>
#include <stdlib.h>
#include <stdio.h>
#define SCRATCH _Alignas(8)
static uint32_t stack[32768];
static ucontext_t caller,worker;
static void suspend(void) { swapcontext(&worker,&caller); }
#endif
typedef struct {
    Directory dir;
    uint32_t artist[GROUPS],title[GROUPS];
    uint16_t owner[GROUPS];
    uint8_t number[SONGS];
    TrackTags tags;
    HalDirEntry entry;
} ScanArena;
_Static_assert(sizeof(ScanArena)<=69*1024,"scan arena");
static SCRATCH union {
    TrackTags tags;
    ScanArena scan;
    uint8_t arena[69*1024];
    struct {
        union {
            uint8_t work[53*1024];
            struct { uint8_t arena[45*1024]; uint16_t pixels[4096]; } background;
        };
        uint16_t decoded[4096],saved[4096];
    } reel;
} scratch;
static uint16_t *thumbnail;
static bool decoded_cover;
bool media_busy(void) { return active && !thumbnail && !indexing; }
// USB notices and album browsing are mutually exclusive. Three more sleeves
// occupy the unpublished now-playing image. The fifth lives above the arena.
uint16_t notice_strip[4096];
uint16_t *sleeve_buffer(unsigned n)
{
    if (n==5) return scratch.reel.background.pixels;
    return n<3 ? media.art+4096*n : n==3 ? notice_strip : scratch.reel.saved;
}

void art_checkpoint(void)
{
#ifdef __arm__
    if (hal_clock_microseconds()-slice>=1500) suspend();
#else
    // Headless SDL advances its clock only between app_step calls.
    if (++slice>=96) suspend();
#endif
}

static bool read_bytes(void *ctx, uint32_t offset, void *target, uint32_t bytes)
{
    art_checkpoint();
    HalFile *file = ctx;
    return offset <= file->size && bytes <= file->size - offset &&
           hal_file_read(*file, offset, target, bytes);
}

// Prefer saturated midtones to borders or typography. Bound all three
// components so white labels stay legible even with a very light cover.
static uint16_t tint(const uint16_t *thumb)
{
    unsigned sum[3] = {0}, total = 0;
    for (unsigned i = 0; i < ART*ART; i += 11) {
        unsigned c = thumb[i], r = (c >> 11) * 2, g = (c >> 5) & 63, b = (c & 31) * 2;
        unsigned hi = r > g ? r : g, lo = r < g ? r : g;
        if (b > hi) hi = b;
        if (b < lo) lo = b;
        unsigned w = 1 + (hi - lo) * (hi - lo);
        sum[0] += r*w;
        sum[1] += g*w;
        sum[2] += b*w;
        total += w;
    }
    return (uint16_t)((sum[0]/total/6 << 11) | (sum[1]/total/3 << 5) | sum[2]/total/6);
}

static bool decode(ByteSource bytes, uint32_t offset, uint32_t length)
{
    if (!length || length > 2*1024*1024) return false;
#ifndef __arm__
    if (getenv("FERRITE_TRACE")) printf("art begin %s\n",song);
#endif
    ImageSource source = {bytes.read, bytes.context, offset, length};
    bool bg=thumbnail==sleeve_buffer(5);
    bool ok=thumbnail ?
        cover_image_decode(source,bg ? scratch.reel.background.arena : scratch.reel.work,
                           bg ? sizeof scratch.reel.background.arena : sizeof scratch.reel.work,
                           scratch.reel.decoded,thumbnail)==COVER_IMAGE_OK :
        cover_image_decode(source,scratch.arena,sizeof scratch.arena,media.art,NULL)==COVER_IMAGE_OK;
    if (ok && !thumbnail) media.color=tint(media.art);
    return ok;
}

static void close_file(void)
{
    if (opened) hal_file_close(&file);
    opened=false;
}

static void load(const char *path)
{
    ByteSource bytes = {read_bytes, &file};
    TrackTags *tags=&scratch.tags;
    if (track_tags_read(bytes, file.size, track_tags_format_for_name(path), tags)) {
        TagPictureReader reader = {0};
        ByteSource image;
        for (unsigned i = 0; !thumbnail && i < PATH_BYTES; ++i) {
            media.title[i] = tags->text[TAG_TITLE][i];
            media.artist[i] = tags->text[TAG_ARTIST][i];
            media.album[i] = tags->text[TAG_ALBUM][i];
        }
        if (!thumbnail) media.duration = tags->duration_ms;
        TagPicture picture=tags->picture;
        changed=true;
        artwork=true;
        suspend();
        if (tags_open_picture(&reader, bytes, file.size, &picture, &image))
            decoded_cover = decode(image, picture.offset, picture.length);
    }
    if (!artwork) { artwork=true; suspend(); }
    close_file();
    if (decoded_cover) return;
    char name[PATH_BYTES];
    unsigned start = 0;
    for (unsigned i = 0; path[i]; ++i) {
        name[i] = path[i];
        if (path[i] == '/') start = i+1;
    }
    if (start + sizeof "cover.jpg" > sizeof name) return;
    const char *names[] = {"cover.jpg", "cover.png"};
    for (unsigned i = 0; i < 2 && !decoded_cover; ++i) {
        for (unsigned j = 0; j < sizeof "cover.jpg"; ++j) name[start+j] = names[i][j];
        art_checkpoint();
        if ((opened=hal_file_open(&file, name))) {
            decoded_cover = decode(bytes, 0, file.size);
            close_file();
        }
    }
}

static void run_job(void)
{
    load(song);
    close_file();
    if (!thumbnail) media.cover=decoded_cover;
    changed|=decoded_cover;
    active=false;
#ifndef __arm__
    if (getenv("FERRITE_TRACE")) printf("art done=%u %s\n",decoded_cover,song);
#endif
    suspend();
}

bool cancel_media(void)
{
    bool interrupted=active;
#ifndef __arm__
    if (active && getenv("FERRITE_TRACE")) printf("art cancel %s\n",song);
#endif
    close_file();
    changed=active=artwork=false;
    return interrupted;
}

static void launch(void (*job)(void))
{
#ifdef __arm__
    worker=stack+sizeof stack/sizeof *stack-9;
    worker[8]=(uintptr_t)job;
#else
    getcontext(&worker);
    worker.uc_stack.ss_sp=stack;
    worker.uc_stack.ss_size=sizeof stack;
    worker.uc_link=&caller;
    makecontext(&worker,job,0);
#endif
    active=true;
}

#include "index_scan.h"

void read_media(const char *name)
{
    album_abort();
    album_invalidate_pixels();
    cancel_media();
    decoded_cover=media.cover=false;
    media.color=media.duration=media.bytes=0;
    media.title[0]=media.artist[0]=media.album[0]=0;
    if (!(opened=hal_file_open(&file,name))) return;
    media.bytes=file.size;
    song=name;
    launch(run_job);
}

void sleeve_stop(void)
{
    if (!thumbnail) return;
    album_cancel_load();
    cancel_media();
    thumbnail=NULL;
}

void sleeve_start(const char *name,uint16_t *out)
{
    cancel_media();
    thumbnail=out;
    decoded_cover=false;
    if (!(opened=hal_file_open(&file,name))) return;
    song=name;
    launch(run_job);
}

bool sleeve_pump(unsigned *hashes,unsigned *unique)
{
    if (active) media_step(false,true);
    if (active) return false;
    if (decoded_cover) {
        uint16_t *tile=scratch.reel.decoded;
        unsigned key=hash_update(HASH_START,tile,8192);
        unsigned n=*unique,i=0;
        while (i<n && hashes[i]!=key) i++;
        if (i==n && n<4) {
            hashes[n]=key;
            *unique=n+1;
            if (!n) memcpy(thumbnail,tile,8192);
            else if (n==1) {
                uint16_t *prev=(uint16_t *)scratch.reel.work;
                memcpy(prev,thumbnail,8192);
                for (i=0;i<4;i++) rt_tile(thumbnail,4096,i%2 ? tile : prev,4096,i);
            } else {
                if (n==2)
                    for (i=0;i<32;i++) memcpy(thumbnail+2080+i*64,thumbnail+i*64,64);
                rt_tile(thumbnail,4096,tile,4096,n);
            }
        }
    } else if (!*unique) memset(thumbnail,0x21,8192);
    sleeve_stop();
    return true;
}

bool media_step(bool playing,bool visible)
{
    if (!active || (artwork && !visible)) return false;
#ifdef __arm__
    if (playing && hal_audio_stats().buffered_ms<35) return false;
    slice=hal_clock_microseconds();
    swap(&caller,worker);
#else
    (void)playing;
    slice=0;
    swapcontext(&caller,&worker);
#endif
    bool redraw=changed;
    changed=false;
    return redraw;
}

// Keep the analyser at 22.05 or 24 kHz. Lower-rate source tracks are
// already interpolated to a supported output rate by the board engine.
static unsigned wave_stride(unsigned rate)
{
#ifdef __arm__
    // Match repeat_for(): e.g. 32 kHz is sent to DMA at 96 kHz.
    for (unsigned repeat=1; repeat<=6; ++repeat) {
        switch (rate*repeat) {
            case 44100: case 48000: return 2;
            case 88200: case 96000: return 4;
            case 176400: case 192000: return 8;
        }
    }
#else
    if (rate<=24000) return 1;
#endif
    return rate>96000 ? 8 : rate>48000 ? 4 : 2;
}

#ifdef __arm__
extern uint32_t *board_audio_stream_ring(uint32_t *frames);
extern uint32_t board_audio_stream_consumed(void);
#else
#include <stdatomic.h>
typedef struct SimDecoder SimDecoder;
enum { SIM_FRAMES = WAVE_SAMPLES*8 };
static atomic_uint latest[SIM_FRAMES];
static atomic_uint latest_end;
static uint16_t pcm16(float sample)
{
    float v=sample*32768;
    return (uint16_t)(int)(v < -32768 ? -32768 : v > 32767 ? 32767 : v);
}
uint64_t __real_sim_decoder_read_stereo(SimDecoder *, float *, uint64_t);
uint64_t __wrap_sim_decoder_read_stereo(SimDecoder *d, float *out, uint64_t n)
{
    uint64_t frames = __real_sim_decoder_read_stereo(d, out, n);
    unsigned end=atomic_load_explicit(&latest_end,memory_order_relaxed);
    for (uint64_t i=frames>SIM_FRAMES ? frames-SIM_FRAMES : 0; i<frames; ++i) {
        uint32_t pair=pcm16(out[2*i]) | (uint32_t)pcm16(out[2*i+1])<<16;
        atomic_store_explicit(&latest[end++ % SIM_FRAMES],pair,memory_order_relaxed);
    }
    atomic_store_explicit(&latest_end,end,memory_order_release);
    return frames;
}
#endif

void sample_pcm(WaveSample *samples, unsigned rate)
{
    unsigned stride=wave_stride(rate), span=stride*WAVE_SAMPLES;
#ifdef __arm__
    uint32_t count;
    const uint32_t *ring=board_audio_stream_ring(&count);
    uint32_t next=board_audio_stream_consumed();
    // clear_played() recycles the slots behind DMA. Only read queued frames.
    if (span>=count || hal_audio_stats().buffered_ms<24) {
        for (unsigned i=0; i<WAVE_SAMPLES; ++i) samples[i]=(WaveSample){0};
        return;
    }
    unsigned at=next%count;
#else
    unsigned at=atomic_load_explicit(&latest_end,memory_order_acquire)-span;
#endif
    for (unsigned i=0; i<WAVE_SAMPLES; ++i) {
        int l=0,r=0;
        for (unsigned j=0; j<stride; ++j) {
#ifdef __arm__
            l+=(int32_t)ring[2*at]>>16;
            r+=(int32_t)ring[2*at+1]>>16;
            if (++at==count) at=0;
#else
            uint32_t pair=atomic_load_explicit(&latest[at++%SIM_FRAMES],memory_order_relaxed);
            l+=(int16_t)pair;
            r+=(int16_t)(pair>>16);
#endif
        }
        samples[i]=(WaveSample){l/(int)stride,r/(int)stride};
    }
}
