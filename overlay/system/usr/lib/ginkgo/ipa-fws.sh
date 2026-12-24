#!/bin/sh
# Load the IPA firmware and switch the WLAN device on once the Android vendor partition is
# mounted. Ported from the Upstart job of the Halium 9 port (ipa_fws.conf); untested on Halium 11.
# Gives up after two minutes instead of blocking the boot.
set -u

tries=0
while ! { [ -e /dev/ipa ] && mountpoint -q -- /vendor; }; do
    tries=$((tries + 1))
    [ "$tries" -gt 120 ] && { echo "ipa-fws: /dev/ipa or /vendor did not show up" >&2; exit 0; }
    sleep 1
done

if [ -f /vendor/firmware/ipa_fws.mdt ]; then
    echo 1 > /dev/ipa
fi

# Enable WLAN
if [ -e /dev/wlan ]; then
    echo ON > /dev/wlan
fi
