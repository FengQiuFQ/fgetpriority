#!/system/bin/sh
PATH=/data/adb/ksu/bin:$PATH

if [ "$KSU_LATE_LOAD" = "1" ]; then
	if grep -q '^fgetpriority ' /proc/modules; then
		if [ -w /sys/module/fgetpriority/parameters/disable_filter ]; then
			echo 1 > /sys/module/fgetpriority/parameters/disable_filter || exit 1
			rmmod fgetpriority
		else
			echo 'fgetpriority requires a reboot to finish removal' >&2
		fi
	fi
fi

# EOF
