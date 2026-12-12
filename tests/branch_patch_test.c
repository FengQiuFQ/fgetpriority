typedef __UINTPTR_TYPE__ uintptr_t;
typedef __PTRDIFF_TYPE__ ptrdiff_t;
typedef __SIZE_TYPE__ size_t;
typedef unsigned int u32;
typedef signed int s32;
typedef unsigned char uint8_t;
typedef _Bool bool;

#define true 1
#define false 0
#define MODULE 1
#define __weak
#define nodiscard __attribute__((warn_unused_result))
#define noinline __attribute__((noinline))
#define pr_err(...) ((void)0)
#define EINVAL 22
#define ERANGE 34
#define EFAULT 14
#define EEXIST 17
#define ENOSPC 28
#define ENOENT 2
#define EBUSY 16
#define EIO 5
#define EUCLEAN 117
#define CHECK(value) do { if (!(value)) return __LINE__ % 255 + 1; } while (0)

void *memset(void *destination, int value, size_t size)
{
	unsigned char *bytes = destination;
	for (size_t i = 0; i < size; ++i)
		bytes[i] = value;
	return destination;
}

enum aarch64_insn_branch_type {
	AARCH64_INSN_BRANCH_NOLINK,
	AARCH64_INSN_BRANCH_LINK,
};

static int writes;
static int fail_after = -1;
static bool persistent_failure;
static bool false_success;
static void *read_fault;

static bool aarch64_insn_is_bl(u32 insn) { return (insn & 0xfc000000) == 0x94000000; }
static bool aarch64_insn_is_b(u32 insn) { return (insn & 0xfc000000) == 0x14000000; }

static u32 aarch64_insn_gen_branch_imm(uintptr_t from, uintptr_t to,
	enum aarch64_insn_branch_type type)
{
	return (type == AARCH64_INSN_BRANCH_LINK ? 0x94000000 : 0x14000000) |
		(((to - from) >> 2) & 0x03ffffff);
}

static int copy_from_kernel_nofault(void *to, const void *from, size_t size)
{
	(void)size;
	if (from == read_fault)
		return -EFAULT;
	*(u32 *)to = *(const u32 *)from;
	return 0;
}

static int aarch64_insn_patch_text(void *addresses[], u32 instructions[], int count)
{
	for (int i = 0; i < count; ++i) {
		if (fail_after == 0) {
			if (!persistent_failure)
				fail_after = -1;
			return -EIO;
		}
		if (fail_after > 0)
			--fail_after;
		if (!false_success) {
			*(u32 *)addresses[i] = instructions[i];
			++writes;
		}
	}
	return 0;
}

static void might_sleep(void) {}

#include "../kernel/arm64_branch_patch.h"

static u32 code[128];

static void reset_code(unsigned int count)
{
	writes = 0;
	fail_after = -1;
	persistent_failure = false;
	false_success = false;
	read_fault = 0;
	for (unsigned int i = 0; i < 128; ++i)
		code[i] = i < count ? aarch64_insn_gen_branch_imm((uintptr_t)&code[i],
			(uintptr_t)&code[100], i & 1 ? AARCH64_INSN_BRANCH_LINK : AARCH64_INSN_BRANCH_NOLINK) : 0;
}

static int prepare(struct arm64_branch_patch_plan *plan, unsigned int count)
{
	return arm64_branch_patch_prepare(plan, (uintptr_t)code, count * sizeof(u32),
		(uintptr_t)&code[100], (uintptr_t)&code[110], BRANCH_TYPE_B_OR_BL);
}

