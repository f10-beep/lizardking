#include "install.h"
#include "config.h"
#include <Arduino.h>

// Clearing the stamp writes to our own image, which is safe only because a UF2
// install records no app CRC; a serial DFU upload records one, which the
// cleared stamp would fail. Volatile: the compiler must read what the install
// wrote, not the values below.
__attribute__((section(".install_block"), aligned(256), used))
const volatile InstallBlock g_install = { INSTALL_FRESH, {}, {} };

// the linker's: the image runs from the start of the app's flash through the
// initial values of .data, which are stored from __etext on
extern "C" {
extern const uint8_t __flash_arduino_start[], __etext[];
extern uint8_t __data_start__[], __data_end__[];
}

const uint8_t *imageStart()
{
	return __flash_arduino_start;
}

uint32_t imageSize()
{
	return (uint32_t)__etext - (uint32_t)__flash_arduino_start +
	       (uint32_t)__data_end__ - (uint32_t)__data_start__;
}

bool finishInstall()
{
	if (g_install.stamp != INSTALL_FRESH)
		return false;
	for (int s = 0; s < NSLOT; s++) {
		for (int i = 0; i < 24; i++)
			g_slot[s].rec[i] = g_install.bonds[s][i];
		g_slot[s].used = !recEmpty(g_slot[s].rec);
	}
	// none to save: loadBonds() then brings back the puck's own
	if (bondedSlotCount())
		saveBonds();
	resetCfg();
	NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Wen << NVMC_CONFIG_WEN_Pos;
	*(volatile uint32_t *)&g_install.stamp = 0;
	while (!NRF_NVMC->READY) {
	}
	NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Ren << NVMC_CONFIG_WEN_Pos;
	return true;
}
