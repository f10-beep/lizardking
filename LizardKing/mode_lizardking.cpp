#include "mode_lizardking.h"
#include "build_info.h"
#include "guide_drive.h"
#include "pairing.h"
#include "xinput_descriptors.h"
#include "triton.h"
#include "config.h"
#include "bonds.h"
#include "usb_tx.h"
#include "haptics.h"
#include "rf_link.h"
#include "link_log.h"
#include "status_led.h"
#include <Adafruit_TinyUSB.h>
#include <Arduino.h>
#include <math.h>
#include <string.h>

LizardKingController g_lizardKingCtl;
bool g_lkTrace;

// ---- tunables (see docs/DESIGN.md) ----

// a layer change must hold this long before buttons follow it
// The feel constants (static int / float, in caps) are variables, not
// #defines, so the console can set them live by name (~T, see lkTune) for
// A/B tests without a reflash. Every boot starts from these values.
static int LK_SWITCH_MS = 30;

// Pad clicks come from pressure: the controller's own click bit needs
// ~8900, which tires the thumb. ON/OFF give hysteresis like its own click.
static int LK_CLICK_ON = 3200;
static int LK_CLICK_OFF = 2300;
// With both thumbs on the pads (typing) clicks are lighter still: there is
// no cursor for a stray click to disturb, and typing wants a light touch.
static int LK_KEY_CLICK_ON = 2400;
static int LK_KEY_CLICK_OFF = 1700;

// pad counts per cursor pixel: a swipe across the pad is 630 counts, as with
// Steam Input's desktop default (measured with tools/mousecount; the
// controller's own mouse, with Steam closed, gives 510)
static int LK_PX_DIV = 104;

// Both pads' output is 1:1 while the input moves straight and PAD_FINE of that
// while it gets nowhere, judged over a window of travel: PAD_STRAIGHT, a share
// of the pad's width (see motionStep). The window has to be well under half
// the pad, the length of an ordinary swipe, or a swipe never gets to 1:1; 1/16
// to 1/4 felt alike.
static float LK_PAD_STRAIGHT = 0.125f;
static float LK_PAD_FINE = 0.25f;

// how fast the pad's pressure changes, in counts per second either way, when
// the thumb's motion counts half (see pressHold)
static float LK_PRESS_RATE = 15000;

// A lifted thumb leaves the output its velocity, averaged over about
// COAST_AVG_S, since the last positions before a lift are the thumb's least
// steady. A brake stops it (see coastKeep), taking `force` px/s off the speed
// per second. Float eases it at speed, to 1 / (1 + floaty x speed in 1000 px/s):
// the wheel has long pages to cross, the cursor only a screen.
struct Brake {
	float force, floaty;
};
static Brake LK_POINTER = { 5000, 0.1f };
static Brake LK_WHEEL = { 3690, 0.2f };
static float LK_COAST_AVG_S = 0.03f;

// The pad refreshes the thumb position only every 2nd-3rd report and repeats
// it in between, so speeds are measured per new position: the travel over the
// time since the previous new position, in px per nominal report
// (REPORT_US). Repeats are skipped; none for STILL_US means the thumb is
// still. Taken per report, the repeats read as stops.
#define LK_REPORT_US 4000.0f
#define LK_STILL_US 16000u

// The left pad is a wheel: the thumb's travel round the pad's center turns it,
// clockwise down, a notch per SCROLL_PX at the edge: 24 for a turn there.
static float LK_SCROLL_PX = 82.0f;
// High-resolution wheel: once Windows sets the HID Resolution Multiplier,
// wheel reports count 1/120 notch.
#define LK_WHEEL_HIRES 120
// Wheel reports go out at most this often, unless one is full: some apps
// stutter on one every 4 ms. Input comes every 4 ms, give or take, so 6 is
// every 2nd one, 125 a second, enough for a 120 Hz screen; 8 would often
// miss the 2nd and wait for the 3rd.
#define LK_WHEEL_GAP_MS 6
// a per-report pad delta this large is a glitch, not a swipe
#define LK_MAX_DELTA 12000

// Clicks use Triton OUTPUT 0x81 HAPTIC_PULSE [side][on_us][off_us][repeat]
// for a sharp pulse; a 0x83 tone is dull and can swallow the next click.
// Pulse side 0 is the RIGHT pad.
static const uint8_t PULSE_SIDE[2] = { 0, 1 }; // PAD_R, PAD_L
static int LK_CLICK_ON_US = 1500;
static int LK_RELEASE_ON_US = 700;
// 0x81 has no gain, so key clicks are made stronger by doubling the on-time
static int LK_KEY_ON_US = 3000;
static int LK_KEY_RELEASE_ON_US = 1400;

// Ticks use Triton OUTPUT 0x83 HAPTIC_LFO_TONE
// [side][gain_db s8][freq u16][dur u16][lfo_freq u16][lfo_depth]: its gain
// sets strength, while 0x81 on-time only sets length. Tone side 0 is the
// LEFT pad, the reverse of 0x81. A 20-unit tick is clearly felt at -24 dB
// and barely at -36 dB.
static const uint8_t TONE_SIDE[2] = { 1, 0 }; // PAD_R, PAD_L
static int LK_TONE_HZ = 200;
static int LK_TICK_DB = -24;
static int LK_TICK_DUR = 20;
// entering / leaving the keyboard layer, and the right pad starting to aim:
// a tone on both pads, dull and round so it never reads as a click
static int LK_KBD_ON_DB = -12;
static int LK_KBD_OFF_DB = -18;
static int LK_KBD_DUR = 30;
// a tick per TICK_PX of cursor travel, so ticks slow down with it
static float LK_TICK_PX = 24.0f;
#define LK_TICK_MIN_MS 12u

// Keyboard layer: a pad's keys are the 8 places along its rim, found blind:
// a corner by pressing into it (two walls stop the thumb), a side by sliding
// along the rim from a corner to the bump. So zones are angles: each corner a
// narrow CORNER_DEG window on its diagonal, the sides the wide windows
// between. Closer in than CENTER (pad counts, on the larger axis) is inert,
// since the center has no wall to find it by. A zone is left only once the
// thumb is ZONE_HYST counts past its border, so a thumb resting on one does
// not flicker between zones.
static int LK_CORNER_DEG = 30;
static int LK_CENTER = 12000;
static int LK_ZONE_HYST = 1300;
// a bump on every zone change: what a sliding thumb counts
static int LK_BUMP_DB = -12;
static int LK_BUMP_DUR = 20;
// A back or shoulder button pressed before a thumb lands is a gamepad
// button, not its key (Ctrl a moment early is Y), and both click alike: a tick
// on that side's pad says the press went out as the key. The triggers need
// none, their key has its own click. DUR 0 turns it off.
static int LK_KEY_TICK_DB = -12;
static int LK_KEY_TICK_DUR = 20;
// triggers act as keys outside the controller layer at a light pull (0..255)
static int LK_TRIG_ON = 24;
static int LK_TRIG_OFF = 12;

// sticks / triggers beyond these count as "in use" for layer latching
#define LK_STICK_REST 8000
#define LK_TRIG_REST 16
// a bond silent this long has dropped; matches the Xbox mode's window
#define LK_CONN_MS 1200u

// the layer numbers the Guide sees: KS's layer and KB's ownN fields
enum { LY_CTRL, LY_KBD, LY_MOUSE, LY_N };

// Physical buttons that carry a meaning. Touch bits (pads, sticks, grips)
// select layers and are never bound.
#define LK_BTN_MASK                                                            \
	(TB_A | TB_B | TB_X | TB_Y | TB_QAM | TB_R3 | TB_VIEW | TB_R4 |        \
	 TB_R5 | TB_RB | TB_DDN | TB_DRT | TB_DLF | TB_DUP | TB_MENU | TB_L3 | \
	 TB_STEAM | TB_L4 | TB_L5 | TB_LB | TB_RPADC | TB_LPADC | TB_R2 |      \
	 TB_L2)
#define LK_PADCLICK (TB_RPADC | TB_LPADC)

// ---- USB: XInput interface 0 + HID keyboard/mouse + CDC + drive ----

enum {
	RID_KBD = 1,
	RID_MOUSE = 2,
	RID_WHEEL_MULT = 3,
	RID_MEDIA = 4,
	RID_SYSTEM = 5
};
// Mouse with the Resolution Multiplier feature in the wheel's logical
// collection (Microsoft's "enhanced wheel" layout): logical 0..1 maps to a
// physical multiplier of 1..120, so a host that sets it reads the wheel in
// 1/120 notches. Input report: buttons, x, y, wheel (4 bytes).
// clang-format off
static const uint8_t LK_HID_DESC[] = {
	TUD_HID_REPORT_DESC_KEYBOARD(HID_REPORT_ID(RID_KBD)),
	0x05, 0x01,		// Usage Page (Generic Desktop)
	0x09, 0x02,		// Usage (Mouse)
	0xA1, 0x01,		// Collection (Application)
	0x85, RID_MOUSE,	//   Report ID
	0x09, 0x01,		//   Usage (Pointer)
	0xA1, 0x00,		//   Collection (Physical)
	0x05, 0x09,		//     Usage Page (Button)
	0x19, 0x01, 0x29, 0x05,	//     Usage Min 1, Max 5
	0x15, 0x00, 0x25, 0x01,	//     Logical 0..1
	0x95, 0x05, 0x75, 0x01,
	0x81, 0x02,		//     5 x 1 bit, Input
	0x95, 0x01, 0x75, 0x03,
	0x81, 0x03,		//     3 bit pad
	0x05, 0x01,		//     Usage Page (Generic Desktop)
	0x09, 0x30, 0x09, 0x31,	//     Usage X, Y
	0x15, 0x81, 0x25, 0x7F,	//     Logical -127..127
	0x75, 0x08, 0x95, 0x02,
	0x81, 0x06,		//     2 x 8 bit, Input Rel
	0xA1, 0x02,		//     Collection (Logical)
	0x85, RID_WHEEL_MULT,	//       Report ID
	0x09, 0x48,		//       Usage (Resolution Multiplier)
	0x15, 0x00, 0x25, 0x01,	//       Logical 0..1
	0x35, 0x01, 0x45, LK_WHEEL_HIRES, // Physical 1..120
	0x75, 0x02, 0x95, 0x01,
	0xB1, 0x02,		//       2 bit, Feature
	0x75, 0x06,
	0xB1, 0x03,		//       6 bit pad
	0x85, RID_MOUSE,	//       Report ID
	0x09, 0x38,		//       Usage (Wheel)
	0x15, 0x81, 0x25, 0x7F,	//       Logical -127..127
	0x35, 0x00, 0x45, 0x00,	//       Physical 0
	0x75, 0x08, 0x95, 0x01,
	0x81, 0x06,		//       8 bit, Input Rel
	0xC0,			//     End Collection
	0xC0,			//   End Collection
	0xC0,			// End Collection
	// media keys: one 16-bit consumer usage, 0 = none
	TUD_HID_REPORT_DESC_CONSUMER(HID_REPORT_ID(RID_MEDIA)),
	// Sleep and Power: 1 power down, 2 sleep, 0 none. Windows does with
	// them what it does with the PC's own buttons.
	TUD_HID_REPORT_DESC_SYSTEM_CONTROL(HID_REPORT_ID(RID_SYSTEM)),
};
// clang-format on
static Adafruit_USBD_HID g_lkHid;
// set by the host through RID_WHEEL_MULT (usbd task)
static volatile bool s_wheelHiRes;

