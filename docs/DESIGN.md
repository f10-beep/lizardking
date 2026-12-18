# LizardKing design

The product behaviour, implemented mostly in `LizardKing/mode_lizardking.cpp`.

Goal: one fixed, predictable layout that behaves the same everywhere: in
games, on the desktop, at the Windows login screen and in admin (UAC)
prompts. There is no Steam handoff and nothing changes by context. What the
thumbs touch is the only thing that picks the layer.

Every decision here is made for the user, never handed to them as a setting
(see "Opinionated by design" in `AGENTS.md`).

## USB

One composite device, USB ID `1209:4C5A` (allocated by pid.codes):

| Interface | What | Why |
|-----------|------|-----|
| 0 | Xbox 360 XInput pad (interface 0 of the genuine pad) | the most widely supported gamepad |
| 1 | HID keyboard + mouse + media keys + Sleep / Power | needs no driver, so it works at login and in UAC prompts |
| 2–3 | CDC serial | the Guide's link and the console (`~b` reboots into the UF2 bootloader for `make flash`) |
| 4 | Mass storage: read-only guide drive | carries the Windows Guide to any PC, and makes more pucks (see Guide drive) |

- Windows' Xbox driver (`xusb22.inf`) only binds a composite interface
  through the compatible ID `USB\MS_COMP_XUSB10`, which interface 0
  advertises with MS OS 1.0 descriptors (string `0xEE` + extended compat ID).
- There is no WebUSB interface: it would raise `bcdUSB` to 2.1, and Windows
  would then read MS OS 2.0 instead of the 1.0 descriptor above.

## Installing, pairing and boot

- **One install path: copy a UF2 onto the bootloader drive.** A release is
  one file, for installing and updating alike, and it never touches the
  pairing. A puck moving over from OpenPuck, or from a LizardKing that kept
  its bonds in OpenPuck's file, brings them along. Settings go back to the defaults every time, so a
  better default reaches every puck.
- **Guide + Y, held 3 s, is the double-tap of reset,** which takes tweezers
  on most boards. It changes nothing by itself: replugged, the puck is as it
  was.
- **The puck is LizardKing, and pairing is a moment.** Steam pairs through
  the puck's own HID interface, so the puck restarts as a Steam puck for it
  (Steam mode, `pairing.h`), keeping the bonds it has, and its LED blinks. It
  ends by itself: once Steam has written a bond and that controller has held
  its link for 2 s, the puck restarts as LizardKing. Three ways in:
  - no bond, as on a new board;
  - Guide + B held 3 s, to add or replace a controller;
  - one press of the board's reset, with no working controller left.

  A puck remembers four controllers; pairing a fifth replaces the one used
  longest ago (kept in `cfg.bin`). With a bond to go back to, 3 minutes
  without pairing ends it too, as does a replug, so neither a slip nor a
  change of mind strands the puck.
- The Guide lists neither held chord: each is rare and part of a job the
  README and the drive's `README.txt` walk through.
- `make flash` installs the same way: `~b` reboots the puck into its UF2
  bootloader and the file is copied onto the drive.
- **A puck copies itself.** Pairing a second puck in Steam overwrites the
  controller's bond with the first, unless the controller was turned on in
  its other slot (docs/MULTI_PUCK.md); a copy of the bond serves both. The
  puck's drive offers `Copy of this puck <version>.uf2`: the running firmware
  with this puck's bonds, which replace the other's. No PC software and no
  Steam, on any OS.
- **Power lost at any moment can't lose the pairing.** It has two flash pages
  of its own, one complete copy in each; a save replaces the older copy and
  its checksum, written last, makes it count (`bonds.cpp`). The file system
  holds only settings: its driver erases 4 KB at a time, so a write cut short
  can take everything in it.
- **The version is in the file names,** on the release page and the puck's
  drive, so a saved file says what it is and the drive says what the puck
  runs. Builds that aren't a release are `dev-<commit>`.
- The copy and the release differ only in a 256-byte block
  (`.install_block`, `install.h`): the bonds it brings, none in the release,
  and a stamp that the install writes blank and the first boot clears. The
  bootloader refuses UF2 writes to the file system itself (the 40 KB below
  it is reserved for app data), hence the block.
  Writing to the image works because a UF2 install records no app checksum.
  A serial DFU upload (`arduino-cli upload`) records one, which the cleared
  stamp then fails, leaving the puck in its bootloader until the next UF2
  install: don't use it.
- **The LED shows the link.** The puck's user LED glows faintly while it
  has the controller (with a puck in each room, the one in use), flashes
  bright when it wakes the PC and blinks while it is ready to pair. A bright
  blinking blue LED on SuperMini boards is the charger's, with no battery
  attached; firmware can't reach it.
- **The PC decides how it wakes.** A PC that suspends the puck lets it
  wake it or not, and the puck does as it says. Allowed, the controller
  stays on, until its own idle power-off, and any input wakes the PC, as
  a mouse would. Not allowed (hibernate, and many laptops' standby,
  where no USB mouse may wake them either), the puck turns the
  controller off after a minute and then its radio, and the power button
  wakes the PC. On Windows, the Xbox controller driver keeps a sleeping
  PC from suspending the puck at all, so there the pads always wake it.
