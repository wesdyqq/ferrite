#include "player.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "image/cover_image.h"
#include "tags_internal.h"
#include <stddef.h>

Media media;
_Static_assert((int)ART == COVER_GRID_SIZE, "cover decoder size");

static bool read_bytes(void *ctx, uint32_t offset, void *target, uint32_t bytes)
{
    hal_system_keep_alive();
    HalFile *file = ctx;
    return offset <= file->size && bytes <= file->size - offset &&
           hal_file_read(*file, offset, target, bytes);
}

// Prefer saturated midtones to borders or typography. Bound all three
// components so white labels stay legible even with a very light cover.
static uint16_t tint(const uint16_t *thumb)
{
    unsigned sum[3] = {0}, total = 0;
    for (unsigned i = 0; i < COVER_GRID_HALF_CELLS; i += 3) {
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
    // The decoder core is stopped only at a track boundary. Its temporary
    // arena is returned before the next audio module starts.
    uint32_t size;
    uint8_t *ram = hal_system_borrow_scratch(&size);
    if (!ram) return false;
    uint32_t small = COVER_GRID_HALF_CELLS * sizeof(uint16_t);
    bool ok = false;
    if (size > small) {
        uint16_t *thumb = (uint16_t *)(ram + size - small);
        ImageSource source = {bytes.read, bytes.context, offset, length};
        ok = cover_image_decode(source, ram, size-small, media.art, thumb) == COVER_IMAGE_OK;
        if (ok) media.color = tint(thumb);
    }
    hal_system_return_scratch();
    return ok;
}

void read_media(const char *path)
{
    static TrackTags tags;
    HalFile file;
    media.cover = false;
    media.color = media.duration = 0;
    media.bytes = 0;
    media.title[0] = media.artist[0] = media.album[0] = 0;
    if (!hal_file_open(&file, path)) return;
    media.bytes = file.size;
    ByteSource bytes = {read_bytes, &file};
    if (track_tags_read(bytes, file.size, track_tags_format_for_name(path), &tags)) {
        TagPictureReader reader = {0};
        ByteSource image;
        for (unsigned i = 0; i < PATH_BYTES; ++i) {
            media.title[i] = tags.text[TAG_TITLE][i];
            media.artist[i] = tags.text[TAG_ARTIST][i];
            media.album[i] = tags.text[TAG_ALBUM][i];
        }
        media.duration = tags.duration_ms;
        if (tags_open_picture(&reader, bytes, file.size, &tags.picture, &image))
            media.cover = decode(image, tags.picture.offset, tags.picture.length);
    }
    hal_file_close(&file);
    if (media.cover) return;
    char name[PATH_BYTES];
    unsigned start = 0;
    for (unsigned i = 0; path[i]; ++i) {
        name[i] = path[i];
        if (path[i] == '/') start = i+1;
    }
    if (start + sizeof "cover.jpg" > sizeof name) return;
    const char *names[] = {"cover.jpg", "cover.png"};
    for (unsigned i = 0; i < 2 && !media.cover; ++i) {
        for (unsigned j = 0; j < sizeof "cover.jpg"; ++j) name[start+j] = names[i][j];
        if (hal_file_open(&file, name)) {
            media.cover = decode(bytes, 0, file.size);
            hal_file_close(&file);
        }
    }
}

#ifdef __arm__
extern uint32_t *board_audio_stream_ring(uint32_t *frames);
extern uint32_t board_audio_stream_consumed(void);

void sample_pcm(int8_t *wave)
{
    uint32_t count;
    const uint32_t *ring = board_audio_stream_ring(&count);
    uint32_t end = board_audio_stream_consumed();
    // The most recent 448 stereo frames, in DMA order. Never modify the ring.
    unsigned at = (end % count + count - 4*ART) % count;
    for (unsigned i = 0; i < ART; ++i) {
        int32_t l = (int32_t)ring[2*at] >> 24, r = (int32_t)ring[2*at+1] >> 24;
        wave[i] = end >= 4*ART ? (l+r)/2 : 0;
        at += 4;
        if (at >= count) at -= count;
    }
}
#else
#include <stdatomic.h>
typedef struct SimDecoder SimDecoder;
static atomic_schar latest[ART];
uint64_t __real_sim_decoder_read_stereo(SimDecoder *, float *, uint64_t);
uint64_t __wrap_sim_decoder_read_stereo(SimDecoder *d, float *out, uint64_t n)
{
    uint64_t frames = __real_sim_decoder_read_stereo(d, out, n);
    for (unsigned i = 0; frames && i < ART; ++i) {
        unsigned at = 2 * (i * frames / ART);
        float s = (out[at] + out[at+1]) * 64;
        atomic_store_explicit(&latest[i], (int)(s < -128 ? -128 : s > 127 ? 127 : s),
                              memory_order_relaxed);
    }
    return frames;
}
void sample_pcm(int8_t *wave)
{
    for (unsigned i = 0; i < ART; ++i) wave[i] = atomic_load_explicit(&latest[i], memory_order_relaxed);
}
#endif
