#include "player.h"
#include "hal/storage.h"
#include "core/hash.h"
#include <string.h>

#ifdef __arm__
size_t strlen(const char *s)
{
    const char *p=s;
    while (*p) ++p;
    return p-s;
}
int strcmp(const char *s, const char *t)
{
    while (*s && *s==*t) { ++s; ++t; }
    return (unsigned char)*s - (unsigned char)*t;
}
#endif

Preferences prefs;
const uint16_t frequencies[BANDS] = {60, 250, 1000, 4000, 12000};
static const int8_t curves[PRESET_COUNT][BANDS] = {
    [FLAT]      = {0,  0,  0,  0, 0},
    [POP]       = {2, -1,  2,  3, 1},
    [BASS]      = {6,  3,  0, -1, 0},
    [JAZZ]      = {3,  1, -1,  2, 3},
    [CLASSICAL] = {2,  0, -1,  0, 2}
};

const int8_t *eq_gains(void)
{
    return prefs.preset == CUSTOM ? prefs.eq : curves[prefs.preset];
}


void apply_eq(void)
{
    EqualizerCurve eq = {0};
    const int8_t *gains = eq_gains();
    for (unsigned i = 0; i < BANDS; ++i)
        if (gains[i]) eq.bands[eq.band_count++] = (EqualizerBand){
            .frequency_hz=frequencies[i], .gain_tenths=gains[i]*10, .q_hundredths=80};
    hal_audio_set_equalizer(&eq);
}

// Two independent A/B journals: normal shutdown changes only one sector.
// The path list is packed and written only when a star changes.
typedef struct Header { uint32_t magic, sequence, sum; } Header;
typedef struct State {
    Header header;
    Preferences data;
    uint8_t pad[512-sizeof(Header)-sizeof(Preferences)];
} State;
typedef struct Stars {
    Header header;
    uint32_t count, used;
    char paths[8192-sizeof(Header)-8];
} Stars;
_Static_assert(sizeof(State)==512 && sizeof(Stars)==8192, "journal alignment");
static State state;
static Stars stars;
static uint16_t offsets[FAVORITE_LIMIT];
#ifdef __arm__
extern bool ferrite_store(const char *, const void *, uint32_t);
#define HOME "/.ferrite/"
#define READ_PREFIX "/:internal"
#else
#define HOME "/.echo/"
#define READ_PREFIX ""
#define ferrite_store hal_file_write
#endif
static const char *const slots[] = {HOME "state0.bin", HOME "state1.bin",
                                    HOME "stars0.bin", HOME "stars1.bin"};
static const char *const reads[] = {READ_PREFIX HOME "state0.bin", READ_PREFIX HOME "state1.bin",
                                    READ_PREFIX HOME "stars0.bin", READ_PREFIX HOME "stars1.bin"};

static bool valid_path(const char *s, unsigned cap)
{
    if (s[0] != '/') return false;
    for (unsigned i = 1; i < cap && i < PATH_BYTES; ++i) {
        if (!s[i]) return i > 1 && s[i-1] != '/';
        if (s[i-1]=='/' && (s[i]=='.' || s[i]=='/')) return false;
    }
    return false;
}

static bool valid_stars(const Stars *s)
{
    if (s->count > FAVORITE_LIMIT || s->used > sizeof s->paths) return false;
    unsigned at = 0;
    for (unsigned i = 0; i < s->count; ++i) {
        if (at >= s->used || !valid_path(s->paths+at, s->used-at)) return false;
        at += strlen(s->paths+at)+1;
    }
    return at == s->used;
}

static bool valid_state(const Preferences *s)
{
    if (s->brightness < 1 || s->brightness > 10 || s->level > 50 || s->mode >= MODE_COUNT ||
        s->art > 2 || s->fav_queue > 1 || s->preset >= PRESET_COUNT || s->remainder_ms >= 1000 ||
        (s->path[0] && !valid_path(s->path, sizeof s->path))) return false;
    for (unsigned i=0; i<BANDS; ++i) if (s->eq[i] < -12 || s->eq[i] > 12) return false;
    return true;
}

static unsigned checksum(const Header *h, unsigned size)
{
    return hash_update(HASH_START ^ h->sequence, h+1, size-sizeof *h);
}

