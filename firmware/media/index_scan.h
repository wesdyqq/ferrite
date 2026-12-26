// Included by media.c. The tag parser, indexer and image decoder share the
// coroutine and arena; only one owns them at any instant.
#include "core/hash.h"
#include <string.h>
unsigned albums,artists,songs;
bool indexing,index_failed;
static HalDir dirs[14];
static unsigned depth;
static bool cached;
static HalFile cache;
static Record rec;
static char path[PATH_BYTES];
static unsigned ends[14];
static const char cache_path[]=CACHE_PATH;
Snapshot snapshot;
#ifndef __arm__
bool index_write(uint32_t offset,const void *data,uint32_t size)
{
    hal_file_reserve(cache_path,65536);
    hal_file_grow(cache_path,(offset+size+65535)&~65535u);
    return hal_file_write_at(cache_path,offset,data,size);
}
#endif

static void release_scan(void)
{
    while (depth) hal_dir_close(&dirs[--depth]);
    if (cached) hal_file_close(&cache);
    cached=false;
}

void album_abort(void)
{
    if (indexing) {
        release_scan();
        indexing=false;
        cancel_media();
    }
    sleeve_stop();
}

static unsigned digest(const char *s)
{
    return hash_update(HASH_START,s,strlen(s));
}

static void label(char *dst,const char *src,unsigned n)
{
    unsigned len=strlen(src);
    if (len>=n) {
        len=n-1;
        while (len && (src[len]&192)==128) len--;
    }
    memcpy(dst,src,len);
    dst[len]=0;
}

static bool remember(HalDirEntry *e,unsigned end)
{
    unsigned pos=RECORDS+songs*sizeof rec;
    if (cached && pos+sizeof rec<=cache.size && hal_file_read(cache,pos,&rec,sizeof rec) &&
        rec.size==e->size && rec.time==e->modified && rec.path[255]==0 &&
        !strcmp(path,rec.path) && rec.title[79]==0 && rec.artist[63]==0 &&
        rec.checksum==hash_update(HASH_START,&rec,sizeof rec-4)) return true;
    if (!(opened=hal_file_open(&file,path))) return false;
    TrackTags *t=&scratch.scan.tags;
    track_tags_read((ByteSource){read_bytes,&file},file.size,track_tags_format_for_name(path),t);
    close_file();
    memset(&rec,0,sizeof rec);
    rec.size=e->size;
    rec.time=e->modified;
    memcpy(rec.path,path,strlen(path)+1);
    path[end]=0;
    const char *folder=path;
    for (char *p=path;*p;p++) if (*p=='/') folder=p+1;
    if (depth==1) folder=end==1 ? "microSD" : "Internal";
    label(rec.title,*t->text[TAG_ALBUM] ? t->text[TAG_ALBUM] :
          folder,sizeof rec.title);
    label(rec.artist,*t->text[TAG_ALBUM_ARTIST] ? t->text[TAG_ALBUM_ARTIST] :
          *t->text[TAG_ARTIST] ? t->text[TAG_ARTIST] : "—",sizeof rec.artist);
    for (char *p=t->text[TAG_TRACK];*p>='0' && *p<='9';p++)
        rec.number=rec.number*10+*p-'0';
    rec.checksum=hash_update(HASH_START,&rec,sizeof rec-4);
    return index_write(pos,&rec,sizeof rec);
}

