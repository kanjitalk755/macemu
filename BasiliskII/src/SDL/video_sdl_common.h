/*
 *  video_sdl_common.h - Shared SDL-version-agnostic helpers for SDL video drivers
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef VIDEO_SDL_COMMON_H
#define VIDEO_SDL_COMMON_H

static inline int get_customized_color_depth(int default_depth)
{
	int display_color_depth = PrefsFindInt32("displaycolordepth");

	D(bug("Get displaycolordepth %d\n", display_color_depth));

	if (display_color_depth == 0) {
		return default_depth;
	}
	switch (display_color_depth) {
	case 8:
		return VIDEO_DEPTH_8BIT;
	case 15:
	case 16:
		return VIDEO_DEPTH_16BIT;
	case 24:
	case 32:
		return VIDEO_DEPTH_32BIT;
	default:
		return default_depth;
	}
}

/*
 *  Windows message handler
 */

#ifdef WIN32
SS_NS_END
#include <dbt.h>
extern void SysMediaArrived(void);
extern void SysMediaRemoved(void);
extern HWND GetMainWindowHandle(void);
SS_NS_BEGIN
static WNDPROC sdl_window_proc = NULL;				// Window proc used by SDL

static LRESULT CALLBACK windows_message_handler(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg) {
	case WM_DEVICECHANGE:
		if (wParam == DBT_DEVICEREMOVECOMPLETE) {
			DEV_BROADCAST_HDR *p = (DEV_BROADCAST_HDR *)lParam;
			if (p->dbch_devicetype == DBT_DEVTYP_VOLUME) {
				SysMediaRemoved();
			}
		} else if (wParam == DBT_DEVICEARRIVAL) {
			DEV_BROADCAST_HDR *p = (DEV_BROADCAST_HDR *)lParam;
			if (p->dbch_devicetype == DBT_DEVTYP_VOLUME) {
				SysMediaArrived();
			}
		}
		return 0;

	default:
		if (sdl_window_proc) {
			return CallWindowProc(sdl_window_proc, hwnd, msg, wParam, lParam);
		}
	}

	return DefWindowProc(hwnd, msg, wParam, lParam);
}
#endif

/*
 *  SheepShaver glue
 */

#ifdef SHEEPSHAVER
// Color depth modes type
typedef int video_depth;

// 1, 2, 4 and 8 bit depths use a color palette
static inline bool IsDirectMode(VIDEO_MODE const &mode)
{
	return ::IsDirectMode(mode.viAppleMode);
}

// Abstract base class representing one (possibly virtual) monitor
// ("monitor" = rectangular display with a contiguous frame buffer)
class monitor_desc {
public:
	monitor_desc(const vector<VIDEO_MODE> &available_modes, video_depth default_depth, uint32 default_id) {}
	virtual ~monitor_desc() {}

	// Get current Mac frame buffer base address
	uint32 get_mac_frame_base(void) const {return screen_base;}

	// Set Mac frame buffer base address (called from switch_to_mode())
	void set_mac_frame_base(uint32 base) {screen_base = base;}

	// Get current video mode
	const VIDEO_MODE &get_current_mode(void) const {return VModes[cur_mode];}

	// Called by the video driver to switch the video mode on this display
	// (must call set_mac_frame_base())
	virtual void switch_to_current_mode(void) = 0;

	// Called by the video driver to set the color palette (in indexed modes)
	virtual void set_palette(uint8 *pal, int num) = 0;

	// Called by the video driver to set the gamma table
	virtual void set_gamma(uint8 *gamma, int num) = 0;
};

// Find Apple mode matching best specified dimensions
static inline int find_apple_resolution(int xsize, int ysize)
{
	if (xsize == 640 && ysize == 480) {
		return APPLE_640x480;
	}
	if (xsize == 800 && ysize == 600) {
		return APPLE_800x600;
	}
	if (xsize == 1024 && ysize == 768) {
		return APPLE_1024x768;
	}
	if (xsize == 1152 && ysize == 768) {
		return APPLE_1152x768;
	}
	if (xsize == 1152 && ysize == 900) {
		return APPLE_1152x900;
	}
	if (xsize == 1280 && ysize == 1024) {
		return APPLE_1280x1024;
	}
	if (xsize == 1600 && ysize == 1200) {
		return APPLE_1600x1200;
	}
	return APPLE_CUSTOM;
}

// Display error alert
static inline void ErrorAlert(int error)
{
	::ErrorAlert(GetString(error));
}
#endif

// Find palette size for given color depth
static inline int palette_size(int mode)
{
	switch (mode) {
	case VIDEO_DEPTH_1BIT: return 2;
	case VIDEO_DEPTH_2BIT: return 4;
	case VIDEO_DEPTH_4BIT: return 16;
	case VIDEO_DEPTH_8BIT: return 256;
	case VIDEO_DEPTH_16BIT: return 32;
	case VIDEO_DEPTH_32BIT: return 256;
	default: return 0;
	}
}

// Map video_mode depth ID to numerical depth value
static inline int mac_depth_of_video_depth(int video_depth)
{
	int depth = -1;
	switch (video_depth) {
	case VIDEO_DEPTH_1BIT:
		depth = 1;
		break;
	case VIDEO_DEPTH_2BIT:
		depth = 2;
		break;
	case VIDEO_DEPTH_4BIT:
		depth = 4;
		break;
	case VIDEO_DEPTH_8BIT:
		depth = 8;
		break;
	case VIDEO_DEPTH_16BIT:
		depth = 16;
		break;
	case VIDEO_DEPTH_32BIT:
		depth = 32;
		break;
	default:
		abort();
	}
	return depth;
}

