/* Reads and writes of the nesp32's files, kept out of the spare sector.
 *
 * The files are on ESP-IDF's wear levelling, which has one 4 KB sector of
 * the flash spare and moves it along as the others are erased. Two sectors
 * side by side in the files are therefore not always so in the flash: the
 * spare one may be between them. WL_Flash's read and write (ESP-IDF 5.5)
 * work out where the first byte is and take up to 4 KB from there in one
 * piece, so one that crosses from a sector into the next, while the spare
 * one is between them, has its second part in the spare one. What was
 * written there is lost, and what is read is out of date, with no error.
 *
 * With files of 512-byte sectors that is an ordinary thing to ask for. A
 * computer copying to a StickS3 as a drive (usb.c) writes 4 KB at a time
 * from wherever the file begins, and files it copied had holes in them.
 *
 * So the linker is told (CMakeLists.txt) to send every call of wl_read and
 * wl_write here, the USB drive's and FATFS's both, and each goes on in
 * pieces that stay inside a sector. tests/test_wear.py runs ESP-IDF's code
 * with this and without.
 */
#include <stddef.h>
#include <stdint.h>

#include "wear_levelling.h"

#define SECTOR 4096u                /* the flash's, which is what is moved */

esp_err_t __real_wl_read(wl_handle_t handle, size_t from, void *to, size_t size);
esp_err_t __real_wl_write(wl_handle_t handle, size_t to, const void *from, size_t size);
esp_err_t __wrap_wl_read(wl_handle_t handle, size_t from, void *to, size_t size);
esp_err_t __wrap_wl_write(wl_handle_t handle, size_t to, const void *from, size_t size);

static size_t piece(size_t at, size_t size)
{
    size_t left = SECTOR - at % SECTOR;
    return size < left ? size : left;
}

esp_err_t __wrap_wl_read(wl_handle_t handle, size_t from, void *to, size_t size)
{
    for (size_t done = 0, take; done < size; done += take) {
        take = piece(from + done, size - done);
        esp_err_t err = __real_wl_read(handle, from + done, (uint8_t *)to + done, take);
        if (err != ESP_OK) {
            return err;
        }
    }
    return ESP_OK;
}

esp_err_t __wrap_wl_write(wl_handle_t handle, size_t to, const void *from, size_t size)
{
    for (size_t done = 0, take; done < size; done += take) {
        take = piece(to + done, size - done);
        esp_err_t err = __real_wl_write(handle, to + done, (const uint8_t *)from + done, take);
        if (err != ESP_OK) {
            return err;
        }
    }
    return ESP_OK;
}