- Steam Input is optional: on, it remaps the gamepad per game; off (per
  game: Properties → Controller → Disable Steam Input), the game reads the
  Xbox pad directly. The pads, gyro and keyboard are LizardKing's either
  way, out of Steam Input's reach.

## The Guide button

The controller's Steam button is the Guide button, and it sits a level
above the rest: it reaches LizardKing before Windows.

Only a press with no thumb on a pad, from start to finish, opens anything.
With a thumb on a pad the Guide button is a chord about to happen or a slip,
where opening Big Picture or the Guide by accident is easy. Opening the Guide
is a hands-off moment anyway: you stop to read.

- **Tap** (released within 400 ms, nothing else pressed), no pad touched:
  Windows gets a normal Xbox Guide press, so Game Bar and the Steam
  overlay still open, just on release.
- **Medium press** (held past 400 ms, alone), no pad touched: LizardKing's
  own, and it acts the moment the hold passes 400 ms, so the Guide or the
  drive appearing is the sign it worked; holding on changes nothing. With
  the Guide running it opens the Guide; without it, it shows or hides the
  guide drive. Never forwarded.
- **While the Guide is up,** any Guide press that isn't a chord, short or
  long, in any layer, puts it away.
- With a thumb on a pad, and the Guide closed, a Guide press that isn't a
  chord does nothing.
- **Chords** (Guide held, then another button): LizardKing's only commands.
  Neither button reaches Windows.

| Chord | Does | Needs the Guide running |
|-------|------|-------------------------|
| Guide + X | key map large / small / off | yes |
| Guide + A | key map up / down | yes |
| Guide + Y | the controller off, on release | no |
| Guide + Y, held 3 s | the puck restarts as its install drive | no |
| Guide + B, held 3 s | the puck restarts to pair a controller | no |

- **Left thumb on Guide, right thumb on a face button,** for every one. X and
  Y are Steam's own, the keyboard and the controller off.
- Off waits for the release, so holding on looks like nothing happening, and
  OpenPuck asks for 2 s: the held chords take 3. Much longer and the controller
  turns itself off, as it does after some 5 s of Guide.
- A switch confirms on the pads: two bumps for on, one for off. Moving the
  key map bumps once. A chord that needs the Guide,
  pressed without it, bumps once and does nothing.
- The back buttons are plain buttons: no gestures, no delay. As keys,
  all four together send Ctrl + Shift + Alt + Win, which
  Windows reads as the Office key.

## Layers

Three layers, and every hand position means one thing:

| Thumbs on | Means |
|-----------|-------|
| no pad | controller: an Xbox gamepad |
| one pad, or both during a drag | mouse: the pads move it, the buttons are the desktop's |
| both pads, outside a drag | keyboard |

- **No pad: controller.** The buttons are the gamepad's, so a button
  never changes meaning mid-game, except the face buttons: they sit beside
  the pointer and are always the desktop's. X and Y are back and forward
  (M4, M5); A and B are Enter and Esc, confirm and cancel as in every
  gamepad menu, so a press out of habit does what it meant. The gamepad's
  A/B/X/Y are the back buttons. The gyro moves the pointer while the thumb
  is on the right stick (see Gyro aiming).
- **One pad: mouse.** The right pad moves the pointer and its click is the
  left button; the left pad scrolls and its click is the middle button.
  Right click is QAM, between the pads, so the right thumb reaches both
  main buttons. Every button is the desktop's: the back buttons are the
  modifiers, the triggers Space and Backspace, the bumpers Tab and Delete,
  so Ctrl-click and Shift-drag take one thumb. The face buttons and QAM
  stay as in the controller; the rest (D-pad, sticks, View, Menu) do
  nothing, and nothing reaches the gamepad. One rule to learn: touch a pad
  and the whole controller is the desktop's.
- **Both pads: keyboard.** The back buttons, triggers and bumpers keep
  their keys, and the pads type (see Keyboard layer).
- **A drag stays in the mouse.** While a pad's click holds its button, the
  other thumb landing doesn't open the keyboard: that pad moves the pointer
  along with the first, so a drag carries on past the pad's edge, where the
  clicking thumb can't lift mid-click to start again. Meanwhile the left
  pad doesn't scroll. Letting go of the click with both thumbs down opens
  the keyboard, as both pads always do.
- A layer change takes effect after 30 ms, so a brushed pad doesn't
  flicker the layer. Entering the keyboard plays a dull tone on both pads,
  leaving it a softer one.
- A held button, and sticks and triggers in use, keep the meaning they had
  when pressed until released. Pad clicks use the undebounced layer, so a
  quick tap still counts as a mouse click.