static uint16_t lkGetReport(uint8_t id, hid_report_type_t type, uint8_t *buf,
			    uint16_t len)
{
	if (id != RID_WHEEL_MULT || type != HID_REPORT_TYPE_FEATURE || !len)
		return 0;
	buf[0] = s_wheelHiRes ? 1 : 0;
	return 1;
}

static void lkSetReport(uint8_t id, hid_report_type_t type, const uint8_t *buf,
			uint16_t len)
{
	if (id == RID_WHEEL_MULT && type == HID_REPORT_TYPE_FEATURE && len)
		s_wheelHiRes = buf[0] & 0x03;
}

// A host that sets the puck up again starts from the default, whole notches,
// and sets the multiplier afterwards if it wants it. Kept across a new
// setup, the puck would count 1/120 notches that the host reads as whole
// ones.
void tud_mount_cb()
{
	s_wheelHiRes = false;
}

// Interface 0 of the genuine pad only: the vendor 0x21 descriptor and the two
// interrupt endpoints. xi_open() checks these bytes, including EP 0x81/0x02.
#define LK_XI_LEN 40

class LkXInputItf : public Adafruit_USBD_Interface {
    public:
	uint16_t getInterfaceDescriptor(uint8_t itfnum, uint8_t *buf,
					uint16_t bufsize) override
	{
		(void)itfnum;
		if (!buf)
			return LK_XI_LEN;
		if (bufsize < LK_XI_LEN)
			return 0;
		uint8_t num = TinyUSBDevice.allocInterface(1);
		uint8_t in = TinyUSBDevice.allocEndpoint(TUSB_DIR_IN);
		// EP OUT 0x01 stays unused: the XInput body pins OUT to 0x02
		TinyUSBDevice.allocEndpoint(TUSB_DIR_OUT);
		uint8_t out = TinyUSBDevice.allocEndpoint(TUSB_DIR_OUT);
		if (num != 0 || in != 0x81 || out != 0x02)
			return 0;
		memcpy(buf, XINPUT_CONFIG_BODY, LK_XI_LEN);
		return LK_XI_LEN;
	}
	bool begin()
	{
		return TinyUSBDevice.addInterface(*this);
	}
};
static LkXInputItf g_lkXi;

// MS OS 1.0: Windows' Xbox driver (xusb22.inf) binds either the genuine
// 045E:028E device or the compatible ID USB\MS_COMP_XUSB10. Only the latter
// works for one interface of a composite device, so interface 0 advertises it
// through the 0xEE string + extended compat ID descriptor. Windows caches the
// "no MS OS descriptor" answer per VID/PID/bcdDevice, so bump bcdDevice if an
// earlier build ever enumerated without it.
#define LK_MS_VENDOR 0x20

const uint16_t *lkStringDescriptor(uint8_t index)
{
	static const uint16_t msos[] = { (TUSB_DESC_STRING << 8) | 18,
					 'M',
					 'S',
					 'F',
					 'T',
					 '1',
					 '0',
					 '0',
					 LK_MS_VENDOR };
	return index == 0xEE ? msos : nullptr;
}

bool lkVendorControl(uint8_t rhport, uint8_t stage,
		     const tusb_control_request_t *request)
{
	// extended compat ID descriptor, one function: interface 0 -> XUSB10
	static const uint8_t compat[40] = {
		40, 0, 0,   0,	 0x00, 0x01, 0x04, 0x00, // len, ver, index
		1,  0, 0,   0,	 0,    0,    0,	   0, // count, reserved
		0,  1, 'X', 'U', 'S',  'B',  '1',  '0', // itf 0, compat ID
		0,  0, 0,   0,	 0,    0,    0,	   0, // sub-compat ID
		0,  0, 0,   0,	 0,    0, // reserved
	};
	if (request->bRequest != LK_MS_VENDOR || request->wIndex != 4 ||
	    !(request->bmRequestType & 0x80))
		return false;
	if (stage != CONTROL_STAGE_SETUP)
		return true;
	uint16_t len = request->wLength < sizeof compat ? request->wLength :
							  sizeof compat;
	return tud_control_xfer(rhport, request, (void *)compat, len);
}

// ---- input state ----

struct Pad {
	bool on; // touched last report
	bool click;
	int16_t x, y;
	int dx, dy; // travel since the last report, see padMove
	float tickDist; // travel since the last tick, see moveTick
	uint32_t tickMs;
	uint8_t kst; // KS_* typing state of this pad's click
	uint8_t key; // HID key held, 0 = none
	uint8_t keyZone; // zone the held key was typed in
	uint32_t keyMs; // when the held key was typed
	uint8_t zone; // zone last report
};

struct GamepadOut {
	uint16_t btn;
	uint8_t lt, rt;
	int16_t lx, ly, rx, ry;
};

enum { PAD_R, PAD_L };
static const uint32_t CLICK_BIT[2] = { TB_RPADC, TB_LPADC };
static const uint32_t TRIG_BIT[2] = { TB_R2, TB_L2 };
// A keyboard click types on the press, and its key ends when the thumb leaves
// the zone. A click with no key (the center, or a zone with none for where
// the other thumb rests) is dead: no pulse, so the thumb feels that nothing
// is there, and nothing until the click lifts.
enum { KS_IDLE, KS_KEY, KS_DEAD };
enum { AN_LT, AN_RT, AN_LSTICK, AN_RSTICK, AN_N };
enum { AN_FREE, AN_OWNED, AN_BLOCKED };

static int s_slot = -1;
static uint8_t s_layer = LY_CTRL, s_cand = LY_CTRL;
static uint32_t s_candMs;
static uint32_t s_prevBtn;
static uint32_t s_own[LY_N];
static uint8_t s_an[AN_N];
static Pad s_pad[2];
static GamepadOut s_gp;
static uint8_t s_sentMBtn, s_sentMod, s_sentKeys[6];
static uint16_t s_sentMedia;
static uint8_t s_sentSystem;
// Sleep or Power acted, and the pads have not yet been let go (see hostOff)
static bool s_settling;
static float s_carryX, s_carryY, s_carryW;
// the Guide button (see guideButton); the puck owns the switches and the
// Guide follows the "KT" line
// key map: 0 off, 1 large, 2 small
static uint8_t s_keymapSize = 1;
static bool s_keymapLow = true;
// gyro aiming, off at every boot: a touch on the right stick is too common in
// play for it to move the mouse unasked
static bool s_gyro;
static uint32_t s_guideTapUntil, s_bumpAgainAt, s_statusMs;

bool g_lkGyroTrace;

static bool bondAlive(int slot, unsigned long now)
{
	return slot >= 0 && slot < NSLOT && g_slot[slot].used &&
	       g_connReplyMs[slot] && now - g_connReplyMs[slot] <= LK_CONN_MS;
}

// A pad's click held as a mouse button: a drag, left or middle
static bool dragging()
{
	return s_own[LY_MOUSE] & LK_PADCLICK;
}

// No pad = controller; one pad = mouse, the pads moving it and every button
// the desktop's, keys or nothing; both pads = keyboard. A drag keeps the
// mouse, so the other thumb can land and carry it on: the clicking thumb
// can't lift mid-click to reach further.
static uint8_t layerFromTouch(uint32_t b)
{
	bool l = b & TB_LPADT, r = b & TB_RPADT;
	if (l && r && !dragging())
		return LY_KBD;
	return l || r ? LY_MOUSE : LY_CTRL;
}

// ---- controller layer: the back buttons carry A/B/X/Y ----

static uint16_t gamepadButtons(uint32_t b)
{
	static const struct {
		uint32_t tb;
		uint16_t xb;
	} MAP[] = {
		{ TB_R4, XB_A },
		{ TB_L4, XB_B },
		{ TB_R5, XB_X },
		{ TB_L5, XB_Y },
		{ TB_DUP, XB_DUP },
		{ TB_DDN, XB_DDOWN },
		{ TB_DLF, XB_DLEFT },
		{ TB_DRT, XB_DRIGHT },
		// TB_VIEW is the physical Start side; see triton.h
		{ TB_VIEW, XB_START },
		{ TB_MENU, XB_BACK },
		{ TB_LB, XB_LB },
		{ TB_RB, XB_RB },
		{ TB_L3, XB_L3 },
		{ TB_R3, XB_R3 },
	};
	uint16_t out = 0;
	for (const auto &m : MAP)
		if (b & m.tb)
			out |= m.xb;
	return out;
}

// ---- keyboard keys from buttons ----

struct LkKey {
	uint32_t tb;
	uint8_t layers; // ON_* bits: where the binding applies
	uint8_t mod;
	uint8_t key;
};
#define ON_CTRL (1u << LY_CTRL)
#define ON_MOUSE (1u << LY_MOUSE)
#define ON_KBD (1u << LY_KBD)

// the held buttons that belong to any of these layers (ON_* bits)
static uint32_t ownedIn(uint8_t layers)
{
	uint32_t own = 0;
	for (int l = 0; l < LY_N; l++)
		if (layers & (1u << l))
			own |= s_own[l];
	return own;
}
static const LkKey BUTTON_KEYS[] = {
	// back buttons: modifiers, from one thumb on a pad (Ctrl-click,
	// Shift-drag). Shift over Ctrl on the left as on a keyboard; Alt
	// mirrors Ctrl.
	{ TB_L4, ON_MOUSE | ON_KBD, KEYBOARD_MODIFIER_LEFTSHIFT, 0 },
	{ TB_L5, ON_MOUSE | ON_KBD, KEYBOARD_MODIFIER_LEFTCTRL, 0 },
	{ TB_R4, ON_MOUSE | ON_KBD, KEYBOARD_MODIFIER_LEFTGUI, 0 },
	{ TB_R5, ON_MOUSE | ON_KBD, KEYBOARD_MODIFIER_LEFTALT, 0 },
	// index fingers: the keys typing needs between letters, reachable while
	// the thumbs are on the pads
	{ TB_R2, ON_MOUSE | ON_KBD, 0, HID_KEY_SPACE },
	{ TB_L2, ON_MOUSE | ON_KBD, 0, HID_KEY_BACKSPACE },
	{ TB_RB, ON_MOUSE | ON_KBD, 0, HID_KEY_DELETE },
	{ TB_LB, ON_MOUSE | ON_KBD, 0, HID_KEY_TAB },
	// face buttons, below the mouse's back and forward (see mouseStep):
	// confirm and cancel where every gamepad menu has them, so a press out
	// of habit does what it meant. Typing reaches Enter by lifting the
	// right thumb.
	{ TB_A, ON_CTRL | ON_MOUSE, 0, HID_KEY_ENTER },
	{ TB_B, ON_CTRL | ON_MOUSE, 0, HID_KEY_ESCAPE },
};

