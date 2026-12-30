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

Some games draw more lines than the ColecoVision shows. To see the rest, hold both fire buttons on a controller and press:

- 5: squeeze the whole picture in, and back
- 6: move the view up, 9: move it down
- 8: the usual view

Two choices are kept on the card for each game, in `/ATARI8/SETTINGS.SAV`. Hold both fire buttons and press:

- 4: the next way to show the Atari's 320 columns: AUTO, USUAL, FIT, CLOSE-UP (see "The picture and the sound")
- 7: the sound, SAMPLES or TONES

The name of the choice shows on the screen for a second. In the close-up, both fire buttons and 0 move the view left, and # moves it right.

On a USB keyboard, F8 squeezes, F9 and F10 move the view up and down, F11 is the usual view, F1 the next picture and F12 the sound. Shift+F9 and Shift+F10 move a close-up left and right.

On a USB pad, press the right stick in to squeeze. Press the left stick in for the next picture, or hold it in for half a second for the sound. The right stick moves a close-up in 8-bit games.

All of these work on the 5200 too, except the right stick.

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
- An Atari 5200 for .a52 files and 5200 .car files

## Atari 5200

The console's controller works as the 5200's:

- Stick: the stick, pushed all the way
- Left fire button: fire. Right fire button: the second button.
- Keypad: the 5200's keypad
- # held half a second: START. \* held half a second: PAUSE. A quick press is still # or \*, and the game gets it when you let go.
- Both fire buttons and 1, 2 or 3: START, PAUSE and RESET. Controller 2's 1, 2 and 3 work alone too.

A USB game pad:

- Left stick: the stick, as far as you push it. D-pad: the stick, pushed all the way.
- Bottom or right button: fire. Left button: the second button.
- Plus: START, minus: PAUSE
- L: \*, R: #, ZL: 1, ZR: 2, top button: 3
- With only one pad plugged in, its right stick is controller 2's stick. Robotron: 2084 and Space Dungeon aim with it.

Some games check whether a stick or a Trak-Ball is plugged in, as on a real 5200, and play differently for each:

- Pole Position steers straight again when you let go. Up is low gear, down is high.
- In Missile Command and Super Breakout, the cursor and the bat follow the stick and go back to the middle when you let go.

A few games learn how far the stick goes as you play. On a real 5200, players rolled the stick around its edge before a game, and the plugin does the same. Each time a game switches its sticks on, a stick you aren't touching goes to its four edges for 8 frames (an eighth of a second). Without this, Galaxian's ship slides right, the Xevious prototype's ship slides left and up, the Tempest prototype's start level climbs and a RealSports Basketball player walks up the court. In the Looney Tunes Hotel prototype the player still walks right until you push the stick part of the way.

In Q\*bert, hold fire and push a diagonal to jump.

In Star Raiders, holding # starts the game, so press # once for each skill level.

## FujiNet

The plugin can be a FujiNet, the network adapter for Atari computers. FujiNet's CONFIG program runs on it, and so do programs that use FujiNet's network.

- Copy CONFIG, `autorun.atr`, to `/FujiNet/Atari 800/` on the card. It comes with FujiNet's firmware, in `data/fs/atari/` at <https://github.com/FujiNetWIFI/fujinet-firmware>.
- The next time the plugin starts (any game, or from the Plugins page), it puts a "(FujiNet)" entry at the top of `/ATARI8`. Press A on it to start CONFIG, as an Atari with a FujiNet does when it's switched on.
- For the network, plug the cart's Wi-Fi adapter (Parrot Wi-Fi 0.2.1 or later, 0.2.2 to list servers' folders) into the powered hub. Without it, disks on the card still work.
- As CONFIG starts, it waits a few seconds for the adapter to come and join its network, as a FujiNet does when it's switched on. If the adapter came later, press C and then C again to connect, and the servers open.

In CONFIG:

