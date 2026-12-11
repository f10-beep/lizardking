#include "link_log.h"
#include <Arduino.h>

struct Entry {
	uint32_t ms;
	uint32_t a;
	uint16_t b, c, d;
	LinkEvent kind;
	// the slot, or for LE_BAD the weakest signal in -dBm
	uint8_t x;
};

// 4 KB: hours of a good link, or about ten minutes of a link that drops
// every couple of seconds
#define RING 256u
static Entry s_ring[RING];
// entries ever written; the newest is s_total - 1
static uint32_t s_total;
static bool s_badOpen;

static Entry &push(LinkEvent kind)
{
	Entry &e = s_ring[s_total++ % RING];
	e = {};
	e.ms = millis();
	e.kind = kind;
	return e;
}

void linkLog(LinkEvent kind, uint8_t slot, uint32_t a, uint16_t b)
{
	// a controller powering off says so several times
	const Entry &last = s_ring[(s_total - 1) % RING];
	if (s_total && last.kind == kind && last.x == slot && last.a == a &&
	    millis() - last.ms < 1000)
		return;
	Entry &e = push(kind);
	e.x = slot;
	e.a = a;
	e.b = b;
	s_badOpen = false;
}

// A second is bad when 5 % of its polls brought nothing fresh; a quiet link
// loses 0-3 of 250. Bad seconds in a row share one entry: a = seconds,
// b = replies lost, c = of them CRC failures, d = the fewest fresh in a
// second.
void linkLogSecond(uint16_t polls, uint16_t fresh, uint16_t crc, uint8_t rssi)
{
	uint16_t lost = polls > fresh ? polls - fresh : 0;
	if (!polls || lost * 20u < polls) {
		s_badOpen = false;
		return;
	}
	if (!s_badOpen) {
		Entry &e = push(LE_BAD);
		// the run began with the second just counted
		e.ms -= 1000;
		e.d = fresh;
		s_badOpen = true;
	}
	Entry &e = s_ring[(s_total - 1) % RING];
	e.a++;
	e.b = (uint16_t)min(65535u, (unsigned)e.b + lost);
	e.c = (uint16_t)min(65535u, (unsigned)e.c + crc);
	e.d = min(e.d, fresh);
	e.x = max(e.x, rssi);
}

// The dump trickles out from linkLogPump: printed at once, 256 lines hold
// the loop (and the RF poll) long enough to drop the link they describe.
static uint32_t s_next, s_end, s_dumpMs;
static bool s_dumping;

void linkLogDump()
{
	s_end = s_total;
	s_next = s_total > RING ? s_total - RING : 0;
	s_dumpMs = millis();
	s_dumping = true;
	Serial.printf("# EL %lu events, uptime %lus\n", (unsigned long)s_total,
		      (unsigned long)(s_dumpMs / 1000));
}

static const char *const NAMES[] = {
	"bad", "down",	  "up",	    "off",  "stall",
	"hop", "suspend", "resume", "wake", "wheel",
};

void linkLogPump()
{
	while (s_dumping && Serial.availableForWrite() > 90) {
		if (s_next >= s_end) {
			Serial.println("# EL end");
			s_dumping = false;
			return;
		}
		// overwritten while the dump ran
		if (s_next + RING < s_total) {
			s_next++;
			continue;
		}
		const Entry &e = s_ring[s_next++ % RING];
		uint32_t ago = s_dumpMs - e.ms;
		Serial.printf("# EL -%lu.%lus %s", (unsigned long)(ago / 1000),
			      (unsigned long)(ago % 1000 / 100), NAMES[e.kind]);
		switch (e.kind) {
		case LE_BAD:
			Serial.printf(
				" %lus lost=%u crc=%u worst=%u/s -%udBm\n",
				(unsigned long)e.a, e.b, e.c, e.d, e.x);
			break;
		case LE_UP:
			if (e.a)
				Serial.printf(" slot%u, down %lums\n", e.x,
					      (unsigned long)e.a);
			else
				Serial.printf(" slot%u, first connect\n", e.x);
			break;
		case LE_OFF:
			Serial.printf(" slot%u others=%lu\n", e.x,
				      (unsigned long)e.a);
			break;
		case LE_STALL:
			Serial.printf(" #%lu\n", (unsigned long)e.a);
			break;
		case LE_HOP:
			Serial.printf(" ch%u -> ch%lu\n", e.b,
				      (unsigned long)e.a);
			break;
		case LE_SUSPEND:
			Serial.printf(" wake %s\n", e.a ? "armed" : "off");
			break;
		case LE_RESUME:
		case LE_WAKE:
			Serial.println();
			break;
		case LE_WHEEL:
			Serial.printf(" %s\n",
				      e.a ? "1/120 notch" : "whole notch");
			break;
		default:
			Serial.printf(" slot%u\n", e.x);
		}
	}
}
