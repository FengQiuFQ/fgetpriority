# Priority filtering and hook lifecycle repair

## Behavior

The repair copy keeps UID filtering enabled. It filters other application-range
UIDs for seccomp-enabled app callers, except for appIds belonging to system
packages. It preserves native queries for the caller's own full kernel UID and
system/service appIds below 10000. There is no default mode that disables the
filter.

At boot the loader runs `cmd package list packages -s -U -u --user 0` and parses
the actual package/UID output. Unique system-package appIds in 10000..19999 are
passed as the load-time `system_app_ids` array. Parsing rejects malformed,
empty, or oversized lists. The loader waits up to 60 seconds for PackageManager;
it reports an error instead of installing an unconfigured filter. Direct
insmod also requires a valid `system_app_ids` array.

The raw backend retains getpriority, setpriority, ioprio_get and ioprio_set.
Kprobe fallback retains the original find_user probe. Unfiltered lookups execute
the original kernel path, including its permission checks and errors. Filtering
still produces absent-user results for the remaining target UIDs. No successful
query, permission error, process, or UID is synthesized.

Allowing real system-app UIDs avoids an empty external-UID scan when an allowed
system-app UID actually owns a task. If none exists, native ESRCH results remain
unchanged; the policy does not manufacture a clean detector result. Shared UIDs
are treated as a whole, including an app sharing a system-package UID.

## Hook installation

Raw installation first prepares every trampoline and syscall branch without
writing instructions. Missing symbols, inaccessible code, invalid branch ranges,
duplicate sites, and the bounded patch-list limit fail before installation.

Trampolines are installed and verified before syscall redirects become active.
A write failure triggers restoration using the exact saved instructions. A
failed restoration prevents kprobe fallback and retains the module's code.

The policy compares complete kernel UIDs for caller identity. An appId match in
another Android user no longer counts as the same caller. Only the system-app
policy uses appIds across Android users; it does not substitute namespace UID 0
for an unrelated target UID. The kernel already translates syscall UID inputs.

Kprobe fallback resolves both registration and unregistration before arming its
probe. Allocation failure is returned rather than using an unbounded no-fail
allocation.

## Status and unload

The module keeps its standard sysfs object for controlled detachment. This
deliberately changes the original removal of that object. Read these root-only
parameters:

```sh
cat /sys/module/fgetpriority/parameters/active_backend
cat /sys/module/fgetpriority/parameters/last_error
```

Backend values are `0` for inactive, `1` for raw, `2` for kprobe, and `3`
for retained incomplete raw cleanup. A successful insmod with backend 3 means
cleanup needs attention; it does not indicate a successful filter installation.
`last_error` preserves the failing installation or cleanup error.

An active filter holds a module reference. Before unloading it, disable and
detach its hooks:

```sh
echo 1 > /sys/module/fgetpriority/parameters/disable_filter
rmmod fgetpriority
```

Detachment restores external syscall redirects, waits for their RCU readers,
then restores the now-unused trampoline instructions. If external restoration
fails, the operation reports an error and retains the module reference. The
parameter can be retried after the cause is resolved. Normal operation does not
invoke this shutdown control or disable filtering.

Use normal unload; forced unload bypasses the lifetime protection. Updating an
already loaded driver requires a reboot. The installer no longer requests hot
replacement of an older driver.

## Validation

Run `sh tests/run.sh` on a Linux host with a C compiler. The tests include the
production branch-patch helper, raw installation/removal functions, and kernel
UID policy, with mocked instruction writes and reader synchronization.

Coverage includes every write-failure position, failed rollback and retry,
foreign instruction changes, inaccessible reads, branch ranges, list capacity,
late symbol resolution failure, ordered trampoline lifetime, seccomp gating,
full UID comparison, invalid policy rejection and real package-output parsing.
These host tests do not execute kernel instructions or replace
device testing. Kernel builds validate the actual module against each DDK.
