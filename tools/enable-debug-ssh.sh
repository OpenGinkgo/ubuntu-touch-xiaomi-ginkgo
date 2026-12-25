#!/bin/bash
# Add a key-only SSH server and a read-only log page to a LOCAL copy of ubuntu.img, for debugging
# a port that has no UI and no developer mode yet.
#
# Usage: sudo tools/enable-debug-ssh.sh ubuntu.img [~/.ssh/id_ed25519.pub]
#        sudo tools/enable-debug-ssh.sh --dir MOUNTED_ROOTFS [PUBKEY]    (already mounted/extracted)
#
# What it installs (everything under /usr, the read-only part of the image, so it does not depend
# on /home or /etc being writable; on Ubuntu Touch /home is a bind mount from userdata):
#
#   ginkgo-debug-sshd.service  runs /usr/sbin/sshd itself on port 22: it does not depend on
#                              ssh.service, ssh.socket or network.target. Only YOUR public key is
#                              accepted, no passwords, no root.
#   ginkgo-debug-logs.service  every 20 s saves dmesg, the journal, failed units, the status of
#                              sshd and the listening ports to a directory and serves it as
#                              http://10.15.19.82:8000/ (bound to the USB address only). It works
#                              even when sshd does not, which is what you need to see WHY.
#
# Never publish an image modified by this script: it authorizes your key and opens a log page.
# Afterwards flash it like any ubuntu.img:  fastboot flash system ubuntu.img
set -euo pipefail

usage() {
    sed -n '2,3p;5,6p' "$0" | sed 's/^# \{0,1\}//' >&2
    exit 1
}

MODE=image
if [ "${1:-}" = "--dir" ]; then
    MODE=dir
    shift
fi
[ $# -ge 1 ] || usage
TARGET="$1"
PUBKEY="${2:-$HOME/.ssh/id_ed25519.pub}"
[ -r "$PUBKEY" ] || { echo "error: public key $PUBKEY not found (create one: ssh-keygen -t ed25519)" >&2; exit 1; }
grep -q '^ssh-\|^ecdsa-\|^sk-' "$PUBKEY" || { echo "error: $PUBKEY does not look like a public key" >&2; exit 1; }

if [ "$MODE" = "image" ] && [ "$(id -u)" -ne 0 ]; then
    exec sudo bash "$0" "$@"
fi

install_into() {
    local root="$1"
    [ -x "$root/usr/sbin/sshd" ] || { echo "error: no sshd in this rootfs (openssh-server missing)" >&2; return 1; }
    [ -x "$root/usr/bin/python3" ] || echo "warning: no python3 in this rootfs, the log page will not start" >&2

    # Remove the first version of this helper (a one-shot unit that started ssh.service)
    rm -f "$root/usr/lib/systemd/system/ginkgo-debug-ssh.service" \
          "$root/usr/lib/systemd/system/multi-user.target.wants/ginkgo-debug-ssh.service" \
          "$root/usr/lib/ginkgo-debug/enable-ssh.sh"

    install -d "$root/usr/share/ginkgo-debug" "$root/usr/lib/ginkgo-debug" \
        "$root/usr/lib/systemd/system/multi-user.target.wants"
    install -m 644 "$PUBKEY" "$root/usr/share/ginkgo-debug/authorized_keys"

    cat > "$root/usr/lib/ginkgo-debug/collect.sh" <<'SCRIPT'
#!/bin/sh
# Save diagnostics into the directory given as $1 (best effort, every command has a timeout).
out="$1"
save() {
    name="$1"
    shift
    { echo "# $*"; timeout 20 "$@"; } > "$out/.$name.tmp" 2>&1
    mv "$out/.$name.tmp" "$out/$name.txt"
}
save dmesg dmesg
save journal journalctl -b --no-pager -o short-monotonic
save failed-units systemctl list-units --failed --no-pager
save sshd-status systemctl status ginkgo-debug-sshd.service ssh.service ssh.socket --no-pager -l
save listening ss -ltnp
save addr ip addr
save mounts mount
save cmdline cat /proc/cmdline
save date date
save pstore sh -c 'ls -la /sys/fs/pstore; cat /sys/fs/pstore/console-ramoops* 2>&1'
SCRIPT

    cat > "$root/usr/lib/ginkgo-debug/serve-logs.sh" <<'SCRIPT'
#!/bin/sh
dir=/run/ginkgo-debug
mkdir -p "$dir"
echo "Ginkgo debug logs, refreshed every 20 s. Files: dmesg.txt journal.txt failed-units.txt sshd-status.txt listening.txt addr.txt mounts.txt cmdline.txt pstore.txt" > "$dir/index.txt"
( while :; do /usr/lib/ginkgo-debug/collect.sh "$dir"; sleep 20; done ) &
exec /usr/bin/python3 -m http.server 8000 --bind 10.15.19.82 --directory "$dir"
SCRIPT
    chmod 755 "$root/usr/lib/ginkgo-debug/collect.sh" "$root/usr/lib/ginkgo-debug/serve-logs.sh"

    cat > "$root/usr/lib/systemd/system/ginkgo-debug-sshd.service" <<'UNIT'
[Unit]
Description=Ginkgo debug: key-only sshd on port 22
After=local-fs.target

[Service]
RuntimeDirectory=sshd
RuntimeDirectoryMode=0755
ExecStart=/usr/sbin/sshd -D -e -o AuthorizedKeysFile=/usr/share/ginkgo-debug/authorized_keys -o StrictModes=no -o PasswordAuthentication=no -o KbdInteractiveAuthentication=no -o PermitRootLogin=no -o UsePAM=yes
Restart=always
RestartSec=5

[Install]
WantedBy=multi-user.target
UNIT

    cat > "$root/usr/lib/systemd/system/ginkgo-debug-logs.service" <<'UNIT'
[Unit]
Description=Ginkgo debug: serve diagnostics on http://10.15.19.82:8000/
After=local-fs.target

[Service]
ExecStart=/usr/lib/ginkgo-debug/serve-logs.sh
# the USB address does not exist yet when this starts, keep retrying until it does
Restart=always
RestartSec=3

[Install]
WantedBy=multi-user.target
UNIT
    for u in ginkgo-debug-sshd ginkgo-debug-logs; do
        ln -sf "../$u.service" "$root/usr/lib/systemd/system/multi-user.target.wants/$u.service"
    done

    # sshd refuses to start without host keys; make them now so the first boot does not depend on
    # a writable /etc
    if ! ls "$root"/etc/ssh/ssh_host_*_key > /dev/null 2>&1; then
        ssh-keygen -A -f "$root"
    fi
}

if [ "$MODE" = "dir" ]; then
    install_into "$(realpath "$TARGET")"
else
    MNT="$(mktemp -d)"
    trap 'umount "$MNT" 2>/dev/null || true; rmdir "$MNT" 2>/dev/null || true' EXIT
    mount -o loop "$TARGET" "$MNT"
    install_into "$MNT"
    sync
    umount "$MNT"
    echo "Done. Flash it with: fastboot flash system $TARGET"
fi
echo "After boot: ssh phablet@10.15.19.82   and   http://10.15.19.82:8000/  (host side: 10.15.19.100/24 on the usb network interface)"
