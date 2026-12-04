// usb_app_drivers.h -- internal registry for custom TinyUSB class drivers.
#pragma once

extern "C" {
#include "device/usbd_pvt.h"
}

const usbd_class_driver_t *xinputClassDriver(void);

#include <Adafruit_TinyUSB.h>
extern Adafruit_USBD_WebUSB usb_web;

// Lets a held-back endpoint stall go once it is safe (see STALL HOLD in
// usb_app_drivers.cpp). Call every loop().
void usbStallTask();