// Map video_mode depth ID to SDL screen depth
static inline int sdl_depth_of_video_depth(int video_depth)
{
	return (video_depth <= VIDEO_DEPTH_8BIT) ? 8 : mac_depth_of_video_depth(video_depth);
}

// Build window title string (including sandbox decoration and mouse-grab hint)
static inline std::string build_sdl_window_title(bool mouse_grabbed)
{
	const char *title = PrefsFindString("title");
	std::string s = title ? title : GetString(STR_WINDOW_TITLE);
	PlatformDecorateSandboxedTitle(s);
	if (mouse_grabbed) {
		s += GetString(STR_WINDOW_TITLE_GRABBED_PRE);
		int hotkey = PrefsFindInt32("hotkey");
		hotkey = hotkey ? hotkey : 1;
		if (hotkey & 1) {
			s += GetString(STR_WINDOW_TITLE_GRABBED1);
		}
		if (hotkey & 2) {
			s += GetString(STR_WINDOW_TITLE_GRABBED2);
		}
		if (hotkey & 4) {
			s += GetString(STR_WINDOW_TITLE_GRABBED4);
		}
		s += GetString(STR_WINDOW_TITLE_GRABBED_POST);
	}
	return s;
}

// Migrate preferences items (XXX to be handled in MigratePrefs())
static inline void migrate_screen_prefs(void)
{
#ifdef SHEEPSHAVER
	// Look-up priorities are: "screen", "screenmodes", "windowmodes".
	if (PrefsFindString("screen")) {
		return;
	}

	uint32 window_modes = PrefsFindInt32("windowmodes");
	uint32 screen_modes = PrefsFindInt32("screenmodes");
	int width = 0, height = 0;
	if (screen_modes) {
		static const struct {
			int id;
			int width;
			int height;
		}
		modes[] = {
			{  1,	 640,	 480 },
			{  2,	 800,	 600 },
			{  4,	1024,	 768 },
			{ 64,	1152,	 768 },
			{  8,	1152,	 900 },
			{ 16,	1280,	1024 },
			{ 32,	1600,	1200 },
			{ 0, }
		};
		for (int i = 0; modes[i].id != 0; i++) {
			if (screen_modes & modes[i].id) {
				if (width < modes[i].width && height < modes[i].height) {
					width = modes[i].width;
					height = modes[i].height;
				}
			}
		}
	} else {
		if (window_modes & 1) {
			width = 640;
			height = 480;
		}
		if (window_modes & 2) {
			width = 800;
			height = 600;
		}
	}
	if (width && height) {
		char str[32];
		snprintf(str, sizeof(str), "%s/%d/%d", screen_modes ? "dga" : "win", width, height);
		PrefsReplaceString("screen", str);
	}
#endif
}

// Load SDL keycode translation table from preferences keycode file
static inline bool load_sdl_keycodes(const char *video_driver, const char *primary_file,
	const char *fallback_file, int invalid_code, int keycode_table[256])
{
	if (!PrefsFindBool("keycodes")) {
		return false;
	}

	// Get keycode file path from preferences
	const char *kc_path = PrefsFindString("keycodefile");
	const char *open_path = (kc_path && *kc_path) ? kc_path : primary_file;

	// Open keycode table
	FILE *f = fopen(open_path, "r");
	if (f == NULL && fallback_file != NULL) {
		f = fopen(fallback_file, "r");
	}
	if (f == NULL) {
		char str[256];
		snprintf(str, sizeof(str), GetString(STR_KEYCODE_FILE_WARN), open_path, strerror(errno));
		WarningAlert(str);
		return false;
	}

	// Default translation table
	for (int i = 0; i < 256; i++) {
		keycode_table[i] = invalid_code;
	}

	// Search for server vendor string, then read keycodes
	bool video_driver_found = false;
	char line[256];
	int n_keys = 0;
	while (fgets(line, sizeof(line) - 1, f)) {
		// Read line
		int len = strlen(line);
		if (len == 0) {
			continue;
		}
		line[len - 1] = 0;

		// Comments begin with "#" or ";"
		if (line[0] == '#' || line[0] == ';' || line[0] == 0) {
			continue;
		}

		if (video_driver_found) {
			// Skip aliases as long as we have not read keycodes yet
			// Otherwise, it's another mapping and we have to stop
			static const char sdl_str[] = "sdl";
			if (strncmp(line, sdl_str, sizeof(sdl_str) - 1) == 0 && n_keys == 0) {
				continue;
			}

			// Read keycode
			int x_code, mac_code;
			if (sscanf(line, "%d %d", &x_code, &mac_code) == 2) {
				keycode_table[x_code & 0xff] = mac_code;
				n_keys++;
			} else {
				break;
			}
		} else {
			// Search for SDL video driver string
			static const char sdl_str[] = "sdl";
			if (strncmp(line, sdl_str, sizeof(sdl_str) - 1) == 0) {
				char *p = line + sizeof(sdl_str);
				if (video_driver && strstr(video_driver, p) == video_driver) {
					video_driver_found = true;
				}
			}
		}
	}

	// Keycode file completely read
	fclose(f);

	// Vendor not found? Then display warning
	if (!video_driver_found) {
		char str[256];
		snprintf(str, sizeof(str), GetString(STR_KEYCODE_VENDOR_WARN), video_driver ? video_driver : "", open_path);
		WarningAlert(str);
		return false;
	}

	D(bug("Using SDL/%s keycodes table, %d key mappings\n", video_driver ? video_driver : "", n_keys));
	return true;
}

static inline int modify_opt_cmd(int code)
{
	static bool f, c;
	if (!f) {
		f = true;
		c = PrefsFindBool("swap_opt_cmd");
	}
	if (c) {
		switch (code) {
		case 0x37: return 0x3a;
		case 0x3a: return 0x37;
		}
	}
	return code;
}

#endif // VIDEO_SDL_COMMON_H
