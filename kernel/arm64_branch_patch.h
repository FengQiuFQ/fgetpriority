// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 \xx
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#ifndef __H_ARM64_BRANCH_PATCH
#define __H_ARM64_BRANCH_PATCH

#include <linux/version.h>
#include <linux/uaccess.h>
#include <asm/insn.h>
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 13, 0)
#include <asm/text-patching.h>
#elif LINUX_VERSION_CODE >= KERNEL_VERSION(5, 14, 0)
#include <asm/patching.h>
#endif

#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 2, 0) || defined(MODULE)
__weak s32 aarch64_get_branch_offset(u32 insn)
{
	s32 imm26 = insn & 0x03FFFFFF;
	if (imm26 & 0x02000000)
		imm26 |= 0xFC000000;
	return imm26 * 4;
}
#endif

#define BRANCH_TYPE_B 1
#define BRANCH_TYPE_BL 2
#define BRANCH_TYPE_B_OR_BL 3
#define ARM64_BRANCH_PATCH_LIMIT 64

struct arm64_branch_patch_plan {
	void *addresses[ARM64_BRANCH_PATCH_LIMIT];
	u32 original[ARM64_BRANCH_PATCH_LIMIT];
	u32 replacement[ARM64_BRANCH_PATCH_LIMIT];
	unsigned int count;
	bool pending_restore;
};

nodiscard static noinline int arm64_branch_patch_prepare(struct arm64_branch_patch_plan *plan,
	uintptr_t target_callsite, ptrdiff_t target_width, uintptr_t symbol_addr,
	uintptr_t hook_addr, uint8_t type)
{
	if (!target_callsite || !symbol_addr || !hook_addr || target_width <= 0 ||
	    (target_callsite & 3) || (target_width & 3) || (hook_addr & 3) ||
	    type < BRANCH_TYPE_B || type > BRANCH_TYPE_B_OR_BL || plan->pending_restore)
		return -EINVAL;

	uintptr_t end = target_callsite + target_width;
	if (end < target_callsite)
		return -ERANGE;

	unsigned int found = 0;
	for (uintptr_t addr = target_callsite; addr < end; addr += sizeof(u32)) {
		u32 insn;
		if (copy_from_kernel_nofault(&insn, (void *)addr, sizeof(insn)))
			return -EFAULT;
		bool link = aarch64_insn_is_bl(insn);
		if (type == BRANCH_TYPE_BL ? !link :
		    type == BRANCH_TYPE_B ? !aarch64_insn_is_b(insn) :
		    !link && !aarch64_insn_is_b(insn))
			continue;
		if (addr + aarch64_get_branch_offset(insn) != symbol_addr)
			continue;
		ptrdiff_t delta = hook_addr - addr;
		if (delta < -(1L << 27) || delta > (1L << 27) - 4)
			return -ERANGE;
		for (unsigned int i = 0; i < plan->count; ++i)
			if (plan->addresses[i] == (void *)addr)
				return -EEXIST;
		if (plan->count == ARM64_BRANCH_PATCH_LIMIT)
			return -ENOSPC;
		unsigned int i = plan->count++;
		plan->addresses[i] = (void *)addr;
		plan->original[i] = insn;
		plan->replacement[i] = aarch64_insn_gen_branch_imm(addr, hook_addr,
			link ? AARCH64_INSN_BRANCH_LINK : AARCH64_INSN_BRANCH_NOLINK);
		++found;
	}
	return found ? 0 : -ENOENT;
}

static bool arm64_branch_patch_matches(const struct arm64_branch_patch_plan *plan,
	const u32 *expected)
{
	for (unsigned int i = 0; i < plan->count; ++i) {
		u32 insn;
		if (copy_from_kernel_nofault(&insn, plan->addresses[i], sizeof(insn)) ||
		    insn != expected[i])
			return false;
	}
	return true;
}

nodiscard static int arm64_branch_patch_restore(struct arm64_branch_patch_plan *plan)
{
	int error = 0;
	for (unsigned int i = plan->count; i > 0; --i) {
		unsigned int index = i - 1;
		u32 insn;
		if (copy_from_kernel_nofault(&insn, plan->addresses[index], sizeof(insn))) {
			error = -EFAULT;
			continue;
		}
		if (insn == plan->original[index])
			continue;
		if (insn != plan->replacement[index]) {
			error = -EBUSY;
			continue;
		}
		int ret = aarch64_insn_patch_text(&plan->addresses[index], &plan->original[index], 1);
		if (ret)
			error = ret;
	}
	plan->pending_restore = !arm64_branch_patch_matches(plan, plan->original);
	return plan->pending_restore ? (error ? error : -EIO) : 0;
}

nodiscard static int arm64_branch_patch_commit(struct arm64_branch_patch_plan *plan)
{
	if (!plan->count || plan->pending_restore)
		return -EINVAL;
	if (!arm64_branch_patch_matches(plan, plan->original))
		return -EBUSY;
	might_sleep();
	int ret = aarch64_insn_patch_text(plan->addresses, plan->replacement, plan->count);
	plan->pending_restore = true;
	if (!ret && arm64_branch_patch_matches(plan, plan->replacement))
		return 0;
	if (!ret)
		ret = -EIO;
	int rollback = arm64_branch_patch_restore(plan);
	if (rollback) {
		pr_err("branch rollback failed: %d (apply: %d)\n", rollback, ret);
		return -EUCLEAN;
	}
	return ret;
}

#endif
