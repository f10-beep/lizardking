#include "usb_app_drivers.h"
#include "config.h"
#include <Adafruit_TinyUSB.h>
#include "device/dcd.h"

extern "C" const usbd_class_driver_t *usbd_app_driver_get_cb(uint8_t *count)
{
	static const usbd_class_driver_t drivers[] = {
		*xinputClassDriver(),
	};

	*count = sizeof(drivers) / sizeof(drivers[0]);
	return drivers;
}

// The Steam pairing presentation keeps a WebUSB interface ahead of the slot
// HIDs: SDL's puck driver only binds slots on interfaces 2..5, as on the real
// puck.
Adafruit_USBD_WebUSB usb_web;

// Vendor-type control requests and the vendor interface's class requests all
// land on one global TinyUSB callback, which the Adafruit core defines for
// WebUSB. Linker wrapping (-Wl,--wrap in the Makefile) lets each mode answer
// its own requests and pass the rest on.
bool lkVendorControl(uint8_t rhport, uint8_t stage,
		     const tusb_control_request_t *request);
extern "C" bool
__real_tud_vendor_control_xfer_cb(uint8_t rhport, uint8_t stage,
				  const tusb_control_request_t *request);
extern "C" bool
__wrap_tud_vendor_control_xfer_cb(uint8_t rhport, uint8_t stage,
				  const tusb_control_request_t *request)
{
	if (g_usbMode == MODE_LIZARDKING)
		return lkVendorControl(rhport, stage, request);
	return __real_tud_vendor_control_xfer_cb(rhport, stage, request);
}

// LizardKing answers the MS OS 1.0 string (0xEE) that binds the Xbox driver.
const uint16_t *lkStringDescriptor(uint8_t index);
extern "C" const uint16_t *__real_tud_descriptor_string_cb(uint8_t index,
							   uint16_t langid);
extern "C" const uint16_t *__wrap_tud_descriptor_string_cb(uint8_t index,
							   uint16_t langid)
{
	const uint16_t *d = g_usbMode == MODE_LIZARDKING ?
				    lkStringDescriptor(index) :
				    nullptr;
	return d ? d : __real_tud_descriptor_string_cb(index, langid);
}

// ---- STALL HOLD: the fix for the wheel scrolling 120 times too fast ----
//
// Stalling an endpoint while a control request is in its last stage makes
// the host see that request stalled too, though the puck has carried it out.
// The guide drive stalls its IN endpoint as a matter of course: hidden, it
// has no medium, and that is how USB mass storage says so. Windows asks it
// just as it sets the mouse up, so in about a third of connections the
// stall hit the wheel's Resolution Multiplier: the puck sent 1/120 notches
// and Windows, told no, read whole ones.
//
// In a trace of Windows' USB requests (docs/DESIGN.md, Smooth scrolling) a
// request with data was refused only when the drive's stall fell in its last
// millisecond. So an IN endpoint's stall waits until the control endpoint
// has been quiet for STALL_QUIET_MS. The host just sees the drive take a
// moment longer to answer.
//
// The wait can't be in the USB task, which has to finish the request being
// waited for, so loop() watches the time and hands the stall back to it.

// each stage of a control request takes about 1 ms; 3 covers the gap between
// two stages and the last one, with millis() a whole tick out
#define STALL_QUIET_MS 3u

// the endpoint whose stall is held, 0 for none; only the drive stalls one
static volatile uint8_t s_heldStall;
static volatile uint32_t s_controlMs;

extern "C" bool __real_dcd_edpt_xfer(uint8_t rhport, uint8_t ep, uint8_t *buf,
				     uint16_t len);
extern "C" bool __wrap_dcd_edpt_xfer(uint8_t rhport, uint8_t ep, uint8_t *buf,
				     uint16_t len)
{
	// every data and status stage starts here
	if (!tu_edpt_number(ep))
		s_controlMs = millis();
	return __real_dcd_edpt_xfer(rhport, ep, buf, len);
}

extern "C" void __real_dcd_edpt_stall(uint8_t rhport, uint8_t ep);
extern "C" void __wrap_dcd_edpt_stall(uint8_t rhport, uint8_t ep)
{
	// the control endpoint's own stalls are answers, due at once
	if (tu_edpt_number(ep) && tu_edpt_dir(ep) == TUSB_DIR_IN)
		s_heldStall = ep;
	else
		__real_dcd_edpt_stall(rhport, ep);
}

static bool controlQuiet()
{
	return millis() - s_controlMs > STALL_QUIET_MS;
}

// in the USB task, so no control request can start in between
static void releaseStall(void *)
{
	uint8_t ep = s_heldStall;
	if (!ep || !controlQuiet())
		return;
	s_heldStall = 0;
	// TinyUSB marked it stalled when it asked; a bus reset or the host
	// clearing it meanwhile takes that back
	if (usbd_edpt_stalled(0, ep))
		__real_dcd_edpt_stall(0, ep);
}

void usbStallTask()
{
	if (s_heldStall && controlQuiet())
		usbd_defer_func(releaseStall, nullptr, false);
}
