/*
 *  test_timeconv.cpp - Check that MacTimeToTime() is the inverse of
 *  TimeToMacTime(), so file dates in the shared folder (extfs) do not move
 *  when the guest writes back the dates it read
 *
 *  The two functions are taken from macos_util.cpp by the Makefile.
 *  Usage: test_xx <TZ>   (empty TZ: the system time zone)
 */

#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <algorithm>

typedef uint32_t uint32;
typedef int32_t int32;
static int32 yearofs, dayofs;
static int32 PrefsFindInt32(const char *name)
{
	return strcmp(name, "yearofs") == 0 ? yearofs : strcmp(name, "dayofs") == 0 ? dayofs : 0;
}
#define D(x)
#define DEBUG 0

#include EXTRACT

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { if (failures++ < 10) { printf("  FAIL: "); printf(__VA_ARGS__); printf("\n"); } } } while (0)

static bool leap(int y)
{
	return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

// Mac time of a local wall clock date, computed independently
static uint32 mac_local(int y, int mon, int d, int h, int mi, int s)
{
	int64_t days = 0;
	for (int yy = 1904; yy < y; yy++)
		days += leap(yy) ? 366 : 365;
	static const int mdays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
	for (int m = 1; m < mon; m++)
		days += mdays[m - 1] + (m == 2 && leap(y));
	days += d - 1;
	return (uint32)(((days * 24 + h) * 60 + mi) * 60 + s);
}

int main(int argc, char **argv)
{
	const char *zone = argc > 1 ? argv[1] : "";
	if (*zone) {
#ifdef _WIN32
		_putenv_s("TZ", zone);
#else
		setenv("TZ", zone, 1);
#endif
	}
	tzset();

	// 1. Every hour (plus a drift of 17 s) from 1990 to 2037: the Mac date
	//    must survive host -> Mac -> host -> Mac, and the host time must come
	//    back unless it lies in the hour repeated at the end of daylight
	//    saving time (then it may be off by that hour, with the same Mac date)
	int repeated = 0;
	for (time_t t = 631152000; t < 2145916800; t += 3600 + 17) {
		uint32 m = TimeToMacTime(t);
		time_t back = MacTimeToTime(m);
		CHECK(back != -1, "MacTimeToTime(%u) failed", m);
		CHECK(TimeToMacTime(back) == m, "t=%lld: Mac %u -> %lld -> Mac %u", (long long)t, m, (long long)back, TimeToMacTime(back));
		if (back != t) {
			repeated++;
			CHECK(llabs((long long)(back - t)) <= 3600, "t=%lld came back as %lld", (long long)t, (long long)back);
		}
	}

	// 2. A local date set in the guest gives the same local date on the host
	static const int dates[][6] = {
		{2026, 1, 15, 12, 0, 0}, {2026, 7, 15, 14, 30, 5}, {1999, 12, 31, 23, 59, 59},
		{2000, 2, 29, 0, 0, 0}, {1985, 6, 1, 8, 0, 0}, {2036, 3, 1, 1, 2, 3},
	};
	for (unsigned i = 0; i < sizeof(dates) / sizeof(dates[0]); i++) {
		const int *d = dates[i];
		uint32 m = mac_local(d[0], d[1], d[2], d[3], d[4], d[5]);
		time_t t = MacTimeToTime(m);
		struct tm *l = localtime(&t);
		CHECK(l && l->tm_year + 1900 == d[0] && l->tm_mon + 1 == d[1] && l->tm_mday == d[2] &&
		      l->tm_hour == d[3] && l->tm_min == d[4] && l->tm_sec == d[5],
		      "%04d-%02d-%02d %02d:%02d:%02d local came back as %s", d[0], d[1], d[2], d[3], d[4], d[5], l ? asctime(l) : "?\n");
		CHECK(TimeToMacTime(t) == m, "Mac date of %04d-%02d-%02d changed", d[0], d[1], d[2]);
	}

	// 3. The offset prefs: applied on the way in, undone on the way out
	yearofs = -10; dayofs = 3;
	for (time_t t = 946684800; t < 1893456000; t += 86400 * 7 + 3600 + 13) {
		uint32 m = TimeToMacTime(t);
		time_t back = MacTimeToTime(m);
		CHECK(TimeToMacTime(back) == m, "offsets: t=%lld: Mac %u -> %lld -> Mac %u", (long long)t, m, (long long)back, TimeToMacTime(back));
		CHECK(llabs((long long)(back - t)) <= 3600 + 86400, "offsets: t=%lld came back as %lld", (long long)t, (long long)back);
	}
	yearofs = dayofs = 0;

	printf("%-18s %s (%d times in a repeated hour)\n", *zone ? zone : "(system)", failures ? "FAIL" : "ok", repeated);
	return failures ? 1 : 0;
}
