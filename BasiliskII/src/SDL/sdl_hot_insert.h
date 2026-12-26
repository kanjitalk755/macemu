// sdl_hot_insert.h - Shared SDL2/SDL3 hot-insert floppy & CD-ROM image helpers
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef SDL_HOT_INSERT_H
#define SDL_HOT_INSERT_H

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

#ifndef _WIN32
#include <errno.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "cdrom.h"
#include "sony.h"
#include "sys.h"

#ifdef __APPLE__
#include "utils_macosx.h"
#endif

#if !SDL_VERSION_ATLEAST(3, 0, 0) && defined(ENABLE_IMGUI)
#include "imgui_file_dialog.h"
#endif

namespace {

constexpr const char *kHotInsertDialogFilter = "dsk;img;image;hfv;iso;cdr;toast;dmg;bin;cue";

std::atomic<bool> g_hot_insert_requested(false);
std::mutex g_hot_insert_mutex;
std::string g_hot_insert_message;
std::string g_hot_insert_pending_path;
#ifndef _WIN32
int g_hot_insert_broker_fd = -1;
#endif
#if !SDL_VERSION_ATLEAST(3, 0, 0) && defined(ENABLE_IMGUI)
NativeFileDialog *g_hot_insert_dialog = nullptr;
#endif

bool hot_insert_is_sandboxed()
{
	const char *sb = std::getenv("MACEMU_SANDBOXED");
	return sb != NULL && std::strcmp(sb, "1") == 0;
}

void hot_insert_set_message(const char *msg)
{
	if (msg == NULL || msg[0] == '\0') {
		return;
	}
	std::lock_guard<std::mutex> lock(g_hot_insert_mutex);
	g_hot_insert_message = msg;
}

void hot_insert_request_dialog(void)
{
	g_hot_insert_requested.store(true);
}

void hot_insert_path(const char *path)
{
	if (path == NULL || path[0] == '\0') {
		return;
	}
	int sony_res = SonyInsertImage(path);
	if (sony_res == SONY_INSERT_OK) {
		return;
	}
	if (sony_res == SONY_INSERT_NO_DRIVE) {
		hot_insert_set_message("Eject the current floppy before mounting a new one.");
		return;
	}
	int cd_res = CDROMDrop(path);
	if (cd_res == CDROM_INSERT_NO_DRIVE) {
		hot_insert_set_message("Eject the current CD (or enable CD-ROM) before mounting a new one.");
	} else if (cd_res == CDROM_INSERT_OPEN_FAILED) {
		if (hot_insert_is_sandboxed()) {
#ifdef __APPLE__
			hot_insert_set_message("Sandboxed VM cannot open files outside the VM folder.\nUse File -> Insert Disk Image... or the Chameleon launcher button instead.");
#else
			hot_insert_set_message("Sandboxed VM cannot open files outside the VM folder.\nUse Hotkey+O or the Chameleon launcher button instead.");
#endif
		} else {
			hot_insert_set_message("Could not open disk image.");
		}
	}
}

#ifndef _WIN32
void hot_insert_handle_fd(int fd, bool read_only)
{
	void *fh = Sys_open_fd(fd, read_only, false);
	if (fh == NULL) {
		::close(fd);
		hot_insert_set_message("Could not open disk image.");
		return;
	}
	switch (SonyInsertHandle(fh)) {
	case SONY_INSERT_OK:
		return;
	case SONY_INSERT_NO_DRIVE:
		Sys_close(fh);
		hot_insert_set_message("Eject the current floppy before mounting a new one.");
		return;
	case SONY_INSERT_NOT_FLOPPY:
		if (CDROMDropHandle(fh) != CDROM_INSERT_OK) {
			Sys_close(fh);
			hot_insert_set_message("Eject the current CD (or enable CD-ROM) before mounting a new one.");
		}
		return;
	default:
		Sys_close(fh);
		hot_insert_set_message("Could not mount disk image.");
		return;
	}
}

void hot_insert_poll_broker()
{
	if (g_hot_insert_broker_fd < 0) {
		return;
	}
	int recv_flags = MSG_DONTWAIT;
#ifdef MSG_CMSG_CLOEXEC
	recv_flags |= MSG_CMSG_CLOEXEC;
#endif
	for (;;) {
		unsigned char flag = 0;
		struct iovec iov;
		iov.iov_base = &flag;
		iov.iov_len = 1;

		union {
			char buf[CMSG_SPACE(sizeof(int))];
			struct cmsghdr align;
		} ctrl;
		std::memset(&ctrl, 0, sizeof(ctrl));

		struct msghdr msg;
		std::memset(&msg, 0, sizeof(msg));
		msg.msg_iov = &iov;
		msg.msg_iovlen = 1;
		msg.msg_control = ctrl.buf;
		msg.msg_controllen = sizeof(ctrl.buf);

		ssize_t n = recvmsg(g_hot_insert_broker_fd, &msg, recv_flags);
		if (n < 0) {
			if (errno == EINTR) {
				continue;
			}
			break;
		}
		if (n == 0) {
			break;
		}
		int received_fd = -1;
		for (struct cmsghdr *cmsg = CMSG_FIRSTHDR(&msg); cmsg != NULL; cmsg = CMSG_NXTHDR(&msg, cmsg)) {
			if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SCM_RIGHTS &&
			    cmsg->cmsg_len >= CMSG_LEN(sizeof(int))) {
				std::memcpy(&received_fd, CMSG_DATA(cmsg), sizeof(int));
				break;
			}
		}
		if (received_fd >= 0) {
			fcntl(received_fd, F_SETFD, FD_CLOEXEC);
			hot_insert_handle_fd(received_fd, flag != 0);
		}
	}
}
#endif

