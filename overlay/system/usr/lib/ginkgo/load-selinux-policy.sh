#!/bin/sh
# Load the vendor's SELinux policy into the kernel once the Android container is running.
#
# Why: the Android container never loads a policy itself, and the vendor's vndservicemanager
# refuses every request while the kernel has no `service_manager` class (the composer then
# cannot register display.qservice). With SELinux disabled it aborts instead. Loading the policy
# before the container starts crashes the container's init, so it is loaded afterwards, while the
# kernel stays in permissive mode. See docs/first-userland-boot.md.
#
# The kernel accepts the policy in a single write only, so dd is used with a large block size
# (cat writes in chunks and fails with EINVAL).
set -u

POLICY="${POLICY:-/android/vendor/etc/selinux/precompiled_sepolicy}"
SELINUXFS="${SELINUXFS:-/sys/fs/selinux}"
WAIT_SECONDS="${WAIT_SECONDS:-120}"
COMPOSER_WAIT_SECONDS="${COMPOSER_WAIT_SECONDS:-60}"

say() {
    echo "load-selinux-policy: $*"
}

# wait_for <seconds> <description> <command...>
wait_for() {
    limit=$1
    what=$2
    shift 2
    waited=0
    until "$@"; do
        waited=$((waited + 1))
        if [ "$waited" -ge "$limit" ]; then
            say "gave up waiting for $what"
            return 1
        fi
        sleep 1
    done
}

# Keeps the last output in $last_lshal so a timeout can be explained in the journal.
last_lshal=
composer_registered() {
    # Absolute path: lxc-attach runs the command with systemd's PATH, which has no /system/bin.
    last_lshal=$(timeout 20 lxc-attach -n android -- /system/bin/lshal < /dev/null 2>&1)
    case $last_lshal in
        *'graphics.composer@2.4::IComposer/default'*) return 0 ;;
    esac
    return 1
}

if [ ! -d "$SELINUXFS" ]; then
    say "no selinuxfs, SELinux is not enabled in the kernel; nothing to do"
    exit 0
fi

if [ -d "$SELINUXFS/class/service_manager" ]; then
    say "a policy is already loaded"
    exit 0
fi

if [ "$(cat "$SELINUXFS/enforce" 2>/dev/null)" != "0" ]; then
    say "the kernel is enforcing; refusing to load a policy that was not made for this system"
    exit 1
fi

wait_for "$WAIT_SECONDS" "the vendor policy ($POLICY)" test -r "$POLICY" || exit 1
wait_for "$WAIT_SECONDS" "vndservicemanager" pgrep -f /vendor/bin/vndservicemanager > /dev/null || exit 1

if ! dd if="$POLICY" of="$SELINUXFS/load" bs=64M 2>/dev/null; then
    say "the kernel rejected the policy (policy version supported: $(cat "$SELINUXFS/policyvers" 2>/dev/null))"
    exit 1
fi
say "loaded $POLICY"

# Hold back the units ordered after this one (lightdm) until the composer is usable. The policy is
# loaded at this point, so a timeout is only reported (with what lshal printed), not treated as a
# failure that would also fail the unit.
if wait_for "$COMPOSER_WAIT_SECONDS" "the graphics composer HAL" composer_registered; then
    say "graphics composer HAL is registered"
else
    say "last lshal output (first lines):"
    printf '%s\n' "$last_lshal" | head -n 8
fi
exit 0
