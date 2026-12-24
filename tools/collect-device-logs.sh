#!/bin/bash
# Collect everything needed to debug a Halium/Ubuntu Touch boot, ON THE DEVICE, into one tarball.
#
# Usage (on the phone, over ssh):  sudo bash collect-device-logs.sh
# Then from the PC:                scp phablet@10.15.19.82:/tmp/device-logs-*.tar.gz .
#
# Every command is best effort: a missing tool or a failing command only writes its error into
# the output file, it never stops the collection.
set -u

if [ "$(id -u)" -ne 0 ]; then
    exec sudo bash "$0" "$@"
fi

OUT="/tmp/device-logs-$(date +%Y%m%d-%H%M%S)"
mkdir -p "$OUT"

run() {
    # run NAME COMMAND...: save stdout+stderr of COMMAND in $OUT/NAME.txt
    local name="$1"
    shift
    { echo "# $*"; "$@"; } > "$OUT/$name.txt" 2>&1
}

sh_run() {
    local name="$1"
    shift
    { echo "# $*"; sh -c "$*"; } > "$OUT/$name.txt" 2>&1
}

# System and kernel
run uname uname -a
run cmdline cat /proc/cmdline
run version cat /proc/version
run dmesg dmesg
run lsmod lsmod
run mounts mount
run partitions cat /proc/partitions
sh_run by-partlabel 'ls -l /dev/disk/by-partlabel'
sh_run meminfo 'head -n 5 /proc/meminfo'
sh_run os-release 'cat /etc/os-release; cat /etc/ubuntu-touch-session.d/*.conf 2>/dev/null'

# USB gadget (what the PC sees) and network
sh_run usb-gadget 'ls /sys/class/udc; ls /sys/kernel/config/usb_gadget/*; cat /sys/kernel/config/usb_gadget/*/UDC /sys/kernel/config/usb_gadget/*/idVendor /sys/kernel/config/usb_gadget/*/idProduct'
sh_run network 'ip addr; ip route'

# Previous boot's kernel log, if the reset kept the ramoops region
sh_run pstore 'ls -la /sys/fs/pstore; cat /sys/fs/pstore/console-ramoops* 2>&1'
sh_run device-tree-memory 'ls /proc/device-tree/reserved-memory; for n in /proc/device-tree/reserved-memory/*/reg; do echo $n; od -An -tx1 $n; done'

# Services: Android container, display manager, session
run failed-units systemctl list-units --failed --no-pager
sh_run services 'systemctl status lxc-android-config.service lxc@android.service lightdm.service --no-pager -l'
sh_run lxc 'lxc-ls -f; cat /var/lib/lxc/android/config 2>/dev/null'
run journal journalctl -b --no-pager -o short-monotonic
sh_run journal-errors 'journalctl -b -p err --no-pager'

# Android side
sh_run android-tree 'ls -la /android /android/system /vendor /system 2>&1 | head -n 80'
sh_run android-props 'lxc-attach -n android -- getprop'
sh_run android-logcat 'lxc-attach -n android -- logcat -d'
sh_run android-init-log 'lxc-attach -n android -- dmesg'

# Display, input, graphics nodes and udev rules in effect
sh_run dev-nodes 'ls -la /dev/dri /dev/graphics /dev/fb* /dev/input /dev/ion /dev/kgsl-3d0 /dev/binder /dev/hwbinder /dev/vndbinder 2>&1'
sh_run drm 'for c in /sys/class/drm/*; do echo "== $c"; cat $c/status $c/modes 2>/dev/null; done'
sh_run udev-rules 'ls -l /usr/lib/udev/rules.d/*ginkgo* /lib/udev/rules.d/*ginkgo* /usr/lib/lxc-android-config/*.rules 2>&1'
sh_run ubuntu-touch-logs 'ls -la /var/log /home/phablet/.cache/upstart /home/phablet/.local/share/lomiri 2>&1 | head -n 80'

tar -C /tmp -czf "$OUT.tar.gz" "$(basename "$OUT")"
rm -rf "$OUT"
echo "Done: $OUT.tar.gz"
