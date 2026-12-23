// chameleon_icon_macos.mm - macOS Dock icon switcher for Chameleon VM processes
// SPDX-License-Identifier: GPL-2.0-or-later

#import <AppKit/AppKit.h>
#include <AvailabilityMacros.h>

#include <cstring>
#include "chameleon_icon.h"
#include "chameleon_icon_data.h"

void ChameleonSetMacOSDockIcon(bool is_ppc)
{
	static int last_mode = -1;
	const int mode = is_ppc ? 1 : 0;
	if (last_mode == mode) {
		return;
	}

	NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
	NSImage *icon = nil;
	NSString *name = is_ppc ? @"SheepShaver" : @"BasiliskII";
	NSString *path = [[NSBundle mainBundle] pathForResource:name ofType:@"icns"];
	if (path) {
		icon = [[NSImage alloc] initWithContentsOfFile:path];
	}

	// Fallback when running the bare binary outside Chameleon.app
	if (!icon) {
		const unsigned char *rgba = is_ppc ? kSheepShaverIconRGBA : kBasiliskIIIconRGBA;
		NSBitmapImageRep *rep = [[NSBitmapImageRep alloc]
			initWithBitmapDataPlanes:NULL
			              pixelsWide:CHAMELEON_ICON_WIDTH
			              pixelsHigh:CHAMELEON_ICON_HEIGHT
			           bitsPerSample:8
			         samplesPerPixel:4
			                hasAlpha:YES
			                isPlanar:NO
			          colorSpaceName:NSDeviceRGBColorSpace
#if defined(MAC_OS_X_VERSION_10_12) && MAC_OS_X_VERSION_MAX_ALLOWED >= MAC_OS_X_VERSION_10_12
			            bitmapFormat:NSBitmapFormatAlphaNonpremultiplied
#else
			            bitmapFormat:NSAlphaNonpremultipliedBitmapFormat
#endif
			             bytesPerRow:CHAMELEON_ICON_WIDTH * 4
			            bitsPerPixel:32];
		if (rep) {
			memcpy([rep bitmapData], rgba, CHAMELEON_ICON_WIDTH * CHAMELEON_ICON_HEIGHT * 4);
			icon = [[NSImage alloc] initWithSize:NSMakeSize(CHAMELEON_ICON_WIDTH, CHAMELEON_ICON_HEIGHT)];
			[icon addRepresentation:rep];
			[rep release];
		}
	}

	NSApplication *app = [NSApplication sharedApplication];
	if (icon) {
		[app setApplicationIconImage:icon];
		last_mode = mode;
		[icon release];
	}
#if defined(MAC_OS_X_VERSION_MIN_REQUIRED) && MAC_OS_X_VERSION_MIN_REQUIRED < 1090
	static bool activated = false;
	if (!activated) {
		[app activateIgnoringOtherApps:YES];
		activated = true;
	}
#endif
	[pool release];
}
