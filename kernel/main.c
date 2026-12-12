// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 \xx
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 */
#include "kernel.h"

#if !defined(__aarch64__)
static_assert(1 == 0, "ARM64 only!");
#endif

#ifdef pr_fmt
#undef pr_fmt
#define pr_fmt(fmt) "fgetpriority: " fmt
#endif

#ifdef MODULE /* overrides for LKM */

static uintptr_t aarch64_insn_patch_text_fn = 0x0;
static __nocfi int __aarch64_insn_patch_text(void *addrs[], u32 insns[], int cnt)
{
	assume(!!aarch64_insn_patch_text_fn);
	return ((typeof(__aarch64_insn_patch_text) *)aarch64_insn_patch_text_fn)(addrs, insns, cnt);
}
#define aarch64_insn_patch_text __aarch64_insn_patch_text

static uintptr_t aarch64_insn_gen_branch_imm_fn = 0x0;
static __nocfi u32 __aarch64_insn_gen_branch_imm(unsigned long pc, unsigned long addr, enum aarch64_insn_branch_type type)
{
	assume(!!aarch64_insn_gen_branch_imm_fn);
	return ((typeof(__aarch64_insn_gen_branch_imm) *)aarch64_insn_gen_branch_imm_fn)(pc, addr, type);
}
#define aarch64_insn_gen_branch_imm __aarch64_insn_gen_branch_imm

static uintptr_t kallsyms_lookup_name_fn = 0x0;
static __nocfi unsigned long __kallsyms_lookup_name(const char *name)
{
	assume(!!kallsyms_lookup_name_fn);
	return ((typeof (__kallsyms_lookup_name) *)kallsyms_lookup_name_fn)(name);
}
#define kallsyms_lookup_name __kallsyms_lookup_name

/**
 * user suppliable kallsyms_lookup_name address
 *
 * kind of needed on KP users. kernel addresses are shifted hugely.
 * I'm not scanning shit that huge.
 */
module_param(kallsyms_lookup_name_fn, ulong, 0000);
MODULE_PARM_DESC(kallsyms_lookup_name_fn, "kallsyms_lookup_name symaddr");

/**
 *  kallsyms_lookup_size_offset from sprint_symbol actually
 */
static int compat_kallsyms_lookup_size_offset(unsigned long addr, unsigned long *symbolsize, unsigned long *offset)
{
	char buf[KSYM_SYMBOL_LEN];
	unsigned long u_sz;
	unsigned long u_off;

	if (!addr || !symbolsize || !offset)
		return 0;

	if (!(sprint_symbol(buf, addr) > 0))
		return 0;		
	
//	pr_info("symbol is: %s \n", buf);

	char *c_sz = strchr(buf, '/');
	if (!c_sz)
		return 0;		

	if (kstrtoul(c_sz + 1, 0, &u_sz))
		return 0;		

	// null '/', strtok called back.
	c_sz[0] = 0;

	char *c_off = strchr(buf, '+');
	if (!c_off)
		return 0;	

	if (kstrtoul(c_off + 1, 0, &u_off))
		return 0;		

//	pr_info("symbol_size: %zu \n", u_sz);
//	pr_info("symbol_offset: %zu \n", u_off);

	*symbolsize = u_sz;
	*offset = u_off;

	return 1;
}
#define kallsyms_lookup_size_offset compat_kallsyms_lookup_size_offset