- Host 1, SD, is the card. Pick a disk there, put it in a drive, and boot it with OPTION.
- The other hosts are TNFS servers. Pick one to see its folders and disks. With Parrot Wi-Fi 0.2.1 a server's folder shows "(update Parrot Wi-Fi to list)" and the disks from it you have used before. Online Updater 0.2.3 puts 0.2.2 on the adapter. A program that names a disk on a server, such as FujiNet's lobby, can mount it either way.
- With no network, a server's folder shows "(server out of reach)" and the disks from it you have used before.
- L starts FujiNet's game lobby, fetched from tnfs.fujinet.online. Pick a game there and its program is fetched and started.
- Games that keep a link open to their server through the Atari's serial port, FujiNet's netstream, work too. FujiBlast is one.
- A disk from a server has as long as the Atari program waits for it, and 30 seconds at most. The lobby waits 16 seconds. If the server is slow, stops answering or the adapter is unplugged, the program gets an error in that time, as from a real FujiNet. The lobby then starts again.
- A disk from a server is kept on the card, in `/FujiNet/Atari 800/` under the server's name. It's checked against the server each time and fetched again when it has changed. With no network, the kept copy is used. If saving a copy stops part of the way, the copy is deleted and fetched again next time.
- Disks are read only, so what a program writes to one isn't saved.
- C shows the adapter's network, address, gateway, DNS server and MAC address.
- The hosts and drives are saved in `/FujiNet/Settings/fnconfig.ini`. App keys are files in `/FujiNet/Settings/` too, the same ones the cart's other FujiNet games use.

The FujiNet's clock gets the time from a time server, pool.ntp.org, through the Wi-Fi adapter. Without the adapter it has no time, and a program that asks gets an error. To set your time zone, put a `timezone=` line under `[General]` in `fnconfig.ini`, in the form FujiNet uses: `timezone=PST8PDT,M3.2.0,M11.1.0` for the US Pacific coast, `timezone=CET-1CEST,M3.5.0,M10.5.0/3` for central Europe. Without one the time is UTC. `sntpserver=` under `[Network]` names another time server.

A few FujiNet commands aren't there yet, such as making new disks and copying files. A program that asks for one gets an error.

## Atari's own ROMs

You don't need them, but a few games only run with Atari's own OS. If these files are in `/BIOS` on the card, the plugin uses them instead of Altirra's:

- `ATARIXL.ROM` (16,384 bytes): the XL and XE OS
- `ATARIOSB.ROM` (10,240 bytes): the 400 and 800 OS, revision B
- `ATARIBAS.ROM` (8,192 bytes): Atari BASIC
- `5200.ROM` (2,048 bytes): the 5200's

Bubble Bobble's cartridge, for one, needs `ATARIXL.ROM`.

## The picture and the sound

The Atari's screen is 320 pixels wide and the ColecoVision's 256. There are three ways to show it.

USUAL: every 8 Atari pixels become 6: the middle 4 stay and each pair at the ends becomes one. Atari letters are drawn in the middle of their 8 columns, so 40-column text keeps every stroke. A light line two pixels wide that falls across two groups is kept too, so inverse text keeps the gaps between its letters. This is best for text and for games with 160-pixel graphics, which are most of them.

FIT: every 5 pixels become 4, so the 320 columns fill the whole width. It's made for 320-pixel graphics, such as Choplifter, Ultima IV, Lode Runner and the pinball games made with Pinball Construction Set. The column that goes is the one that's missed least, so thin lines, dots and small letters stay whole. In stripes and checks one pixel wide, a line and a gap go together, so the rest stays even. A TV may hide a few pixels at each side.

CLOSE-UP: 256 of the 320 columns, one for one. Every pixel is shown as it is, and you move the view to see the rest. One-pixel stripes and checks can only be exact here, because 256 columns can't show 320.

AUTO, which each game starts with, shows the fit when at least half the screen is 320-pixel graphics (ANTIC mode F), and the usual picture for the rest. It changes after a second of the new kind of screen.

The 192 lines are shown one for one. When a game's screen sits higher or lower than usual, the picture moves to follow it after half a second.

About a third of Atari games use more than 192 lines, up to 240, and lose a few at the top and bottom. Squeezing the picture shows them all by leaving out a few lines spread over the screen, so small text looks a little rougher. A game with 192 lines or fewer looks the same. Some busy games update the picture less often while it's squeezed. When you move the view it stays there until you go back to the usual view or another program starts. The game sees the fire buttons until you press the number.

Each Atari colour becomes one of the ColecoVision's 15 from the same family, so yellow stays yellow and dark green stays green. Dark shades take the darkest colour of their family, since the ColecoVision has few dark ones, and the palest pinks and blues become white. The ColecoVision allows two colours in each 8-pixel row of a tile, so busy, colourful pictures lose some detail.