| Button | Controller layer | Mouse layer | Keyboard layer |
|--------|------------------|-------------|----------------|
| R4 / L4 / R5 / L5 | A / B / X / Y | Win / Shift / Alt / Ctrl | Win / Shift / Alt / Ctrl |
| A / B | Enter / Esc | Enter / Esc | — |
| X / Y | back / forward (M4 / M5) | back / forward (M4 / M5) | — |
| D-pad | D-pad | — | — |
| LB / RB | LB / RB | Tab / Delete | Tab / Delete |
| LT / RT | LT / RT | Backspace / Space (a light pull) | Backspace / Space (a light pull) |
| View / Menu | Start / Back | — | — |
| Steam | the Guide button (see above) | chords only | chords only |
| QAM | right click (M2) | right click (M2) | — |
| Right pad | — | pointer | types |
| Right pad click | — | left click (M1) | types |
| Left pad | — | scroll (pointer during a drag) | types |
| Left pad click | — | middle click (M3) | types |
| Right stick, touched | the gyro moves the pointer | the gyro moves the pointer | — |

The arrows, the page keys and the media keys are key map keys (see
Keyboard layer). Typing reaches Enter by lifting the right thumb to A, or
as the key map's numpad Enter.

The back buttons carry the primary functions because they are the easiest
to reach. Outside the controller they are the modifiers, so Shift and Ctrl
are held with the left hand while a thumb drives the cursor.

## Gyro aiming

- **Gyro is part of the right stick:** while the thumb is on the stick (its
  touch, not a deflection), outside the keyboard, the gyro moves the
  pointer. The stick stays the gamepad's, so a game can aim with the stick
  and the gyro's mouse at once, as Steam Input's gyro-to-mouse setups do.
  Lifting the thumb lets go of the gyro, so the aim ratchets, and the
  pointer stops where the hand let go: a gyro turn doesn't coast. A game
  that wants WASD gets it from Steam Input on the gamepad's left stick, and
  still takes our mouse.
- Not the right pad's touch: gyro players expect it on the stick, where the
  thumb already is in a game, and a pad that carries the gyro moves with the
  hands, so on a train or in a car the pointer drifted under a thumb that
  held still. The right pad is the mouse alone.
- The controller reports one touch per side and the stick wins: while the
  stick is touched the right pad reads untouched. So the thumb and the gyro
  never drive the pointer together, and a thumb moving from pad to stick
  stops a coast as a thumb back on the pad does.
- The gyro goes through the pointer's precision (Cursor and scroll), so
  fine motion steadies it as it does the thumb. It makes no ticks.
- No switch: the thumb on the stick is the switch.
- The input is raw: the controller's own tilt (up and down) and its turn
  about its face (left and right), at 20 counts per degree, which fine
  motion brings down to 5. No smoothing, dead zones, speed curve or gravity
  correction: smoothing and dead zones in front of the pointer's precision
  gave odd effects as the two interacted.
- The controller's gyro reads 16.4 counts per degree per second. At rest a
  gyro can read a small constant turn, which would creep the cursor while
  the thumb is on the stick; it differs between controllers and with
  temperature. With the thumb off the stick, a second in which no axis
  varies by more than 4°/s is rest, and its average is subtracted from then
  on, kept per controller until the puck restarts. The limit leaves room for
  noisier sensors and steadier hands than the sample it was checked on (one
  controller, one person): about 1°/s on a table, 9°/s or more in the hands.
- Rest is judged by how steady the gyro reads, not by how near zero: that
  learns a large error as well as a small one. Judging by nearness to zero
  took slow turns in the hands for the error, and the cursor then crept on
  the next touch.
- The pointer's precision adds an offset of its own: swinging out and back
  to the same heading can end about 20 counts (1°) off in simulation. It
  levels off there however long the swinging goes on.
- The puck asks the controller for raw IMU samples on every connect in
  LizardKing (Steam can leave them switched off, and the setting persists
  in the controller).

## Keyboard layer (prototype)

- Active while both thumbs touch the pads. Entering plays a dull tone on
  both pads (−12 dB); leaving plays a softer one (−18 dB).
- A pad's keys are the 8 places along its rim, found blind. A thumb finds
  a corner by pressing into it, because two walls stop it there. It lands
  on a side directly, since the side is long along the rim, or slides
  along the rim from a corner to the bump. The center has no wall on
  either axis to find it by, so it holds no key and only the rarest page.
  - Zones are angles from the pad's center: each corner is a 30° window on
    its diagonal, each side the 60° between. Closer in than 12,000 pad
    counts (on the larger axis) is the inert center: no key, no pulse.
  - A thumb has to go 1,300 pad counts past a border to leave a zone, so
    it doesn't flicker on borders.
  - **Every zone change:** a bump (−12 dB), felt at the actual hysteresis
    switch point. It is the one cue a sliding thumb counts.
  - Easiest to find first: the top inner corner, the top side, the top
    outer corner, the inner side, the bottom inner corner, the bottom
    side, the bottom outer corner, the outer side, and last the center.
- A click types the key for its zone combined with the zone the other
  thumb rests in (8 × 9 per pad, 144 in all). Keys repeat while the click
  is held, using the OS key repeat. Sliding off the zone releases the key,
  and nothing more types until the click lifts.