static int bootstrap_kallsyms_lookup_name(uintptr_t ptr)
{
	extern long copy_from_kernel_nofault(void *dst, const void *src, size_t size);

	constexpr int max_iter = 400000;
	constexpr char sym[] = "kallsyms_lookup_name+";
	uintptr_t anchor = ptr;

	char buf[KSYM_SYMBOL_LEN];
	uint32_t ibuf;
	int iter = 0;

	uintptr_t curr = ptr;
	bool up = true;

	// record
	uintptr_t r_high = 0x0;
	uintptr_t r_low = 0x0;

	/**
	 * radiating scan, expect some cache trashing.
	 * however for this one it is worth it.
	 */
start_r:
	if (iter >= max_iter) {
		pr_info("%s: bootsrap fail! iter: %d range: 0x%lx ~ 0x%lx\n", __func__, iter, r_high, r_low);
		return -ERANGE;
	}

	if (!!copy_from_kernel_nofault(&ibuf, (void *)curr, sizeof(uint32_t)))
		goto inc;

	if (sprint_symbol(buf, curr) < sizeof(sym))
		goto inc;

	if (strstarts(buf, sym))
		goto found_candidate;

inc: // assumes that kallsyms_lookup_name is atleast 32 insns
	if (up) {
		iter++;
		r_high = curr;
		curr = anchor + sizeof(uint32_t) * 16 * iter;
		up = false;
	} else {
		r_low = curr;
		curr = anchor - sizeof(uint32_t) * 16 * iter;
		up = true;
	}

	goto start_r;

found_candidate:;
	char *sl = strchr(buf, '/');
	if (!sl)
		goto inc;
	
	sl[0] = 0;

	char *pl = strchr(buf, '+');
	if (!pl)
		goto inc;

	pr_info("candidate found: %s @ 0x%lx\n", buf, curr);

	unsigned long offset;
	if (kstrtoul(pl + 1, 0, &offset))
		goto inc;

	uintptr_t test_p = curr - offset;
	if (!(sprint_symbol(buf, test_p) > 0))
		goto inc;

	if (!strstr(buf, "+0x0"))
		goto inc;

	curr = curr - offset;
	pr_info("%s: %s found at 0x%lx iter: %d range: 0x%lx ~ 0x%lx\n", __func__, buf, curr, iter, r_high, r_low);
	*(volatile uintptr_t *)&kallsyms_lookup_name_fn = curr;
	smp_mb();
	return 0;
}

static int bootstrap_module(void)
{
	/**
	 * holy fucking shit. KP shifts the kernel so much that
	 * it is unplausible to scan at this point. reee
	 *
	 * this serves as a fallback for now.
	 * will out figure shit later. (261105)
	 */
	if (!kallsyms_lookup_name_fn)
		goto bootstrap;
		
	constexpr char ksym[] = "kallsyms_lookup_name";
	char buf[KSYM_SYMBOL_LEN];

	if (sprint_symbol(buf, kallsyms_lookup_name_fn) < sizeof(ksym))
		goto bootstrap;

	if (!strstarts(buf, ksym))
		goto bootstrap;

	pr_info("kallsyms_lookup_name: 0x%lx (via module_param)\n", kallsyms_lookup_name_fn);
	goto resolve;

bootstrap:;
	constexpr char sym[] = "sprint_symbol";
	uintptr_t addr = (uintptr_t)&sprint_symbol;
	pr_info("%s: %s @ 0x%lx \n", __func__, sym, addr);
	int err = bootstrap_kallsyms_lookup_name(addr);
	if (err)
		return err;
resolve:
	aarch64_insn_gen_branch_imm_fn = (uintptr_t)kallsyms_lookup_name("aarch64_insn_gen_branch_imm");
	if (!aarch64_insn_gen_branch_imm_fn)
		return -ENOENT;

	aarch64_insn_patch_text_fn = (uintptr_t)kallsyms_lookup_name("aarch64_insn_patch_text");
	if (!aarch64_insn_patch_text_fn)
		return -ENOENT;

	smp_mb();

	return 0;
}

#endif // MODULE

// override kprobe reg and unreg
static uintptr_t register_kprobe_fn;
static uintptr_t unregister_kprobe_fn;

static __nocfi int __register_kprobe(struct kprobe *p)
{
	if (!register_kprobe_fn || !unregister_kprobe_fn)
		return -ENOENT;
	return ((typeof(__register_kprobe) *)register_kprobe_fn)(p);
}
#define register_kprobe __register_kprobe

static __nocfi void __unregister_kprobe(struct kprobe *p)
{
	((typeof(__unregister_kprobe) *)unregister_kprobe_fn)(p);
}
#define unregister_kprobe __unregister_kprobe

static size_t get_ksym_size(uintptr_t symbol_addr, size_t retfail)
{
	unsigned long offset = 0;
	unsigned long symbolsize = 0;

	// means lookup failed, just return retfail
	if (!kallsyms_lookup_size_offset(symbol_addr, &symbolsize, &offset))
		return retfail;		

	if (!symbolsize && !offset)
		return retfail;

	return symbolsize;
}

