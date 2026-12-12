// pairing.h -- pairing as a short visit to Steam mode that ends by itself.
//
// Steam pairs through the puck's own HID interface, so the puck restarts as a
// Steam puck for it (puck_hid), with the bonds it has, and back as LizardKing
// once the new controller has connected. It starts when the puck has no bond,
// on Guide + B held, or on one press of the board's reset, the way in with no
// working controller.
#pragma once
#include <stdint.h>

// From setup(), once the bonds are loaded: whether this boot is for pairing.
// freshInstall: the first boot after an install.
bool pairingBoot(bool freshInstall);
// this boot is for pairing
bool pairingNow();
// restart to pair
void pairingRestart();
// Steam has written a bond to this slot
void pairingWrote(uint8_t slot);
// call from loop(), after the bonds are saved; restarts as LizardKing when done
void pairingTask();
