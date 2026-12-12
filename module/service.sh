#!/system/bin/sh
PATH=/data/adb/ksu/bin:$PATH
MODDIR=${0%/*}
KO="$MODDIR/ko/fgetpriority.ko"

if grep -q '^fgetpriority ' /proc/modules; then
	echo 'fgetpriority is already loaded; reboot to load an updated driver' >&2
	exit 0
fi

system_ids=""
attempt=0
while [ "$attempt" -lt 60 ]; do
	if packages=$(cmd package list packages -s -U -u --user 0 2>/dev/null); then
		if system_ids=$(printf '%s\n' "$packages" | awk -f "$MODDIR/system-app-ids.awk"); then
			break
		fi
	fi
	attempt=$((attempt + 1))
	[ "$attempt" -ge 60 ] || sleep 1
done
if [ -z "$system_ids" ]; then
	echo 'fgetpriority: system-package UID policy unavailable; no hooks installed' >&2
	exit 1
fi

kptr_set=$(cat /proc/sys/kernel/kptr_restrict)
echo 1 > /proc/sys/kernel/kptr_restrict
addr=$(grep " kallsyms_lookup_name$" /proc/kallsyms | awk {'print "0x"$1'})
echo $kptr_set > /proc/sys/kernel/kptr_restrict

if ! insmod "$KO" kallsyms_lookup_name_fn="$addr" system_app_ids="$system_ids"; then
	ksud insmod "$KO" kallsyms_lookup_name_fn="$addr" system_app_ids="$system_ids"
fi