static bool collect(HalDirEntry *e,unsigned end)
{
    if (songs==SONGS || !remember(e,end)) return false;
    ScanArena *s=&scratch.scan;
    unsigned artist=digest(rec.artist),title=digest(rec.title),a=0,i=0;
    while (a<artists && s->artist[a]!=artist) a++;
    while (i<albums && (s->owner[i]!=a || s->title[i]!=title)) i++;
    Group *g=&s->dir.albums[i];
    if (i==albums) {
        if (albums==GROUPS) return false;
        if (a==artists) {
            s->artist[artists++]=artist;
            s->dir.artists[a]=(Group){songs,i,0,0};
        }
        s->dir.artists[a].count++;
        s->owner[i]=a;
        s->title[i]=title;
        *g=(Group){songs,songs,0,0};
        albums++;
    }
    // Keep an ordered permutation. No path strings move with the entries.
    unsigned at=g->first+g->count;
    while (at>g->first && s->number[s->dir.order[at-1]]>rec.number) at--;
    memmove(s->dir.order+at+1,s->dir.order+at,(songs-at)*2);
    s->dir.order[at]=songs;
    s->number[songs++]=rec.number>255 ? 255 : rec.number;
    g->count++;
    g->track=s->dir.order[g->first];
    for (unsigned j=i+1;j<albums;j++) s->dir.albums[j].first++;
    return true;
}

static bool walk(void)
{
    HalDirEntry *e=&scratch.scan.entry;
    bool mounted=false;
    cached=hal_file_open(&cache,cache_path);
    // Invalidate before any in-place change. A cancelled walk cannot be
    // mistaken for a committed catalogue on the next boot.
    if (cached && !index_write(HEADER,&songs,4)) return false;
    for (unsigned root=0;root<2;root++) {
        const char *name=root ? "/" : "/:internal";
        memcpy(path,name,strlen(name)+1);
        if (!hal_dir_open(dirs,path)) continue;
        mounted=true;
        ends[0]=strlen(path);
        depth=1;
        while (depth) {
            art_checkpoint();
            unsigned end=ends[depth-1];
            path[end]=0;
            if (!hal_dir_next(&dirs[depth-1],e)) {
                hal_dir_close(&dirs[--depth]);
                continue;
            }
            if (e->hidden || e->name[0]=='.' || e->name[0]==':') continue;
            unsigned n=end+(end!=1),len=strlen(e->name);
            if (n+len>=PATH_BYTES) continue;
            if (end!=1) path[end]='/';
            memcpy(path+n,e->name,len+1);
            if (e->directory) {
                if (depth<14 && hal_dir_open(&dirs[depth],path)) ends[depth++]=n+len;
            } else if (music(e->name) && !collect(e,end)) return false;
        }
    }
    if (!songs) return mounted;
    Directory *d=&scratch.scan.dir;
    for (unsigned off=0;off<sizeof *d;off+=512) {
        if ((off>=albums*sizeof(Group) && off+512<=offsetof(Directory,artists)) ||
            (off>=offsetof(Directory,artists)+artists*sizeof(Group) &&
             off+512<=offsetof(Directory,order))) continue;
        if (off>=offsetof(Directory,order)+songs*2) break;
        unsigned n=sizeof *d-off;
        if (n>512) n=512;
        uint8_t *p=(uint8_t *)d+off;
        art_checkpoint();
        if (cached && hal_file_read(cache,off,&rec,n) && !memcmp(&rec,p,n)) continue;
        if (!index_write(off,p,n)) return false;
    }
    return true;
}

static void scan_job(void)
{
    index_failed=!walk();
    if (!index_failed && songs) {
        snapshot=(Snapshot){0x374c4146,songs,albums,artists,hal_storage_card_ready(),
                            snapshot.epoch+1,0};
        snapshot.check=hash_update(HASH_START,&snapshot,sizeof snapshot-4);
        unsigned zero=0;
        index_failed=!index_write(HEADER+32,&zero,2) || !index_write(HEADER,&snapshot,sizeof snapshot);
    }
#ifndef __arm__
    if (getenv("FERRITE_TRACE"))
        printf("index tracks=%u albums=%u artists=%u error=%d\n",songs,albums,artists,index_failed);
#endif
    release_scan();
    indexing=active=false;
    suspend();
}

void index_start(void)
{
    cancel_media();
    albums=artists=songs=0;
    indexing=true;
    index_failed=false;
    memset(&scratch.scan.dir,0,sizeof(Directory));
    launch(scan_job);
}

void index_pump(void) { media_step(false,true); }
unsigned album_progress(void) { return songs; }
bool album_error(void) { return index_failed; }
