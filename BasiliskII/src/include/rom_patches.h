/*
 *  rom_patches.h - ROM patches
 *
 *  Basilisk II (C) 1997-2008 Christian Bauer
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#ifndef ROM_PATCHES_H
#define ROM_PATCHES_H

#include <stdio.h>

// ROM version number, set by CheckROM()
enum {
	ROM_VERSION_64K = 0x0000,		// Original Macintosh (64KB)
	ROM_VERSION_PLUS = 0x0075,		// Mac Plus ROMs (128KB)
	ROM_VERSION_CLASSIC = 0x0276,	// SE/Classic ROMs (256/512KB)
	ROM_VERSION_II = 0x0178,		// Not 32-bit clean Mac II ROMs (256KB)
	ROM_VERSION_32 = 0x067c			// 32-bit clean Mac II ROMs (512KB/1MB)
};

// ROM & Classic 24-bit address space constants
const uint32 ROM_MIN_SIZE = 64 * 1024;
const uint32 ROM_MAX_SIZE = 1024 * 1024;
const uint32 ROM_HEADER_PEEK_SIZE = 10;
const uint32 CLASSIC_RAM_SIZE = 0x00400000;			// 4 MB (Classic ROM sits at 0x00400000)
const uint32 CLASSIC_ADDR_SPACE_SIZE = 0x01000000;	// 16 MB full 24-bit address space

inline bool IsValidROMSize(uint32 size)
{
	return size >= ROM_MIN_SIZE && size <= ROM_MAX_SIZE && (size & (size - 1)) == 0;
}

inline uint16 ReadROMVersion(const uint8 *hdr)
{
	return (uint16(hdr[8]) << 8) | hdr[9];
}

// Adjusts ram_size for 24-bit Classic ROMs in DIRECT_ADDRESSING and returns the
// total host virtual address space size to allocate for RAM + ROM (+ scratch).
inline uint32 PrepareRAMRomLayout(const uint8 *rom_hdr, uint32 &ram_size, uint32 extra_size)
{
#if DIRECT_ADDRESSING
	if (ReadROMVersion(rom_hdr) == ROM_VERSION_CLASSIC) {
		// Mac Classic ROM expects ROM at 0x00400000 and probes up to 4 MB of RAM.
		ram_size = CLASSIC_RAM_SIZE;
		return CLASSIC_ADDR_SPACE_SIZE;
	}
#else
	(void)rom_hdr;
#endif
	return ram_size + extra_size;
}

extern uint16 ROMVersion;

// ROM offset of breakpoint, used by PatchROM()
extern uint32 ROMBreakpoint;

// ROM offset of UniversalInfo, set by PatchROM()
extern uint32 UniversalInfo;

// Mac address of PutScrap() patch
extern uint32 PutScrapPatch;

// Mac address of GetScrap() patch
extern uint32 GetScrapPatch;

// Flag: print ROM information in PatchROM()
extern bool PrintROMInfo;

extern FILE *OpenROMFile(const char *rom_path, uint8 rom_hdr[ROM_HEADER_PEEK_SIZE]);
extern bool LoadROMFromFile(FILE *rom_file);
extern bool CheckROM(void);
extern bool PatchROM(void);
extern void InstallDrivers(uint32 pb);
extern void InstallSERD(void);
extern void PatchAfterStartup(void);

#endif