static int run_tests(void)
{
	struct arm64_branch_patch_plan plan = {0};
	reset_code(4);
	CHECK(prepare(&plan, 4) == 0 && plan.count == 4 && writes == 0);
	CHECK(arm64_branch_patch_commit(&plan) == 0 && plan.pending_restore);
	CHECK(aarch64_insn_is_b(code[0]) && aarch64_insn_is_bl(code[1]));
	CHECK(arm64_branch_patch_restore(&plan) == 0 && !plan.pending_restore);
	CHECK(arm64_branch_patch_matches(&plan, plan.original));

	for (int fault = 0; fault < 4; ++fault) {
		reset_code(4);
		memset(&plan, 0, sizeof(plan));
		CHECK(prepare(&plan, 4) == 0);
		fail_after = fault;
		CHECK(arm64_branch_patch_commit(&plan) == -EIO);
		CHECK(!plan.pending_restore && arm64_branch_patch_matches(&plan, plan.original));
	}

	reset_code(4);
	memset(&plan, 0, sizeof(plan));
	CHECK(prepare(&plan, 4) == 0);
	fail_after = 2;
	persistent_failure = true;
	CHECK(arm64_branch_patch_commit(&plan) == -EUCLEAN && plan.pending_restore);
	persistent_failure = false;
	fail_after = -1;
	CHECK(arm64_branch_patch_restore(&plan) == 0 && !plan.pending_restore);

	reset_code(4);
	memset(&plan, 0, sizeof(plan));
	CHECK(prepare(&plan, 4) == 0);
	false_success = true;
	CHECK(arm64_branch_patch_commit(&plan) == -EIO && !plan.pending_restore);

	reset_code(4);
	memset(&plan, 0, sizeof(plan));
	CHECK(prepare(&plan, 4) == 0);
	code[0] = 0xd503201f;
	CHECK(arm64_branch_patch_commit(&plan) == -EBUSY && writes == 0);

	reset_code(4);
	memset(&plan, 0, sizeof(plan));
	CHECK(prepare(&plan, 4) == 0 && arm64_branch_patch_commit(&plan) == 0);
	code[1] = 0xd503201f;
	CHECK(arm64_branch_patch_restore(&plan) == -EBUSY && plan.pending_restore);
	CHECK(code[1] == 0xd503201f && code[0] == plan.original[0] && code[3] == plan.original[3]);
	code[1] = plan.replacement[1];
	CHECK(arm64_branch_patch_restore(&plan) == 0);

	reset_code(4);
	memset(&plan, 0, sizeof(plan));
	read_fault = &code[2];
	CHECK(prepare(&plan, 4) == -EFAULT && writes == 0);

	reset_code(65);
	memset(&plan, 0, sizeof(plan));
	CHECK(prepare(&plan, 65) == -ENOSPC && writes == 0);

	reset_code(0);
	memset(&plan, 0, sizeof(plan));
	CHECK(prepare(&plan, 4) == -ENOENT && writes == 0);
	CHECK(arm64_branch_patch_commit(&plan) == -EINVAL);
	CHECK(arm64_branch_patch_prepare(&plan, (uintptr_t)code, 0, 4, 8, BRANCH_TYPE_B) == -EINVAL);
	CHECK(arm64_branch_patch_prepare(&plan, (uintptr_t)code + 1, 4, 4, 8, BRANCH_TYPE_B) == -EINVAL);
	CHECK(arm64_branch_patch_prepare(&plan, (uintptr_t)code, 4, 4, 8, 0) == -EINVAL);

	reset_code(1);
	memset(&plan, 0, sizeof(plan));
	CHECK(arm64_branch_patch_prepare(&plan, (uintptr_t)code, 4, (uintptr_t)&code[100],
		(uintptr_t)code + (1L << 27) - 4, BRANCH_TYPE_B) == 0);
	memset(&plan, 0, sizeof(plan));
	CHECK(arm64_branch_patch_prepare(&plan, (uintptr_t)code, 4, (uintptr_t)&code[100],
		(uintptr_t)code + (1L << 27), BRANCH_TYPE_B) == -ERANGE);
	memset(&plan, 0, sizeof(plan));
	CHECK(arm64_branch_patch_prepare(&plan, (uintptr_t)code, 4, (uintptr_t)&code[100],
		(uintptr_t)code - (1L << 27), BRANCH_TYPE_B) == 0);
	return 0;
}

