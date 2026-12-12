#include "bonds.h"
#include "flash.h"
#include "rf_journal_layout.h"
#include <Arduino.h>
#include <Adafruit_LittleFS.h>
#include <InternalFileSystem.h>
using namespace Adafruit_LittleFS_Namespace;

Slot g_slot[NSLOT];
unsigned long g_connReplyMs[NSLOT] = { 0 };
volatile bool g_dirty = false;

// Two flash pages of their own, just above the RF journal, each holding one
// complete copy. A save replaces the older one and leaves the newer alone, so
// losing power at any point costs at most the change being saved. The file
// system can't promise that: its driver erases 4 KB at a time, other files
// and its own root included. An update keeps these pages, so the layout must
// stay readable.
#define BOND_STORE RF_CHANNEL_JOURNAL_END

struct BondCopy {
	// the higher is the newer
	uint32_t sequence;
	uint8_t rec[NSLOT][24];
	// written last: it makes the copy valid
	uint32_t crc;
};

// Where OpenPuck, and LizardKing up to 1.2.0, keep the bonds: each slot's used
// flag and record.
#define BOND_FILE "/bonds.bin"

bool recEmpty(const uint8_t *r)
{
	for (int i = 0; i < 24; i++)
		if (r[i])
			return false;
	return true;
}

static const BondCopy *bondCopy(int page)
{
	return (const BondCopy *)(BOND_STORE + page * FLASH_PAGE_BYTES);
}

// the page with the bonds in force, -1 for none
static int bondPage()
{
	int best = -1;
	for (int i = 0; i < 2; i++) {
		const BondCopy *c = bondCopy(i);
		if (c->crc == crc32(c, offsetof(BondCopy, crc)) &&
		    (best < 0 || c->sequence > bondCopy(best)->sequence))
			best = i;
	}
	return best;
}

void saveBonds()
{
	int from = bondPage();
	BondCopy c;
	c.sequence = from < 0 ? 1 : bondCopy(from)->sequence + 1;
	for (int i = 0; i < NSLOT; i++)
		memcpy(c.rec[i], g_slot[i].rec, 24);
	c.crc = crc32(&c, offsetof(BondCopy, crc));

	uint32_t to = (uint32_t)bondCopy(from == 0 ? 1 : 0);
	uint32_t word[sizeof c / 4];
	memcpy(word, &c, sizeof c);
	flashErasePage(to);
	for (size_t i = 0; i < sizeof c / 4; i++)
		flashWriteWord(to + i * 4, word[i]);
}

// The file is only there if other firmware ran here since: its bonds are the
// newer ones. It goes once they are saved.
static void importBondFile()
{
	File f(InternalFS);
	if (!f.open(BOND_FILE, FILE_O_READ))
		return;
	for (int i = 0; i < NSLOT; i++) {
		uint8_t used = 0;
		f.read(&used, 1);
		if (f.read(g_slot[i].rec, 24) != 24 || !used)
			memset(g_slot[i].rec, 0, 24);
	}
	f.close();
	saveBonds();
	InternalFS.remove(BOND_FILE);
}

void loadBonds()
{
	int page = bondPage();
	if (page >= 0)
		for (int i = 0; i < NSLOT; i++)
			memcpy(g_slot[i].rec, bondCopy(page)->rec[i], 24);
	importBondFile();
	for (int i = 0; i < NSLOT; i++)
		g_slot[i].used = !recEmpty(g_slot[i].rec);
}

int bondedSlotCount()
{
	int n = 0;
	for (int i = 0; i < NSLOT; i++)
		if (g_slot[i].used)
			n++;
	return n;
}
