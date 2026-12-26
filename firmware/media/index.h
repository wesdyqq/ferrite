#pragma once
#include "player.h"
#include "hal/storage.h"
#ifdef __arm__
#define CACHE_PATH "/:internal/.ferrite/index.bin"
#else
#define CACHE_PATH "/.echo/index.bin"
#endif
enum { GROUPS=1200, SONGS=10000, RECORDS=65536 };
enum { HEADER=RECORDS-512 };
typedef struct { uint32_t magic,songs,albums,artists,card,epoch,check; } Snapshot;
extern Snapshot snapshot;
bool index_write(uint32_t,const void *,uint32_t);
typedef struct {
    uint16_t track,first,count,slot;
} Group;
typedef struct {
    char path[PATH_BYTES],title[80],artist[64];
    uint32_t size,time,number;
    uint8_t reserved[96];
    uint32_t checksum;
} Record;
_Static_assert(sizeof(Record)==512,"cache sector");
typedef struct {
    Group albums[GROUPS],artists[GROUPS];
    uint16_t order[SONGS];
} Directory;
extern unsigned albums,artists,songs;
extern bool indexing,index_failed;
void index_start(void);
void index_pump(void);
void sleeve_start(const char *path,uint16_t *out);
bool sleeve_pump(unsigned *hashes,unsigned *unique);
void sleeve_stop(void);
void album_cancel_load(void);
void album_invalidate_pixels(void);
uint16_t *sleeve_buffer(unsigned n);