#if SDL_VERSION_ATLEAST(3, 0, 0)
void SDLCALL hot_insert_sdl3_dialog_cb(void *userdata, const char * const *filelist, int filter)
{
	(void)userdata;
	(void)filter;
	if (filelist != NULL && filelist[0] != NULL && filelist[0][0] != '\0') {
		std::lock_guard<std::mutex> lock(g_hot_insert_mutex);
		g_hot_insert_pending_path = filelist[0];
	}
}
#endif

void hot_insert_init()
{
#ifndef _WIN32
	if (g_hot_insert_broker_fd < 0) {
		const char *env = std::getenv("CHAMELEON_INSERT_DISK_FD");
		if (env != NULL && env[0] != '\0') {
			char *endp = NULL;
			long v = std::strtol(env, &endp, 10);
			if (endp != env && *endp == '\0' && v >= 3 && v <= 65535) {
				int fd = static_cast<int>(v);
				int flags = fcntl(fd, F_GETFL, 0);
				if (flags >= 0) {
					fcntl(fd, F_SETFL, flags | O_NONBLOCK);
					fcntl(fd, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
					int one = 1;
					setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
					g_hot_insert_broker_fd = fd;
				}
			}
		}
	}
#endif
#ifdef __APPLE__
	bool has_picker = false;
#if SDL_VERSION_ATLEAST(3, 0, 0) || defined(ENABLE_IMGUI)
	has_picker = true;
#endif
	if (g_hot_insert_broker_fd >= 0) {
		has_picker = true;
	}
	if (has_picker) {
		add_insert_disk_menu_osx(hot_insert_request_dialog);
	}
#endif
}

void hot_insert_exit()
{
#ifndef _WIN32
	if (g_hot_insert_broker_fd >= 0) {
		::close(g_hot_insert_broker_fd);
		g_hot_insert_broker_fd = -1;
	}
#endif
#if !SDL_VERSION_ATLEAST(3, 0, 0) && defined(ENABLE_IMGUI)
	delete g_hot_insert_dialog;
	g_hot_insert_dialog = nullptr;
#endif
}

void hot_insert_poll(SDL_Window *window, void (*release_fullscreen)(void))
{
#ifndef _WIN32
	hot_insert_poll_broker();
#endif
#if !SDL_VERSION_ATLEAST(3, 0, 0) && defined(ENABLE_IMGUI)
	if (g_hot_insert_dialog != nullptr) {
		g_hot_insert_dialog->PumpCallbacks();
	}
#endif

	std::string pending_path;
	{
		std::lock_guard<std::mutex> lock(g_hot_insert_mutex);
		if (!g_hot_insert_pending_path.empty()) {
			pending_path.swap(g_hot_insert_pending_path);
		}
	}
	if (!pending_path.empty()) {
		hot_insert_path(pending_path.c_str());
	}

	std::string msg;
	{
		std::lock_guard<std::mutex> lock(g_hot_insert_mutex);
		if (!g_hot_insert_message.empty()) {
			msg.swap(g_hot_insert_message);
		}
	}
	if (!msg.empty()) {
		if (release_fullscreen != NULL) {
			release_fullscreen();
		}
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Insert Disk Image", msg.c_str(), window);
	}

	if (!g_hot_insert_requested.exchange(false)) {
		return;
	}

	if (release_fullscreen != NULL) {
		release_fullscreen();
	}

#ifndef _WIN32
	if (g_hot_insert_broker_fd >= 0) {
		const char req = 'P';
		int send_flags = 0;
#ifdef MSG_NOSIGNAL
		send_flags |= MSG_NOSIGNAL;
#endif
		ssize_t n = send(g_hot_insert_broker_fd, &req, 1, send_flags);
		if (n == 1) {
			return;
		}
		if (errno != EAGAIN && errno != EWOULDBLOCK) {
			::close(g_hot_insert_broker_fd);
			g_hot_insert_broker_fd = -1;
		} else {
			return;
		}
	}
#endif

	if (hot_insert_is_sandboxed()) {
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Insert Disk Image",
		                         "Cannot open file picker: the Chameleon launcher connection is closed.", window);
		return;
	}

#if SDL_VERSION_ATLEAST(3, 0, 0)
	static const SDL_DialogFileFilter filters[] = {
		{ "Disk Images", kHotInsertDialogFilter },
		{ "All Files", "*" }
	};
	SDL_ShowOpenFileDialog(hot_insert_sdl3_dialog_cb, NULL, window, filters, 2, NULL, false);
#elif defined(ENABLE_IMGUI)
	if (g_hot_insert_dialog == nullptr) {
		g_hot_insert_dialog = new NativeFileDialog();
	}
	if (!g_hot_insert_dialog->IsOpen()) {
		g_hot_insert_dialog->OpenFile(
			window,
			"",
			{{"Disk Images", kHotInsertDialogFilter}, {"All Files", "*"}},
			[](const std::string &selected) {
				if (!selected.empty()) {
					hot_insert_path(selected.c_str());
				}
			});
	}
#endif
}

} // namespace

#endif // SDL_HOT_INSERT_H
