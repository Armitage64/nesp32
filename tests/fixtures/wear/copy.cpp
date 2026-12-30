/* A file copied to ESP-IDF's wear levelling as a computer copies one to the
 * USB drive, 4 KB at a time and not from the start of a flash sector, and
 * read back so, on a flash that is an array. Prints how many of its 512-byte
 * sectors came back wrong, over a spare sector that starts in many places.
 *
 *   copy <0: straight to the wear levelling, 1: through firmware/main/wear.c>
 */
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "Partition.h"      /* 6.x's WL_Flash.h no longer includes it */
#include "WL_Ext_Safe.h"
#include "esp_partition.h"
#include "wear_levelling.h"

#define SECTOR 512u
#define PIECE 4096u
#define FILE_SECTORS 1200u

static std::vector<uint8_t> flash;
static WL_Ext_Safe *wear;

Partition::Partition(const esp_partition_t *p) { partition = p; }
Partition::~Partition() {}
size_t Partition::get_flash_size() { return partition->size; }
size_t Partition::get_sector_size() { return PIECE; }
bool Partition::is_readonly() { return false; }
esp_err_t Partition::erase_sector(size_t sector) { return erase_range(sector * PIECE, PIECE); }
esp_err_t Partition::erase_range(size_t at, size_t size)
{
    memset(&flash[at], 0xFF, size);
    return ESP_OK;
}
esp_err_t Partition::write(size_t at, const void *from, size_t size)
{
    for (size_t i = 0; i < size; i++) {
        flash[at + i] &= ((const uint8_t *)from)[i];
    }
    return ESP_OK;
}
esp_err_t Partition::read(size_t at, void *to, size_t size)
{
    memcpy(to, &flash[at], size);
    return ESP_OK;
}

extern "C" {
esp_err_t __real_wl_read(wl_handle_t, size_t from, void *to, size_t size)
{
    return wear->read(from, to, size);
}
esp_err_t __real_wl_write(wl_handle_t, size_t to, const void *from, size_t size)
{
    return wear->write(to, from, size);
}
esp_err_t __wrap_wl_read(wl_handle_t handle, size_t from, void *to, size_t size);
esp_err_t __wrap_wl_write(wl_handle_t handle, size_t to, const void *from, size_t size);
}

static int copy(bool wrapped, int moved)
{
    esp_partition_t partition = {0x200000, PIECE, false};
    flash.assign(partition.size, 0xFF);
    Partition part(&partition);
    WL_Ext_Safe layer;
    wear = &layer;
    wl_ext_cfg_t cfg = {};
    cfg.wl_partition_size = partition.size;
    cfg.wl_page_size = cfg.flash_sector_size = PIECE;
    cfg.wl_update_rate = 16;
    cfg.wl_pos_update_record_size = 16;
    cfg.version = 2;
    cfg.wl_temp_buff_size = 32;
    cfg.fat_sector_size = SECTOR;
    if (layer.config((wl_config_t *)&cfg, &part) != ESP_OK || layer.init() != ESP_OK) {
        exit(2);
    }
    for (int i = 0; i < moved; i++) {
        layer.flush();                  /* the spare sector, on by one */
    }
    std::vector<uint8_t> file(FILE_SECTORS * SECTOR), back(file.size());
    for (auto &byte : file) {
        byte = (uint8_t)rand();
    }
    size_t base = 20 * PIECE + 5 * SECTOR;
    for (size_t at = 0; at < file.size(); at += PIECE) {
        layer.erase_range(base + at, PIECE);
        (wrapped ? __wrap_wl_write : __real_wl_write)(0, base + at, &file[at], PIECE);
    }
    for (size_t at = 0; at < file.size(); at += PIECE) {
        (wrapped ? __wrap_wl_read : __real_wl_read)(0, base + at, &back[at], PIECE);
    }
    int wrong = 0;
    for (size_t at = 0; at < file.size(); at += SECTOR) {
        wrong += memcmp(&file[at], &back[at], SECTOR) != 0;
    }
    return wrong;
}

int main(int argc, char **argv)
{
    int wrong = 0;
    for (int moved = 0; moved < 500; moved += 9) {
        wrong += copy(argc > 1 && atoi(argv[1]) != 0, moved);
    }
    printf("%d\n", wrong);
}
