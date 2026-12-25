#!/bin/sh
# Separate one-shot launchd job. Never run code from the user's app as root.
set -u
umask 077
export LC_ALL=C PATH=/usr/bin:/bin:/usr/sbin:/sbin
cd / || exit 1
job=local.nativerdp.awdl
plist=/Library/LaunchDaemons/$job.plist
helper=/Library/PrivilegedHelperTools/$job.sh
marker=/private/var/run/$job.restore
db=/private/var/db/$job.health
note() { /usr/bin/logger -t "$job.health" "$*"; }
inspect() {
    reason=service
    info=$(/bin/launchctl print "system/$job" 2>/dev/null) || return 1
    pid=
    while read -r key equals value; do
        if [ "$key" = pid ] && [ "$equals" = = ]; then pid=$value; break; fi
    done <<INFO
$info
INFO
    case "$pid" in ''|*[!0-9]*) return 1 ;; esac
    case "$info" in *'state = running'*) ;; *) return 1 ;; esac
    reason=process
    native=/Library/PrivilegedHelperTools/local.nativerdp.awdl.event
    if [ -x "$native" ]; then
        "$native" --inspect "$pid"
        case $? in
            0) return 0 ;;
            21) reason=stalled; return 1 ;;
            22) reason=path; return 1 ;;
            23) reason=restore; return 1 ;;
            24) reason=interface; return 1 ;;
            25) reason=pause; return 1 ;;
        esac
    fi
    # Preserve the independent shell check if the native probe is unavailable.
    procs=$(/bin/ps -axww -o pid=,state=,comm=) || return 1
    result=$(printf '%s\n' "$procs" | /usr/bin/awk -v pid="$pid" '
        $1==pid && $2 !~ /^[TZ]/ {live=1}
        / \/Applications\/NativeRDP[.]app\/Contents\/.*\/(sdl-freerdp|sfreerdp)[0-9]*$/ {active=1}
        / \/Applications\/NativeRDP[.]app\/Contents\/Helpers\/.*\/Contents\/MacOS\/[^\/]+$/ {child=1}
        END {print !live ? "stalled" : active ? "active" : child ? "unknown" : "idle"}') || return 1
    case "$result" in
        stalled) reason=stalled; return 1 ;;
        unknown) reason=path; return 1 ;;
        idle) if [ -d "$marker" ]; then reason=restore; return 1; fi; return 0 ;;
        active) ;;
        *) return 1 ;;
    esac
    reason=interface
    line=$(/sbin/ifconfig awdl0 2>/dev/null) || return 1
    case "$line" in
        "awdl0: flags="*"<UP,"*) reason=pause; return 1 ;;
        "awdl0: flags="*"<"*) return 0 ;;
        *) return 1 ;;
    esac
}
healthy() {
    if [ -f "$db/incident" ]; then
        note 'AWDL health restored'
        /bin/rm -f "$db/incident" "$db/notified"
    fi
}
repair() {
    case "$reason" in service|stalled|pause|restore) ;; *) return 0 ;; esac
    # Reload only the exact trusted pair installed by this deployment.
    h=$(/usr/bin/shasum -a 256 "$helper" "$plist" 2>/dev/null) || return 1
    [ "$h" = "154fcc45ace1c04294660e2f774f3b960f3c969d8c552168b26efbd1c25b2273  $helper
3ae39b7e848d9c96ea8029f3440f16c05b50742c6be9a577410af51b2218f3a9  $plist" ] || return 1
    /bin/launchctl enable "system/$job" || return 1
    if ! /bin/launchctl print "system/$job" >/dev/null 2>&1; then
        /bin/launchctl bootstrap system "$plist"
    else
        /bin/launchctl kickstart -k "system/$job"
    fi
}
notify() {
    case "$reason" in
        service|stalled) msg='AWDL 自动开关服务未能恢复。远程桌面可能出现延迟。' ;;
        pause) msg='FreeRDP 运行中，AWDL 暂停失败。画面或声音可能卡顿。' ;;
        restore) msg='FreeRDP 已退出，AWDL 恢复失败。隔空投送可能暂时不可用。' ;;
        path) msg='检测到未知的 NativeRDP 辅助程序，请核对新版客户端路径。' ;;
        *) msg='无法确认 FreeRDP 或 AWDL 状态，请检查远程桌面网络优化服务。' ;;
    esac
    uid=$(/usr/bin/stat -f %u /dev/console) || return 1
    case "$uid" in ''|*[!0-9]*) return 1 ;; esac
    [ "$uid" -ge 501 ] || return 1
    /bin/launchctl asuser "$uid" /usr/bin/sudo -n -H -u "#$uid" /usr/bin/osascript -e 'on run argv' -e 'display alert "远程桌面网络优化异常" message (item 1 of argv) as warning buttons {"知道了"} default button 1 giving up after 45' -e 'end run' "$msg" >/dev/null
}
if inspect; then healthy; exit 0; fi
# A direct app launch bypasses the optional local command hook.
case "$reason" in pause|restore) /usr/bin/notifyutil -p local.nativerdp.awdl.start || : ;; esac
# Grace period covers ordinary startup, shutdown and automatic interface changes.
/bin/sleep 4
if inspect; then healthy; exit 0; fi
now=$(/bin/date +%s)
last=$(/usr/bin/stat -f %m "$db/incident" 2>/dev/null || echo 0)
if [ "$now" -ge "$last" ] && [ "$((now-last))" -lt 120 ]; then
    [ ! -f "$db/notified" ] || exit 0
else
    note "AWDL check failed ($reason), attempting repair"
    /usr/bin/touch "$db/incident"
    repair || note 'Repair command failed'
    /bin/sleep 7
    if inspect; then healthy; exit 0; fi
fi
[ ! -f "$db/notified" ] || exit 0
note "AWDL issue persists ($reason)"
if notify; then /usr/bin/touch "$db/notified"; fi