- A click in the center, or in a zone with no key for where the other
  thumb rests, is dead: no pulse and nothing typed, so the thumb feels
  that nothing is there.
- Layout: `docs/KEYBOARD_LAYOUT.md`. Vowels on the left thumb, consonants
  on the right, E and R on the home corners. Home is the other thumb in its top inner corner, the
  rarer letters on its top side, and navigation (right pad) and media
  (left pad) in its top outer corner. The three number pages sit
  together: numbers on its inner side, F-keys in its bottom inner corner,
  the numpad in the center. The remaining keys, with Sleep and Power, are
  in its bottom outer corner, and the bottom and outer sides are free.
- Key clicks pulse for twice as long as mouse clicks (3,000 / 1,400 µs);
  0x81 has no gain setting.
- Index fingers (mouse and keyboard layers): RT = Space, LT = Backspace
  (a light pull: on at 24/255, off at 12, with a click pulse on that side),
  RB = Delete, LB = Tab. Back buttons stay Shift / Ctrl / Alt / Win.

## LizardKing Guide

`guide/LizardKingGuide.cs` and `guide/Gpu.cs`: a C# program for the .NET
Framework 4.x that ships with Windows 10/11, so it needs nothing installed.
`make build` compiles it with the framework's own `csc` (or run
`guide/build.cmd`) into `build/guide/LizardKingGuide.exe`, about 75 KB.

Look: lizard greens (olive-tinted darks, an anole-green accent, a lime
highlight; low battery stays amber), with a faint pattern of rounded scales
inside the Guide's panels only, generated in code and kept a couple of
levels off the surface so it never competes with text; window backgrounds,
keys and chips stay plain. The tray icon is the controller's own outline in
green with the pads cut in dark, so it reads as a face, wearing a gold
crown; it still reads at 16 px.

The Guide teaches the chords; the chords are the only interface. Nothing on
screen is clickable: every window is click-through. Two independent
switches, both on the Guide button:

