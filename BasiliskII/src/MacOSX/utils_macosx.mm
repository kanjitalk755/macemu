/*
 *	utils_macosx.mm - Mac OS X utility functions.
 *
 *  Copyright (C) 2011 Alexei Svitkine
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

#include <Cocoa/Cocoa.h>
#include "sysdeps.h"
#include <SDL.h>
#include "utils_macosx.h"

#if SDL_VERSION_ATLEAST(2, 0, 0) && !SDL_VERSION_ATLEAST(3, 0, 0)
#include <SDL_syswm.h>
#endif

#include <sys/sysctl.h>

#if SDL_VERSION_ATLEAST(2, 0, 0)
#include <Metal/Metal.h>

bool MetalIsAvailable() {
	const int EL_CAPITAN = 15; // Darwin major version of El Capitan
	char s[16];
	size_t size = sizeof(s);
	int v;
	if (sysctlbyname("kern.osrelease", s, &size, NULL, 0) || sscanf(s, "%d", &v) != 1 || v < EL_CAPITAN) return false;
	id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
	bool r = dev != nil;
	[dev release];
	return r;
}

void disable_SDL2_macosx_menu_bar_keyboard_shortcuts() {
	for (NSMenuItem * menu_item in [NSApp mainMenu].itemArray) {
		if (menu_item.hasSubmenu) {
			for (NSMenuItem * sub_item in menu_item.submenu.itemArray) {
				sub_item.keyEquivalent = @"";
				sub_item.keyEquivalentModifierMask = 0;
			}
		}
		if ([menu_item.title isEqualToString:@"View"]) {
			[[NSApp mainMenu] removeItem:menu_item];
			break;
		}
	}
}

static NSWindow *get_nswindow(SDL_Window *window) {
#if SDL_VERSION_ATLEAST(3, 0, 0)
	SDL_PropertiesID props = SDL_GetWindowProperties(window);
	return (NSWindow *)SDL_GetPointerProperty(props, "SDL.window.cocoa.window", NULL);
#else
	SDL_SysWMinfo wmInfo;
	SDL_VERSION(&wmInfo.version);
	return SDL_GetWindowWMInfo(window, &wmInfo) ? wmInfo.info.cocoa.window : nil;
#endif
}

bool is_fullscreen_osx(SDL_Window * window)
{
	if (!window) {
		return false;
	}
	
	const NSWindowStyleMask styleMask = [get_nswindow(window) styleMask];
	return (styleMask & NSWindowStyleMaskFullScreen) != 0;
}

#endif // SDL_VERSION_ATLEAST(2, 0, 0)

#if SDL_VERSION_ATLEAST(3, 0, 0) && defined(VIDEO_CHROMAKEY)

// from https://github.com/zydeco/macemu/tree/rootless/

void make_window_transparent(SDL_Window *window)
{
	if (!window) {
		return;
	}
	NSWindow *cocoaWindow = get_nswindow(window);
	static bool observing;
    if (!observing) {
		cocoaWindow.level = NSMainMenuWindowLevel + 1;
        NSNotificationCenter *nc = [NSNotificationCenter defaultCenter];
        [nc addObserverForName:NSWindowDidBecomeKeyNotification object:cocoaWindow queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification * _Nonnull note) {
            NSWindow *window = (NSWindow *)note.object;
            window.level = NSMainMenuWindowLevel + 1;
        }];
        [nc addObserverForName:NSWindowDidResignKeyNotification object:cocoaWindow queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification * _Nonnull note) {
            NSWindow *window = (NSWindow *)note.object;
            // hack for window to be sent behind new key window
            [window setIsVisible:NO];
            [window setLevel:NSNormalWindowLevel];
            [window setIsVisible:YES];
        }];
        observing = true;
    }
}

void set_mouse_ignore(SDL_Window *window, int flag) {
	if (!window) {
		return;
	}
	dispatch_async(dispatch_get_main_queue(), ^{
		get_nswindow(window).ignoresMouseEvents = flag;
	});
}

#endif // SDL_VERSION_ATLEAST(3, 0, 0) && defined(VIDEO_CHROMAKEY)

void set_menu_bar_visible_osx(bool visible)
{
	[NSMenu setMenuBarVisible:(visible ? YES : NO)];
}

@interface InsertDiskMenuTarget : NSObject {
@public
	void (*action_)(void);
}
- (void)insertDisk:(id)sender;
@end

@implementation InsertDiskMenuTarget
- (void)insertDisk:(id)sender
{
	(void)sender;
	if (action_ != NULL) {
		action_();
	}
}
@end

void add_insert_disk_menu_osx(void (*action)(void))
{
	static InsertDiskMenuTarget *target = nil;
	NSMenu *main_menu = [NSApp mainMenu];
	if (target != nil || main_menu == nil) {
		return;
	}
	NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
	target = [[InsertDiskMenuTarget alloc] init];
	target->action_ = action;
	NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:@"Insert Disk Image..."
	                                              action:@selector(insertDisk:)
	                                       keyEquivalent:@""];
	[item setTarget:target];
	NSMenuItem *file_item = [main_menu itemWithTitle:@"File"];
	if (file_item != nil && [file_item submenu] != nil) {
		[[file_item submenu] addItem:item];
	} else {
		NSMenu *menu = [[NSMenu alloc] initWithTitle:@"File"];
		[menu addItem:item];
		NSMenuItem *menu_item = [[NSMenuItem alloc] initWithTitle:@"File"
		                                                   action:nil
		                                            keyEquivalent:@""];
		[menu_item setSubmenu:menu];
		[menu release];
		int idx = ([main_menu numberOfItems] > 0) ? 1 : 0;
		[main_menu insertItem:menu_item atIndex:idx];
		[menu_item release];
	}
	[item release];
	[pool release];
}

void set_current_directory()
{
	NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
	chdir([[[[NSBundle mainBundle] bundlePath] stringByDeletingLastPathComponent] UTF8String]);
	[pool release];
}

#ifdef NSINTEGER_DEFINED
typedef NSInteger IWPageIndex;
#else
typedef int IWPageIndex;
#endif

@interface ImageWriterPDFPrintView : NSView {
	CGPDFDocumentRef doc_;
	size_t pageCount_;
	NSString *jobTitle_;
}
- (id)initWithPDFDocument:(CGPDFDocumentRef)doc jobTitle:(NSString *)title;
@end

@implementation ImageWriterPDFPrintView

- (id)initWithPDFDocument:(CGPDFDocumentRef)doc jobTitle:(NSString *)title
{
	NSRect initialFrame = NSMakeRect(0, 0, 612, 792);
	size_t count = (doc != NULL) ? CGPDFDocumentGetNumberOfPages(doc) : 0;
	if (count > 0) {
		double maxW = 0.0;
		double maxH = 0.0;
		for (size_t i = 1; i <= count; i++) {
			CGPDFPageRef p = CGPDFDocumentGetPage(doc, i);
			if (p != NULL) {
				CGRect box = CGPDFPageGetBoxRect(p, kCGPDFMediaBox);
				if (box.size.width > maxW) {
					maxW = box.size.width;
				}
				if (box.size.height > maxH) {
					maxH = box.size.height;
				}
			}
		}
		if (maxW > 0.0 && maxH > 0.0) {
			initialFrame = NSMakeRect(0, 0, maxW, maxH);
		}
	}
	self = [super initWithFrame:initialFrame];
	if (self != nil) {
		doc_ = CGPDFDocumentRetain(doc);
		pageCount_ = count;
		jobTitle_ = [title copy];
	}
	return self;
}

- (void)dealloc
{
	if (doc_ != NULL) {
		CGPDFDocumentRelease(doc_);
		doc_ = NULL;
	}
	[jobTitle_ release];
	[super dealloc];
}

- (NSString *)printJobTitle
{
	return (jobTitle_ != nil) ? jobTitle_ : @"ImageWriter II Document";
}

- (BOOL)knowsPageRange:(NSRangePointer)range
{
	range->location = 1;
	range->length = pageCount_;
	return (pageCount_ > 0) ? YES : NO;
}

- (NSRect)rectForPage:(IWPageIndex)page
{
	if (doc_ == NULL || page < 1 || (size_t)page > pageCount_) {
		return [self bounds];
	}
	CGPDFPageRef pdfPage = CGPDFDocumentGetPage(doc_, (size_t)page);
	if (pdfPage == NULL) {
		return [self bounds];
	}
	CGRect box = CGPDFPageGetBoxRect(pdfPage, kCGPDFMediaBox);
	return NSMakeRect(0, 0, box.size.width, box.size.height);
}

- (void)drawRect:(NSRect)dirtyRect
{
	(void)dirtyRect;
	if (doc_ == NULL) {
		return;
	}
	IWPageIndex page = [[NSPrintOperation currentOperation] currentPage];
	if (page < 1 || (size_t)page > pageCount_) {
		return;
	}
	CGPDFPageRef pdfPage = CGPDFDocumentGetPage(doc_, (size_t)page);
	if (pdfPage == NULL) {
		return;
	}
	NSGraphicsContext *nsCtx = [NSGraphicsContext currentContext];
	if (nsCtx == nil) {
		return;
	}
#if defined(MAC_OS_X_VERSION_10_10) && MAC_OS_X_VERSION_MIN_REQUIRED >= MAC_OS_X_VERSION_10_10
	CGContextRef ctx = [nsCtx CGContext];
#else
	CGContextRef ctx = (CGContextRef)[nsCtx graphicsPort];
#endif
	if (ctx == NULL) {
		return;
	}
	CGRect box = CGPDFPageGetBoxRect(pdfPage, kCGPDFMediaBox);
	CGContextSaveGState(ctx);
	CGContextSetRGBFillColor(ctx, 1.0, 1.0, 1.0, 1.0);
	CGContextFillRect(ctx, CGRectMake(0, 0, box.size.width, box.size.height));
	CGContextDrawPDFPage(ctx, pdfPage);
	CGContextRestoreGState(ctx);
}

@end

@interface ImageWriterPrintRunner : NSObject {
	NSData *pdfData_;
	NSString *jobTitle_;
}
- (id)initWithPDFData:(NSData *)data jobTitle:(NSString *)title;
- (void)runPrintJob;
@end

@implementation ImageWriterPrintRunner

- (id)initWithPDFData:(NSData *)data jobTitle:(NSString *)title
{
	self = [super init];
	if (self != nil) {
		pdfData_ = [data retain];
		jobTitle_ = [title copy];
	}
	return self;
}

- (void)dealloc
{
	[pdfData_ release];
	[jobTitle_ release];
	[super dealloc];
}

- (void)runPrintJob
{
	if (pdfData_ == nil || [pdfData_ length] == 0) {
		return;
	}
	CGDataProviderRef provider = CGDataProviderCreateWithCFData((CFDataRef)pdfData_);
	if (provider == NULL) {
		return;
	}
	CGPDFDocumentRef doc = CGPDFDocumentCreateWithProvider(provider);
	if (doc == NULL || CGPDFDocumentGetNumberOfPages(doc) == 0) {
		if (doc != NULL) {
			CGPDFDocumentRelease(doc);
		}
		CGDataProviderRelease(provider);
		return;
	}

	NSPrintInfo *printInfo = [[[NSPrintInfo sharedPrintInfo] copy] autorelease];
	CGPDFPageRef firstPage = CGPDFDocumentGetPage(doc, 1);
	if (firstPage != NULL) {
		CGRect firstBox = CGPDFPageGetBoxRect(firstPage, kCGPDFMediaBox);
		if (firstBox.size.width > 0.0 && firstBox.size.height > 0.0) {
			[printInfo setPaperSize:NSMakeSize(firstBox.size.width, firstBox.size.height)];
		}
	}
	[printInfo setLeftMargin:0.0];
	[printInfo setRightMargin:0.0];
	[printInfo setTopMargin:0.0];
	[printInfo setBottomMargin:0.0];
#if defined(MAC_OS_X_VERSION_10_14) && MAC_OS_X_VERSION_MIN_REQUIRED >= MAC_OS_X_VERSION_10_14
	[printInfo setHorizontalPagination:NSPrintingPaginationModeFit];
	[printInfo setVerticalPagination:NSPrintingPaginationModeFit];
#else
	[printInfo setHorizontalPagination:NSFitPagination];
	[printInfo setVerticalPagination:NSFitPagination];
#endif

	ImageWriterPDFPrintView *view = [[[ImageWriterPDFPrintView alloc] initWithPDFDocument:doc jobTitle:jobTitle_] autorelease];
	NSPrintOperation *op = [NSPrintOperation printOperationWithView:view printInfo:printInfo];
	[op setShowsPrintPanel:YES];
	[op setShowsProgressPanel:YES];
	[NSApp activateIgnoringOtherApps:YES];
	[op runOperation];

	CGPDFDocumentRelease(doc);
	CGDataProviderRelease(provider);
}

@end

bool MacOSXPrintPDFData(const uint8 *pdf_data, size_t pdf_len, const char *job_title)
{
	if (pdf_data == NULL || pdf_len == 0) {
		return false;
	}
	NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
	NSData *data = [[NSData alloc] initWithBytes:pdf_data length:pdf_len];
	NSString *title = (job_title != NULL && job_title[0] != '\0')
		? [NSString stringWithUTF8String:job_title]
		: @"ImageWriter II Document";
	ImageWriterPrintRunner *runner = [[ImageWriterPrintRunner alloc] initWithPDFData:data jobTitle:title];
	[data release];
	if (runner == nil) {
		[pool release];
		return false;
	}
	[runner performSelectorOnMainThread:@selector(runPrintJob)
	                         withObject:nil
	                      waitUntilDone:NO
	                              modes:[NSArray arrayWithObject:NSDefaultRunLoopMode]];
	[runner release];
	[pool release];
	return true;
}
