# Priority filtering and hook lifecycle repair

## Behavior

The repair copy enables the original UID filter at boot. There is no native-mode
default or mode switch. `kernel/routine.h` is unchanged from upstream baseline
`9bd9b68658192765517405c2fbad88b68b95eec4`, preserving its seccomp gating, app UID
boundaries, multi-user appId comparison and isolated-process namespace mapping.

The raw backend retains getpriority, setpriority, ioprio_get and ioprio_set.
Kprobe fallback retains the original find_user probe. Queries outside the filter
continue through the kernel's existing lookup and permission logic. Filtered
lookups still produce absent-user results. A detector that compares existing
external UIDs with those results can therefore still report hidden UID behavior.
This repair does not claim to remove that observable behavior while preserving
the same filtering results.

## Hook installation

Raw installation first prepares every trampoline and syscall branch without
writing instructions. Missing symbols, inaccessible code, invalid branch ranges,
duplicate sites, and the bounded patch-list limit fail before installation.

Trampolines are installed and verified before syscall redirects become active.
A write failure triggers restoration using the exact saved instructions. A
failed restoration prevents kprobe fallback and retains the module's code.

The original kernel UID filter and namespace mapping remain unchanged.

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
UID filter, with mocked instruction writes and reader synchronization.

Coverage includes every write-failure position, failed rollback and retry,
foreign instruction changes, inaccessible reads, branch ranges, list capacity,
late symbol resolution failure, ordered trampoline lifetime, seccomp gating,
multi-user comparison and isolated namespace mapping. These host tests do not
execute kernel instructions or replace
device testing. Kernel builds validate the actual module against each DDK.