// ---- keyboard layer: 3x3 zones per pad ----

enum { Z_NW, Z_N, Z_NE, Z_W, Z_C, Z_E, Z_SW, Z_S, Z_SE, Z_COUNT };

// A click in one of a pad's 8 outer zones types KEYMAP[pad][zone the other
// thumb rests in][ring position], ring = clockwise from N. Layout and its
// rationale: docs/KEYBOARD_LAYOUT.md. Letters are placed by English letter
// pairs (vowels on the left thumb, consonants on the right, so thumbs
// alternate); numbers and F-keys are placed to be memorable.
// Each symbol appears once as its main-keyboard key, so Shift acts as on a
// keyboard (/ -> ?). The number pages use numpad operators, the keyboard's
// own duplicates, which ignore Shift; = has no numpad key there.
static const int8_t RING_POS[Z_COUNT] = { 7, 0, 1, 6, -1, 2, 5, 4, 3 };
// Media keys are consumer usages, not keyboard ones, so the map holds them as
// codes past the keyboard page's last usage (0xE7) and MEDIA_USAGE gives the
// real usage.
enum { KM_VOL_DOWN = 0xF0, KM_VOL_UP, KM_PREV, KM_NEXT, KM_PLAY, KM_MUTE };
static const uint16_t MEDIA_USAGE[] = {
	HID_USAGE_CONSUMER_VOLUME_DECREMENT,
	HID_USAGE_CONSUMER_VOLUME_INCREMENT,
	HID_USAGE_CONSUMER_SCAN_PREVIOUS,
	HID_USAGE_CONSUMER_SCAN_NEXT,
	HID_USAGE_CONSUMER_PLAY_PAUSE,
	HID_USAGE_CONSUMER_MUTE,
};
// The Copilot key, which Windows defines as Win + Shift + F23: one key here,
// as on the keyboards that have it. The system's Sleep and Power are key map
// keys too.
enum { KM_SLEEP = 0xEB, KM_POWER, KM_COPILOT };
// Sleep and Power act only once held this long (the Guide's key map fills
// their cell meanwhile, and the pad bumps when they act): a stray click would
// end the session, and neither needs to be quick.
#define SYS_HOLD_MS 1000

static bool holdKey(uint8_t key)
{
	return key == KM_SLEEP || key == KM_POWER;
}
#define K(k) HID_KEY_##k
static const uint8_t KEYMAP[2][Z_COUNT][8] = {
	// PAD_R clicked; ring N NE E SE S SW W NW. The letters and controls
	// take the spots the resting thumb finds most easily (top inner
	// corner, top side, top outer corner); the three number pages sit
	// together on the inner side, the bottom inner corner and the center.
	{
		// left thumb NW: the arrows by direction, the page and line
		// ends in the corners as on a keyboard's nav cluster
		{ K(ARROW_UP), K(PAGE_UP), K(ARROW_RIGHT), K(PAGE_DOWN),
		  K(ARROW_DOWN), K(END), K(ARROW_LEFT), K(HOME) },
		// left thumb N: the rarer letters. The letters of both pads are
		// placed by the layout search (docs/KEYBOARD_LAYOUT.md): a
		// thumb's zone is also the other pad's page, so E and R on the
		// home corners make ER and RE free with both thumbs home, as I
		// and N on the top sides make IN and NI, and T leaves the right
		// thumb on the page H needs.
		{ K(N), K(C), K(Q), K(Z), K(J), K(V), K(M), K(L) },
		// left thumb NE: home
		{ K(T), K(S), K(W), K(X), K(B), K(F), K(D), K(R) },
		// left thumb W: free, and beside Power
		{},
		// left thumb center: the numpad's 6..0 where 6..0 are. The
		// bottom rows run / * - + . Enter across both pads, the
		// operators under the digits.
		{ K(KEYPAD_8), K(KEYPAD_9), K(KEYPAD_0), K(KEYPAD_ENTER),
		  K(KEYPAD_DECIMAL), K(KEYPAD_ADD), K(KEYPAD_6), K(KEYPAD_7) },
		// left thumb E: the number row. The digits in an arch over the
		// top, where the thumb reaches most easily: 6 on the inner side
		// round to 0 on the outer, each a zone from the next (see the
		// left pad's W page). Its punctuation along the bottom, ] - = as
		// on a keyboard after 0, ] mirroring [.
		{ K(8), K(9), K(0), K(EQUAL), K(MINUS), K(BRACKET_RIGHT), K(6),
		  K(7) },
		// left thumb SW: keys that aren't F-keys or typing, on the
		// corner hardest to reach. The top row is a keyboard's Print
		// Screen, Scroll Lock, Pause; the AI key on the inner side,
		// mirroring Caps Lock. Power on SE, the right thumb's own
		// hardest corner, with every key two zones from it, and the
		// pages beside this one leave SE empty, so reaching Power by
		// mistake takes more than one misstep.
		{ K(SCROLL_LOCK), K(PAUSE), 0, KM_POWER, 0, 0, KM_COPILOT,
		  K(PRINT_SCREEN) },
		// left thumb S: free, and beside Power
		{},
		// left thumb SE: F6..F10 where 6..0 are, F12 below
		{ K(F8), K(F9), K(F10), 0, K(F12), 0, K(F6), K(F7) },
	},
	// PAD_L clicked
	{
		// right thumb NW: home
		{ K(A), K(E), K(O), K(Y), K(PERIOD), K(COMMA), K(K), K(U) },
		// right thumb N: the rarer letters (see the right pad's N page),
		// and the rest of the punctuation in the zones they leave: ; '
		// side by side and \ above /, as on a keyboard
		{ K(I), K(H), K(P), K(APOSTROPHE), K(SEMICOLON), K(SLASH),
		  K(BACKSLASH), K(G) },
		// right thumb NE: play/pause top center, tracks either side,
		// the volume keys along the bottom row
		{ KM_PLAY, 0, KM_NEXT, KM_VOL_UP, KM_VOL_DOWN, KM_MUTE, KM_PREV,
		  0 },
		// right thumb W: the number row. 1 on the outer side round the
		// top to 5 on the inner, so 5 and 6 face each other across the
		// pads; ` in the corner below 1, as on a keyboard before it, [
		// across from it
		{ K(3), K(4), K(5), K(BRACKET_LEFT), 0, K(GRAVE), K(1), K(2) },
		// right thumb center: the numpad's 1..5 where 1..5 are, / * -
		// below (see the right pad's center page)
		{ K(KEYPAD_3), K(KEYPAD_4), K(KEYPAD_5), K(KEYPAD_SUBTRACT),
		  K(KEYPAD_MULTIPLY), K(KEYPAD_DIVIDE), K(KEYPAD_1),
		  K(KEYPAD_2) },
		// right thumb E: free, and beside Sleep
		{},
		// right thumb SW: F1..F5 where 1..5 are, F11 below
		{ K(F3), K(F4), K(F5), 0, K(F11), 0, K(F1), K(F2) },
		// right thumb S: free, and beside Sleep
		{},
		// right thumb SE: the rest of the keys that aren't F-keys or
		// typing (see the right pad's SW page). Num Lock mirrors Scroll
		// Lock, Insert Print Screen, Caps Lock the AI key. Sleep on SW,
		// the left thumb's own hardest corner, every key two zones from
		// it, and the pages beside this one leave SW empty.
		{ K(NUM_LOCK), K(INSERT), K(CAPS_LOCK), 0, 0, KM_SLEEP, 0, 0 },
	},
};
#undef K
// the live key map: KEYMAP until the console changes a page (~K)
static uint8_t s_keymap[2][Z_COUNT][8];

// The pad's zone this report, from the zone it was in last report (see
// LK_CORNER_DEG). Pad y grows upward.
static uint8_t padZone(const Pad &p, bool touch, int16_t x, int16_t y)
{
	static const uint8_t CORNER[4] = { Z_NE, Z_NW, Z_SW, Z_SE };
	static const uint8_t SIDE[4] = { Z_E, Z_N, Z_W, Z_S };
	if (!touch)
		return Z_C;
	int reach = max(abs(x), abs(y));
	if (reach < LK_CENTER + (p.zone == Z_C ? LK_ZONE_HYST : -LK_ZONE_HYST))
		return Z_C;
	// quarter turns counterclockwise from E, and degrees off the diagonal
	float q = atan2f((float)y, (float)x) * (2.0f / (float)M_PI) + 4.0f;
	float off = fabsf(q - floorf(q) - 0.5f) * 90.0f;
	// the border's hysteresis as an angle at this reach
	float slack = LK_ZONE_HYST * (180.0f / (float)M_PI) / reach;
	float half = LK_CORNER_DEG * 0.5f;
	if (p.zone == Z_NE || p.zone == Z_NW || p.zone == Z_SW ||
	    p.zone == Z_SE)
		half += slack;
	else if (p.zone != Z_C)
		half -= slack;
	if (off < half)
		return CORNER[(int)q % 4];
	return SIDE[(int)(q + 0.5f) % 4];
}

// ---- helpers ----

// the whole units of the carry that fit a report; the rest stays carried
static int wholeSteps(float &carry, float unit)
{
	int n = (int)fmaxf(-127, fminf(carry / unit, 127));
	carry -= n * unit;
	return n;
}

// what the host counts as a notch
static float wheelUnits()
{
	return s_wheelHiRes ? LK_WHEEL_HIRES : 1;
}

static bool stickActive(int16_t x, int16_t y)
{
	return x > LK_STICK_REST || x < -LK_STICK_REST || y > LK_STICK_REST ||
	       y < -LK_STICK_REST;
}

// Analog inputs follow the same latching rule as buttons: one in use when the
// layer changes keeps its old meaning (gamepad, or off) until it rests.
static bool analogPasses(uint8_t ch, bool active)
{
	if (!active)
		s_an[ch] = AN_FREE;
	else if (s_an[ch] == AN_FREE)
		s_an[ch] = s_layer == LY_CTRL ? AN_OWNED : AN_BLOCKED;
	if (s_layer == LY_CTRL)
		return s_an[ch] != AN_BLOCKED;
	return s_an[ch] == AN_OWNED;
}

