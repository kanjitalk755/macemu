// display_mode_controller.cpp - Display-mode state & subscriber broadcast
// (C) 2026 Sierra Burkhart (sierra760)
// SPDX-License-Identifier: GPL-2.0-or-later

#include "sysdeps.h"
#ifdef ENABLE_GFXACCEL
#include "display_mode_controller.h"

#include <atomic>
#include <cstring>
#include <mutex>
#include <vector>

static std::mutex s_write_mutex;
static std::atomic<const DMCModeSnapshot *> s_current(NULL);
static DMCModeSnapshot s_snap_ring[4];
static uint32_t s_snap_cursor = 0;

static bool s_initialized = false;
static uint32_t s_next_generation = 1;
static std::vector<DMCSubscriber> s_subscribers;

static bool s_mode_switch_prepared = false;
static DMCModeDesc s_mode_switch_requested = {};

static int32_t dmc_validate_mode_desc(const DMCModeDesc *m)
{
	if (!m || m->width == 0 || m->width > 4096 || m->height == 0 || m->height > 4096) {
		return kDMCErrInvalidModeDesc;
	}
	switch (m->depth) {
		case 1: case 2: case 4: case 8: case 16: case 32: break;
		default: return kDMCErrInvalidModeDesc;
	}
	if (m->row_bytes == 0 || m->pitch < m->row_bytes) {
		return kDMCErrInvalidModeDesc;
	}
	return kDMCNoErr;
}

static bool dmc_same_geometry(const DMCModeDesc *a, const DMCModeDesc *b)
{
	return a && b && a->width == b->width && a->height == b->height &&
		   a->depth == b->depth && a->row_bytes == b->row_bytes && a->pitch == b->pitch;
}

static DMCModeSnapshot *dmc_next_snapshot(const DMCModeDesc *m, uint32_t owner)
{
	DMCModeSnapshot *s = &s_snap_ring[(s_snap_cursor++) & 3u];
	s->generation       = s_next_generation++;
	s->width            = m->width;
	s->height           = m->height;
	s->depth            = m->depth;
	s->row_bytes        = m->row_bytes;
	s->pitch            = m->pitch;
	s->vbl_usec         = m->vbl_usec;
	s->active_owner     = owner;
	s->screen_base_mac  = m->screen_base_mac;
	s->screen_base_host = m->screen_base_host;
	return s;
}

static void dmc_fire_exit(const DMCModeSnapshot *outgoing)
{
	for (const DMCSubscriber &sub : s_subscribers) {
		if (sub.on_mode_exit) {
			(void)sub.on_mode_exit(outgoing, sub.ctx);
		}
	}
}

static int32_t dmc_fire_enter(const DMCModeSnapshot *incoming, bool advisory)
{
	for (size_t idx = s_subscribers.size(); idx > 0; --idx) {
		const DMCSubscriber &sub = s_subscribers[idx - 1];
		if (!sub.on_mode_enter) {
			continue;
		}
		if (sub.on_mode_enter(incoming, sub.ctx) != kDMCNoErr && !advisory) {
			return kDMCErrSubscriberRejected;
		}
	}
	return kDMCNoErr;
}

static void dmc_rollback_prepared_locked(void)
{
	const DMCModeSnapshot *outgoing = s_current.load(std::memory_order_relaxed);
	s_mode_switch_prepared = false;
	memset(&s_mode_switch_requested, 0, sizeof(s_mode_switch_requested));
	if (outgoing) {
		(void)dmc_fire_enter(outgoing, true);
	}
}

int32_t dmc_create(const struct DMCModeDesc *initial_mode)
{
	std::lock_guard<std::mutex> guard(s_write_mutex);
	if (s_initialized) {
		return kDMCErrAlreadyInitialized;
	}
	int32_t verr = dmc_validate_mode_desc(initial_mode);
	if (verr != kDMCNoErr) {
		return verr;
	}
	s_current.store(dmc_next_snapshot(initial_mode, kDMCOwnerQuickDraw), std::memory_order_release);
	s_initialized = true;
	return kDMCNoErr;
}

int32_t dmc_subscribe(const struct DMCSubscriber *sub)
{
	std::lock_guard<std::mutex> guard(s_write_mutex);
	if (!s_initialized) {
		return kDMCErrNotInitialized;
	}
	if (!sub || !sub->name) {
		return kDMCErrSubscriberRejected;
	}
	for (const DMCSubscriber &existing : s_subscribers) {
		if (strcmp(existing.name, sub->name) == 0) {
			return kDMCErrSubscriberAlreadyRegistered;
		}
	}
	s_subscribers.push_back(*sub);

	const DMCModeSnapshot *cur = s_current.load(std::memory_order_relaxed);
	if (cur && !s_mode_switch_prepared && sub->on_mode_enter) {
		(void)sub->on_mode_enter(cur, sub->ctx);
	}
	return kDMCNoErr;
}

