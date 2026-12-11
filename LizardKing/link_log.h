// link_log.h -- a RAM ring of RF link events, so a lag or drop the user
// noticed minutes ago can still be looked up (console "EL").
#pragma once
#include <stdint.h>

enum LinkEvent : uint8_t {
	// a run of seconds that lost replies (see linkLogSecond)
	LE_BAD,
	// no reply from the controller for 300 ms
	LE_DOWN,
	// replies again; a = ms since the down (0: the first connect)
	LE_UP,
	// the controller said it is disconnecting (F2); a = other live slots
	LE_OFF,
	// the radio was power-cycled to recover a wedged link
	LE_STALL,
	// the session moved channel; a = new, b = old
	LE_HOP,
	// the host suspended the bus; a = remote wake armed
	LE_SUSPEND,
	LE_RESUME,
	// the puck signalled the suspended host to wake
	LE_WAKE,
	// the wheel's Resolution Multiplier changed; a = 1/120 notches
	LE_WHEEL,
};

void linkLog(LinkEvent kind, uint8_t slot, uint32_t a = 0, uint16_t b = 0);
// once a second, the link's totals over that second; rssi in -dBm, 0 unknown
void linkLogSecond(uint16_t polls, uint16_t fresh, uint16_t crc, uint8_t rssi);
// the ring, oldest first, as "# EL" lines: starts a dump that linkLogPump
// prints a little of on each call
void linkLogDump();
void linkLogPump();
