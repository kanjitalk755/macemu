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

#include "emu_mode.h"
#include "prefs.h"
#include "xpram.h"

#ifdef __linux__
// XPRAM file name, defined and set by LoadPrefs() in prefs_unix.cpp
extern string xpram_name;
#endif

SS_NS_BEGIN

#ifdef __linux__

void SetXPRAMVmDir(const char *vmdir)
{
	if (vmdir && *vmdir) {
		xpram_name = string(vmdir) + '/' + GetEmuConfigPaths().xdg_xpram_file;
	} else {
		xpram_name.clear();
	}
}

static string fallback_xpram_path(void)
{
	assert(!xpram_name.empty());
	return xpram_name;
}

#else	// __linux__

// Default or bundle XPRAM file path
static string xpram_path;

static string build_default_xpram_path(void)
{
	const char *xpram_file = GetEmuConfigPaths().xpram_file;
	const char *home = getenv("HOME");
	if (home != NULL && *home) {
		return string(home) + '/' + xpram_file;
	}
	return xpram_file;
}

void SetXPRAMVmDir(const char *vmdir)
{
	if (vmdir && *vmdir) {
		xpram_path = string(vmdir) + '/' + GetEmuConfigPaths().xdg_xpram_file;
	} else {
		xpram_path.clear();
	}
}

static string fallback_xpram_path(void)
{
	if (xpram_path.empty()) {
		xpram_path = build_default_xpram_path();
	}
	return xpram_path;
}

#endif	// __linux__

static string resolve_xpram_path(void)
{
	const char *pref_path = PrefsFindString("xpram");
	if (pref_path && *pref_path) {
		return pref_path;
	}
	return fallback_xpram_path();
}

/*
 *  Load XPRAM from settings file
 */

void LoadXPRAM(const char *vmdir)
{
	if (vmdir && *vmdir) {
		SetXPRAMVmDir(vmdir);
	}
	string path = resolve_xpram_path();
	if (path.empty()) {
		return;
	}
	int fd;
	if ((fd = open(path.c_str(), O_RDONLY)) >= 0) {
		if (read(fd, XPRAM, XPRAM_SIZE) < 0) {}
		close(fd);
	}
}

/*
 *  Save XPRAM to settings file
 */

void SaveXPRAM(void)
{
	string path = resolve_xpram_path();
	if (path.empty()) {
		return;
	}
	int fd;
	if ((fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666)) >= 0) {
		if (write(fd, XPRAM, XPRAM_SIZE) < 0) {}
		close(fd);
	} else {
		fprintf(stderr, "WARNING: Unable to save %s (%s)\n",
		        path.c_str(), strerror(errno));
	}
}

/*
 *  Delete PRAM file
 */

void ZapPRAM(void)
{
	string path = resolve_xpram_path();
	if (!path.empty()) {
		unlink(path.c_str());
	}
}

SS_NS_END

