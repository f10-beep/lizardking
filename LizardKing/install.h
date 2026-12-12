// install.h -- what an install (a UF2 copied onto the bootloader drive) does
// to the puck's pairing.
//
// LizardKing.uf2 never touches it, so updating is just installing. The copy
// the puck's drive offers (guide_drive.h) is the same firmware with that puck's
// bonds, which replace those of the puck it is installed on.
#pragma once
#include <stdint.h>
#include "bonds.h"

// The part of the image an install uses to talk to its first boot. 256 bytes,
// a whole UF2 block (Makefile, INSTALL_BLOCK_BASE).
struct InstallBlock {
	// INSTALL_FRESH until the first boot clears it
	uint32_t stamp;
	// in a copy, the bonds to start with; all empty otherwise
	uint8_t bonds[NSLOT][24];
	uint8_t unused[256 - 4 - NSLOT * 24];
};
// blank flash, so the stamp can be cleared without an erase
#define INSTALL_FRESH 0xFFFFFFFFu
extern const volatile InstallBlock g_install;

// The firmware's own code and data in flash, without the install block.
const uint8_t *imageStart();
uint32_t imageSize();

// On the first boot after an install, save the bonds it brought, if any, and
// drop the settings, so a changed default reaches every puck; returns whether
// this is that boot. Call after InternalFS.begin(), before anything is loaded.
bool finishInstall();