SAMPLES, which each game starts with, plays all of POKEY: its four channels, each kind of noise and buzz, the 16-bit notes, the filters, and the speech and drums that games play through the volume. The console gets about 5,900 samples a second, so nothing over 2.9 kHz is heard, and it's a little quieter than tones. The samples share the line to the console with the picture, so a busy game shows fewer pictures a second with them. The game keeps its speed.

TONES plays POKEY's channels on the console's three tones and its noise. The three loudest tones play, and noise goes to the noise channel. It's sharper and louder, and the picture moves at its fastest. Notes under 110 Hz go up an octave, and sampled sound and speech are silent.

With either one, the sound may catch for a moment while the FujiNet fetches a disk and saves it to the card.

## Credits

- atari800, by the atari800 development team, GPL-2.0-or-later: <https://github.com/atari800/atari800>
- Pico2Atari8, the RP2350 version of atari800 this plugin started from, by alijani1, GPL-3.0: <https://github.com/alijani1/Pico2Atari8>
- AltirraOS and Altirra BASIC, by Avery Lee, free to copy with their notice: <https://www.virtualdub.org/altirra.html>
- POKEY as samples was checked against MAME's POKEY (lib/pokey), by Brad Oliver, Eric Smith and Juergen Buchmueller, BSD 3-Clause: <https://github.com/mamedev/mame>
- The picture encoder (lib/nescv), from the NES plugin by the Parrot Cart contributors, LGPL-2.1: <https://github.com/plasticbugs/parrot-plugin-nes>
- FujiNet, by the FujiNet project, GPL-3.0. The FujiNet device follows its firmware and CONFIG: <https://github.com/FujiNetWIFI/fujinet-firmware>, <https://github.com/FujiNetWIFI/fujinet-config>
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

- `test/run.sh atari8 atari8-open atari8-usb atari8-5200 atari8-view atari8-samples atari8-settings` tries it on a model of the console (docs/testing.md)
- `test/run.sh atari8-pokey` checks the samples against MAME's POKEY and the tones' pitches
- `test/run.sh atari8-fujinet atari8-fujinet-serial atari8-fujinet-host atari8-fujinet-plain atari8-fujinet-old` tries the FujiNet with the Wi-Fi adapter's model (test/wifi), and `A8_FUJINET_CONFIG=autorun.atr test/run.sh atari8-fujinet-config atari8-fujinet-wifi` with FujiNet's CONFIG, the second with an adapter plugged in late and one slow to join its network
- `test/run.sh atari8-fujinet-stream atari8-fujinet-stream-serial` tries the netstream with a test program and an echo server, and `A8_FUJIBLAST=fujiblst.atr test/run.sh atari8-fujinet-blast` FujiNet's FujiBlast with a stand-in server (`test/fujiblast.py`) on this computer
- `test/run.sh atari8-fujinet-mount` starts a game from a lobby-like program on a poor network, as FujiNet's lobby does. It also has the server stop part of the way, the adapter unplugged, a line too slow for the disk, and the card stopping part of the way through a copy. Each must end with an error before the program stops waiting. It checks that the lobby boots again after a failed mount, and that a game that's an .xex boots. `A8_FUJINET_LOOP=50` adds 50 more starts on worse networks.
- `A8_FUJINET_LIVE=1 A8_FUJINET_CONFIG=autorun.atr test/run.sh atari8-fujinet-lobby` goes on the internet: FujiNet's lobby from its server, and a game started from it, up to the game's title. It only reads (TNFS reads and HTTP GETs), and the game can't reach its own server. `atari8-fujinet-list` lists tnfs.fujinet.online's ATARI folder in CONFIG, TNFS reads only
- `-DA8_NET=OFF` builds it without the Wi-Fi adapter
- `test/bench.sh GAME.xex 900 150` times it on a model of the cart's processor at 150 MHz (tools/armcount), with `SQUEEZE=1` before it for the picture squeezed, `TONES=1` for tones, and `PICTURE=2` for the fit or `PICTURE=3` for the close-up
- `tools/a8palette/build.sh` makes `src/a8palette.h` from atari800's palette code
- docs/getting-started.md: installing the tools, and using the card
- docs/simulator.md: playing it in a window, with sound and controls