// The thumb's position and its travel since the last report, in pad counts; no
// travel on the first touched report.
static void padMove(Pad &p, bool touch, int16_t x, int16_t y)
{
	p.dx = x - p.x;
	p.dy = y - p.y;
	if (!touch || !p.on || abs(p.dx) > LK_MAX_DELTA ||
	    abs(p.dy) > LK_MAX_DELTA)
		p.dx = p.dy = 0;
	p.on = touch;
	p.x = x;
	p.y = y;
}

// The input's path over the last window of travel, as points evenly spaced
// along it, oldest at `at`, in px from the touchdown. An average that fades
// with distance would be shorter, but it takes each stroke of a jitter for
// straight motion, and the cursor drifts as the gap is paid out.
#define PATH_N 32
// per report: the meter follows within about 50 ms
#define LK_METER_EASE 0.08f
struct Motion {
	float x[PATH_N], y[PATH_N];
	int at;
	float since; // travel since the newest point
	float px, py;
	float pz; // the pad's pressure at the newest position
	float gapX, gapY; // from the output to where 1:1 would have it
	// 0 getting nowhere .. 1 straight; after the lift the brake's grip, from
	// 0 a dead stop to 1 the lightest
	float straight;
	bool driving; // the input was, on the last report
	// px per report: the thumb's while it drives, then the output's
	float vx, vy;
	uint32_t sampleUs; // when the pad last gave a new position
};
// s_drag is the left pad's share of the pointer during a drag: its own, so
// that it coasts when the left thumb lifts while the right one holds the click
static Motion s_pointer, s_drag, s_wheel;

// each pad's straightness as the Guide shows it, eased
static float s_meter[2];

static void meterStep(int pad, const Motion &m)
{
	s_meter[pad] +=
		((m.driving ? m.straight : 0) - s_meter[pad]) * LK_METER_EASE;
}

// the output's speed against 1:1
static float motionGain(const Motion &m)
{
	return LK_PAD_FINE + (1 - LK_PAD_FINE) * m.straight;
}

// Output movement for the input's, (dx, dy): the thumb's or the gyro's for the
// pointer, the thumb's round the pad for the wheel. `hold` scales it all (see
// pressHold).
// Straightness is how far the input got over the last window of travel,
// against the window. Straight motion is 1:1 and closes the gap; motion that
// gets nowhere is fine motion and leaves the gap alone. Correcting an aim is
// turning back, so precision arrives by itself, at any thumb speed, and jitter
// is steadied the same way. Everything goes by distance, not time, so the
// output never moves by itself. A touch starts with no gap and the window all
// at one point, so it starts fine.
// What did not work: precision by thumb speed (without a gap circles drifted,
// and with one a slow return ran out of pad and the pay-out dragged the cursor
// sideways); a fixed map with a slow center and fast edges (off-center moves
// bend); moving the output to the thumb's averaged position (it carries on
// forward for a moment after the thumb reverses).
static void motionStep(Motion &m, float dx, float dy, float hold, float *fx,
		       float *fy)
{
	*fx = *fy = 0;
	float d = sqrtf(dx * dx + dy * dy);
	if (d == 0)
		return;
	float window = fmaxf(LK_PAD_STRAIGHT * 65534.0f / LK_PX_DIV, 1.0f);
	float seg = window / PATH_N;
	float t = seg - m.since;
	for (; t <= d; t += seg) {
		m.x[m.at] = m.px + dx * t / d;
		m.y[m.at] = m.py + dy * t / d;
		m.at = (m.at + 1) % PATH_N;
	}
	m.since = d - (t - seg);
	m.px += dx;
	m.py += dy;

	float nx = m.px - m.x[m.at];
	float ny = m.py - m.y[m.at];
	// squared, so that jitter, which is never quite 0, still counts as fine
	float w = fminf((nx * nx + ny * ny) / (window * window), 1.0f);
	m.straight = w;
	float k = motionGain(m) * hold;
	// a thumb usually lands moving, and starts fine, so a gap is waiting when
	// a click comes: paying it out then moves the cursor as far as the roll
	float close = (1 - expf(-w * d / window)) * hold;
	*fx = dx * k + m.gapX * close;
	*fy = dy * k + m.gapY * close;
	m.gapX += dx - *fx;
	m.gapY += dy - *fy;
}

// The share of the thumb's motion that counts while its pressure changes at
// `rate`, in counts per second either way. A thumb rolls as it presses into a
// click and as it eases off one, and the roll is not aim; what it leaves out
// joins the gap to 1:1. Squared, so that the pressure's own noise barely
// counts. A drag at a steady pressure moves normally, and light swipes, which
// read no pressure, are untouched.
// What did not work, going by the pressure's level instead: slowing the output
// crept while clicks were held, a dead zone sized by pressure paid out stored
// travel as it shrank so the cursor moved by itself, and damping the velocity
// by pressure killed swipe momentum.
static float pressHold(float rate)
{
	float r = rate / LK_PRESS_RATE;
	return 1 / (1 + r * r);
}

// moves a velocity toward (dx, dy) over the given number of reports
static void averageVelocity(float *vx, float *vy, float dx, float dy,
			    float reports)
{
	float a = 1 - expf(-reports * LK_REPORT_US * 1e-6f / LK_COAST_AVG_S);
	*vx += (dx / reports - *vx) * a;
	*vy += (dy / reports - *vy) * a;
}

// Keeps the velocity a lift would launch up to date: the thumb's per new
// position (see LK_REPORT_US).
static void coastAim(Motion &m, float px, float py)
{
	uint32_t now = micros(), dt = now - m.sampleUs;
	float reports = 1;
	if (px || py) {
		m.sampleUs = now;
		reports = fmaxf(dt / LK_REPORT_US, 1);
	} else if (dt <= LK_STILL_US) {
		return;
	}
	averageVelocity(&m.vx, &m.vy, px, py, reports);
}

// The share of its velocity that a coast keeps this report. The brake is lighter
// the faster the output, but never lets go, or the fastest flicks would not stop.
// It grips by the straightness the thumb lifted with, so fine motion stops dead.
static float coastKeep(const Motion &m, const Brake &b)
{
	float dt = LK_REPORT_US * 1e-6f;
	float v = sqrtf(m.vx * m.vx + m.vy * m.vy) / dt;
	float lost = b.force / (1 + b.floaty * v / 1000) * dt;
	float hold = v * m.straight;
	return lost < hold ? 1 - lost / hold : 0;
}

// The output movement this report, from the input's (dx, dy) while it drives,
// and coasting after. Only a thumb on the pad launches a coast: the gyro stops
// where the hand lets go, which is how its aim ratchets.
static void driveStep(Motion &m, const Brake &b, bool driving, bool touch,
		      int pz, float dx, float dy, float *fx, float *fy)
{
	if (driving) {
		if (!m.driving) {
			memset(&m, 0, sizeof m);
			m.sampleUs = micros();
			m.pz = pz;
		}
		float hold = 1;
		if (touch) {
			// the pressure comes with each new position, so its rate
			// is taken over the time since the last one, before
			// coastAim moves sampleUs on
			if (dx || dy) {
				float s = fmaxf(micros() - m.sampleUs,
						LK_REPORT_US);
				hold = pressHold(fabsf(pz - m.pz) /
						 (s * 1e-6f));
				m.pz = pz;
			}
			coastAim(m, dx, dy);
		}
		motionStep(m, dx, dy, hold, fx, fy);
	} else {
		if (m.driving) {
			float k = motionGain(m);
			m.vx *= k;
			m.vy *= k;
		}
		// a thumb on the pad for the keyboard stops it too
		if (touch)
			m.straight = 0;
		float keep = coastKeep(m, b);
		*fx = m.vx *= keep;
		*fy = m.vy *= keep;
	}
	m.driving = driving;
}

// ---- output ----

// The Guide's practice mode: while it shows its full-screen window it asks
// for the controller's input (a "~g" at least every GUIDE_BEAT_MS) and the
// host gets none, only "nothing pressed", cursor included (the Guide parks
// the cursor out of its way). The Guide still sees
// everything through its serial feed. The beat comes from the Guide's
// window thread, so a Guide that hangs, crashes or closes the port hands the
// controller back within GUIDE_BEAT_MS.
#define GUIDE_BEAT_MS 1000
static uint32_t s_guideBeat;

void lkGuideBeat()
{
	s_guideBeat = millis() | 1;
}

void lkGuideRelease()
{
	s_guideBeat = 0;
}

static bool guideHolds()
{
	if (!s_guideBeat)
		return false;
	if (!Serial || millis() - s_guideBeat > GUIDE_BEAT_MS)
		s_guideBeat = 0;
	return s_guideBeat;
}

// the host gets nothing pressed and no motion
static bool muted()
{
	return s_settling || guideHolds();
}

// Input for a host that suspended the bus and armed remote wake wakes it
// first, as a mouse would; the report waits in the send queue meanwhile.
static void wakeHost()
{
	static uint32_t lastMs;
	if (!usbWakeArmed() || millis() - lastMs < 100)
		return;
	lastMs = millis();
	USBDevice.remoteWakeup();
	ledWakePulse();
}

static void send(uint8_t rid, const void *data, uint16_t len)
{
	wakeHost();
	usbTxHid(&g_lkHid, rid, data, len);
}

static void sendKeyboard(uint8_t mod, const uint8_t keys[6])
{
	static const uint8_t none[6] = {};
	if (muted()) {
		mod = 0;
		keys = none;
	}
	if (mod == s_sentMod && !memcmp(keys, s_sentKeys, 6))
		return;
	s_sentMod = mod;
	memcpy(s_sentKeys, keys, 6);
	uint8_t rep[8] = { mod,	    0,	     keys[0], keys[1],
			   keys[2], keys[3], keys[4], keys[5] };
	send(RID_KBD, rep, sizeof rep);
}

static void sendMouse(uint8_t btn, int dx, int dy, int wheel)
{
	if (muted())
		btn = dx = dy = wheel = 0;
	if (!dx && !dy && !wheel && btn == s_sentMBtn)
		return;
	s_sentMBtn = btn;
	int8_t m[4] = { (int8_t)btn, (int8_t)dx, (int8_t)dy, (int8_t)wheel };
	send(RID_MOUSE, m, sizeof m);
}

static void sendMedia(uint16_t usage)
{
	if (muted())
		usage = 0;
	if (usage == s_sentMedia)
		return;
	s_sentMedia = usage;
	send(RID_MEDIA, &usage, sizeof usage);
}

static void sendSystem(uint8_t usage)
{
	if (muted())
		usage = 0;
	if (usage == s_sentSystem)
		return;
	s_sentSystem = usage;
	send(RID_SYSTEM, &usage, sizeof usage);
}

static void haptic(uint8_t rid, const uint8_t *p, uint8_t n)
{
	if (s_slot >= 0 && hapticLinkUp(s_slot))
		relayEnqueue(rid, p, n, true, (uint8_t)s_slot);
}

