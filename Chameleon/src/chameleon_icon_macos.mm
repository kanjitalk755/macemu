// chameleon_icon_macos.mm - macOS Dock icon switcher for Chameleon VM processes
// SPDX-License-Identifier: GPL-2.0-or-later

#import <AppKit/AppKit.h>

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

	@autoreleasepool {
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
				            bitmapFormat:NSBitmapFormatAlphaNonpremultiplied
				             bytesPerRow:CHAMELEON_ICON_WIDTH * 4
				            bitsPerPixel:32];
			if (rep) {
				memcpy([rep bitmapData], rgba, CHAMELEON_ICON_WIDTH * CHAMELEON_ICON_HEIGHT * 4);
				icon = [[NSImage alloc] initWithSize:NSMakeSize(CHAMELEON_ICON_WIDTH, CHAMELEON_ICON_HEIGHT)];
				[icon addRepresentation:rep];
#if !__has_feature(objc_arc)
				[rep release];
#endif
			}
		}

		if (icon) {
			NSApplication *app = [NSApplication sharedApplication];
			[app setApplicationIconImage:icon];
			last_mode = mode;
#if !__has_feature(objc_arc)
			[icon release];
#endif
		}
	}
}
