The first release. Atari 8-bit plays Atari 400, 800, XL and XE programs (.xex), disks (.atr) and cartridges (.car), and Atari 5200 games.

- AltirraOS and Altirra BASIC are built in, so you don't need Atari's ROMs. If Atari's ROMs are in `/BIOS`, the plugin uses them instead. No games come with it.
- Put games in `/ATARI8` on the SD card. Started from the Plugins page, it goes to BASIC.
- The plugin picks the machine: an 800XL for most games, a 130XE or 320K when a game needs it, and a 5200 for .a52 files.
- The ColecoVision controllers are joysticks 1 and 2, and the keypad has START, SELECT, OPTION and RESET. A USB keyboard is the Atari's keyboard.
- On the 5200, a USB pad's left stick is an analog stick, and hold # for START or * for PAUSE.
- The Switch 2 Pro Controller works, plugged in with a cable, and new USB pads work as soon as the cart's firmware knows them (firmware 1.17 and later).

Source: https://github.com/plasticbugs/parrot-plugin-atari8/tree/v0.1.3
