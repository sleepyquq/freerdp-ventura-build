#!/bin/bash
# Run as the logged-in user; sudo is only used for installation.
set -euo pipefail
umask 077
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
base=$(cd "$(dirname "$0")" && pwd)
check=false
if [[ ${1:-} == --check ]]; then check=true; shift; fi
if [[ $# != 1 || $EUID == 0 ]]; then
    echo "Usage: bash install.sh [--check] /path/to/private/rdp-profiles.plist (as a normal user)" >&2
    exit 2
fi
profiles=$1
[[ $(uname -m) == x86_64 && $(sw_vers -productVersion | cut -d. -f1) == 13 ]] || {
    echo "This deployment targets Intel macOS Ventura." >&2; exit 1;
}
(cd "$base" && shasum -a 256 -c SHA256SUMS)
plutil -lint "$profiles"
stage=$(mktemp -d "${TMPDIR:-/tmp}/nativerdp-install.XXXXXX")
app="$stage/NativeRDP.app"
job=local.nativerdp.awdl
helpers=/Library/PrivilegedHelperTools
daemons=/Library/LaunchDaemons
state="/private/var/db/$job.health"
appdest=/Applications/NativeRDP.app
appcreated=false
clicreated=false
awdlcreated=false
success=false
cleanup() {
    local rc=$?
    if ! $success && $awdlcreated; then
        sudo launchctl bootout "system/$job.health" 2>/dev/null || :
        sudo launchctl bootout "system/$job" 2>/dev/null || :
        if ! sudo test -d "/private/var/run/$job.restore"; then
            sudo rm -f "$helpers/$job.event" "$helpers/$job.sh" "$helpers/$job.health.sh" "$daemons/$job.plist" "$daemons/$job.health.plist"
            sudo rmdir "$state" 2>/dev/null || :
        else
            echo "AWDL restore pending; helper files retained. See awdl/README.md." >&2
        fi
    fi
    if ! $success && $clicreated; then sudo rm -f /usr/local/bin/rdp; fi
    if ! $success && $appcreated; then sudo rm -rf "$appdest"; fi
    rm -rf "$stage"
    exit "$rc"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
mkdir -p "$stage/client" "$app/Contents/MacOS" "$app/Contents/Helpers"
tar -xzf "$base/FreeRDP-3.35.0-macos13-x86_64.tar.gz" -C "$stage/client"
mv "$stage/client/FreeRDP.app" "$app/Contents/Helpers/"
client="$app/Contents/Helpers/FreeRDP.app/Contents/MacOS/sdl-freerdp"
test -x "$client"
codesign --verify --deep --strict "$app/Contents/Helpers/FreeRDP.app"
"$client" /buildconfig > "$stage/buildconfig.txt" 2>&1
grep -Eiq 'WITH_RDPEUDP=(ON|TRUE|1)' "$stage/buildconfig.txt"
grep -Eiq 'WITH_APPLE_VIDEOTOOLBOX=(ON|TRUE|1)' "$stage/buildconfig.txt"
echo "FreeRDP UDP and VideoToolbox build options verified."
install -m 0755 "$base/NativeRDP" "$app/Contents/MacOS/NativeRDP"
plist="$app/Contents/Info.plist"
cp "$base/Info.plist" "$plist"
# Construct a fresh plist using only documented, non-password profile keys.
for alias in s m p b; do
    plutil -insert "RDPProfiles.$alias" -dictionary "$plist"
    for key in RDPHost RDPUser RDPCertificate RDPDomain RDPCredentialHost RDPCredentialAccount; do
        if value=$(plutil -extract "$alias.$key" raw -expect string "$profiles" 2>/dev/null); then
            case "$key" in
                RDPHost|RDPCredentialHost)
                    [[ "$value" =~ ^[0-9]{1,3}(\.[0-9]{1,3}){3}$ ]] || { echo "Invalid IPv4 address for profile $alias" >&2; exit 1; }
                    if ! printf '%s\n' "$value" | awk -F. '{for (i=1;i<=4;i++) if ($i>255) exit 1}'; then
                        echo "Invalid IPv4 octet for profile $alias" >&2; exit 1
                    fi
                    ;;
                RDPCertificate)
                    [[ "$value" =~ ^[[:xdigit:]]{64}$ ]] || { echo "Invalid SHA-256 fingerprint for profile $alias" >&2; exit 1; }
                    [[ ! "$value" =~ ^0{64}$ ]] || { echo "Replace certificate placeholder for profile $alias" >&2; exit 1; }
                    ;;
                RDPUser|RDPCredentialAccount)
                    [[ -n "$value" ]] || { echo "Empty account for profile $alias" >&2; exit 1; }
                    ;;
            esac
            plutil -insert "RDPProfiles.$alias.$key" -string "$value" "$plist"
            if [[ "$alias" == s ]]; then plutil -insert "$key" -string "$value" "$plist"; fi
        elif [[ "$key" == RDPHost || "$key" == RDPUser || "$key" == RDPCertificate ]] ||
             plutil -extract "$alias.$key" xml1 -o /dev/null "$profiles" >/dev/null 2>&1; then
            echo "Missing or invalid key $key for profile $alias" >&2; exit 1
        fi
    done
    for key in RDPMicrophone RDPCamera; do
        if value=$(plutil -extract "$alias.$key" raw -expect bool "$profiles" 2>/dev/null); then
            plutil -insert "RDPProfiles.$alias.$key" -bool "$value" "$plist"
            if [[ "$alias" == s ]]; then plutil -insert "$key" -bool "$value" "$plist"; fi
        elif plutil -extract "$alias.$key" xml1 -o /dev/null "$profiles" >/dev/null 2>&1; then
            echo "Invalid boolean $key for profile $alias" >&2; exit 1
        fi
    done