#undef MODULE
#define CONFIG_MODULES 1
#define __init
#define __always_inline inline
#define unlikely(value) (value)
#define likely(value) (value)
#define TIF_SECCOMP 1
#define pr_info(...) ((void)0)
#define nullptr ((void *)0)

typedef struct { unsigned int val; } kuid_t;
static unsigned int caller_uid = 10123;
static bool seccomp = true;
static kuid_t current_uid(void) { return (kuid_t){caller_uid}; }
static bool test_thread_flag(int flag) { (void)flag; return seccomp; }
static bool uid_eq(kuid_t a, kuid_t b) { return a.val == b.val; }
static bool uid_valid(kuid_t uid) { return uid.val != (unsigned int)-1; }
#define DECLARE_BITMAP(name, bits) unsigned long name[((bits) + 63) / 64]
static void bitmap_zero(unsigned long *map, unsigned int bits)
{
	memset(map, 0, ((bits + 63) / 64) * sizeof(*map));
}
static void __set_bit(unsigned int bit, unsigned long *map)
{
	map[bit / 64] |= 1UL << (bit % 64);
}
static bool test_bit(unsigned int bit, const unsigned long *map)
{
	return !!(map[bit / 64] & (1UL << (bit % 64)));
}

#include "../kernel/routine.h"

struct user_struct { int unused; };
void free_uid(struct user_struct *user) { (void)user; }

static u32 lifecycle_code[12];
static int rcu_calls;
static bool rcu_while_redirected;
static bool missing_last_symbol;

static bool same(const char *a, const char *b)
{
	while (*a && *a == *b) { ++a; ++b; }
	return *a == *b;
}

static uintptr_t kallsyms_lookup_name(const char *name)
{
	if (same(name, "find_user")) return (uintptr_t)&lifecycle_code[10];
	if (same(name, "gphook_find_user")) return (uintptr_t)&lifecycle_code[0];
	if (same(name, "__arm64_sys_getpriority")) return (uintptr_t)&lifecycle_code[4];
	if (same(name, "__arm64_sys_setpriority")) return (uintptr_t)&lifecycle_code[5];
	if (same(name, "__arm64_sys_ioprio_set")) return (uintptr_t)&lifecycle_code[6];
	if (same(name, "__arm64_sys_ioprio_get") && !missing_last_symbol)
		return (uintptr_t)&lifecycle_code[7];
	return 0;
}

static size_t get_ksym_size(uintptr_t address, size_t fallback)
{
	(void)address;
	(void)fallback;
	return sizeof(u32);
}

static void synchronize_rcu(void)
{
	++rcu_calls;
	for (int i = 4; i < 8; ++i)
		if (lifecycle_code[i] != aarch64_insn_gen_branch_imm((uintptr_t)&lifecycle_code[i],
			(uintptr_t)&lifecycle_code[10], AARCH64_INSN_BRANCH_LINK))
			rcu_while_redirected = true;
}

#include "../kernel/routine_raw.c"

static void reset_lifecycle(void)
{
	reset_code(0);
	memset(&trampoline_patches, 0, sizeof(trampoline_patches));
	memset(&syscall_patches, 0, sizeof(syscall_patches));
	memset(lifecycle_code, 0, sizeof(lifecycle_code));
	lifecycle_code[0] = aarch64_insn_gen_branch_imm((uintptr_t)&lifecycle_code[0],
		(uintptr_t)&lifecycle_code[0], AARCH64_INSN_BRANCH_LINK);
	for (int i = 4; i < 8; ++i)
		lifecycle_code[i] = aarch64_insn_gen_branch_imm((uintptr_t)&lifecycle_code[i],
			(uintptr_t)&lifecycle_code[10], AARCH64_INSN_BRANCH_LINK);
	rcu_calls = 0;
	rcu_while_redirected = false;
	missing_last_symbol = false;
}

