// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 \xx
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 */

#pragma once

#define MIN_APP_PROCESS_UID      10000
#define MAX_APP_PROCESS_UID      19999
#define MAX_SYSTEM_APP_IDS       1024

static const int AID_USER_OFFSET = 100000;
static unsigned int system_app_ids[MAX_SYSTEM_APP_IDS];
static unsigned int system_app_count;
static DECLARE_BITMAP(system_app_map, MAX_APP_PROCESS_UID - MIN_APP_PROCESS_UID + 1);

/* (uid_t)-1 is unmappable; unlike an isolated UID, it cannot own tasks. */
#define HIDDEN_PRIORITY_UID (-1)

#ifdef TIF_SECCOMP
#define is_seccomp_enabled() test_thread_flag(TIF_SECCOMP)
#else
#define is_seccomp_enabled() (!!current->seccomp.mode)
#endif

static int priority_policy_init(void)
{
	if (!system_app_count || system_app_count > MAX_SYSTEM_APP_IDS)
		return -EINVAL;
	for (unsigned int i = 0; i < system_app_count; ++i)
		if (system_app_ids[i] < MIN_APP_PROCESS_UID || system_app_ids[i] > MAX_APP_PROCESS_UID)
			return -EINVAL;
	bitmap_zero(system_app_map, MAX_APP_PROCESS_UID - MIN_APP_PROCESS_UID + 1);
	for (unsigned int i = 0; i < system_app_count; ++i)
		__set_bit(system_app_ids[i] - MIN_APP_PROCESS_UID, system_app_map);
	return 0;
}

static __always_inline bool getpriority_should_swap(kuid_t who)
{
	if (unlikely(!is_seccomp_enabled()))
		return false;

	kuid_t caller = current_uid();
	if (unlikely(!uid_valid(caller) || !uid_valid(who)) || uid_eq(caller, who))
		return false;

	unsigned int caller_appid = caller.val % AID_USER_OFFSET;
	unsigned int target_appid = who.val % AID_USER_OFFSET;
	if (caller_appid < MIN_APP_PROCESS_UID || target_appid < MIN_APP_PROCESS_UID)
		return false;
	if (target_appid <= MAX_APP_PROCESS_UID &&
	    test_bit(target_appid - MIN_APP_PROCESS_UID, system_app_map))
		return false;

	return true;
}

