/*
 *  xpram_unix.cpp - XPRAM handling, Unix specific stuff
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

#include "sysdeps.h"

#include <string>
using std::string;

#include "xpram.h"


#ifdef __linux__


// XPRAM file name, defined and set by LoadPrefs() in prefs_unix.cpp
extern string xpram_name;

void SetXPRAMVmDir(const char *vmdir)
{
	if (vmdir && *vmdir) {
#if POWERPC_ROM
		xpram_name = string(vmdir) + "/nvram";
#else
		xpram_name = string(vmdir) + "/xpram";
#endif
	} else {
		xpram_name.clear();
	}
}

/*
 *  Load XPRAM from settings file
 */

void LoadXPRAM(const char* vmdir)
{
	assert(!xpram_name.empty());
	int fd;
	if ((fd = open(xpram_name.c_str(), O_RDONLY)) >= 0)
	{
		if (read(fd, XPRAM, XPRAM_SIZE) < 0) {}
		close(fd);
	}
}

/*
 *  Save XPRAM to settings file
 */

void SaveXPRAM(void)
{
	assert(!xpram_name.empty());
	int fd;
	if ((fd = open(xpram_name.c_str(), O_WRONLY | O_CREAT, 0666)) >= 0)
	{
		if (write(fd, XPRAM, XPRAM_SIZE) < 0) {}
		close(fd);
	}
	else
	{
		fprintf(stderr, "WARNING: Unable to save %s (%s)\n",
		        xpram_name.c_str(), strerror(errno));
	}
}

/*
 *  Delete PRAM file
 */

void ZapPRAM(void)
{
	// Delete file
	assert(!xpram_name.empty());
	unlink(xpram_name.c_str());
}


#else	// __linux__


// XPRAM file name and path
#if POWERPC_ROM
const char XPRAM_FILE_NAME[] = ".sheepshaver_nvram";
#else
const char XPRAM_FILE_NAME[] = ".basilisk_ii_xpram";
#endif
static char xpram_path[1024];

static void build_default_xpram_path(void)
{
	const char *home = getenv("HOME");
	if (home != NULL && strlen(home) < sizeof(xpram_path) - sizeof(XPRAM_FILE_NAME) - 1) {
		snprintf(xpram_path, sizeof(xpram_path), "%s/%s", home, XPRAM_FILE_NAME);
	} else {
		snprintf(xpram_path, sizeof(xpram_path), "%s", XPRAM_FILE_NAME);
	}
}

void SetXPRAMVmDir(const char *vmdir)
{
	if (vmdir && *vmdir) {
#if POWERPC_ROM
		snprintf(xpram_path, sizeof(xpram_path), "%s/nvram", vmdir);
#else
		snprintf(xpram_path, sizeof(xpram_path), "%s/xpram", vmdir);
#endif
	} else {
		xpram_path[0] = 0;
	}
}


/*
 *  Load XPRAM from settings file
 */

void LoadXPRAM(const char *vmdir)
{
	if (vmdir && *vmdir) {
		SetXPRAMVmDir(vmdir);
	} else if (xpram_path[0] == 0) {
		build_default_xpram_path();
	}

	// Load XPRAM from settings file
	int fd;
	if ((fd = open(xpram_path, O_RDONLY)) >= 0) {
		if (read(fd, XPRAM, XPRAM_SIZE) < 0) {}
		close(fd);
	}
}


/*
 *  Save XPRAM to settings file
 */

void SaveXPRAM(void)
{
	int fd;
	if ((fd = open(xpram_path, O_WRONLY | O_CREAT, 0666)) >= 0) {
		if (write(fd, XPRAM, XPRAM_SIZE) < 0) {}
		close(fd);
	}
}


/*
 *  Delete PRAM file
 */

void ZapPRAM(void)
{
	// Construct default PRAM path only if LoadXPRAM() has not already set one (e.g. from vmdir)
	if (xpram_path[0] == 0) {
		build_default_xpram_path();
	}

	// Delete file
	unlink(xpram_path);
}


#endif	// __linux__

