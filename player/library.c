#include "player.h"
#include "hal/storage.h"
#include "index.h"
#include "hal/clock.h"
#include "core/hash.h"
#include <string.h>

typedef struct {
    Album item;
    uint32_t id, loaded;
    unsigned hashes[4],unique;
    uint16_t pixels[1600];
} Slot;
_Static_assert(sizeof(Album)==156,"FAL2 record");
static Slot slots[5];
static unsigned center,count,base;
static bool ready;
static Slot *loading;
static Record current;
void album_focus(unsigned index) { center=index; }
static HalFile file;
static bool opened;

void album_close(void)
{
    album_abort();
    loading=NULL;
    ready=false;
    if (opened) hal_file_close(&file);
    opened=false;
}

static bool record(unsigned id)
{
    return id<songs && hal_file_read(file,RECORDS+id*sizeof current,&current,sizeof current) &&
        current.checksum==hash_update(HASH_START,&current,sizeof current-4) &&
        current.path[0]=='/' && !current.path[255];
}

bool album_path(unsigned index,char *path)
{
    uint16_t id;
    if (!opened || index>=songs ||
        !hal_file_read(file,offsetof(Directory,order)+2*index,&id,2) || !record(id)) return false;
    memcpy(path,current.path,PATH_BYTES);
    return true;
}

static unsigned id_at(int rel)
{
    return (center+2*count+rel)%count+1;
}

static Slot *lookup(int rel)
{
    if (!opened || !count) return NULL;
    unsigned id=id_at(rel);
    for (unsigned i=0;i<5;i++) if (slots[i].id==id) return &slots[i];
    return NULL;
}

const Album *album_info(int rel)
{
    Slot *s=lookup(rel);
    return s ? &s->item : NULL;
}

const uint16_t *album_pixels(int rel)
{
    Slot *s=lookup(rel);
    return s && s->loaded ? s->pixels : NULL;
}

static char art_path[PATH_BYTES];
void album_cancel_load(void)
{
    loading=NULL;
}

bool album_step(View *v)
{
    if (v->scanning) {
        if (!ready) {
            if (!indexing) index_start();
            unsigned before=songs;
            index_pump();
            if (indexing) return before/16!=songs/16;
            ready=songs!=0;
            if (index_failed) goto bad;
            if (songs && !(opened=hal_file_open(&file,CACHE_PATH))) goto bad;
        }
        sleeve_stop();
        loading=NULL;
        for (unsigned i=0;i<5;i++) slots[i].id=0;
        v->scanning=false;
        count=v->count=v->artists ? artists : albums;
        base=v->artists ? offsetof(Directory,artists) : 0;
        if (v->selected>=v->count) v->selected=0;
        album_motion(0,hal_clock_milliseconds());
        if (!count) return true;
    }
    if (!v->count) return false;
    center=v->selected;
    static const int8_t order[]={0,1,-1,2,-2};
    // Load one sleeve for each visible album before extending mosaics.
    for (unsigned i=0;i<10;i++) {
        int rel=order[i%5];
        Slot *s=lookup(rel);
        if (!s) {
            for (unsigned j=0;j<5;j++) {
                unsigned d=(slots[j].id+count-center-1)%count;
                if (!slots[j].id || (d>2 && d+2<count)) { s=&slots[j]; break; }
            }
            if (!s) goto bad;
            if (s==loading) sleeve_stop();
            s->id=id_at(rel);
            s->loaded=s->unique=0;
            Album *a=&s->item;
            Group g;
            if (!hal_file_read(file,base+(s->id-1)*sizeof g,&g,sizeof g) ||
                !g.count || !record(g.track)) goto bad;
            memcpy(a->title,current.title,sizeof a->title);
            memcpy(a->artist,current.artist,sizeof a->artist);
            if (v->artists) {
                memcpy(a->title,current.artist,sizeof a->artist);
                a->artist[0]=0;
            }
            a->count=g.count;
            a->first=g.first;
            a->cover=g.track;
            a->title[79]=a->artist[63]=0;
            return true;
        }
        if (i<5 && s->loaded) continue;
        if (s->unique<4 && s->loaded<(v->artists ? 1 : s->item.count)) {
            if (loading!=s) {
                sleeve_stop();
                if (v->artists) {
                    if (!record(s->item.cover)) goto bad;
                    memcpy(art_path,current.path,PATH_BYTES);
                } else if (!album_path(s->item.first+s->loaded,art_path)) goto bad;
                sleeve_start(art_path,s->pixels);
                loading=s;
            }
            unsigned before=s->unique;
            if (!sleeve_pump(s->hashes,&s->unique)) return false;
            loading=NULL;
            s->loaded++;
            return s->loaded==1 || s->unique!=before;
        }
    }
    return false;
bad:
    album_close();
    index_failed=true;
    v->scanning=false;
    v->count=0;
    return true;
}