static void hapticPulse(uint8_t side, uint16_t us)
{
	uint8_t p[7] = { side, (uint8_t)us, (uint8_t)(us >> 8), 0, 0, 1, 0 };
	haptic(0x81, p, sizeof p);
}

static void hapticClick(uint8_t side, bool down)
{
	hapticPulse(side, down ? LK_CLICK_ON_US : LK_RELEASE_ON_US);
}

static void hapticKey(uint8_t side, bool down)
{
	hapticPulse(side, down ? LK_KEY_ON_US : LK_KEY_RELEASE_ON_US);
}

static void hapticTone(uint8_t side, int8_t gainDb, uint16_t dur)
{
	uint8_t p[9] = { side,
			 (uint8_t)gainDb,
			 (uint8_t)LK_TONE_HZ,
			 (uint8_t)(LK_TONE_HZ >> 8),
			 (uint8_t)dur,
			 (uint8_t)(dur >> 8),
			 0,
			 0,
			 0 };
	haptic(0x83, p, sizeof p);
}

static void hapticTick(uint8_t side)
{
	hapticTone(side, LK_TICK_DB, LK_TICK_DUR);
}

// one faint tick per LK_TICK_PX of a pad's output, touching or coasting
static void moveTick(int pad, float px, uint32_t now)
{
	Pad &pd = s_pad[pad];
	pd.tickDist += px;
	if (pd.tickDist < LK_TICK_PX || now - pd.tickMs < LK_TICK_MIN_MS)
		return;
	pd.tickDist = 0;
	pd.tickMs = now;
	hapticTick(TONE_SIDE[pad]);
}

// Sends only what is still held: the send queue keeps the newest few, and to
// a sleeping host even an empty mouse report is input that wakes it.
static void releaseAll()
{
	static const uint8_t none[6] = {};
	sendKeyboard(0, none);
	sendMouse(0, 0, 0, 0);
	sendMedia(0);
	sendSystem(0);
	memset(s_own, 0, sizeof s_own);
	memset(s_an, 0, sizeof s_an);
	memset(s_pad, 0, sizeof s_pad);
	memset(&s_gp, 0, sizeof s_gp);
	memset(&s_pointer, 0, sizeof s_pointer);
	memset(&s_drag, 0, sizeof s_drag);
	memset(&s_wheel, 0, sizeof s_wheel);
	s_prevBtn = 0;
	s_layer = s_cand = LY_CTRL;
	s_carryX = s_carryY = s_carryW = 0;
}

// The controller's pad-click and trigger-click bits replaced by threshold
// ones with hysteresis: pad clicks from pressure, trigger "keys" at a light
// pull (the controller's own trigger bit needs a full pull).
static uint32_t deriveButtons(const PuckInput &in)
{
	static bool r, l, rt2, lt2;
	bool rt = in.buttons & TB_RPADT, lt = in.buttons & TB_LPADT;
	bool typing = layerFromTouch(in.buttons) == LY_KBD;
	int16_t on = typing ? LK_KEY_CLICK_ON : LK_CLICK_ON;
	int16_t off = typing ? LK_KEY_CLICK_OFF : LK_CLICK_OFF;
	r = rt && (r ? in.rpz > off : in.rpz >= on);
	l = lt && (l ? in.lpz > off : in.lpz >= on);
	rt2 = rt2 ? in.rt > LK_TRIG_OFF : in.rt >= LK_TRIG_ON;
	lt2 = lt2 ? in.lt > LK_TRIG_OFF : in.lt >= LK_TRIG_ON;
	uint32_t b = in.buttons & ~(LK_PADCLICK | TB_R2 | TB_L2);
	if (r)
		b |= TB_RPADC;
	if (l)
		b |= TB_LPADC;
	if (rt2)
		b |= TB_R2;
	if (lt2)
		b |= TB_L2;
	return b;
}

// Debounced layer switch, with the keyboard on/off tones.
static void layerStep(uint8_t touchLayer, uint32_t now)
{
	if (touchLayer == s_layer) {
		s_cand = s_layer;
		return;
	}
	if (touchLayer != s_cand) {
		s_cand = touchLayer;
		s_candMs = now;
		return;
	}
	if (now - s_candMs < LK_SWITCH_MS)
		return;
	bool on = touchLayer == LY_KBD, off = s_layer == LY_KBD;
	s_layer = touchLayer;
	if (on || off) {
		int8_t db = on ? LK_KBD_ON_DB : LK_KBD_OFF_DB;
		for (int i = 0; i < 2; i++)
			hapticTone(TONE_SIDE[i], db, LK_KBD_DUR);
	}
}

// New presses join the current layer and keep it until released. Pad clicks
// use the undebounced layer: the thumb is down by definition, and a quick
// tap would otherwise land in the controller layer.
static void ownButtons(uint32_t b, uint8_t touchLayer)
{
	uint32_t pressed = b & ~s_prevBtn;
	uint32_t released = s_prevBtn & ~b;
	s_prevBtn = b;
	for (int l = 0; l < LY_N; l++)
		s_own[l] &= ~released;
	s_own[s_layer] |= pressed & ~LK_PADCLICK;
	s_own[touchLayer] |= pressed & LK_PADCLICK;
}

static void gamepadStep(const PuckInput &in)
{
	s_gp.btn = gamepadButtons(s_own[LY_CTRL]);
	if (s_guideTapUntil && (int32_t)(s_guideTapUntil - millis()) > 0)
		s_gp.btn |= XB_GUIDE;
	else
		s_guideTapUntil = 0;
	bool lt = analogPasses(AN_LT, in.lt > LK_TRIG_REST);
	bool rt = analogPasses(AN_RT, in.rt > LK_TRIG_REST);
	bool ls = analogPasses(AN_LSTICK, stickActive(in.lx, in.ly));
	bool rs = analogPasses(AN_RSTICK, stickActive(in.rx, in.ry));
	s_gp.lt = lt ? in.lt : 0;
	s_gp.rt = rt ? in.rt : 0;
	s_gp.lx = ls ? in.lx : 0;
	s_gp.ly = ls ? in.ly : 0;
	s_gp.rx = rs ? in.rx : 0;
	s_gp.ry = rs ? in.ry : 0;
}

// Pad clicks: a sharp pulse on each edge. In the keyboard layer a click types
// the key for its zone and the other thumb's zone. See KS_*.
static void padClicks(uint32_t raw, const uint8_t zone[2])
{
	for (int i = 0; i < 2; i++) {
		Pad &pd = s_pad[i];
		bool click = raw & CLICK_BIT[i];
		uint8_t z = zone[i];
		int8_t pos = RING_POS[z];
		uint8_t key = pos >= 0 ? s_keymap[i][zone[1 - i]][pos] : 0;
		if (click != pd.click) {
			pd.click = click;
			if (!click) {
				if (pd.kst == KS_KEY)
					hapticKey(PULSE_SIDE[i], false);
				else if (pd.kst == KS_IDLE)
					hapticClick(PULSE_SIDE[i], false);
				pd.kst = KS_IDLE;
				pd.key = 0;
			} else if (!(s_own[LY_KBD] & CLICK_BIT[i])) {
				hapticClick(PULSE_SIDE[i], true);
			} else if (key) {
				pd.kst = KS_KEY;
				pd.key = key;
				pd.keyZone = z;
				pd.keyMs = millis();
				hapticKey(PULSE_SIDE[i], true);
			} else {
				pd.kst = KS_DEAD;
			}
			continue;
		}
		if (click && pd.kst == KS_KEY && z != pd.keyZone) {
			hapticKey(PULSE_SIDE[i], false);
			pd.key = 0;
			pd.kst = KS_DEAD;
		}
	}
}

// Sleep and Power are a deliberate hold, so unlike other held keys anything
// else cancels them, as sliding off their zone does: another button, the other
// pad's click, the other thumb changing page or lifting.
static void holdGuard(uint32_t raw, const uint8_t zone[2])
{
	for (int i = 0; i < 2; i++) {
		Pad &pd = s_pad[i];
		int8_t pos = RING_POS[zone[i]];
		if (!holdKey(pd.key) ||
		    (pos >= 0 && s_keymap[i][zone[1 - i]][pos] == pd.key &&
		     !(raw & LK_BTN_MASK & ~CLICK_BIT[i])))
			continue;
		hapticKey(PULSE_SIDE[i], false);
		pd.key = 0;
		pd.kst = KS_DEAD;
	}
}

// Trigger keys have no physical click at a light pull: pulse the pad on that
// side on press and release, where they are keys.
static void triggerPulses(uint32_t raw)
{
	static bool down[2], keyed[2];
	for (int i = 0; i < 2; i++) {
		bool d = raw & TRIG_BIT[i];
		if (d == down[i])
			continue;
		down[i] = d;
		if (d)
			keyed[i] = s_layer != LY_CTRL;
		if (keyed[i])
			hapticClick(PULSE_SIDE[i], d);
	}
}

static void keyTicks()
{
	const uint32_t left = TB_L4 | TB_L5 | TB_LB;
	const uint32_t right = TB_R4 | TB_R5 | TB_RB;
	static uint32_t was;
	uint32_t on = ownedIn(ON_MOUSE | ON_KBD) & (left | right);
	uint32_t pressed = on & ~was;
	was = on;
	if (!pressed || LK_KEY_TICK_DUR <= 0 || muted())
		return;
	if (pressed & left)
		hapticTone(TONE_SIDE[PAD_L], LK_KEY_TICK_DB, LK_KEY_TICK_DUR);
	if (pressed & right)
		hapticTone(TONE_SIDE[PAD_R], LK_KEY_TICK_DB, LK_KEY_TICK_DUR);
}

// A bump on each zone change in the keyboard layer, felt where the zone
// actually changes
static void zoneHaptics(const uint8_t zone[2], const bool wasOn[2])
{
	for (int i = 0; i < 2; i++) {
		Pad &pd = s_pad[i];
		if (s_layer == LY_KBD && pd.on && wasOn[i] &&
		    zone[i] != pd.zone)
			hapticTone(TONE_SIDE[i], LK_BUMP_DB, LK_BUMP_DUR);
		pd.zone = zone[i];
	}
}

// Guide feed (tools/guide): a "KS layer zoneR zoneL
// shift hold" line whenever one of them changes, only while a host holds the serial
// port open, and skipped (retried next report) rather than blocking when the
// CDC buffer is full.
static uint8_t s_ksLast[5] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

static void streamState(const uint8_t zone[2])
{
	// the Shift held, whether or not it reaches the host (the Guide holds
	// the host's input while it's up, and its key map still shifts)
	bool shift = ownedIn(ON_MOUSE | ON_KBD) & TB_L4;
	// a bit per pad holding Sleep or Power, for the key map's fill
	uint8_t hold = 0;
	for (int i = 0; i < 2; i++)
		if (holdKey(s_pad[i].key))
			hold |= 1 << i;
	const uint8_t cur[5] = { s_layer, zone[PAD_R], zone[PAD_L], shift,
				 hold };
	if (!memcmp(cur, s_ksLast, sizeof cur) || !Serial ||
	    Serial.availableForWrite() < 24)
		return;
	memcpy(s_ksLast, cur, sizeof cur);
	Serial.printf("KS %u %u %u %u %u\n", cur[0], cur[1], cur[2], cur[3],
		      cur[4]);
}

