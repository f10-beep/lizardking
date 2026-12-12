// flash.h -- writing the chip's own flash, outside the file system.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define FLASH_PAGE_BYTES 4096u

// takes 85 ms, with the CPU halted
void flashErasePage(uint32_t address);
// only clears bits: erase the page first to write anything
void flashWriteWord(uint32_t address, uint32_t value);
uint32_t crc32(const void *data, size_t len);
