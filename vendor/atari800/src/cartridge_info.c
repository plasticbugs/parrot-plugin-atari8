/*
 * cartridge_info.c - cartridge information
 *
 * Copyright (C) 2001-2010 Piotr Fusik
 * Copyright (C) 2001-2020 Atari800 development team (see DOC/CREDITS)
 *
 * This file is part of the Atari800 emulator project which emulates
 * the Atari 400, 800, 800XL, 130XE, and 5200 8-bit computers.
 *
 * Atari800 is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Atari800 is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Atari800; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
*/

#include "memory.h"
#include "cartridge.h"

/* Parrot Cart: nothing shows the names (3 KB of them), so each is "" */
#ifdef A8_NO_CART_NAMES
#define N(name) ""
#else
#define N(name) name
#endif

cart_t const CARTRIDGES[CARTRIDGE_TYPE_COUNT] = {
	{ N("NONE"),                                      0 }, /* 0 */
	{ N("Standard 8 KB cartridge"),                   8 },
	{ N("Standard 16 KB cartridge"),                 16 },
	{ N("OSS two chip 16 KB cartridge (034M)"),      16 },
	{ N("Standard 32 KB 5200 cartridge"),            32 },
	{ N("DB 32 KB cartridge"),                       32 },
	{ N("Two chip 16 KB 5200 cartridge"),            16 },
	{ N("Bounty Bob 40 KB 5200 cartridge"),          40 },
	{ N("64 KB Williams cartridge"),                 64 },
	{ N("Express 64 KB cartridge"),                  64 },
	{ N("Diamond 64 KB cartridge"),                  64 }, /* 10 */
	{ N("SpartaDOS X 64 KB cartridge"),              64 },
	{ N("XEGS 32 KB cartridge"),                     32 },
	{ N("XEGS 64 KB cartridge (banks 0-7)"),         64 },
	{ N("XEGS 128 KB cartridge"),                   128 },
	{ N("OSS one chip 16 KB cartridge"),             16 },
	{ N("One chip 16 KB 5200 cartridge"),            16 },
	{ N("Decoded Atrax 128 KB cartridge"),          128 },
	{ N("Bounty Bob 40 KB cartridge"),               40 },
	{ N("Standard 8 KB 5200 cartridge"),              8 },
	{ N("Standard 4 KB 5200 cartridge"),              4 }, /* 20 */
	{ N("Right slot 8 KB cartridge"),                 8 },
	{ N("32 KB Williams cartridge"),                 32 },
	{ N("XEGS 256 KB cartridge"),                   256 },
	{ N("XEGS 512 KB cartridge"),                   512 },
	{ N("XEGS 1 MB cartridge"),                    1024 },
	{ N("MegaCart 16 KB cartridge"),                 16 },
	{ N("MegaCart 32 KB cartridge"),                 32 },
	{ N("MegaCart 64 KB cartridge"),                 64 },
	{ N("MegaCart 128 KB cartridge"),               128 },
	{ N("MegaCart 256 KB cartridge"),               256 }, /* 30 */
	{ N("MegaCart 512 KB cartridge"),               512 },
	{ N("MegaCart 1 MB cartridge"),                1024 },
	{ N("Switchable XEGS 32 KB cartridge"),          32 },
	{ N("Switchable XEGS 64 KB cartridge"),          64 },
	{ N("Switchable XEGS 128 KB cartridge"),        128 },
	{ N("Switchable XEGS 256 KB cartridge"),        256 },
	{ N("Switchable XEGS 512 KB cartridge"),        512 },
	{ N("Switchable XEGS 1 MB cartridge"),         1024 },
	{ N("Phoenix 8 KB cartridge"),                    8 },
	{ N("Blizzard 16 KB cartridge"),                 16 }, /* 40 */
	{ N("Atarimax 128 KB Flash cartridge"),         128 },
	{ N("Atarimax 1 MB Flash cartridge (old)"),    1024 },
	{ N("SpartaDOS X 128 KB cartridge"),            128 },
	{ N("OSS 8 KB cartridge"),                        8 },
	{ N("OSS two chip 16 KB cartridge (043M)"),      16 },
	{ N("Blizzard 4 KB cartridge"),                   4 },
	{ N("AST 32 KB cartridge"),                      32 },
	{ N("Atrax SDX 64 KB cartridge"),                64 },
	{ N("Atrax SDX 128 KB cartridge"),              128 },
	{ N("Turbosoft 64 KB cartridge"),                64 }, /* 50 */
	{ N("Turbosoft 128 KB cartridge"),              128 },
	{ N("Ultracart 32 KB cartridge"),                32 },
	{ N("Low bank 8 KB cartridge"),                   8 },
	{ N("SIC! 128 KB cartridge"),                   128 },
	{ N("SIC! 256 KB cartridge"),                   256 },
	{ N("SIC! 512 KB cartridge"),                   512 },
	{ N("Standard 2 KB cartridge"),                   2 },
	{ N("Standard 4 KB cartridge"),                   4 },
	{ N("Right slot 4 KB cartridge"),                 4 },
	{ N("Blizzard 32 KB cartridge"),                 32 }, /* 60 */
	{ N("MegaMax 2 MB cartridge"),                 2048 },
	{ N("The!Cart 128 MB cartridge"),          128*1024 },
	{ N("Flash MegaCart 4 MB cartridge"),        4*1024 },
	{ N("MegaCart 2 MB cartridge"),              2*1024 },
	{ N("The!Cart 32 MB cartridge"),            32*1024 },
	{ N("The!Cart 64 MB cartridge"),            64*1024 },
	{ N("XEGS 64 KB cartridge (banks 8-15)"),        64 },
	{ N("Atrax 128 KB cartridge"),                  128 },
	{ N("aDawliah 32 KB cartridge"),                 32 },
	{ N("aDawliah 64 KB cartridge"),                 64 }, /* 70 */
	{ N("Super Cart 64 KB 5200 cartridge"),          64 },
	{ N("Super Cart 128 KB 5200 cartridge"),        128 },
	{ N("Super Cart 256 KB 5200 cartridge"),        256 },
	{ N("Super Cart 512 KB 5200 cartridge"),        512 },
	{ N("Atarimax 1 MB Flash cartridge (new)"),    1024 },

	{ N("16 KB Williams cartridge"),                 16 },
	{ N("MIO diagnostics 8KB cartridge"),             8 },
	{ N("Telelink II cartridge"),                     8 },
	{ N("Pronto cartridge"),                         16 },
	{ N("JRC64 cartridge (linear)"),                 64 }, /* 80 */
	{ N("MDDOS cartridge"),                          64 },
	{ N("COS32 cartridge"),                          32 },
	{ N("SIC+ 1024 KB cartridge"),                 1024 },
	{ N("Corina 1M + 8K EEPROM cartridge"),        1024+8 },
	{ N("Corina 512K + 512K SRAM + 8K EEPROM cartridge"), 512+8 },
	{ N("XE Multicart (8KB) cartridge"),              8 },
	{ N("XE Multicart (16KB) cartridge"),            16 },
	{ N("XE Multicart (32KB) cartridge"),            32 },
	{ N("XE Multicart (64KB) cartridge"),            64 },
	{ N("XE Multicart (128KB) cartridge"),          128 }, /* 90 */
	{ N("XE Multicart (256KB) cartridge"),          256 },
	{ N("XE Multicart (512KB) cartridge"),          512 },
	{ N("XE Multicart (1024KB) cartridge"),        1024 },

	{ N("Ram-Cart 64 KB cartridge"),                 64 },
	{ N("Ram-Cart 128 KB cartridge"),               128 },
	{ N("Double Ram-Cart 256 KB cartridge"),        256 },
	{ N("Ram-Cart 1 MB cartridge"),              1*1024 },
	{ N("Ram-Cart 2 MB cartridge"),              2*1024 },
	{ N("Ram-Cart 4 MB cartridge"),              4*1024 },
	{ N("Ram-Cart 8 MB cartridge"),              8*1024 }, /* 100 */
	{ N("Ram-Cart 16 MB cartridge"),            16*1024 },
	{ N("Ram-Cart 32 MB cartridge"),            32*1024 },
	{ N("SiDiCar 32 KB cartridge"),                  32 },

	{ N("J(atari)Cart8(kB) cartridge"),               8 },
	{ N("J(atari)Cart16(kB) cartridge"),             16 },
	{ N("J(atari)Cart32(kB) cartridge"),             32 },
	{ N("J(atari)Cart64(kB) cartridge"),             64 },
	{ N("J(atari)Cart128(kB) cartridge"),           128 },
	{ N("J(atari)Cart256(kB) cartridge"),           256 },
	{ N("J(atari)Cart512(kB) cartridge"),           512 }, /* 110 */
	{ N("J(atari)Cart1024(kB) cartridge"),         1024 },
	
	{ N("DCart cartridge"),                         512 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 }, /* 120 */
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 }, /* 130 */
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 }, /* 140 */
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 }, /* 150 */
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N(""),                                          0 },
	{ N("Bounty Bob 40 KB 5200 cartridge (alt.)"),   40 },

	{ N("JRC64 cartridge (interleaved)"),            64 } /* 160 */
};

int CARTRIDGE_Checksum(const UBYTE *image, int nbytes)
{
	int checksum = 0;
	while (nbytes > 0) {
		checksum += *image++;
		nbytes--;
	}
	return checksum;
}