// Live input for the Guide's controller drawing: "KB buttons lt rt lx ly rx
// ry lpx lpy rpx rpy own0 own1 own2 mx my mw fr fl" (buttons in hex as the Guide
// sees them, with derived pad clicks and trigger bits; triggers 0..31; sticks
// and pad positions -32..32, pads 0 when untouched; ownN in hex, the held
// buttons that belong to layer N, so a button held across a layer change
// stays lit in the panel it acts in, without dead pad clicks (KS_DEAD); m the
// mouse output's travel, see travelStep; fr, fl the right and left pad's
// straightness, 0 fine .. 31 1:1). Coarse steps keep stick and pad jitter from
// flooding the port; sent only on a change, at most every 8 ms, and dropped
// rather than waited for when the CDC buffer is full.
static int32_t s_travelX, s_travelY;
static float s_travelW;

static void streamInput(const PuckInput &in, uint32_t b, uint32_t now)
{
	static int16_t last[15];
	static uint32_t lastB = 0xFFFFFFFF, lastOwn[LY_N], lastMs;
	bool lTouch = b & TB_LPADT, rTouch = b & TB_RPADT;
	const int16_t cur[15] = {
		(int16_t)(in.lt >> 3),
		(int16_t)(in.rt >> 3),
		(int16_t)(in.lx / 1024),
		(int16_t)(in.ly / 1024),
		(int16_t)(in.rx / 1024),
		(int16_t)(in.ry / 1024),
		(int16_t)(lTouch ? in.lpx / 1024 : 0),
		(int16_t)(lTouch ? in.lpy / 1024 : 0),
		(int16_t)(rTouch ? in.rpx / 1024 : 0),
		(int16_t)(rTouch ? in.rpy / 1024 : 0),
		(int16_t)s_travelX,
		(int16_t)s_travelY,
		(int16_t)(int32_t)s_travelW,
		(int16_t)(s_meter[PAD_R] * 31 + 0.5f),
		(int16_t)(s_meter[PAD_L] * 31 + 0.5f),
	};
	uint32_t own[LY_N];
	memcpy(own, s_own, sizeof own);
	for (int i = 0; i < 2; i++)
		if (s_pad[i].kst == KS_DEAD)
			own[LY_KBD] &= ~CLICK_BIT[i];
	if (b == lastB && !memcmp(cur, last, sizeof cur) &&
	    !memcmp(own, lastOwn, sizeof own))
		return;
	if (now - lastMs < 8 || !Serial || Serial.availableForWrite() < 114)
		return;
	lastB = b;
	lastMs = now;
	memcpy(last, cur, sizeof cur);
	memcpy(lastOwn, own, sizeof own);
	Serial.printf(
		"KB %lx %d %d %d %d %d %d %d %d %d %d %lx %lx %lx %d %d %d %d %d\n",
		(unsigned long)b, cur[0], cur[1], cur[2], cur[3], cur[4],
		cur[5], cur[6], cur[7], cur[8], cur[9],
		(unsigned long)own[LY_CTRL], (unsigned long)own[LY_KBD],
		(unsigned long)own[LY_MOUSE], cur[10], cur[11], cur[12],
		cur[13], cur[14]);
}

void lkDumpKeymap()
{
	// the Guide asks for the key map as it connects; by this it knows
	// whether the drive has a newer copy of it
	Serial.printf("KV %s\n", LK_VERSION);
	for (int pad = 0; pad < 2; pad++) {
		for (int z = 0; z < Z_COUNT; z++) {
			Serial.printf("KM %d %d", pad, z);
			for (int k = 0; k < 8; k++)
				Serial.printf(" %02X", s_keymap[pad][z][k]);
			Serial.printf("\n");
		}
	}
	Serial.printf("KM end\n");
	// a freshly started Guide also needs the current state
	memset(s_ksLast, 0xFF, sizeof s_ksLast);
}

// After Sleep or Power the host gets nothing until half a second after the
// thumbs first leave both pads: the lift itself, and a thumb brushing a pad
// on its way off, would wake it straight back up. Then the pads wake it, as
// a mouse would. It ends then whatever is touched, so a PC that did not go
// to sleep is never left without input. Only the pads: holding the
// controller touches the grips and sticks.
#define LK_SETTLE_MS 500

static void hostOff(uint8_t usage)
{
	// the press last, so nothing after it is input that wakes the host
	releaseAll();
	sendSystem(usage);
	sendSystem(0);
	s_settling = true;
}

static void settle(const PuckInput &in, uint32_t now)
{
	static uint32_t liftMs;
	if (!liftMs) {
		if (!(in.buttons & (TB_LPADT | TB_RPADT | TB_LPADC | TB_RPADC)))
			liftMs = now | 1;
	} else if (now - liftMs >= LK_SETTLE_MS) {
		liftMs = 0;
		s_settling = false;
	}
}

static void mediaStep()
{
	uint16_t usage = 0;
	uint8_t sys = 0;
	for (int i = 0; i < 2; i++) {
		const Pad &pd = s_pad[i];
		if (pd.key >= KM_VOL_DOWN)
			usage = MEDIA_USAGE[pd.key - KM_VOL_DOWN];
		if (!holdKey(pd.key) || millis() - pd.keyMs < SYS_HOLD_MS)
			continue;
		sys = pd.key == KM_POWER ? 1 : 2;
		if (!guideHolds())
			hapticTone(TONE_SIDE[i], LK_BUMP_DB, LK_BUMP_DUR);
	}
	sendMedia(usage);
	if (sys && !guideHolds())
		hostOff(sys);
}

static void keyboardStep()
{
	uint8_t mod = 0, keys[6] = {}, nk = 0;
	for (const auto &k : BUTTON_KEYS) {
		if (!(ownedIn(k.layers) & k.tb))
			continue;
		mod |= k.mod;
		if (k.key && nk < 6)
			keys[nk++] = k.key;
	}
	for (const auto &pd : s_pad) {
		uint8_t key = pd.key;
		if (key == KM_COPILOT) {
			mod |= KEYBOARD_MODIFIER_LEFTGUI |
			       KEYBOARD_MODIFIER_LEFTSHIFT;
			key = HID_KEY_F23;
		}
		if (key && key <= HID_KEY_GUI_RIGHT && nk < 6)
			keys[nk++] = key;
	}
	sendKeyboard(mod, keys);
}

// The wheel's report value, from the left pad
static int wheelStep(bool mouse, bool touch, int pz, uint32_t now)
{
	// The part of the move that goes round the center, as a distance: an
	// angle would make a twitch at the center a whole turn. Taken from the
	// middle of the move, it is never longer than the move itself. It counts
	// for more toward the center, as on a real wheel, but only up to twice
	// the edge's: smoothly, so that no place on the pad feels like a border.
	const Pad &pd = s_pad[PAD_L];
	float x = pd.x - pd.dx / 2.0f, y = pd.y - pd.dy / 2.0f;
	float r = sqrtf(x * x + y * y), edge = r / 32767;
	float round = r > 0 ? (x * pd.dy - y * pd.dx) / r / LK_PX_DIV : 0;
	float f, none;
	driveStep(s_wheel, LK_WHEEL, mouse && touch, touch, pz,
		  round * 2 / (1 + edge * edge), 0, &f, &none);
	moveTick(PAD_L, fabsf(f), now);

	// carried in px, not in what the host counts, which it can change
	static uint32_t sentMs;
	float unit = LK_SCROLL_PX / wheelUnits();
	s_carryW += f;
	if (now - sentMs < LK_WHEEL_GAP_MS && fabsf(s_carryW) < 127 * unit)
		return 0;
	// counter-clockwise scrolls up, like turning a wheel away
	int wheel = wholeSteps(s_carryW, unit);
	if (wheel)
		sentMs = now;
	return wheel;
}

// ---- gyro aiming ----

// raw gyro counts per degree per second (the +-2000 deg/s range)
#define LK_GYRO_PER_DPS 16.4f
// cursor counts per degree the controller turns, before motionStep
static float LK_GYRO_SENS = 20.0f;
// A gyro at rest can read a small constant turn that would creep the cursor,
// different on every controller and with its temperature. It counts as at rest
// when no axis varies by more than REST_RANGE raw counts (4 deg/s) over REST_N
// samples (1 s). The one controller measured varied by about 1 deg/s on a
// table and by 9 or more in one person's hands; the limit leaves room for
// noisier sensors and steadier hands.
// Rest is judged by steadiness, not nearness to zero, so a large error is
// learned too. What did not work: judging by nearness to zero took slow turns
// in the hands for the error, so the cursor crept on the next touch.
#define LK_GYRO_REST_N 250
static int LK_GYRO_REST_RANGE = 66;
// what each controller's gyro reads at rest: none until it has been at rest
static float s_gyroRest[NSLOT][3];

static void gyroRest(const int16_t g[3])
{
	static int n;
	static int16_t lo[3], hi[3];
	static int32_t sum[3];
	if (!g) {
		n = 0;
		return;
	}
	for (int i = 0; i < 3; i++) {
		lo[i] = n ? min(lo[i], g[i]) : g[i];
		hi[i] = n ? max(hi[i], g[i]) : g[i];
		sum[i] = n ? sum[i] + g[i] : g[i];
	}
	n++;
	for (int i = 0; i < 3; i++)
		if (hi[i] - lo[i] > LK_GYRO_REST_RANGE)
			n = 0;
	if (n < LK_GYRO_REST_N)
		return;
	for (int i = 0; i < 3; i++)
		s_gyroRest[s_slot][i] = (float)sum[i] / n;
	n = 0;
}

// The gyro's movement this report, for the pointer while the thumb is on the
// right stick: the controller's own two axes, tilting the top up or down (x
// right, top up reads negative) and rolling it left or right (y toward the
// top, right side down reads negative), less what they read at rest. The
// stick's touch, not the right pad's: gyro players expect it on the
// stick, where the thumb already is in a game (the stick stays the gamepad's),
// and a pad carrying the gyro would drift with the hands on a train or in a
// car.
// Kept raw: no smoothing, dead zones, speed curve or gravity correction. What
// did not work: smoothing and dead zones in front of motionStep gave odd
// effects as the two interacted. motionStep adds a bounded offset of its own:
// swinging out and back to the same heading can end about 20 counts (1 deg)
// off in simulation, and levels off there however long the swinging goes on.
static void gyroStep(const PuckInput &in, bool aiming, float *dx, float *dy)
{
	static uint32_t lastUs;
	*dx = *dy = 0;
	uint32_t dtUs = in.imuTimestampUs - lastUs;
	lastUs = in.imuTimestampUs;
	if (!dtUs)
		return;
	// a gap (a lost report, a reconnect) is not a turn, nor rest
	bool gap = dtUs > 20000;
	const int16_t g[3] = { in.gx, in.gy, in.gz };
	gyroRest(aiming || gap ? nullptr : g);
	if (!aiming || gap)
		return;
	const float *rest = s_gyroRest[s_slot];
	float k = dtUs * 1e-6f * LK_GYRO_SENS / LK_GYRO_PER_DPS;
	*dx = (rest[1] - in.gy) * k;
	*dy = (rest[0] - in.gx) * k;
}