done
plutil -lint "$plist"
codesign -f -s - "$app/Contents/MacOS/NativeRDP"
codesign -f -s - "$app"
codesign --verify --deep --strict "$app"
install -m 0755 "$base/awdl-event" "$stage/awdl-event"
codesign -f -s - "$stage/awdl-event"
(cd "$base/awdl" && sh check.sh "$stage/awdl-event")
/bin/bash -n "$base/rdp"
if $check; then
    echo "Package, private configuration, signed app and AWDL checks passed. No installation performed."
    success=true
    exit 0
fi
# Clean installs only; prevent replacing existing applications or service state.
for dest in "$appdest" /usr/local/bin/rdp "$helpers/$job.event" "$helpers/$job.sh" "$helpers/$job.health.sh" "$daemons/$job.plist" "$daemons/$job.health.plist" "$state" "/private/var/run/$job.restore"; do
    if [[ -e "$dest" || -L "$dest" ]]; then echo "Already exists: $dest (installation stopped)" >&2; exit 1; fi
done
if pgrep -x NativeRDP >/dev/null || pgrep -x sdl-freerdp >/dev/null; then
    echo "Close NativeRDP first." >&2; exit 1
fi
sudo -v
if [[ ! -d /Applications/Tailscale.app ]]; then
    pkg="$stage/Tailscale.pkg"
    curl --fail --location --proto '=https' --retry 2 https://pkgs.tailscale.com/stable/Tailscale-latest-macos.pkg -o "$pkg"
    pkgutil --check-signature "$pkg" > "$stage/tailscale-signature.txt"
    grep -Fq 'Developer ID Installer: Tailscale Inc. (W5364U7YZB)' "$stage/tailscale-signature.txt"
    spctl -a -t install "$pkg"
    sudo installer -pkg "$pkg" -target /
fi
test -x /Applications/Tailscale.app/Contents/MacOS/Tailscale
for directory in /usr/local/bin "$helpers" "$daemons"; do
    if [[ ! -d "$directory" ]]; then sudo install -d -o root -g wheel -m 0755 "$directory"; fi
done
appcreated=true
sudo ditto "$app" "$appdest"
sudo chown -R root:wheel "$appdest"
sudo chmod -R a+rX,go-w "$appdest"
codesign --verify --deep --strict "$appdest"
clicreated=true
sudo install -o root -g wheel -m 0755 "$base/rdp" /usr/local/bin/rdp
awdlcreated=true
sudo install -d -o root -g wheel -m 0700 "$state"
sudo install -o root -g wheel -m 0755 "$stage/awdl-event" "$helpers/$job.event"
for label in "$job" "$job.health"; do
    sudo install -o root -g wheel -m 0755 "$base/awdl/$label.sh" "$helpers/$label.sh"
    sudo install -o root -g wheel -m 0644 "$base/awdl/$label.plist" "$daemons/$label.plist"
done
for label in "$job" "$job.health"; do
    sudo launchctl enable "system/$label"
    sudo launchctl bootstrap system "$daemons/$label.plist"
done
sudo "$helpers/$job.event" --probe
sudo launchctl print "system/$job" >/dev/null
sudo launchctl print "system/$job.health" >/dev/null
success=true
open -a Tailscale || :
echo "Installation complete. Sign in to Tailscale and approve its VPN extension. Then run rdp s, rdp m, rdp p or rdp b."
