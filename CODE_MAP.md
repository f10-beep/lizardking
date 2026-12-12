# Code map

nRF52840, Adafruit Arduino core, TinyUSB. The puck talks to Steam Controller 2
controllers over a bare-metal nRF52 RADIO protocol (no SoftDevice) and
presents itself to the PC over USB. The RF protocol is documented in
[docs/PROTOCOL.md](docs/PROTOCOL.md); the product in
[docs/DESIGN.md](docs/DESIGN.md).

## Execution contexts

Every piece of shared state lives in one of these:

| Context | Priority / stack | What runs there |
|---|---|---|
| loop task | low priority, ~4 KB | `setup()`, everything `loop()` calls, and all radio code (polled from `rfLinkTask` / `rfDiagTask`; there is no radio ISR) |
| usbd task | high priority, ~800 B | TinyUSB callbacks: HID get/set report, the XInput class driver, vendor and string descriptor requests. The stack is tiny: a `Serial.printf` here can overflow it |

Producers shared between contexts run under PRIMASK; the per-slot HID reply
rings are single-producer (usbd) / single-consumer (loop).

## Pipeline

```
radio.cpp            nRF52 RADIO: channels, addresses, raw TX/RX
rf_link.cpp          the controller protocol: discovery, bonding, the poll
                     loop, decoding input report 0x45 into g_in[slot]
                     (triton.h), relaying host commands
   │
   ▼  g_active->onReport45(slot, …)          (controllers.h)
mode_lizardking.cpp  LizardKing: layers (both pads = keyboard, else the
                     gamepad, its pads the mouse), pointer, scroll, keyboard
                     zones, the Guide button and its chords, the Guide's
                     serial protocol
   ├─ mode_xinput.cpp   XInput class driver, bond selection, rumble
   ├─ HID keyboard + mouse + consumer interface (in mode_lizardking.cpp)
   └─ guide_drive.cpp   the read-only guide drive (synthesized FAT12):
                        the Guide, and an install file with the bonds
puck_hid.cpp         Steam mode, for pairing: the Valve puck presentation
   └─ mode_lizard.cpp / lizard_map.cpp   its keyboard/mouse fallback
usb_tx.cpp           every device→host report drains from the loop, never
                     off it
usb_app_drivers      custom class drivers and the vendor / string descriptor
                     hooks (linker-wrapped, see the Makefile)
```

## Around it

| File | What |
|---|---|
| `LizardKing.ino` | `setup()` picks the mode (LizardKing, or Steam mode to pair), presents USB, arms the ~8 s watchdog and prints why it last reset; `loop()` pumps each subsystem |
| `config.*` | the boot's USB presentation, the poll rate and `cfg.bin` (rumble and sleep tunables) |
| `install.*` | the first boot after an install, and the block in the image that can bring bonds |
| `pairing.*` | when the puck pairs, and when it is done |
| `bonds.*`, `identity.*` | the four controller bond slots, kept in two alternating copies; the unit serial |
| `flash.*` | erasing and writing the chip's own flash |
| `haptics.*` | host→controller haptic and rumble relay |
| `serial_console.*` | the CDC console: the Guide's `~` protocol, haptic tuning, and a few tuning and diagnosis commands |
| `link_log.*` | a RAM ring of RF link events (drops, lossy seconds, channel moves), read back with console `EL` |
| `wake_hid.*`, `status_led.*` | host wake, LED |
| `guide/` | the LizardKing Guide (C#, Windows) |
| `tools/flash.ps1` | `make flash`: reboots the puck into its UF2 bootloader and copies the UF2 |
| `tools/layout/` | the keyboard layout search |
| `tools/keymap-chart/` | `make keymap-chart`: the README's key map picture, drawn by the Guide's own key map |
| `tools/keymap-lines.ps1` | `KEYMAP` from the source as the puck's `~K` lines, for `make keymap` and the chart |