static void load(void *data, unsigned size, unsigned base)
{
    Header *best = data;
    // Startup only, before splash or track art uses this buffer.
    Header *tmp = (void *)media.art;
    for (unsigned i = base; i < base+2; ++i) {
        HalFile f;
        if (!hal_file_open(&f, reads[i])) continue;
        bool ok = f.size == size && hal_file_read(f, 0, tmp, size);
        hal_file_close(&f);
        if (!ok || tmp->magic != 0x33545246u+base || tmp->sum != checksum(tmp,size) ||
            (best->magic && (int32_t)(tmp->sequence-best->sequence) <= 0)) continue;
        if (base ? valid_stars((void *)tmp) : valid_state(&((State *)(void *)tmp)->data))
            memcpy(data, tmp, size);
    }
}

static void reindex(void)
{
    unsigned at = 0;
    for (unsigned i=0; i<stars.count; ++i) {
        offsets[i] = at;
        at += strlen(stars.paths+at)+1;
    }
}

void state_load(void)
{
    memset(&state,0,sizeof state);
    memset(&stars,0,sizeof stars);
    load(&state, sizeof state, 0);
    BOOT_LOG(state.header.magic ? "state: journal loaded" : "state: defaults");
    load(&stars, sizeof stars, 2);
    BOOT_LOG(stars.header.magic ? "stars: journal loaded" : "stars: empty");
    reindex();
    prefs = state.header.magic ? state.data : (Preferences){.brightness=6, .level=10, .preset=FLAT};
    if (prefs.language>=UI_LANGS) prefs.language=UI_RU;
    if (prefs.timer>=TIMERS) prefs.timer=0;
    if (!prefs.art) prefs.art=1;
    if (prefs.bt_on>1 || prefs.bt_count>BT_SAVED) prefs.bt_on=prefs.bt_count=0;
    for (unsigned i=0;i<prefs.bt_count;++i)
        prefs.paired[i].name[HAL_BLUETOOTH_NAME_CAPACITY-1]=0;
    if (prefs.dac_level_plus_one>51) prefs.dac_level_plus_one=0;
    state.data = prefs;
}

static bool save(void *data, unsigned size, unsigned base)
{
    Header *h = data;
    h->magic = 0x33545246u + base;
    ++h->sequence;
    h->sum = checksum(h,size);
    if (ferrite_store(slots[base+(h->sequence&1)],data,size)) return true;
    --h->sequence;
    return false;
}

bool state_save(void)
{
    if (memcmp(&state.data, &prefs, sizeof prefs)) {
        state.data = prefs;
        if (!save(&state,sizeof state,0)) {
            state.data.brightness = 0; // keep retrying on the next checkpoint
            return false;
        }
    }
    return true;
}

unsigned favorite_count(void) { return stars.count; }
const char *favorite(unsigned i) { return stars.paths+offsets[i]; }
int favorite_find(const char *path)
{
    for (unsigned i = 0; i < stars.count; ++i)
        if (!strcmp(path, favorite(i))) return (int)i;
    return -1;
}

StringId favorite_toggle(const char *path)
{
    if (!valid_path(path,PATH_BYTES)) return UI_CHOOSE;
    int pos = favorite_find(path);
    unsigned len = strlen(path)+1;
    // The caller supplies a stable copy, even when removing a row from stars.
    unsigned at = pos>=0 ? offsets[pos] : stars.used;
    if (pos >= 0) {
        stars.used -= len;
        memmove(stars.paths+at, stars.paths+at+len, stars.used-at);
        memset(stars.paths+stars.used, 0, len);
        --stars.count;
    } else {
        if (stars.count == FAVORITE_LIMIT || stars.used+len > sizeof stars.paths) return UI_FULL;
        memcpy(stars.paths+stars.used,path,len);
        stars.used += len;
        ++stars.count;
    }
    // Publish only after writing the alternate copy. Roll back in place
    // instead of keeping a second 8 KiB table in SRAM.
    hal_audio_service();
    bool ok = save(&stars,sizeof stars,2);
    hal_audio_service();
    if (!ok) {
        if (pos>=0) {
            memmove(stars.paths+at+len,stars.paths+at,stars.used-at);
            memcpy(stars.paths+at,path,len);
            stars.used+=len;
            ++stars.count;
        } else {
            stars.used-=len;
            memset(stars.paths+at,0,len);
            --stars.count;
        }
        return UI_STAR_FAILED;
    }
    reindex();
    return pos>=0 ? UI_REMOVED : UI_ADDED;
}