int32_t dmc_unsubscribe(const char *name)
{
	std::lock_guard<std::mutex> guard(s_write_mutex);
	if (!s_initialized) {
		return kDMCErrNotInitialized;
	}
	if (!name) {
		return kDMCErrSubscriberNotFound;
	}
	for (size_t i = 0; i < s_subscribers.size(); ++i) {
		if (strcmp(s_subscribers[i].name, name) == 0) {
			s_subscribers.erase(s_subscribers.begin() + (std::ptrdiff_t)i);
			return kDMCNoErr;
		}
	}
	return kDMCErrSubscriberNotFound;
}

const struct DMCModeSnapshot *dmc_current_snapshot(void)
{
	return s_current.load(std::memory_order_acquire);
}

int32_t dmc_prepare_mode_switch(const struct DMCModeDesc *new_mode)
{
	std::lock_guard<std::mutex> guard(s_write_mutex);
	if (!s_initialized) {
		return kDMCErrNotInitialized;
	}
	if (s_mode_switch_prepared) {
		return kDMCErrTransitionInProgress;
	}
	int32_t verr = dmc_validate_mode_desc(new_mode);
	if (verr != kDMCNoErr) {
		return verr;
	}

	const DMCModeSnapshot *outgoing = s_current.load(std::memory_order_relaxed);
	s_mode_switch_requested = *new_mode;
	s_mode_switch_prepared = true;
	if (outgoing) {
		dmc_fire_exit(outgoing);
	}
	return kDMCNoErr;
}

int32_t dmc_cancel_prepared_mode_switch(void)
{
	std::lock_guard<std::mutex> guard(s_write_mutex);
	if (!s_initialized) {
		return kDMCErrNotInitialized;
	}
	if (!s_mode_switch_prepared) {
		return kDMCErrIllegalTransition;
	}
	dmc_rollback_prepared_locked();
	return kDMCNoErr;
}

int32_t dmc_request_mode_switch(const struct DMCModeDesc *new_mode)
{
	std::lock_guard<std::mutex> guard(s_write_mutex);
	if (!s_initialized) {
		return kDMCErrNotInitialized;
	}
	const bool prepared = s_mode_switch_prepared;
	int32_t verr = dmc_validate_mode_desc(new_mode);
	if (verr == kDMCNoErr && prepared && !dmc_same_geometry(&s_mode_switch_requested, new_mode)) {
		verr = kDMCErrInvalidModeDesc;
	}
	if (verr != kDMCNoErr) {
		if (prepared) {
			dmc_rollback_prepared_locked();
		}
		return verr;
	}

	const DMCModeSnapshot *outgoing = s_current.load(std::memory_order_relaxed);
	uint32_t new_owner = outgoing ? outgoing->active_owner : (uint32_t)kDMCOwnerQuickDraw;
	if (!prepared && outgoing) {
		dmc_fire_exit(outgoing);
	}

	DMCModeSnapshot *incoming = dmc_next_snapshot(new_mode, new_owner);
	s_current.store(incoming, std::memory_order_release);
	s_mode_switch_prepared = false;
	memset(&s_mode_switch_requested, 0, sizeof(s_mode_switch_requested));

	if (dmc_fire_enter(incoming, false) != kDMCNoErr) {
		dmc_fire_exit(incoming);
		s_current.store(outgoing, std::memory_order_release);
		if (outgoing) {
			(void)dmc_fire_enter(outgoing, true);
		}
		return kDMCErrSubscriberRejected;
	}
	return kDMCNoErr;
}

int32_t dmc_set_active_owner(uint32_t owner)
{
	std::lock_guard<std::mutex> guard(s_write_mutex);
	if (!s_initialized) {
		return kDMCErrNotInitialized;
	}
	if (owner != (uint32_t)kDMCOwnerQuickDraw && owner != (uint32_t)kDMCOwnerRAVE) {
		return kDMCErrInvalidOwner;
	}
	if (s_mode_switch_prepared) {
		return kDMCErrTransitionInProgress;
	}
	const DMCModeSnapshot *outgoing = s_current.load(std::memory_order_relaxed);
	if (!outgoing) {
		return kDMCErrNotInitialized;
	}
	if (outgoing->active_owner == owner) {
		return kDMCNoErr;
	}

	DMCModeSnapshot *incoming = &s_snap_ring[(s_snap_cursor++) & 3u];
	*incoming = *outgoing;
	incoming->generation = s_next_generation++;
	incoming->active_owner = owner;
	s_current.store(incoming, std::memory_order_release);
	return kDMCNoErr;
}
#endif // ENABLE_GFXACCEL
