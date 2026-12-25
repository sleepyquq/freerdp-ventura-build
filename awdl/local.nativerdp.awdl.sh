#!/bin/sh
# Single instance, managed by the system launchd domain.
set -u
umask 077
export LC_ALL=C PATH=/usr/bin:/bin:/usr/sbin:/sbin
# The resident monitor sleeps in kqueue when idle. Keep the original logic
# for recovery if the native binary has been removed.
native=/Library/PrivilegedHelperTools/local.nativerdp.awdl.event
if [ -x "$native" ]; then exec "$native"; fi
marker='/private/var/run/local.nativerdp.awdl.restore'
note() { /usr/bin/logger -t local.nativerdp.awdl "$*"; }
running() {
    # Only executable names. Never inspect arguments, credentials or window titles.
    paths=$(/bin/ps -axww -o comm=) || return 2
    [ -n "$paths" ] || return 2
    printf '%s\n' "$paths" | /usr/bin/awk '
        /^\/Applications\/NativeRDP[.]app\/Contents\/.*\/(sdl-freerdp|sfreerdp)[0-9]*$/ { found=1 }
        END { exit !found }'
}
state() {
    desc=$(/sbin/ifconfig awdl0 2>/dev/null) || return 2
    case "$desc" in
        "awdl0: flags="*"<UP,"*) return 0 ;;
        "awdl0: flags="*"<"*) return 1 ;;
        *) return 2 ;;
    esac
}
restore() {
    [ -d "$marker" ] || return 0
    if ! state; then
        /sbin/ifconfig awdl0 up || return 1
        state || return 1
    fi
    /bin/rmdir "$marker" || return 1
    note 'AWDL restored'
}
pause_awdl() {
    state || { rc=$?; [ "$rc" -eq 1 ]; return; }
    if [ ! -d "$marker" ]; then
        /bin/mkdir -m 700 "$marker" || return 1
    fi
    /sbin/ifconfig awdl0 down || return 1
    note 'AWDL paused for FreeRDP'
}
trap 'exit 0' TERM INT HUP
trap 'restore' EXIT
while :; do
    delay=3
    if running; then
        delay=2
        pause_awdl || delay=6
    elif [ "$?" -eq 1 ]; then
        restore || delay=6
    fi
    /bin/sleep "$delay"
done
