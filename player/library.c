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
    uint16_t disk;
} Slot;
static Slot slots[6];
static unsigned next_art;
static bool attempted;
static unsigned center,count,base;
static bool ready;
static bool refresh;
static uint16_t allocated;
static Slot *loading;
static Record current;
void album_focus(unsigned index) { center=index; }
static HalFile file;
static bool opened;
void album_invalidate_pixels(void)
{
    for (unsigned i=0;i<5;i++) slots[i].id=0;
}

void album_refresh(void)
{
    album_close();
    refresh=true;
}

void album_close(void)
{
    attempted=false;
    next_art=0;
    album_abort();
    loading=NULL;
    album_invalidate_pixels();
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
    return s && s->loaded ? sleeve_buffer(s-slots) : NULL;
}

static char art_path[PATH_BYTES];
void album_cancel_load(void)
{
    loading=NULL;
}

static bool resume_index(void)
{
    if (!(opened=hal_file_open(&file,CACHE_PATH))) return false;
    Snapshot *p=&snapshot;
    if (!hal_file_read(file,HEADER,p,sizeof *p) || p->magic!=0x374c4146 ||
        p->check!=hash_update(HASH_START,p,sizeof *p-4) ||
        !p->artists || p->artists>p->albums || p->albums>GROUPS ||
        p->albums>p->songs || p->songs>SONGS || file.size<RECORDS+p->songs*512 ||
        p->card!=hal_storage_card_ready() || refresh) {
        album_close();
        return false;
    }
    songs=p->songs;
    albums=p->albums;
    artists=p->artists;
    if (!hal_file_read(file,HEADER+32,&allocated,sizeof allocated) || allocated>albums)
        allocated=0;
    index_failed=false;
    return true;
}

// Each image has its own commit marker. Metadata remains usable on a full disk.
static bool cache_art(Slot *s,bool save)
{
    unsigned id=base && s!=slots+5 ? s->item.first : s->id-1;
    if (!s->disk) {
        if (!save || allocated>=albums) return false;
        s->disk=++allocated;
        if (!index_write(HEADER+32,&allocated,2) ||
            !index_write(id*sizeof(Group)+offsetof(Group,slot),&s->disk,2)) return false;
    }
    if (s->disk>albums) return false;
    unsigned at=RECORDS+songs*512+(s->disk-1)*8704;
    uint16_t *pixels=sleeve_buffer(s-slots);
    uint32_t key[2]={snapshot.epoch*GROUPS+id,0};
    if (!save)
        return at+8704<=file.size && hal_file_read(file,at,key,sizeof key) &&
            key[0]==snapshot.epoch*GROUPS+id && hal_file_read(file,at+512,pixels,8192) &&
            key[1]==hash_update(HASH_START,pixels,8192);
    key[1]=hash_update(HASH_START,pixels,8192);
    if (!index_write(at+512,pixels,8192) || !index_write(at,key,sizeof key)) return false;
    if (file.size<at+8704) {
        hal_file_close(&file);
        opened=hal_file_open(&file,CACHE_PATH);
    }
    return opened;
}

unsigned album_total(bool tracks)
{
    return ready ? (tracks ? songs : albums) : UINT32_MAX;
}

static void prepare(void)
{
    if (!indexing && resume_index()) { ready=true; return; }
    if (!indexing) index_start();
    index_pump();
    if (indexing) return;
    attempted=true;
    if (index_failed) return;
    refresh=false;
    allocated=0;
    next_art=0;
    if (songs && !(opened=hal_file_open(&file,CACHE_PATH))) index_failed=true;
    ready=!index_failed;
}

// One unclaimed album per job. Its output uses the tail of the decoder
// workspace, never playback pixels, the notice strip or the five reel slots.
void album_background(void)
{
    if (media_busy()) return;
    if (!ready) {
        if (!attempted) prepare();
        return;
    }
    Slot *s=slots+5;
    if (!opened || next_art>=albums || (!loading && allocated==albums)) return;
    if (!loading) {
        Group g;
        if (!hal_file_read(file,next_art*sizeof g,&g,sizeof g) || g.slot ||
            !g.count || g.first+g.count>songs || !album_path(g.first,art_path)) {
            next_art++;
            return;
        }
        s->id=next_art+1;
        s->item.first=g.first;
        s->item.count=g.count;
        s->disk=s->unique=s->loaded=0;
        sleeve_start(art_path,sleeve_buffer(5));
        loading=s;
    }
    if (loading==s && sleeve_pump(s->hashes,&s->unique)) {
        if (++s->loaded<s->item.count && s->unique<4 &&
            album_path(s->item.first+s->loaded,art_path)) {
            sleeve_start(art_path,sleeve_buffer(5));
            loading=s;
            return;
        }
        // A foreground request may have populated this album meanwhile.
        // Never persist a failed decode with the smaller background arena.
        if (s->unique) cache_art(s,true);
        next_art++;
    }
}

bool album_step(View *v)
{
    if (v->scanning) {
        if (!ready) {
            unsigned before=songs;
            prepare();
            if (indexing) return before/16!=songs/16;
            if (index_failed) goto bad;
        }
        sleeve_stop();
        cancel_media();
        media.cover=false;
        loading=NULL;
        album_invalidate_pixels();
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
    // Check all disk hits before touching a decoder, then prioritize first
    // images over mosaics. Keep an in-flight job if it is still visible.
    for (unsigned i=0;i<15;i++) {
        int rel=order[i%5];
        Slot *s=lookup(rel);
        if (!s) {
            for (unsigned j=0;j<5;j++) {
                unsigned d=(slots[j].id+count-center-1)%count;
                if (!slots[j].id || (d>2 && d+2<count)) { s=&slots[j]; break; }
            }
            if (!s) goto bad;
            if (s==loading || loading==slots+5) sleeve_stop();
            s->id=id_at(rel);
            s->loaded=s->unique=0;
            Album *a=&s->item;
            Group g;
            if (!hal_file_read(file,base+(s->id-1)*sizeof g,&g,sizeof g) ||
                !g.count || (base ? g.first>=albums : g.first+g.count>songs) ||
                !record(g.track)) goto bad;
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
            if (base && !hal_file_read(file,g.first*sizeof g,&g,sizeof g)) goto bad;
            s->disk=g.slot;
            if (cache_art(s,false)) s->loaded=a->count;
            return rel>=-1 && rel<=1;
        }
        if (i<5 || (i<10 && s->loaded)) continue;
        if (s->unique<4 && s->loaded<(v->artists ? 1 : s->item.count)) {
            if (loading!=s) {
                sleeve_stop();
                if (v->artists) {
                    if (!record(s->item.cover)) goto bad;
                    memcpy(art_path,current.path,PATH_BYTES);
                } else if (!album_path(s->item.first+s->loaded,art_path)) goto bad;
                sleeve_start(art_path,sleeve_buffer(s-slots));
                loading=s;
            }
            unsigned before=s->unique;
            if (!sleeve_pump(s->hashes,&s->unique)) return false;
            loading=NULL;
            s->loaded++;
            if (!base && (s->loaded==s->item.count || s->unique==4 || (s->loaded==1 && s->unique)))
                cache_art(s,true);
            return (rel>=-1 && rel<=1) && (s->loaded==1 || s->unique!=before);
        }
    }
    if (!album_moving()) album_background();
    return false;
bad:
    album_close();
    attempted=true;
    index_failed=true;
    v->scanning=false;
    v->count=0;
    return true;
}
