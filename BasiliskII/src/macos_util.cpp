/*
 *  macos_util.cpp - MacOS definitions/utility functions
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
#include "cpu_emulation.h"
#include "adb.h"
#include "main.h"
#include "sony.h"
#include "disk.h"
#include "cdrom.h"
#include "macos_util.h"
#include "prefs.h"
#include <algorithm>
#include <string.h>
#include <time.h>

#define DEBUG 0
#include "debug.h"


/*
 *  Enqueue QElem to list
 */

void EnqueueMac(uint32 elem, uint32 list)
{
	WriteMacInt32(elem + qLink, 0);
	if (!ReadMacInt32(list + qTail)) {
		WriteMacInt32(list + qHead, elem);
		WriteMacInt32(list + qTail, elem);
	} else {
		WriteMacInt32(ReadMacInt32(list + qTail) + qLink, elem);
		WriteMacInt32(list + qTail, elem);
	}
}


/*
 *  Find first free drive number, starting at num
 */

static bool is_drive_number_free(int num)
{
	uint32 e = ReadMacInt32(0x308 + qHead);
	while (e) {
		uint32 d = e - dsQLink;
		if ((int)ReadMacInt16(d + dsQDrive) == num)
			return false;
		e = ReadMacInt32(e + qLink);
	}
	return true;
}

int FindFreeDriveNumber(int num)
{
	while (!is_drive_number_free(num))
		num++;
	return num;
}


/*
 *  Mount volume with given file handle (call this function when you are unable to
 *  do automatic media change detection and the user has to press a special key
 *  or something to mount a volume; this function will check if there's really a
 *  volume in the drive with SysIsDiskInserted(); volumes which are present on startup
 *  are automatically mounted)
 */

void MountVolume(void *fh)
{
	SonyMountVolume(fh) || DiskMountVolume(fh) || CDROMMountVolume(fh);
}


/*
 *  Calculate disk image file layout given file size and first 256 data bytes
 */

void FileDiskLayout(loff_t size, uint8 *data, loff_t &start_byte, loff_t &real_size)
{
	if (size == 419284 || size == 838484) {
		// 400K/800K DiskCopy image, 84 byte header
		start_byte = 84;
		real_size = (size - 84) & ~0x1ff;
	} else {
		// 0..511 byte header
		start_byte = size & 0x1ff;
		real_size = size - start_byte;
	}
}


uint32 DebugUtil(uint32 Selector)
{
	switch (Selector) {
		case duDebuggerGetMax:
			return 3;
		case duDebuggerEnter:
			return 0;
		case duDebuggerExit:
			return 0;
		case duDebuggerPoll:
			ADBInterrupt();
			return 0;
		default:
			return (uint32) paramErr;
	}
}


/*
 *  Convert time_t value to MacOS time (seconds since 1.1.1904)
 */

uint32 TimeToMacTime(time_t t)
{
	// This code is taken from glibc 2.2

	// Convert to number of seconds elapsed since 1-Jan-1904

	#ifdef WIN32
	if (t == -1) {
		// failsafe as this will segfault
		return 0;
	}
	#endif
	struct tm *local = localtime(&t);
	const int TM_EPOCH_YEAR = 1900;
	const int MAC_EPOCH_YEAR = 1904;
	// Clip year and day offsets to prevent dates earlier than 1-Jan-1904
	local->tm_year = std::max(MAC_EPOCH_YEAR - TM_EPOCH_YEAR, local->tm_year + PrefsFindInt32("yearofs"));
	int a4 = ((local->tm_year + TM_EPOCH_YEAR) >> 2) - !(local->tm_year & 3);
	int b4 = (MAC_EPOCH_YEAR >> 2) - !(MAC_EPOCH_YEAR & 3);
	int a100 = a4 / 25 - (a4 % 25 < 0);
	int b100 = b4 / 25 - (b4 % 25 < 0);
	int a400 = a100 >> 2;
	int b400 = b100 >> 2;
	int intervening_leap_days = (a4 - b4) - (a100 - b100) + (a400 - b400);
	uint32 days = local->tm_yday + 365 * (local->tm_year - 4) + intervening_leap_days;
	int32 dayofs = -PrefsFindInt32("dayofs");
	if(dayofs > 0 && dayofs > days)
		dayofs = days;
	return local->tm_sec + 60 * (local->tm_min + 60 * (local->tm_hour + 24 * (days - dayofs)));
}

/*
 *  Convert MacOS time to time_t (seconds since 1.1.1970)
 *
 *  This is the inverse of TimeToMacTime(): MacOS time is local wall clock
 *  time, so split it into a local date and time of day and let mktime()
 *  find the UTC offset in effect on that date (standard or daylight saving
 *  time, and historical offsets). Applying one fixed offset instead made
 *  dates move by an hour each time the guest wrote them back. Returns -1
 *  if the date cannot be represented.
 */

time_t MacTimeToTime(uint32 t)
{
	// Days since 1-Jan-1904 and time of day
	int32 days = t / 86400;
	uint32 secs = t % 86400;

	// Undo the offset prefs, as TimeToMacTime() applies them
	days -= PrefsFindInt32("dayofs");

	// Split into year and day of year, as TimeToMacTime() counts them (its
	// year offset pref keeps the day of year)
	int32 year = 1904;
	if (days < 0)
		days = 0;
	for (;;) {
		int32 year_days = ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0) ? 366 : 365;
		if (days < year_days)
			break;
		days -= year_days;
		year++;
	}

	struct tm local;
	memset(&local, 0, sizeof(local));
	local.tm_year = year - 1900 - PrefsFindInt32("yearofs");
	local.tm_mon = 0;
	local.tm_mday = days + 1;	// mktime() normalizes this to month and day
	local.tm_hour = secs / 3600;
	local.tm_min = (secs / 60) % 60;
	local.tm_sec = secs % 60;
	local.tm_isdst = -1;
	time_t out = mktime(&local);
	if (out == -1) {
		D(bug("MacTimeToTime: mktime() can't convert %u\n", t));
		return -1;
	}

#if DEBUG
	uint32 round_trip_val = TimeToMacTime(out);
	D(bug("MacTimeToTime: round trip %u -> %ld -> %u\n", t, (long)out, round_trip_val));
#endif
	return out;
}