// The Guide draws the mouse the pads make as a surface under each pad that
// moves with the output: the pointer's travel in counts (y up), the wheel's
// in sixteenths of a notch, both wrapping at 16 bits. The Guide takes the
// difference from the last line, so a line it never gets costs nothing.
static void travelStep(int dx, int dy, int wheel)
{
	s_travelX += dx;
	s_travelY -= dy;
	s_travelW += wheel * 16 / wheelUnits();
	s_travelW = fmodf(s_travelW, 65536.0f);
}

// In the mouse layer the pads are the mouse: right pad = pointer,
// left pad = circular wheel. During a drag the left pad moves the pointer
// too. With gyro aiming on (Guide + R3), the gyro moves the pointer while the
// thumb is on the right stick; the controller reports one touch per side and
// the stick wins, so thumb and gyro never drive the pointer together, and
// moving from pad to stick stops a coast as landing back on the pad does.
static void mouseStep(const PuckInput &in, uint8_t touchLayer, uint32_t now)
{
	bool rTouch = in.buttons & TB_RPADT, lTouch = in.buttons & TB_LPADT;
	// the pointer moves outside the keyboard: by the pads in the mouse
	// layer, by the gyro in the controller layer too
	bool pointing = touchLayer != LY_KBD && s_layer != LY_KBD;
	bool aiming = pointing && s_gyro && (in.buttons & TB_RSTICKT);
	bool drag = pointing && dragging();
	float rx = (float)s_pad[PAD_R].dx / LK_PX_DIV;
	float ry = (float)-s_pad[PAD_R].dy / LK_PX_DIV;
	float lx = (float)s_pad[PAD_L].dx / LK_PX_DIV;
	float ly = (float)-s_pad[PAD_L].dy / LK_PX_DIV;
	float gx, gy, fx, fy, lfx, lfy;
	gyroStep(in, aiming, &gx, &gy);
	driveStep(s_pointer, LK_POINTER, (pointing && rTouch) || aiming, rTouch,
		  in.rpz, rx + gx, ry + gy, &fx, &fy);
	driveStep(s_drag, LK_POINTER, drag && lTouch, lTouch, in.lpz, lx, ly,
		  &lfx, &lfy);
	meterStep(PAD_R, s_pointer);
	if (g_lkTrace && Serial.availableForWrite() > 60)
		Serial.printf("R %lu %d %d %d %d %.1f %.1f\n",
			      (unsigned long)now, rTouch ? 1 : 0, in.rpz,
			      in.rpx, in.rpy, fx, fy);
	// the ticks are the thumbs' and the coasts', each on its own pad: none
	// for the gyro's
	if (!aiming)
		moveTick(PAD_R, sqrtf(fx * fx + fy * fy), now);
	moveTick(PAD_L, sqrtf(lfx * lfx + lfy * lfy), now);

	s_carryX += fx + lfx;
	s_carryY += fy + lfy;
	int dx = wholeSteps(s_carryX, 1), dy = wholeSteps(s_carryY, 1);
	int wheel = wheelStep(pointing && !drag, lTouch, in.lpz, now);
	meterStep(PAD_L, s_wheel);
	travelStep(dx, dy, wheel);

	uint8_t mbtn = 0;
	uint32_t own = ownedIn(ON_CTRL | ON_MOUSE);
	if (own & TB_RPADC)
		mbtn |= MOUSE_BUTTON_LEFT;
	if (own & TB_LPADC)
		mbtn |= MOUSE_BUTTON_MIDDLE;
	// QAM, between the pads, puts right click in reach of the thumb that
	// drives the pointer
	if (own & TB_QAM)
		mbtn |= MOUSE_BUTTON_RIGHT;
	// back and forward on the face's upper pair, back on the left as in a
	// browser
	if (own & TB_X)
		mbtn |= MOUSE_BUTTON_BACKWARD;
	if (own & TB_Y)
		mbtn |= MOUSE_BUTTON_FORWARD;
	sendMouse(mbtn, dx, dy, wheel);
}

static void bumpBoth()
{
	for (int i = 0; i < 2; i++)
		hapticTone(TONE_SIDE[i], LK_BUMP_DB, LK_BUMP_DUR);
}

// The Guide button (the controller's Steam button) reaches LizardKing before
// the host. In the controller layer a tap goes to Windows as the Xbox Guide
// press (Game Bar, the Steam overlay), and a hold past GUIDE_MEDIUM_MS is
// LizardKing's own: the Guide on, or without a Guide the guide drive. Guide +
// another button is a chord, in any layer, and neither reaches the host.
// While the Guide is up, any press that isn't a chord puts it away.
#define GUIDE_MEDIUM_MS 400
// how long the forwarded tap holds the Xbox Guide button
#define GUIDE_TAP_MS 80

// a switch confirms with two bumps for on, one for off
static void confirm(bool on)
{
	bumpBoth();
	s_bumpAgainAt = on ? (millis() + 120) | 1 : 0;
}

// Guide + Y or B, while it lasts: which, and since when. Either held for
// GUIDE_HOLD_MS restarts the puck, Y as its install drive (as a double-tap of
// reset does) and B to pair. Past the 2 s OpenPuck taught people to hold Y for
// off, and short of the 5 s or so of Guide at which the controller turns
// itself off.
static uint32_t s_holdBtn, s_holdSince;
#define GUIDE_HOLD_MS 3000

static void guideChord(uint32_t btn, uint32_t now)
{
	// X and Y as in Steam: the keyboard, and the controller off
	if (btn & (TB_Y | TB_B)) {
		s_holdBtn = btn & TB_Y ? TB_Y : TB_B;
		s_holdSince = now;
		return;
	}
	// a click of the stick the gyro aims from
	if (btn & TB_R3) {
		s_gyro = !s_gyro;
		confirm(s_gyro);
		s_statusMs = 0;
		return;
	}
	if (!(btn & (TB_X | TB_A)))
		return;
	if (!Serial) {
		// these need the Guide
		bumpBoth();
		return;
	}
	if (btn & TB_X) {
		s_keymapSize = (uint8_t)((s_keymapSize + 1) % 3);
		confirm(s_keymapSize);
	} else {
		s_keymapLow = !s_keymapLow;
		bumpBoth();
	}
	// report the switches now rather than within the second
	s_statusMs = 0;
}

static void holdStep(uint32_t raw, uint32_t now)
{
	if (!s_holdBtn)
		return;
	uint32_t both = TB_STEAM | s_holdBtn, held = raw & both;
	if (held == both && now - s_holdSince >= GUIDE_HOLD_MS) {
		if (s_holdBtn == TB_Y)
			enterUf2Dfu();
		pairingRestart();
	}
	if (held)
		return;
	// Off waits for both: a Guide button still down as the controller
	// powers off turns it straight back on, and on its USB cable it then
	// comes up wired, past the puck.
	if (s_holdBtn == TB_Y && s_slot >= 0)
		hapticSendShutdown((uint8_t)s_slot);
	s_holdBtn = 0;
}

// Only a press with no thumb on a pad, from start to finish, opens anything
// (the Guide, the drive, Windows' Guide): with a thumb on a pad the Guide
// button is a chord about to happen or a slip. Closing the Guide works from
// anywhere. The medium press answers the moment the hold passes
// GUIDE_MEDIUM_MS, so the Guide (or the drive) appearing is the sign it
// worked; holding on changes nothing.
static void guideMedium(bool gamepad)
{
	bool up = guideHolds();
	if (up || (gamepad && Serial)) {
		Serial.printf("KG\n");
		confirm(!up);
	} else if (gamepad) {
		confirm(guideDriveToggle());
	}
}

static void guideTap(uint32_t now, bool gamepad)
{
	if (guideHolds())
		guideMedium(gamepad);
	else if (gamepad)
		s_guideTapUntil = (now + GUIDE_TAP_MS) | 1;
}

// Takes the Guide button and any chord buttons out of the report; a chord's
// button stays the puck's until it is released. A press is spent by a chord
// or by reaching the medium press; a release that isn't is a tap.
static uint32_t guideButton(uint32_t raw, uint32_t now)
{
	static bool down, spent, gamepad;
	static uint32_t since, prev, swallow;
	uint32_t fresh = raw & ~prev & LK_BTN_MASK & ~TB_STEAM;
	prev = raw;
	if (raw & TB_STEAM) {
		if (!down) {
			down = true;
			spent = false;
			gamepad = true;
			since = now;
		}
		// a thumb on a pad, at the press or any time during it, means a
		// chord is coming or a slip: the press opens nothing
		if (raw & (TB_LPADT | TB_RPADT))
			gamepad = false;
		if (fresh) {
			spent = true;
			swallow |= fresh;
			guideChord(fresh, now);
		}
		if (!spent && now - since >= GUIDE_MEDIUM_MS) {
			spent = true;
			guideMedium(gamepad);
		}
	} else if (down) {
		down = false;
		if (!spent)
			guideTap(now, gamepad);
	}
	holdStep(raw, now);
	swallow &= raw;
	return raw & ~TB_STEAM & ~swallow;
}

static void lkProcess(const PuckInput &in)
{
	uint32_t now = millis();
	uint32_t derived = deriveButtons(in);
	uint32_t raw = guideButton(derived, now);
	uint8_t touchLayer = layerFromTouch(in.buttons);
	layerStep(touchLayer, now);
	ownButtons(raw & LK_BTN_MASK, touchLayer);
	gamepadStep(in);

	bool rTouch = in.buttons & TB_RPADT, lTouch = in.buttons & TB_LPADT;
	const uint8_t zone[2] = { padZone(s_pad[PAD_R], rTouch, in.rpx, in.rpy),
				  padZone(s_pad[PAD_L], lTouch, in.lpx,
					  in.lpy) };
	const bool wasOn[2] = { s_pad[PAD_R].on, s_pad[PAD_L].on };
	padMove(s_pad[PAD_R], rTouch, in.rpx, in.rpy);
	padMove(s_pad[PAD_L], lTouch, in.lpx, in.lpy);

	padClicks(raw, zone);
	holdGuard(raw, zone);
	triggerPulses(raw);
	keyTicks();
	zoneHaptics(zone, wasOn);
	streamState(zone);
	keyboardStep();
	mediaStep();
	mouseStep(in, touchLayer, now);
	// last, so the Guide is shown what this report came to
	streamInput(in, derived, now);
}