static int run_lifecycle_tests(void)
{
	reset_lifecycle();
	CHECK(getpriority_hook_init() == 0);
	CHECK(syscall_patches.pending_restore && trampoline_patches.pending_restore);
	CHECK(getpriority_hook_exit() == 0);
	CHECK(!syscall_patches.pending_restore && !trampoline_patches.pending_restore);
	CHECK(rcu_calls == 1 && !rcu_while_redirected);

	for (int fault = 0; fault < 5; ++fault) {
		reset_lifecycle();
		fail_after = fault;
		CHECK(getpriority_hook_init() < 0);
		CHECK(!syscall_patches.pending_restore && !trampoline_patches.pending_restore);
		CHECK(arm64_branch_patch_matches(&syscall_patches, syscall_patches.original));
		CHECK(!rcu_while_redirected);
	}

	reset_lifecycle();
	fail_after = 2;
	persistent_failure = true;
	CHECK(getpriority_hook_init() == -EUCLEAN && syscall_patches.pending_restore);
	CHECK(lifecycle_code[0] == trampoline_patches.replacement[0]);
	CHECK(getpriority_hook_exit() < 0 && syscall_patches.pending_restore);
	CHECK(lifecycle_code[0] == trampoline_patches.replacement[0] && rcu_calls == 0);
	fail_after = -1;
	persistent_failure = false;
	CHECK(getpriority_hook_exit() == 0 && !rcu_while_redirected);
	CHECK(!syscall_patches.pending_restore && !trampoline_patches.pending_restore);

	reset_lifecycle();
	missing_last_symbol = true;
	CHECK(getpriority_hook_init() == -ENOENT && writes == 0);

	caller_uid = 10123;
	seccomp = true;
	CHECK(priority_policy_init() == -EINVAL);
	system_app_count = 1;
	system_app_ids[0] = 9999;
	CHECK(priority_policy_init() == -EINVAL);
	system_app_ids[0] = 20000;
	CHECK(priority_policy_init() == -EINVAL);
	system_app_count = MAX_SYSTEM_APP_IDS + 1;
	CHECK(priority_policy_init() == -EINVAL);
	system_app_count = 2;
	system_app_ids[0] = 10124;
	system_app_ids[1] = 19999;
	CHECK(priority_policy_init() == 0);
	CHECK(!getpriority_should_swap((kuid_t){10123}));
	CHECK(!getpriority_should_swap((kuid_t){1000}));
	CHECK(!getpriority_should_swap((kuid_t){0}));
	CHECK(!getpriority_should_swap((kuid_t){(unsigned int)-1}));
	CHECK(!getpriority_should_swap((kuid_t){10124}));
	CHECK(!getpriority_should_swap((kuid_t){19999}));
	CHECK(getpriority_should_swap((kuid_t){10125}));
	CHECK(getpriority_should_swap((kuid_t){20000}));
	caller_uid = 1010123;
	CHECK(getpriority_should_swap((kuid_t){10123}));
	CHECK(!getpriority_should_swap((kuid_t){1010123}));
	CHECK(!getpriority_should_swap((kuid_t){1010124}));
	CHECK(!getpriority_should_swap((kuid_t){10124}));
	CHECK(!getpriority_should_swap((kuid_t){1001000}));
	seccomp = false;
	CHECK(!getpriority_should_swap((kuid_t){10125}));
	seccomp = true;
	caller_uid = 2000;
	CHECK(!getpriority_should_swap((kuid_t){10125}));
	caller_uid = 1002000;
	CHECK(!getpriority_should_swap((kuid_t){10125}));
	caller_uid = 99001;
	CHECK(!getpriority_should_swap((kuid_t){99001}));
	CHECK(getpriority_should_swap((kuid_t){99002}));
	CHECK(getpriority_should_swap((kuid_t){10123}));
	CHECK(!getpriority_should_swap((kuid_t){10124}));
	return 0;
}

#ifdef FREESTANDING
__attribute__((noreturn)) void _start(void)
{
	int result = run_tests();
	if (!result)
		result = run_lifecycle_tests();
	__asm__ volatile("syscall" : : "a"(60L), "D"((long)result) : "rcx", "r11", "memory");
	__builtin_unreachable();
}
#else
int main(void)
{
	int result = run_tests();
	return result ? result : run_lifecycle_tests();
}
#endif
