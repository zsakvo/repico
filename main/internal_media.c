#include "esp_partition.h"
#include "esp_rom_crc.h"
#include "esp_vfs_fat.h"
#include <string.h>

// ESP-IDF v6.1 WL v2, 4 KiB sectors. wl_mount may initialize unknown metadata
// before FAT is checked. Check both state headers and geometry read-only first.
bool mount_internal(void)
{
    const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                              ESP_PARTITION_SUBTYPE_DATA_FAT,"storage");
    enum { sector=4096, bytes=0x500000, record=16, config=bytes-sector,
           state=((64 + (bytes/sector)*record + sector - 1) / sector) * sector };
    if (!p || p->address != 0x410000 || p->size != bytes || p->erase_size != sector) return false;
    uint32_t cfg[9], a[16], b[16];
    if (esp_partition_read(p,config,cfg,sizeof(cfg)) ||
        esp_partition_read(p,config-2*state,a,sizeof(a)) ||
        esp_partition_read(p,config-state,b,sizeof(b))) return false;
    if (cfg[0] || cfg[1] != bytes || cfg[2] != sector || cfg[3] != sector || cfg[5] != record ||
        cfg[6] != 2 || cfg[8] != esp_rom_crc32_le(UINT32_MAX,(const uint8_t *)cfg,32)) return false;
    if (memcmp(a,b,sizeof(a)) || a[6] != 2 || a[5] != sector ||
        a[1] != (config-2*state)/sector || a[0] >= a[1] || a[2] >= a[1] ||
        a[15] != esp_rom_crc32_le(UINT32_MAX,(const uint8_t *)a,60)) return false;
    esp_vfs_fat_mount_config_t mount = VFS_FAT_MOUNT_DEFAULT_CONFIG();
    mount.max_files = 24;
    static wl_handle_t handle;
    return !esp_vfs_fat_spiflash_mount_rw_wl("/flash","storage",&mount,&handle);
}
