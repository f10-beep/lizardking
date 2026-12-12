#include "install.h"
#include "config.h"
#include "flash.h"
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
	uint8_t rec[NSLOT][24];
	bool any = false;
	for (int s = 0; s < NSLOT; s++) {
		for (int i = 0; i < 24; i++)
			rec[s][i] = g_install.bonds[s][i];
		any |= !recEmpty(rec[s]);
	}
	if (any) {
		for (int s = 0; s < NSLOT; s++) {
			memcpy(g_slot[s].rec, rec[s], 24);
			g_slot[s].used = !recEmpty(rec[s]);
		}
		saveBonds();
	}
	resetCfg();
	flashWriteWord((uint32_t)&g_install.stamp, 0);
	return true;
}
