#include "player.h"
#include "hal/storage.h"
#include <string.h>

// FAL2: header, album and artist records, path offsets (including sentinel),
// deduplicated thumbnails and a packed UTF-8 path pool.
typedef struct { uint32_t magic, albums, tracks, stride, artists; } Header;
typedef struct {
    Album item;
    uint32_t id, loaded;
    uint16_t pixels[1600];
} Slot;
_Static_assert(sizeof(Album)==156,"FAL2 record");
static Header h;
static Slot slots[5];
static unsigned center, offsets, images, count, base;
void album_focus(unsigned index) { center=index; }
static HalFile file;
static bool opened;

void album_close(void)
{
    if (opened) hal_file_close(&file);
    opened=false;
}

static bool open_index(void)
{
    if (opened) return true;
    if (!hal_file_open(&file,"/:internal/.ferrite/albums.bin")) return false;
    opened=true;
    if (hal_file_read(file,0,&h,sizeof h) && h.magic==0x324c4146 &&
        h.artists && h.artists<=h.albums &&
        h.stride==sizeof(Album) && h.albums && h.albums<=h.tracks && h.tracks<=1000000) {
        offsets=sizeof h+(h.albums+h.artists)*sizeof(Album);
        images=offsets+4*(h.tracks+1);
        if (images<=file.size) return true;
    }
    album_close();
    return false;
}

bool album_path(unsigned index,char *path)
{
    uint32_t pos[2];
    if (!open_index() || index>=h.tracks ||
        !hal_file_read(file,offsets+4*index,pos,sizeof pos)) return false;
    unsigned n=pos[1]-pos[0];
    if (pos[0]<images || pos[1]>file.size || n<3 || n>PATH_BYTES ||
        !hal_file_read(file,pos[0],path,n) || path[0]!='/' || path[n-1]) return false;
    for (unsigned i=1;i<n-1;i++)
        if (!path[i] || path[i]=='\\' || (path[i-1]=='/' && (path[i]=='.'||path[i]=='/')))
            return false;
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
    return s && s->loaded==sizeof s->pixels ? s->pixels : NULL;
}

// One read per pass after opening. Choose the most urgent slot anew on
// every pass so reversal cancels prefetch without a queue or stale writes.
bool album_step(View *v)
{
    if (v->scanning) {
        for (unsigned i=0;i<5;i++) slots[i].id=0;
        v->scanning=false;
        if (!open_index()) goto bad;
        count=v->count=v->artists ? h.artists : h.albums;
        base=v->artists ? h.albums : 0;
        if (v->selected>=v->count) v->selected=0;
    }
    if (!v->count) return false;
    center=v->selected;
    static const int8_t order[]={0,1,-1,2,-2};
    for (unsigned i=0;i<5;i++) {
        int rel=order[i];
        Slot *s=lookup(rel);
        if (!s) {
            for (unsigned j=0;j<5;j++) {
                unsigned d=(slots[j].id+count-center-1)%count;
                if (!slots[j].id || (d>2 && d+2<count)) { s=&slots[j]; break; }
            }
            if (!s) goto bad;
            s->id=id_at(rel);
            s->loaded=0;
            Album *a=&s->item;
            unsigned limit=v->artists ? h.albums : h.tracks;
            if (!hal_file_read(file,sizeof h+(base+s->id-1)*sizeof *a,a,sizeof *a) ||
                !a->count || a->count>limit || a->first>limit-a->count ||
                a->cover>=(file.size-images)/sizeof s->pixels) goto bad;
            a->title[79]=a->artist[63]=0;
            return true;
        }
        if (s->loaded<sizeof s->pixels) {
            unsigned n=sizeof s->pixels-s->loaded;
            if (n>1024) n=1024;
            if (!hal_file_read(file,images+s->item.cover*sizeof s->pixels+s->loaded,
                               (uint8_t *)s->pixels+s->loaded,n)) goto bad;
            s->loaded+=n;
            return s->loaded==sizeof s->pixels;
        }
    }
    return false;
bad:
    album_close();
    v->count=0;
    return true;
}
