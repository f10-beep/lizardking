#include "flash.h"
#include <Arduino.h>

// waits for the operation before it: the mode may not change under one
static void nvmcMode(uint32_t mode)
{
	while (!NRF_NVMC->READY) {
	}
	NRF_NVMC->CONFIG = mode << NVMC_CONFIG_WEN_Pos;
}

void flashErasePage(uint32_t address)
{
	nvmcMode(NVMC_CONFIG_WEN_Een);
	NRF_NVMC->ERASEPAGE = address;
	nvmcMode(NVMC_CONFIG_WEN_Ren);
}

void flashWriteWord(uint32_t address, uint32_t value)
{
	nvmcMode(NVMC_CONFIG_WEN_Wen);
	*(volatile uint32_t *)address = value;
	nvmcMode(NVMC_CONFIG_WEN_Ren);
}

uint32_t crc32(const void *data, size_t len)
{
	const uint8_t *p = (const uint8_t *)data;
	uint32_t crc = 0xFFFFFFFFu;
	while (len--) {
		crc ^= *p++;
		for (uint8_t i = 0; i < 8u; i++)
			crc = (crc >> 1) ^
			      (0xEDB88320u & (uint32_t) - (int32_t)(crc & 1u));
	}
	return ~crc;
}
