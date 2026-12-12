# Atari 8-bit

Atari 400, 800, XL and XE games on the ColecoVision: programs (.xex), disks (.atr) and cartridges (.car). AltirraOS and Altirra BASIC are built in, so you don't need Atari's ROMs. No games come with it.

## Controls

The console's controllers are joysticks 1 and 2:

- Stick: the joystick
- Either fire button: fire
- 1: START, 2: SELECT, 3: OPTION
- 4, held half a second: the Atari's RESET
- 5: Space, 6: Return, 7: Esc
- 8: Y, 9: N
- \*, 0 and #: the 1, 2 and 3 keys

A USB game pad works as a joystick too:

- D-pad or left stick: the joystick
- Bottom or right button: fire
- Plus: START, minus: SELECT
- Top button: OPTION, left button: Space
- L: Esc, R: Return

A USB keyboard is the Atari's keyboard, by what's printed on the keys (US layout):

- F2: OPTION, F3: SELECT, F4: START
- F5: RESET, Shift+F5: power off and on
- F6: HELP, F7 or Pause: BREAK
- Arrows: the cursor keys
- Caps Lock: CAPS, the \` key: the Atari key

To go back to the cart's menu, press RESET on the console, or hold both fire buttons and \* for 2 seconds (minus and plus on a USB pad).

## Setting up

- Put your games in `/ATARI8` on the card and press A on one in the menu.
- Started from the Plugins page, it goes to BASIC.
- A disk goes in drive 1, one disk at a time. What a game writes to it isn't saved.
- For a keyboard or game pads, you need a powered USB hub between them and the cart, because the cart can't power them.

The plugin picks the machine:

- An 800XL with 64 KB for most games
- A 130XE (128 KB) when the file's name has "130" or "XE)" in it, and for cartridges over 128 KB
- 320 KB when the name has "320"
- If a game crashes the XL, it starts again on an 800
- An Atari 5200 for .a52 files and 5200 .car files. Its keypad is the controller's keypad. For START, PAUSE and RESET, hold both fire buttons and press 1, 2 or 3 on either controller (controller 2's 1, 2 and 3 work alone too). 5200 games haven't been tried yet.

## Atari's own ROMs

You don't need them, but a few games only run with Atari's own OS. If these files are in `/BIOS` on the card, the plugin uses them instead of Altirra's:

- `ATARIXL.ROM` (16,384 bytes): the XL and XE OS
- `ATARIOSB.ROM` (10,240 bytes): the 400 and 800 OS, revision B
- `ATARIBAS.ROM` (8,192 bytes): Atari BASIC
- `5200.ROM` (2,048 bytes): the 5200's

Bubble Bobble's cartridge, for one, needs `ATARIXL.ROM`.

## The picture and the sound

The Atari's screen is 320 pixels wide and the ColecoVision's 256, so every 8 Atari pixels become 6: the middle 4 stay and each pair at the ends becomes one. Atari letters are drawn in the middle of their 8 columns, so 40-column text keeps every stroke. The 192 lines are shown one for one. When a game's screen sits higher or lower than usual, the picture moves to follow it after half a second.

Each Atari colour becomes the nearest of the ColecoVision's 15, keeping light colours light and dark ones dark. The ColecoVision allows two colours in each 8-pixel row of a tile, so busy, colourful pictures lose some detail.

POKEY's four sound channels play on the console's three tones and its noise. The three loudest tones play, and noise goes to the noise channel. Sampled sound and speech are silent.

## Credits

- atari800, by the atari800 development team, GPL-2.0-or-later: <https://github.com/atari800/atari800>
- Pico2Atari8, the RP2350 version of atari800 this plugin started from, by alijani1, GPL-3.0: <https://github.com/alijani1/Pico2Atari8>
- AltirraOS and Altirra BASIC, by Avery Lee, free to copy with their notice: <https://www.virtualdub.org/altirra.html>
- The picture encoder (lib/nescv), from the NES plugin by the Parrot Cart contributors, LGPL-2.1: <https://github.com/plasticbugs/parrot-plugin-nes>
- Parrot Cart plugin template and SDK, by the Parrot Cart contributors, MIT: <https://github.com/plasticbugs/parrot-plugin-template>
- TinyUSB, by Ha Thach and contributors, MIT: <https://github.com/hathach/tinyusb>
- Raspberry Pi Pico SDK, BSD 3-Clause: <https://github.com/raspberrypi/pico-sdk>

Atari is a trademark of its owner. This plugin isn't made or approved by them.

Source: <https://github.com/plasticbugs/parrot-plugin-atari8>

## License

GPL-3.0-only. See LICENSE. THIRD-PARTY.md lists the parts that came from other projects, and vendor/atari800/VENDORED.md the changes made to atari800.

## Building

To build `build/ATARI8.CVP`:

```sh
cmake -B build -G Ninja \
  -DPICO_SDK_PATH=$HOME/pico-sdk
ninja -C build
```

- `test/run.sh atari8 atari8-open atari8-usb` tries it on a model of the console (docs/testing.md)
- `test/bench.sh GAME.xex 900 150` times it on a model of the cart's processor at 150 MHz (tools/armcount)
- `tools/a8palette/build.sh` makes `src/a8palette.h` from atari800's palette code
- docs/getting-started.md: installing the tools, and using the card
- docs/simulator.md: playing it in a window, with sound and controls