// ---- controller ----

void LizardKingController::usbIdentity()
{
	// pid.codes 1209:4C5A, allocated to LizardKing; the Guide and
	// tools/puck-port.ps1 find the puck by it
	USBDevice.setID(0x1209, 0x4C5A);
	USBDevice.setVersion(0x0200);
	USBDevice.setDeviceVersion(0x0100);
	USBDevice.setManufacturerDescriptor("LizardKing");
	USBDevice.setProductDescriptor("LizardKing");
	USBDevice.setConfigurationMaxPower(500);
	// CDC is described with an IAD, which needs the Misc/IAD device class
	tusb_desc_device_t *device =
		(tusb_desc_device_t *)tud_descriptor_device_cb();
	device->bDeviceClass = TUSB_CLASS_MISC;
	device->bDeviceSubClass = MISC_SUBCLASS_COMMON;
	device->bDeviceProtocol = MISC_PROTOCOL_IAD;
}

void LizardKingController::begin()
{
	memcpy(s_keymap, KEYMAP, sizeof s_keymap);
	beginShared();
	usbIdentity();
	g_lkXi.begin();
	g_lkHid.setReportDescriptor(LK_HID_DESC, sizeof LK_HID_DESC);
	g_lkHid.setReportCallback(lkGetReport, lkSetReport);
	g_lkHid.setStringDescriptor("LizardKing Keyboard/Mouse");
	g_lkHid.setPollInterval(1);
	g_lkHid.begin();
	// standard CDC: the Guide's link and the serial console
	Serial.setStringDescriptor("LizardKing Serial");
	TinyUSBDevice.addInterface(Serial);
	// last, so the CDC function keeps its interface number (and Windows
	// its COM port) whether or not the drive is built in
	guideDriveBegin();
}

void LizardKingController::onReport45(int slot, const uint8_t *rep, bool fresh,
				      uint8_t bodyTlen)
{
	unsigned long now = millis();
	if (slot >= 0 && slot < NSLOT) {
		if ((s_slot < 0 || !bondAlive(s_slot, now)) && fresh &&
		    bondAlive(slot, now)) {
			if (s_slot >= 0)
				releaseAll();
			s_slot = slot;
			slotUsed((uint8_t)slot);
		}
		if (slot == s_slot && s_settling)
			settle(g_in[slot], now);
		else if (slot == s_slot)
			lkProcess(g_in[slot]);
		const PuckInput &in = g_in[slot];
		if (g_lkGyroTrace && slot == s_slot && fresh &&
		    Serial.availableForWrite() > 60)
			Serial.printf("Y %lu %d %d %d %d %d %d\n",
				      (unsigned long)in.imuTimestampUs, in.gx,
				      in.gy, in.gz, in.ax, in.ay, in.az);
	}
	XboxController::onReport45(slot, rep, fresh, bodyTlen);
}

// The sticks report their resting noise to the gamepad, as a game expects, so
// only movement past rest is input that wakes the host.
static bool gamepadMoved(const GamepadOut &g)
{
	return g.btn || g.lt > LK_TRIG_REST || g.rt > LK_TRIG_REST ||
	       stickActive(g.lx, g.ly) || stickActive(g.rx, g.ry);
}

void LizardKingController::emit(uint8_t slot, uint32_t generation,
				const uint8_t *rep)
{
	(void)rep;
	if ((int)slot != s_slot || muted()) {
		xinputSubmit(slot, generation, 0, 0, 0, 0, 0, 0, 0);
		return;
	}
	static GamepadOut sent;
	if (memcmp(&s_gp, &sent, sizeof sent)) {
		sent = s_gp;
		if (gamepadMoved(s_gp))
			wakeHost();
	}
	xinputSubmit(slot, generation, s_gp.btn, s_gp.lt, s_gp.rt, s_gp.lx,
		     s_gp.ly, s_gp.rx, s_gp.ry);
}

// Status for the Guide, about once a second while it holds the port:
// "KT connected battery% charge signal keymap low gyro dev serial" (charge as
// in report 0x43: 1 discharging, 2 charging, 4 charged, 0 unknown; signal in
// -dBm, 0 = no sample yet; keymap the key map's size, 0 off, 1 large, 2 small,
// and low its place; gyro, gyro aiming on; dev, the console
// has the key map or a feel constant off what ships, see lkTune; serial,
// from its bond, the connected controller's, else the paired one's, or "-").
static bool devOverrides();
static void streamStatus(uint32_t now)
{
	if (now - s_statusMs < 1000 || !Serial ||
	    Serial.availableForWrite() < 40)
		return;
	s_statusMs = now;
	bool on = s_slot >= 0;
	int rssi = on && g_linkRssi[s_slot] > RSSI_DBM_OFFSET ?
			   g_linkRssi[s_slot] - RSSI_DBM_OFFSET :
			   0;
	unsigned batt = on ? g_battery[s_slot] : 0;
	unsigned charge = on ? g_batteryState[s_slot] : 0;
	// the bond record is [4 + 4 uuids][16 serial, ASCII, zero padded]; off,
	// the first paired controller's
	int bond = s_slot;
	for (int i = 0; bond < 0 && i < NSLOT; i++)
		if (g_slot[i].used)
			bond = i;
	char serial[17] = "-";
	if (bond >= 0) {
		memcpy(serial, g_slot[bond].rec + 8, 16);
		serial[16] = 0;
		for (char *c = serial; *c; c++)
			if (*c <= ' ' || *c > '~')
				*c = 0;
		if (!serial[0])
			strcpy(serial, "-");
	}
	Serial.printf("KT %d %u %u %d %d %d %d %d %s\n", on ? 1 : 0, batt,
		      charge, rssi, s_keymapSize, s_keymapLow, s_gyro,
		      devOverrides(), serial);
}

void LizardKingController::task()
{
	XboxController::task();
	guideDriveTask();
	streamStatus(millis());
	static bool hiRes;
	if (s_wheelHiRes != hiRes) {
		hiRes = s_wheelHiRes;
		linkLog(LE_WHEEL, 0, hiRes);
	}
	if (s_bumpAgainAt && (int32_t)(millis() - s_bumpAgainAt) >= 0) {
		s_bumpAgainAt = 0;
		bumpBoth();
	}
	if (s_slot >= 0 && !bondAlive(s_slot, millis())) {
		releaseAll();
		s_slot = -1;
	}
}

// ---- live tuning from the serial console ----

// Saving these to flash, so a change survives a reboot, is left for when
// LizardKing lets its owner keep a customization (docs/ROADMAP.md).

void lkSetKeymapPage(const char *a)
{
	// pad, zone, k0..k7: strtol reads a missing number as 0, so a short
	// line would erase keys instead of being refused
	long v[10] = {};
	int n = 0;
	for (char *e; n < 10; n++, a = e) {
		v[n] = strtol(a, &e, 16);
		if (e == a)
			break;
	}
	long pad = v[0], zone = v[1];
	if (n < 10 || pad < 0 || pad > 1 || zone < 0 || zone >= Z_COUNT) {
		Serial.printf("# ~K pad zone k0..k7 (hex)\n");
		return;
	}
	for (int k = 0; k < 8; k++)
		s_keymap[pad][zone][k] = (uint8_t)v[2 + k];
	s_statusMs = 0;
}

// each with the value it ships with, read before the console can change it
#define TUNE_I(n) { #n, nullptr, &n, (float)n }
#define TUNE_F(n) { #n, &n, nullptr, n }
static const struct {
	const char *name;
	float *f;
	int *i;
	float shipped;
} TUNABLES[] = {
	TUNE_I(LK_SWITCH_MS),	    TUNE_I(LK_CLICK_ON),
	TUNE_I(LK_CLICK_OFF),	    TUNE_I(LK_KEY_CLICK_ON),
	TUNE_I(LK_KEY_CLICK_OFF),   TUNE_I(LK_PX_DIV),
	TUNE_I(LK_CLICK_ON_US),	    TUNE_I(LK_RELEASE_ON_US),
	TUNE_I(LK_KEY_ON_US),	    TUNE_I(LK_KEY_RELEASE_ON_US),
	TUNE_I(LK_TONE_HZ),	    TUNE_I(LK_TICK_DB),
	TUNE_I(LK_TICK_DUR),	    TUNE_I(LK_KBD_ON_DB),
	TUNE_I(LK_KBD_OFF_DB),	    TUNE_I(LK_KBD_DUR),
	TUNE_I(LK_CORNER_DEG),	    TUNE_I(LK_CENTER),
	TUNE_I(LK_ZONE_HYST),	    TUNE_I(LK_BUMP_DB),
	TUNE_I(LK_BUMP_DUR),	    TUNE_I(LK_TRIG_ON),
	TUNE_I(LK_TRIG_OFF),	    TUNE_F(LK_PAD_STRAIGHT),
	TUNE_F(LK_PAD_FINE),	    TUNE_F(LK_POINTER.force),
	TUNE_F(LK_POINTER.floaty),  TUNE_F(LK_WHEEL.force),
	TUNE_F(LK_WHEEL.floaty),    TUNE_F(LK_COAST_AVG_S),
	TUNE_F(LK_TICK_PX),	    TUNE_F(LK_GYRO_SENS),
	TUNE_I(LK_GYRO_REST_RANGE), TUNE_F(LK_SCROLL_PX),
	TUNE_I(LK_KEY_TICK_DB),	    TUNE_I(LK_KEY_TICK_DUR),
	TUNE_F(LK_PRESS_RATE),
};

static bool devOverrides()
{
	if (memcmp(s_keymap, KEYMAP, sizeof s_keymap))
		return true;
	for (const auto &t : TUNABLES)
		if ((t.f ? *t.f : (float)*t.i) != t.shipped)
			return true;
	return false;
}

void lkTune(const char *a)
{
	while (*a == ' ')
		a++;
	char name[32];
	size_t n = strcspn(a, " ");
	if (n >= sizeof name)
		n = sizeof name - 1;
	memcpy(name, a, n);
	name[n] = 0;
	const char *value = a + n;
	while (*value == ' ')
		value++;
	for (const auto &t : TUNABLES) {
		if (n && strcmp(name, t.name))
			continue;
		if (n && *value) {
			double v = atof(value);
			if (t.f)
				*t.f = (float)v;
			else
				*t.i = (int)v;
			s_statusMs = 0;
		}
		if (t.f)
			Serial.printf("# %s %g\n", t.name, (double)*t.f);
		else
			Serial.printf("# %s %d\n", t.name, *t.i);
		if (n)
			return;
	}
	if (n)
		Serial.printf("# no tunable %s\n", name);
}
