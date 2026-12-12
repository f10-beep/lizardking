#include "pairing.h"
#include "bonds.h"
#include "config.h"
#include <Arduino.h>

// Survives a soft reset, not a replug. The bootloader keeps its own requests
// in GPREGRET and leaves this one alone.
#define PAIRING_REQUEST 0x50
// with a bond to go back to, and nothing paired for this long
#define PAIRING_IDLE_MS 180000u
// a new controller's link must last this long: Steam has finished with it
#define PAIRING_LINK_MS 2000u

static bool s_now;
// usbd task writes, loop reads
static volatile int8_t s_slot = -1;
static volatile uint32_t s_wroteMs;

bool pairingBoot(bool freshInstall)
{
	bool asked = NRF_POWER->GPREGRET2 == PAIRING_REQUEST;
	NRF_POWER->GPREGRET2 = 0;
	// the pin still shows after an install that began with a double-tap
	bool pressed = !freshInstall &&
		       (readResetReason() & POWER_RESETREAS_RESETPIN_Msk);
	s_now = !bondedSlotCount() || asked || pressed;
	// Steam only fills an empty slot. Not saved, so without a new bond the
	// next boot still has all four.
	if (s_now && bondedSlotCount() == NSLOT) {
		Slot &s = g_slot[slotLeastUsed()];
		s.used = false;
		memset(s.rec, 0, sizeof s.rec);
	}
	return s_now;
}

bool pairingNow()
{
	return s_now;
}

void pairingRestart()
{
	flushCfg();
	NRF_POWER->GPREGRET2 = PAIRING_REQUEST;
	NVIC_SystemReset();
}

void pairingWrote(uint8_t slot)
{
	s_wroteMs = millis();
	s_slot = slot;
}

void pairingTask()
{
	static uint32_t upMs;
	if (!s_now)
		return;
	uint32_t now = millis();
	int slot = s_slot;
	bool up = slot >= 0 && g_connReplyMs[slot] > s_wroteMs &&
		  now - g_connReplyMs[slot] < 300;
	if (!up)
		upMs = now;
	if (now - upMs >= PAIRING_LINK_MS ||
	    (bondedSlotCount() && now - s_wroteMs >= PAIRING_IDLE_MS))
		NVIC_SystemReset();
}
