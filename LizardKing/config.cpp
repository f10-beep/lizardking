#include "config.h"
#include "bonds.h"
#include "haptics.h"
#include "rf_link.h"
#include <Adafruit_TinyUSB.h>
#include <Adafruit_LittleFS.h>
#include <InternalFileSystem.h>
#include <string.h>
using namespace Adafruit_LittleFS_Namespace;

uint8_t g_usbMode = 0;
bool g_xbox = false;
uint32_t g_pollUs = POLL_US_DEFAULT;

#define CFG_FILE "/cfg.bin"
// Every install drops the file, so the layout needn't stay compatible: one
// with another magic is ignored and rewritten with the defaults.
#define CFG_MAGIC 0x1E
struct Cfg {
	uint8_t magic;
	// host-rumble strength as percent/2, so 500% fits a byte
	uint8_t rumbScale2;
	// RUMBLE_STYLE_*
	uint8_t rumbleStyle;
	uint8_t ext[CFG_EXT_STORAGE_BYTES];
	// slots, the last used first
	uint8_t recent[NSLOT];
};

static uint8_t g_cfgExt[CFG_EXT_STORAGE_BYTES];

uint8_t cfgExtRead(uint8_t index)
{
	return index < CFG_EXT_STORAGE_BYTES ? g_cfgExt[index] : 0xFFu;
}

void cfgExtWrite(uint8_t index, uint8_t value)
{
	if (index < CFG_EXT_STORAGE_BYTES)
		g_cfgExt[index] = value;
}

static bool s_dirty;

// until it is known, the earliest paired counts as the longest unused
static uint8_t s_recent[NSLOT] = { 3, 2, 1, 0 };

void slotUsed(uint8_t slot)
{
	if (s_recent[0] == slot)
		return;
	int at = 1;
	while (at < NSLOT - 1 && s_recent[at] != slot)
		at++;
	memmove(s_recent + 1, s_recent, at);
	s_recent[0] = slot;
	saveCfg();
}

uint8_t slotLeastUsed()
{
	return s_recent[NSLOT - 1];
}

void saveCfg()
{
	s_dirty = true;
}

void flushCfg()
{
	if (!s_dirty)
		return;
	s_dirty = false;
	Cfg c = {
		CFG_MAGIC, (uint8_t)(g_rumbleScale / 2), g_rumbleStyle, {}, {}
	};
	memcpy(c.ext, g_cfgExt, sizeof c.ext);
	memcpy(c.recent, s_recent, sizeof c.recent);
	InternalFS.remove(CFG_FILE);
	File f(InternalFS);
	if (f.open(CFG_FILE, FILE_O_WRITE)) {
		f.write((uint8_t *)&c, sizeof c);
		f.close();
	}
}

// A LittleFS write erases flash, which halts the CPU for hundreds of ms: long
// enough for the RF link to drop mid-play (and a held chord to fire twice).
// So writes wait until no controller is live. Nor while suspended: that is also
// how losing power begins, unplugged or as the PC shuts down, and a write cut
// short takes the whole file system with it.
void cfgTask()
{
	if (!anySlotLinkUp() && !USBDevice.suspended())
		flushCfg();
}

void loadCfg()
{
	Cfg c;
	memset(g_cfgExt, 0xFF, sizeof g_cfgExt);
	File f(InternalFS);
	if (f.open(CFG_FILE, FILE_O_READ)) {
		bool ok = f.read((uint8_t *)&c, sizeof c) == (int)sizeof c &&
			  c.magic == CFG_MAGIC;
		f.close();
		if (ok) {
			memcpy(g_cfgExt, c.ext, sizeof g_cfgExt);
			memcpy(s_recent, c.recent, sizeof s_recent);
			uint16_t pct = (uint16_t)c.rumbScale2 * 2;
			if (pct >= RUMBLE_SCALE_MIN && pct <= RUMBLE_SCALE_MAX)
				g_rumbleScale = pct;
			if (c.rumbleStyle <= RUMBLE_STYLE_MAX)
				g_rumbleStyle = c.rumbleStyle;
			return;
		}
	}
	saveCfg();
}

void resetCfg()
{
	InternalFS.remove(CFG_FILE);
}