#if LINUX_VERSION_CODE < KERNEL_VERSION(5, 8, 0) // probe_kernel_read
__weak long copy_from_kernel_nofault(void *dst, const void *src, size_t size)
{
	// https://elixir.bootlin.com/linux/v5.2.21/source/mm/maccess.c#L27
	long ret;
	mm_segment_t old_fs = get_fs();

	set_fs(KERNEL_DS);
	pagefault_disable();
	ret = __copy_from_user_inatomic(dst, (__force const void __user *)src, size);
	pagefault_enable();
	set_fs(old_fs);

	return ret ? -EFAULT : 0;
}
#endif

#include "arch.h"
#include "arm64_branch_patch.h"
#include "routine.h"
#include "routine_kp.c"
#include "routine_raw.c"

module_param_array(system_app_ids, uint, &system_app_count, 0400);
MODULE_PARM_DESC(system_app_ids, "System-package appIds from PackageManager, kept on native priority semantics");
module_param(system_app_count, uint, 0400);

static int active_backend;
module_param(active_backend, int, 0400);
MODULE_PARM_DESC(active_backend, "0: inactive, 1: raw, 2: kprobe, 3: retained incomplete raw cleanup");

static int last_error;
module_param(last_error, int, 0400);
static bool hook_pinned;
static bool hook_ready;
static DEFINE_MUTEX(backend_lock);

static int deactivate_filter(void)
{
	mutex_lock(&backend_lock);
	int ret = 0;
	if (active_backend == 1 || active_backend == 3)
		ret = getpriority_hook_exit();
	else if (active_backend == 2)
		ret = getpriority_kp_exit();
	if (ret) {
		last_error = ret;
		mutex_unlock(&backend_lock);
		return ret;
	}
	active_backend = 0;
	bool release = hook_pinned;
	hook_pinned = false;
	mutex_unlock(&backend_lock);
#ifdef MODULE
	if (release)
		module_put(THIS_MODULE);
#endif
	return 0;
}

static int disable_filter_set(const char *value, const struct kernel_param *kp)
{
	bool disable;
	int ret = kstrtobool(value, &disable);
	if (ret || !disable)
		return ret ? ret : -EINVAL;
	if (!hook_ready)
		return -EAGAIN;
	return deactivate_filter();
}

static const struct kernel_param_ops disable_filter_ops = {
	.set = disable_filter_set,
};
module_param_cb(disable_filter, &disable_filter_ops, nullptr, 0200);

static int __init fgetpriority_init(void)
{
	pr_info("init: Hello World!\n");
	int policy = priority_policy_init();
	if (policy) {
		pr_err("init: valid system_app_ids are required: %d\n", policy);
		return policy;
	}
	pr_info("init: filtering third-party UIDs; %u system appIds retain native semantics\n", system_app_count);

#ifdef MODULE
	int err = bootstrap_module();
	if (err)
		return err;
#endif
	int ret = getpriority_hook_init();
	pr_info("init: ret: %d\n", ret);
	if (!ret) {
		active_backend = 1;
		goto done;
	}
	last_error = ret;
	if (syscall_patches.pending_restore) {
		active_backend = 3;
		pr_crit("raw cleanup incomplete; retaining module until disable_filter succeeds\n");
		goto done;
	}

	pr_info("init: raw branch patching fail! falling back to kprobes!\n");
	ret = getpriority_kp_init();
	if (!ret) {
		active_backend = 2;
		goto done;
	}

	pr_info("init: kp fallback failed! ret: %d\n", ret);
	return ret;

done:;
#ifdef MODULE
	__module_get(THIS_MODULE);
	hook_pinned = true;
#endif
	hook_ready = true;
	pr_info("init: backend %d; disable_filter must succeed before unload\n", active_backend);
	return 0;
}

static void __exit fgetpriority_exit(void)
{
	int ret = deactivate_filter();
	if (ret)
		pr_crit("exit: forced unload with incomplete cleanup: %d\n", ret);
	pr_info("exit: Goodbye!\n");
}

module_init(fgetpriority_init);
module_exit(fgetpriority_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("xx");
MODULE_DESCRIPTION("fgetpriority");

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 13, 0)
MODULE_IMPORT_NS("VFS_internal_I_am_really_a_filesystem_and_am_NOT_a_driver");
#elif LINUX_VERSION_CODE >= KERNEL_VERSION(5, 0, 0)
MODULE_IMPORT_NS(VFS_internal_I_am_really_a_filesystem_and_am_NOT_a_driver);
#endif
