#!/bin/bash
# Enable SSH with key login in a LOCAL copy of ubuntu.img, for debugging a port that has no UI yet.
#
# Usage: sudo tools/enable-debug-ssh.sh ubuntu.img [~/.ssh/id_ed25519.pub]
#        sudo tools/enable-debug-ssh.sh --dir MOUNTED_ROOTFS [PUBKEY]    (already mounted/extracted)
#
# Why a systemd unit and not just a key in /home/phablet/.ssh: on Ubuntu Touch /home lives on
# the userdata partition (a writable path bind-mounted over the image), so a key written into the
# image's /home is hidden by that mount. The unit and the key live under /usr (read-only part of
# the image) and the unit installs the key into the real /home/phablet on every boot, then starts
# sshd. Only the PUBLIC key goes into the image; it never contains a private key or a password.
#
# Never publish an image modified by this script: it authorizes your key.
# Afterwards flash it like any ubuntu.img:  fastboot flash system ubuntu.img
set -euo pipefail

usage() {
    sed -n '2,5p' "$0" | sed 's/^# \{0,1\}//' >&2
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

    install -d "$root/usr/share/ginkgo-debug" "$root/usr/lib/ginkgo-debug"
    install -m 644 "$PUBKEY" "$root/usr/share/ginkgo-debug/authorized_keys"

    cat > "$root/usr/lib/ginkgo-debug/enable-ssh.sh" <<'SCRIPT'
#!/bin/sh
# Debug helper installed by tools/enable-debug-ssh.sh: authorize the key and start sshd.
set -eu
user=phablet
home=$(getent passwd "$user" | cut -d: -f6)
group=$(id -gn "$user")
install -d -m 700 -o "$user" -g "$group" "$home/.ssh"
install -m 600 -o "$user" -g "$group" /usr/share/ginkgo-debug/authorized_keys "$home/.ssh/authorized_keys"
systemctl start ssh.service
SCRIPT
    chmod 755 "$root/usr/lib/ginkgo-debug/enable-ssh.sh"

    cat > "$root/usr/lib/systemd/system/ginkgo-debug-ssh.service" <<'UNIT'
[Unit]
Description=Ginkgo debug: authorize the developer SSH key and start sshd
After=local-fs.target network.target

[Service]
Type=oneshot
ExecStart=/usr/lib/ginkgo-debug/enable-ssh.sh

[Install]
WantedBy=multi-user.target
UNIT
    install -d "$root/usr/lib/systemd/system/multi-user.target.wants"
    ln -sf ../ginkgo-debug-ssh.service "$root/usr/lib/systemd/system/multi-user.target.wants/ginkgo-debug-ssh.service"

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
echo "SSH key authorized. After boot: ssh phablet@10.15.19.82 (host side: 10.15.19.100/24 on the usb network interface)"
