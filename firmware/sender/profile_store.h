#pragma once
#include "../gateway/radio_config.h"
#include "hardware/flash.h"
#include "pico/flash.h"

/* Linker FLASH region ends at this sector (platformio.ini). Only the radio
 * loop on core 0 writes it; flash_safe_execute masks its IRQs and core 1 is
 * parked in ROM. If core 1 is ever launched, use SDK multicore lockout. */
_Static_assert(PICO_FLASH_SIZE_BYTES == 4194304u, "Check reserved radio profile sector for this board");
#define PROFILE_OFFSET (PICO_FLASH_SIZE_BYTES - FLASH_SECTOR_SIZE)
static const uint8_t *const profile_record = (const uint8_t *)(XIP_BASE + PROFILE_OFFSET);
static void __not_in_flash_func(program_profile)(void *page) {
    flash_range_erase(PROFILE_OFFSET,FLASH_SECTOR_SIZE);
    flash_range_program(PROFILE_OFFSET,(const uint8_t *)page,FLASH_PAGE_SIZE);
}
static bool save_profile(gw_profile good) {
    uint8_t page[FLASH_PAGE_SIZE];
    memset(page,0xff,sizeof(page));
    gw_record_encode(page,GW_PICO,good);
    return flash_safe_execute(program_profile,page,100) == PICO_OK &&
           !memcmp(profile_record,page,GW_RECORD_SIZE);
}