- **The Guide** (medium press on, any Guide press off): a large window.
  The gamepad on the left; the keyboard on the right, with the live
  key map under it. Each panel draws the controller with every button
  labelled for that layer; the layer the thumbs select is outlined and the
  other fades. The mouse layer outlines both and splits them: the pads,
  the right stick's touch (the gyro), face buttons and QAM light in the
  gamepad panel, the back buttons,
  bumpers and triggers in the keyboard panel, and the rest of each panel,
  the key map included, stays dark, as those do nothing there. An outlined
  panel responds live: pressed buttons fill and
  their labels light up, stick caps move in their rings, and a dot follows
  each thumb on its pad; a pad lights only while it is clicked. The Guide
  shows what the PC gets, not the raw input: in the gamepad panel each pad
  is a surface that moves exactly as far as the mouse it makes (dots
  rolling with the pointer on the right, ribs turning with the wheel on the
  left), and the thumb is only a faint ring. So the pointer shows as one
  motion, whether the thumb or the gyro moves it. Fast motion would strobe (a cell's step in one
  frame reads as no step), so each mark is blurred by its step since the
  last frame, as a camera's shutter would, and an inner zone at 1:1 is
  ringed by a band zoomed out 4x, which still reads when the inner one is a
  blur. Each inner zone is two thirds of the pad while its thumb moves
  fine and shrinks to one third as it nears 1:1, so its size shows the
  precision. A surface is lit while its thumb is on the pad (the right one
  also while the thumb is on the right stick, for the gyro), not while it
  moves: the output comes in bursts too quick to light by. A held button
  stays lit where the layer it was pressed in says what it does, as it
  keeps acting there, even after the thumbs move on. Triggers fill as they are pulled in the controller panel; in the
  desktop panels they are keys (Space, Backspace) and fill on or off at the
  firmware's thresholds. The key map shows its keys only while both thumbs
  are down; a zone with no key stays blank, like the inert centers. A cheat sheet lists the Guide button's gestures and chords;
  each says what it will do now ("hide key map", "key map up"), and lights
  up when it is used. The Guide button is labelled in the controller panel
  only, the one layer where it does more than chords.
  While it is up the Guide is a practice space: nothing from the
  controller reaches the apps behind it, cursor included (the puck sends
  the PC "nothing pressed"). The Guide parks the cursor in a screen corner
  while it is up and puts it back when it goes away. A key, click or wheel
  turn from another keyboard or mouse, software-made ones like Steam
  Input's included, also puts it away, as a safety net; so do the
  controller disconnecting (the Guide button can't reach it then) and a
  click on the tray icon. A controller turned on while plugged into the PC
  (to charge, say) skips the puck and talks to the PC as a wired Steam
  Controller: when the Guide program sees that (the puck hearing no
  controller, and the paired one, by the serial in its bond, on USB as
  `28DE:1302`) it says "Unplug the controller and turn it back on" for six
  seconds, once each time. Guide + Y turns the controller off only once
  both are released: a Guide button still down would wake it straight back
  up, wired.
  It stays light over a game: no animations, the window edge, panels and
  texture drawn once and copied under each repaint, and input repainting
  only the panel it changes, at most 60 times a second.
- **The key map** (Guide + X: large, small, off): the
  keyboard overlay alone. Large is a titled panel,
  shown while the Guide is down and both thumbs are
  on the pads: both pads' 3x3 grids for wherever the other thumb rests,
  each thumb's zone highlighted. Small faded glyphs around each key show
  what it becomes if the other thumb steps one zone that way; letters show
  lower case and Shift shows shifted forms. It repaints only when a thumb
  changes zone or Shift changes; a typed key's confirmation is the
  controller's click. Small, the expert's, is each zone's own key alone in cells with
  half the padding, and the battery over the signal between the pads (no
  percentage): no hints, title or legend. Guide + A moves it
  between one and two thirds of the screen height. Both key map chords, used
  with the Guide closed, are announced with a brief word in the middle of the
  screen
  ("Key map small", "Key map top"). Each pad's grid has rounded outer
  corners, like the pad itself.

The puck owns both switches and the key map position (in RAM, so a reboot
starts with the key map on and low); the Guide follows what the puck
reports.

How it works:

- The controller drawing is built in code from measurements of the real
  controller (outline from a dozen landmarks joined by Bezier curves and
  mirrored; buttons, sticks and pads at measured positions). Bumpers and
  triggers are drawn lifted off the shoulders; back buttons, on the
  underside, dashed and pulled out from under the pads.
- It reads the puck's serial port. The key table comes from the firmware
  (`~m`), so it always matches what's flashed. `KS layer zoneR zoneL
  shift` arrives whenever the layer, a thumb's zone or Shift changes; `KG`
  on a Guide on/off press; `KT connected battery charge signal keymap low dev
  serial` about
  once a second and at once when a switch changes; `KB
  buttons lt rt lx ly rx ry lpx lpy rpx rpy own0 own1 own2 mx my mw fr fl`
  for the live drawing (buttons in hex, triggers 0..31, sticks and pads
  -32..32, the held buttons each layer owns in hex (0 controller, 1
  keyboard, 2 mouse, the numbers `KS` uses), the mouse output's travel
  wrapping at 16 bits, each pad's precision, right then left, from 0 fine to
  31 1:1, sent on a change at most every 8 ms). The button labels themselves are
  written into the Guide, which repaints at most about 60 times a
  second.
- It finds the puck by its USB ID (`1209:4C5A`) in the registry and talks
  to the port with plain Win32 calls; .NET's `SerialPort` can crash the
  process from its own thread when the device is unplugged.
- Serial lines are handled the moment they arrive, and only the newest
  state and input wait for the window thread, never a queue of them: a
  window thread held up catches up in one step instead of replaying the
  past. A window redraws once whatever has changed: what changes while
  it draws joins the next picture, so the Guide following the controller
  draws about 60 times a second, as fast as drawing goes, with no timer
  of its own.
- Every window draws with GDI+ into a bitmap and hands it to the
  compositor through its own Direct3D swap chain and DirectComposition
  visual (`guide/Gpu.cs`), never through the window's GDI surface.
  Windows copies a GDI surface to the compositor on the GPU at no
  priority of the app's, and with a game holding an integrated GPU behind
  a browser (Elite behind Firefox) a key map change took 1-10 s to show,
  or never did. The swap chain's copy is the Guide's own GPU work, asked
  at the realtime GPU scheduling class (high where that's refused): over
  the same game a zone change reaches the screen in about 50 ms; what it
  puts ahead of the game is one copy per change. Measured with PresentMon
  over fullscreen Elite, a key map changing every 110 ms cost the game
  about 1 fps of 59 and left it in independent flip. A GPU lost to a
  driver reset is let go and reopened within about 2 s, the windows blank
  meanwhile. Without a hardware GPU (a VM, the basic display driver) it
  draws on Windows' software one. Opacity is the compositor's, and the
  rounded corners are transparent pixels. A window that's down draws
  nothing, though the puck streams input and status all the while.
- `make bench` checks that with no puck and no one typing, the Guide's own
  windows on this PC read back off the screen: an overlay shows at its
  opacity and lets clicks through, and the key map keeps up with zone
  changes. Run it with what was slow in front.
- The Guide and the key map share one title bar (same code, same look):
  title, then a status chip with the controller's battery (a bolt while
  charging, amber at 15% and below) and signal bars, or "Controller
  asleep"; then the chords that act on it.
- Practice mode is held by a heartbeat: every 250 ms the Guide's window
  thread asks for the input (`~g`), and the puck keeps it from the PC only
  while those keep coming (at most a second apart) and the port is open,
  so a Guide that hangs, crashes or closes hands the controller back on
  its own. Putting the Guide away sends `~h` to hand it back at once.
- The tray icon is a signpost, not a second interface: its tooltip gives
  the status ("LizardKing: 72%, strong signal"), and clicking it shows a
  hint card above the tray for five seconds: the top of the controller
  with the Guide button lit and an arrow pointing at it, and "Hold the
  Guide button on the controller for more info." ("on the controller"
  tells a newcomer where to look). Like the toast, it is click-through. A
  Windows notification can't carry a picture without registering the app
  with the Start menu, and doubled the app's name in its header. Its menu holds only what has no chord:
  Uninstall (when installed) and Quit.
- One instance at a time: a newly started copy (an update, a dev build)
  asks the running one to quit and takes over the serial port. `--demo`
  cycles fake states without a puck and runs alongside a real copy.

## Guide drive

The puck carries the Guide so it can be opened on any PC, without working
around any of Windows' safeguards:

- The puck is also a USB drive (interface 4) that reports "no disk", like a
  card reader without a card; Windows hides empty drives by default.
- A medium press of the Guide button, with no Guide running, shows a
  read-only volume, `LIZARDKING`, with `LizardKing Guide <version>.exe`, a
  short `README.txt` and `Copy of this puck <version>.uf2` (Installing,
  pairing and boot).
  The same press hides it again; the Guide connecting or the
  puck being unplugged hides it too. No PC is shown the drive
  uninvited: only an older installed Guide asks for it, to update itself.
- Nothing runs by itself and nothing starts at sign-in unless asked.
  Opened from the drive, the Guide asks once whether to install for this
  Windows user (not when it already is), then copies itself to
  `%LOCALAPPDATA%\Programs\LizardKing` (replacing an older copy, which it
  asks to quit first) and runs from there, with the Guide up. Installing
  only adds two per-user registry entries: a startup entry in
  `HKCU\...\Run`, visible in Settings > Apps > Startup, and an
  `HKCU\...\Uninstall` entry that lists it in Settings > Apps, whose
  Uninstall runs the Guide with `--uninstall`. Opening it from the drive
  again writes both afresh. Declined, the copy runs just this once and
  removes its folder when it quits (not when a newer copy takes over). The
  moment someone opens the exe is when they've chosen to use it, so that's
  when to ask. One path on purpose:
  Windows keeps an entry in Settings' list of tray icons for every path an
  icon ever came from. Nothing needs admin rights. Uninstall, from the
  tray icon or Settings, removes the folder and both entries.
- **An installed Guide follows the puck,** so one install updates both. As
  it connects the puck names its release (`KV`). An older Guide asks for the
  drive (`~d`, which shows it once the port closes) and starts the newer copy
  there, which takes its place as above, but closed. It only moves forward,
  so two pucks on different versions can't trade it back and forth, and a
  dev build never triggers it. Nothing goes online.
- The volume is synthesized on the fly (`LizardKing/guide_drive.cpp`): a FAT12
  boot sector, FAT and root directory computed from the README and the exe
  embedded at build time as `LizardKing/guide_exe.h` (generated with `xxd`,
  gitignored). The UF2 is made from flash as it's read: a UF2 block is 512
  bytes, exactly one sector. Writes are refused.
- `make build LIZARD_DRIVE=0` leaves the drive out entirely, as do builds
  on machines without the .NET Framework (CI).

The letter layout proposal is in `docs/KEYBOARD_LAYOUT.md`.

## Cursor and scroll

- **Speed:** a straight swipe across the whole pad moves the pointer about
  630 counts, the speed of Steam Input's desktop default (measured with
  `tools/mousecount`). The controller's own mouse, with Steam closed, is
  slower (510).
- **Straightness sets the precision.** While the thumb moves straight the
  cursor is 1:1 with it; while it gets nowhere, turning back on itself, the
  cursor moves at a quarter of that. Correcting an aim is turning back, so
  precision arrives by itself, at any thumb speed and with nothing to learn.
  Jitter is steadied the same way. Each touch starts fine.
- **It stays absolute.** What fine motion holds back is kept as a gap, and
  straight motion pays it out, so over a touch the cursor returns to where
  1:1 would have it. A gap left when the thumb lifts is dropped.
- **Pressing holds the cursor.** A thumb rolls as it presses into a click
  and as it eases off one, and enough roll turns a click into a drag, even
  at full precision. So while the pad's pressure changes fast, either way,
  the thumb's motion counts for less, down to nothing, and what it leaves out
  joins the gap. The gap's pay-out is held back the same way: a thumb usually
  lands moving, and starts fine, so a gap is waiting when the click comes,
  and paying it out moved the cursor as far as the roll did. A drag at a
  steady pressure moves normally, and light swipes, which read no pressure,
  are untouched.
- **The math,** per movement d of the thumb or the gyro, in counts,
  with X an eighth of the pad's width (79 counts):
  - straightness: s = (how far the input got over its last X of travel ÷ X)²,
    from 0 to 1. Squared because jitter never quite averages to 0. The path
    starts each touch as a single point;
  - pressing: h = 1 / (1 + (r / 15,000)²), with r how fast the pad's
    pressure changes, in counts a second, either way;
  - the cursor moves by d·(¼ + ¾s)·h, plus a share (1 − e^(−s·|d|/X))·h of
    the gap;
  - the gap grows by d less what the cursor moved.

  Everything goes by distance, not time, so the cursor never moves by itself.
  X only has to be well under half the pad, an ordinary swipe; 1/16 to 1/4
  of the width felt alike.
- **Coasting.** A lifted thumb leaves the output its velocity, and a brake
  stops it. Both pads have the same brake, each with its own two numbers. At
  a speed of v thousand counts a second it takes off F / (1 + f·v) counts a
  second, every second, divided by the straightness at the lift, so fine
  motion stops at once, with no threshold between:
  - the cursor: F = 5,000, f = 0.1. It has only a screen to cross;
  - the wheel: F = 3,690, f = 0.2, so that a hard flick crosses pages. A notch
    is 82 counts.

  f is the float: the brake is light at speed and grips harder as it slows.
  The distance grows faster than the square of the speed, so light flicks
  stay short and hard ones go far. A thumb back on the pad stops it.
- **The velocity is the thumb's,** times the pointer's speed as the thumb
  lifts, averaged over about 30 ms. It is measured per new pad position: the
  pad refreshes the position only every 2nd–3rd report and repeats it in
  between, and taken per report the repeats read as stops. The gyro leaves
  none (Gyro aiming).
- **No separate guard for the lift:** precision and the brake soften it.
  After fine motion the thumb rolling off moves the cursor at about a
  quarter speed, and hardly coasts. What is left is small
  (docs/ROADMAP.md).
- **The left pad is a wheel,** and works like the right pad: the same
  straightness, precision, gap and coasting, in the same code, on one input
  instead of two. The input is how far the thumb travels round the pad's
  center, so going on round is straight motion, and a tap or a wobble is fine
  motion. Clockwise scrolls down.
- **Round the center by distance, not by angle.** By angle, the slightest
  move near the center is a big turn, which takes dead zones to hide. By
  distance alone, small circles feel disconnected, since a real wheel spins
  faster the closer in it is turned. So the distance counts for more toward
  the center: × 2 / (1 + r²), with r from 0 at the center to 1 at the edge.
  A turn is then 24 notches × 2r / (1 + r²): 24 at the edge, hardly fewer in
  the outer third, as if by angle; 19 at half way; and fading out at the
  center, as by distance. One smooth curve, with no zones and nothing to
  tune.
- **Ticks:** both pads tick once per 24 counts of their output, the thumb's
  and the coast's; the gyro's makes none.
- **Wheel reports** go out on every 2nd input report at most, 125 a second, or
  sooner when one is full: some apps stutter on one every 4 ms, and a 120 Hz
  screen shows no more. Nothing is lost, only sent in larger steps. At one
  per 16 ms long coasts ended less smoothly.
- **Smooth scrolling:** the mouse exposes the HID Resolution Multiplier
  (1..120), so Windows reads the wheel in 1/120 notches. Windows sets the
  multiplier again on every reconnect, hibernate included; the puck starts
  each one from the default, whole notches, as the HID spec has it, so a
  host that never sets it reads whole notches too.
- **Stall hold** (`usb_app_drivers.cpp`), so the wheel never scrolls 120×
  too fast. In about a third of connections Windows was told that its
  request to set the multiplier had failed, though the puck had carried it
  out: the puck sent 1/120 notches and Windows read whole ones.
  - The cause is the hidden guide drive. It has no medium, and USB mass
    storage reports that by stalling its IN endpoint, about 14 times per
    connection. A stall in the last millisecond of a control request made
    that request fail too. In a log of Windows' USB requests, 47 of the 144
    that overlapped a stall failed, and none of the 6,987 others.
  - So the puck holds the drive's stalls until the control endpoint has been
    quiet for 3 ms. Why the two collide, in the nRF52840 or in TinyUSB, is
    not known; only a hardware USB analyzer would show it.
  - Measured over 65 connections each: 24 bad without the hold, none with
    it, and none with the drive left out.
  - What did not help: a HID interface of its own for the mouse, a sideways
    wheel with its own multiplier, and reconnecting after a bad connection
    (each one is a fresh draw).

What did not work, so it isn't tried again:

- Velocity damping by pressure: it killed swipe momentum.
- Slowing the cursor by pressure: it crept while clicks were held, and
  precision did not improve.
- A dead zone sized by pressure: it paid out stored travel as it shrank, so
  the cursor moved by itself and looked glitchy.
- Pressure-based grip on a gliding cursor: about 1 in 6 light swipes read
  zero pressure.
- Lift-off freezes, touch-down settling, rewinding the last reports, and
  rules for carrying momentum over: each misread intent or fought the
  others.
- Precision by thumb speed: without a gap circles drifted, and with one a
  slow return ran out of pad and the pay-out dragged the cursor sideways.
- A direction average that fades with distance instead of the path's last X:
  shorter, but each stroke of a jitter counts as straight, so the cursor
  drifts as the gap is paid out.
- A coast launched without the gyro's motion: the cursor turned sharply at
  the lift. Fading the gyro out with the brake instead made it curve, which
  looked just as uncommanded.
- Going back, on a lift, to where the thumb was when its pressure last
  wasn't falling (worked out on recordings, never built): pressure reads 0
  for the last 16 ms or more of a touch, so it is never falling at the lift
  and nothing is undone. Counting only rises instead pulls light swipes,
  which read 0 throughout, back by hundreds of counts.
- A brake that goes by the time since the lift: every flick took as long to
  slow, so the distance only grew in step with the speed. Light flicks ran on
  while hard ones fell short, most of all on the wheel.
- A brake that eases in a straight line down to nothing at some speed (worked
  out, never built): a flick faster than that would not stop.
- A fixed map with a slow center and fast edges: off-center moves bend.
- Moving the cursor to the thumb's averaged position: it carries on forward
  for a moment after the thumb reverses.

## Clicks

- The firmware decides pad clicks from pressure: **on at 3,200, off at
  2,300**, and lighter while both thumbs are on the pads (typing): on at
  2,400, off at 1,700. The controller's own click needs about 8,900, which
  tires the thumb.
- Pressure readings on report 0x42/0x45 are the s16 after each pad's x/y
  (`s16off` 20 for left, 26 for right; 0x47: 22 and 28). Measured: 0
  untouched, about 150–2,000 for a light touch, 16,000–18,000 for a full
  squeeze. Some light swipes read 0 throughout.

## Haptics

- **Click:** a sharp 0x81 HAPTIC_PULSE, 1,500 µs on press and 700 µs on
  release. Pulse side 0 = right pad.
- **Movement:** a faint 0x83 HAPTIC_LFO_TONE (−24 dB, 200 Hz, 20 units) per
  24 px of cursor travel and per 2/3 scroll notch, touching or gliding. Tone
  side 0 = **left** pad, the reverse of 0x81.
- **Keyboard layer on / off:** a 0x83 tone (200 Hz, 30 units) on both
  pads, −12 dB on and −18 dB off, deliberately dull so it never reads as a
  click.
- 0x81 on-time changes only length; 0x83 gain sets strength.
- The controller's own pad ticks are switched off in this mode (`id9 = 0`):
  they are as strong as a click.

## Serial console

`~` commands, for tuning:

| Command | Sends |
|---------|-------|
| `~p side on_us off_us repeat` | 0x81 HAPTIC_PULSE |
| `~c side command gain_db` | 0x82 HAPTIC_COMMAND |
| `~t side gain_db freq dur lfo depth` | 0x83 HAPTIC_LFO_TONE |
| `~s side script gain_db` | 0x85 HAPTIC_SCRIPT |
| `~k setting value` | SET_SETTINGS_VALUES |
| `~r` | toggles a one-line-per-report trace of the pointer: `R ms touch pressure x y dx dy`, the pad's raw position and the pointer's movement |
| `~y` | toggles a trace of the IMU: `Y us gx gy gz ax ay az` per fresh report, raw |
| `~m` | dumps the keyboard key table (`KM` lines) |
| `~K pad zone k0..k7` | replaces a key table page, in hex as `KM` prints it, until reboot |
| `~T [name [value]]` | lists the feel constants, or shows or sets one by its source name, until reboot |
| `~b` | reboots into the UF2 bootloader (`make flash`) |
| `~g` | Guide practice mode: hold the host's input for another second |
| `~h` | Guide practice mode over: hand the input back now |

`~K` and `~T` let the key map and the feel constants (the `static int` /
`static float` LK_ values in `mode_lizardking.cpp`) be tried without a
reflash; `make keymap` pushes the source's key map and `make tune SET="name
value"` sets a constant (`tools/tune.ps1`). Nothing is saved: a reboot
restores what ships, and while anything differs the Guide's title reads
"dev overrides". A value that feels right goes into the source.

Plain commands, for tuning and diagnosis:

| Command | Does |
|---------|------|
| `SS` | one line: poll rate, fresh reports per second, lost replies |
| `PR<hz>` | RF poll rate for this session, 100–1000 Hz |
| `RS<pct>` | host-rumble strength, persisted |
| `RY<n>` | host-rumble style, persisted |
| `TR` | a test buzz at the current style and strength |
| `UP` | reprints the boot line, with why the puck last reset (`watchdog` is a hang it recovered from) |
| `EL` | the link log: the RF link's recent events, oldest first, each with how long ago (`make linklog`) |

The link log keeps the last 256 events in RAM, so a lag or a revert to the
controller's own lizard mode can be looked up after it happened: `down`
(no reply for 300 ms), `up` (replies again, after how long), `off` (the
controller said it is disconnecting), `stall` (the radio power-cycled to
recover), `hop` (the session changed channel) and `bad` (a run of seconds
that each lost at least 5 % of their polls: how many lost, how many of
them CRC failures, the fewest fresh reports in a second and the weakest
signal). It also notes when the PC suspends the bus (`suspend`, saying
whether it armed remote wake) and resumes it (`resume`), when the puck
wakes it (`wake`), and when the wheel's Resolution Multiplier changes (`wheel`). Lost replies at a strong
signal point at interference; at a weak one, at range. A reboot empties
it.

## Next

See [ROADMAP.md](ROADMAP.md).
