# AWDL session guard for NativeRDP

This optional pair of system LaunchDaemons targets Intel macOS 13. Use it only if disabling AWDL has measurably helped your Wi-Fi latency. It affects **all local users**. AirDrop, Handoff, Sidecar and AirPlay may be interrupted. It changes no Wi-Fi credentials, Tailscale settings or RDP transport options. It requires administrator access. SIP changes are unnecessary.

The supported layout is `/Applications/NativeRDP.app/Contents/Helpers/FreeRDP.app/Contents/MacOS/sdl-freerdp`. The monitor recognizes sdl-freerdp and sfreerdp with optional numeric suffixes under that app bundle. A standalone FreeRDP download or a differently named binary will not trigger it. Keep the app and installed helpers under administrator control.

## Operation

- A Darwin notification wakes the monitor. It checks executable paths before taking action. A notification alone cannot disable the interface. The monitor never launches the user app or reads its arguments.
- While a client exists, kqueue watches process exit and kernel link events. A link event prompts a fresh check of awdl0. The helper retries after two seconds if registration or reconciliation fails. On a missing native binary, the main shell script falls back to polling.
- A marker under /private/var/run records when the helper takes responsibility for restoring AWDL. After the last client exits it restores the link only if marked. If the interface stays down from before launch it is left down. A system reactivation during a session can cause the helper to take ownership.
- The separate 12-second check gives transitions four seconds to settle, attempts recovery for supported failures, and deduplicates alerts to the active console user. It rate-limits repairs to one per 120 seconds. Reload checks pin the main shell script and plist by SHA-256. Keep LF endings and update both pins after edits. Protect the native executable and all installed files as root-owned code.
- The system event ABI and process names can change across OS or client releases. Run the checks again after upgrades. Detection of a stopped process does not guarantee detection of every possible hang.

## Build and check

Review the source first. In this directory, use the macOS SDK and Apple clang as a regular user, or cross-compile with Zig 0.13 using the command below. Signing and checks run on the target Mac.

```sh
clang -arch x86_64 -mmacosx-version-min=13.0 -Os -Wall -Wextra -fstack-protector-strong -o awdl-event awdl-event.c
# Cross-build alternative
# zig cc -target x86_64-macos.13.0 -Os -Wl,-headerpad,0x400 -Wall -Wextra -Werror -fstack-protector-strong -o awdl-event awdl-event.c
codesign -f -s - awdl-event
sh check.sh ./awdl-event
```

Ad hoc signing verifies local integrity only. Do not install untrusted builds.

## First installation

Close FreeRDP first. These commands are for a clean install. If either job or its files already exist, back them up and unload the health job before the main job. Do not overwrite a different installation. Use a trusted local directory.

```sh
(
set -eu
j=local.nativerdp.awdl
h=/Library/PrivilegedHelperTools
d=/Library/LaunchDaemons
sh check.sh ./awdl-event
for f in "$h/$j.event" "$h/$j.sh" "$h/$j.health.sh" "$d/$j.plist" "$d/$j.health.plist" "/private/var/db/$j.health"; do
    if [ -e "$f" ] || [ -L "$f" ]; then echo "Already exists $f" >&2; exit 1; fi
done
sudo install -d -o root -g wheel -m 0700 "/private/var/db/$j.health"
sudo install -o root -g wheel -m 0755 awdl-event "$h/$j.event"
for label in "$j" "$j.health"; do
    sudo install -o root -g wheel -m 0755 "$label.sh" "$h/$label.sh"
    sudo install -o root -g wheel -m 0644 "$label.plist" "$d/$label.plist"
done
for label in "$j" "$j.health"; do
    sudo launchctl enable "system/$label"
    sudo launchctl bootstrap system "$d/$label.plist"
done
)
```

In your **user** launch script, place this hook immediately before opening NativeRDP, after argument checks. Direct Finder launches can take a health-check interval to be detected.

```sh
/usr/bin/notifyutil -p local.nativerdp.awdl.start 2>/dev/null || :
```

## Verify and remove

Run `sudo /Library/PrivilegedHelperTools/local.nativerdp.awdl.event --probe` before, during and after a session. Starting from an enabled interface, expect client=0, awdl_up=1, owned=0 initially, a positive client PID with awdl_up=0 and owned=1 while connected, and the initial state after the last disconnect. Right Shift+D on the tested SDL client produces exit 145. The companion Swift launcher treats it as a normal disconnect. Check job status with `sudo launchctl print system/local.nativerdp.awdl.health`.

To uninstall, close all clients and remove the optional notification hook. Unload the health job first so it cannot reload the main job. If a job was never loaded, skip its bootout line. Verify the marker is absent before deleting files. If it remains, investigate the restore failure and bring awdl0 up only if it was previously enabled.

```sh
(
set -eu
j=local.nativerdp.awdl
sudo launchctl bootout "system/$j.health"
sudo launchctl bootout "system/$j"
sudo /Library/PrivilegedHelperTools/$j.event --probe
if sudo test -d "/private/var/run/$j.restore"; then echo "Restore pending" >&2; exit 1; fi
sudo rm -f "/Library/LaunchDaemons/$j.health.plist" "/Library/LaunchDaemons/$j.plist"
sudo rm -f "/Library/PrivilegedHelperTools/$j.health.sh" "/Library/PrivilegedHelperTools/$j.sh" "/Library/PrivilegedHelperTools/$j.event"
sudo rmdir "/private/var/db/$j.health" || echo "Nonempty state directory preserved"
)
```
