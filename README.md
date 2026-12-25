<img src="docs/icon.png" alt="" width="128" align="right">

# LizardKing

**Lizard mode, grown into a complete gamepad, mouse and keyboard.**

https://github.com/user-attachments/assets/b587b2e6-7634-4021-9aff-20fcdef8c6bc

Without Steam, a Steam Controller falls back to lizard mode: a basic mouse
and a few keys, just enough to get you to Steam. LizardKing is firmware for
a small USB puck that replaces Valve's and makes lizard mode the whole
product: a full gamepad, mouse and keyboard, with or without Steam.

- **No Steam needed, but great with it.** Windows sees a plain Xbox
  controller, keyboard and mouse, so it works at the login screen, in admin
  prompts and before Steam starts. With Steam running, the Steam button
  still opens the overlay, and Steam Input can still rebind the gamepad.
- **Gamepad, mouse and keyboard at once.** The sticks and buttons are an
  Xbox pad while the trackpads are a tuned mouse: light clicks, precise
  aim, glide, momentum scroll, haptics. Rest both thumbs on the pads and they type
  every key a keyboard has. On a table, it's a full trackpad mouse.
- **Gyro aiming in any game.** Guide + R3 turns it on; then with a thumb
  resting on the right stick the gyro moves the mouse, so every game that
  aims with a mouse gets gyro aim, no config needed.
- **One consistent layout.** The same controller on the desktop, at the
  login screen and in games, so what your hands learn holds everywhere.
- **Wake the PC from the couch,** and put it to sleep from the pads.
- **About 3 ms added,** every report polled at 1 ms
  ([docs/LATENCY.md](docs/LATENCY.md)).
- **Carries its own guide.** Hold the Steam button on any PC for the
  LizardKing Guide, which shows the controller live, key under each thumb
  included, until you know it by heart.

Trying it costs an inexpensive nRF52840 board and a drag-and-drop install.
Going back to Valve's puck is a re-pair in Steam.

## How it works

No thumb on a pad: an Xbox gamepad. One thumb on a pad: the mouse, with
every button the desktop's. Both thumbs on the pads: keyboard.

| Button | Controller layer | Mouse layer | Keyboard layer |
|---|---|---|---|
| Right pad / click | — | pointer / left click | types |
| Right stick, touched | gyro on: the gyro moves the pointer | gyro on: the gyro moves the pointer | — |
| Left pad / click | — | scroll / middle click | types |
| QAM | right click | right click | — |
| A / B | Enter / Esc | Enter / Esc | — |
| X / Y | back / forward | back / forward | — |
| L4 / L5 / R4 / R5 (back) | the gamepad's B / Y / A / X | Shift / Ctrl / Win / Alt | Shift / Ctrl / Win / Alt |
| LT / RT | triggers | Backspace / Space | Backspace / Space |
| LB / RB | bumpers | Tab / Delete | Tab / Delete |
| Sticks, d-pad, View, Menu | the gamepad's | — | — |
| Steam | the Xbox Guide button; held, the LizardKing Guide | chords | chords |

## The keyboard

Every key a keyboard has, on the two pads. It takes a little practice, and
the Guide is there for it.

![The button map: what each button does in the controller layer and in the keyboard layer](docs/buttonmap.png)

![Every page of the LizardKing key map: the left pad's pages on the left, the right pad's on the right](docs/keymap.png)

How it all fits together: [docs/KEYBOARD_LAYOUT.md](docs/KEYBOARD_LAYOUT.md).

## Opinionated on purpose

One layout and one way to do each thing, decided for you: no profiles and
no settings screens.

- Design and behaviour: [docs/DESIGN.md](docs/DESIGN.md)
- Latency: [docs/LATENCY.md](docs/LATENCY.md)
- What's next: [docs/ROADMAP.md](docs/ROADMAP.md)
- Working on the code: [AGENTS.md](AGENTS.md), [CODE_MAP.md](CODE_MAP.md)

## Hardware

A Steam Controller 2 and an nRF52840 board running the Adafruit UF2
bootloader. Tested on a [Pro Micro nRF52840](https://a.co/d/0bRC0sc9), a
nice!nano-compatible clone sold on Amazon by Teyleten Robot (its bootloader
reports itself as a nice!nano). Other boards that [OpenPuck](https://github.com/safijari/openpuck)
supports should work but are untested here.

Works on Windows and Linux (in daily use on Ubuntu). The Guide is a Windows
app.

## Install

1. Download `LizardKing-<version>.uf2` from the latest release.
2. Double-tap the board's reset button: a drive appears. Copy the file onto
   it. The board restarts, ready to pair: its LED blinks. (Coming from
   OpenPuck it keeps its pairing, and starts as LizardKing right away.)
3. Plug the puck and the controller into the PC and, with Steam running,
   pair as you would with Valve's puck.
4. Unplug the controller and turn it on. Once it connects, the puck restarts
   as LizardKing.
5. Hold the controller's Steam button for half a second: the guide drive
   appears. Start `LizardKing Guide` from it to learn the layout.

Steam Input is optional. Leave it on to remap the gamepad per game (stick
curves, bindings), or turn it off for a game that should read the Xbox pad
directly (Properties → Controller → Disable Steam Input).

### Updating

Hold Steam + Y on the controller for 3 seconds: the board's drive appears,
as with a double-tap of reset. Copy the new `LizardKing-<version>.uf2` onto
it. The puck keeps its pairing, and an installed Guide updates itself from
the puck. Changed your mind? Unplug the puck and plug it back in.

The files on the guide drive carry the version the puck runs.

### Adding or replacing a controller

Hold Steam + B on a paired controller for 3 seconds: the puck is ready to
pair again, and its LED blinks. Pair the new one as in steps 3 and 4. The
others stay paired; the puck remembers four, and a fifth replaces the one you
haven't used for the longest time. With no working controller, press the
board's reset button once instead. Changed your mind? Unplug the puck and plug
it back in, or leave it: it goes back by itself after 3 minutes.

### A puck for another PC

Pairing a second puck in Steam normally replaces the controller's pairing
with the first. Copy the first puck instead:

1. Hold the controller's Steam button for half a second, so the guide drive
   appears. If the Guide opens, quit it from its tray icon first.
2. Plug in the new board and double-tap its reset button: its drive appears.
3. Copy `Copy of this puck` from the guide drive onto it. The board restarts
   as LizardKing, with every controller the first puck has.

From then on each puck updates by itself. Replacing or adding a controller on
one means copying it to the other again.

Keep the file to yourself: it holds your controllers' pairing. With both
pucks on and in range, either may take the controller; unplug the one you
aren't using if it picks the wrong one.

## Build

Needs [arduino-cli](https://arduino.github.io/arduino-cli/) with the Adafruit
nRF52 core. On Windows the build also embeds the Guide, compiled with the
.NET Framework's own C# compiler.

```sh
make build          # build/out/LizardKing.uf2
make flash          # install LizardKing.uf2 on the puck
make keymap-chart   # redraw docs/buttonmap.png and docs/keymap.png
```

## Credits and licence

LizardKing builds on [OpenPuck](https://github.com/safijari/openpuck), whose
reverse-engineered RF link, bonding and USB groundwork it carries over; see
[NOTICE](NOTICE). Licensed under the AGPL-3.0, as OpenPuck is.
