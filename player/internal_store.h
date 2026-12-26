// Included after board/storage.c: use the same mounted volume and cache as
// playback. Never give other HAL clients a writable internal BlockDevice.
#include <string.h>
// Only this cache may grow. Restore the read-only volume on every exit.
bool index_write(uint32_t offset,const void *data,uint32_t size);
bool index_write(uint32_t offset,const void *data,uint32_t size)
{
    FatVolume *v=mounted(INTERNAL_VOLUME);
    if (!v) return false;
    const char *path="/.ferrite/index.bin";
    FatFile f;
    v->device.write=emmc_volume_write;
    bool ok=fat_open(v,path,&f);
    if (!ok || f.size<offset+size) {
        uint32_t cap=(offset+size+65535)&~65535u;
        if (ok) fat_grow(v,path,cap);
        else fat_reserve(v,path,cap);
        ok=fat_open(v,path,&f);
    }
    if (ok) ok=fat_write(v,&f,offset,data,size);
    v->device.write=NULL;
    return ok;
}
bool ferrite_store(const char *path, const void *data, uint32_t size);
bool ferrite_store(const char *path, const void *data, uint32_t size)
{
    FatVolume *v = mounted(INTERNAL_VOLUME);
    if (!v) return false;
    FatFile file;
    v->device.write = emmc_volume_write;
    FatReserveResult r = fat_reserve(v, path, size);
    bool ok = (r == FAT_RESERVE_CREATED || r == FAT_RESERVE_EXISTS) &&
              fat_open(v, path, &file) && file.size == size &&
              fat_write(v, &file, 0, data, size);
    v->device.write = NULL;
    // Validate the new copy before allowing the journal to alternate again.
    uint32_t sector[FAT_SECTOR_SIZE/4];
    if (ok) ok = fat_open(v, path, &file);
    for (uint32_t at = 0; ok && at < size; at += FAT_SECTOR_SIZE) {
        ok = fat_read(v, &file, at, sector, sizeof sector) &&
             !memcmp(sector, (const uint8_t *)data + at, sizeof sector);
    }
    return ok;
}
