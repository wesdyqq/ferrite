#include "player.h"
#include "core/hash.h"
#include "hal/language.h"
#include "settings/settings.h"
#include <string.h>

const char *const language_names[] = {"Русский","English","Deutsch","日本語","Español"};
const char *const language_codes[] = {"ru","en","de","ja","es"};
static const uint8_t slots[] = {LANGUAGE_RUSSIAN,LANGUAGE_ENGLISH,LANGUAGE_GERMAN,
                                LANGUAGE_JAPANESE,LANGUAGE_SPANISH};
enum { GLYPH_WORDS=17 };
static const uint16_t *atlas;
static unsigned glyphs;

bool load_language(unsigned id)
{
    // Both HALs reuse a single 12 KiB buffer. Detach before overwriting it.
    i18n_detach();
    glyphs=0;
    const uint8_t *pack;
    uint32_t size, end, sum;
    if (id>=UI_LANGS || !hal_language_pack(slots[id],&pack,&size) ||
        size<I18N_HEADER_BYTES+4) return false;
    size-=4;
    memcpy(&end,pack+8,4);
    memcpy(&sum,pack+size,4);
    if (end>size || (end&1) || (size-end)%(2*GLYPH_WORDS) ||
        hash_update(HASH_START,pack,size)!=sum || !i18n_attach(pack,end)) return false;
    atlas=(const uint16_t *)(pack+end);
    glyphs=(size-end)/(2*GLYPH_WORDS);
    return true;
}

const uint16_t *language_glyph(unsigned cp)
{
    unsigned lo=0, hi=glyphs;
    while (lo<hi) {
        unsigned mid=(lo+hi)/2;
        const uint16_t *record=atlas+GLYPH_WORDS*mid;
        if (*record==cp) return record+1;
        if (*record<cp) lo=mid+1; else hi=mid;
    }
    return NULL;
}

const uint16_t *language_atlas(size_t *count)
{
    *count = glyphs*GLYPH_WORDS;
    return glyphs ? atlas : (const uint16_t *)"";
}
