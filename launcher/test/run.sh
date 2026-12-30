#!/bin/bash
# Tests the launcher in Wine. usage: run.sh FOLDER_WITH_BUILT_FILES
set -u
list=$(cd "$(dirname "$0")/../../config" && pwd)/allowed-sites.txt
bin=$(cd "$1" && pwd)
wine=${WINE:-wine}
export WINEDEBUG=-all WINEARCH=win64
user="$WINEPREFIX/drive_c/users/$(id -un)"
failed=0
check() { if eval "$2"; then echo "  ok: $1"; else echo "  FAILED: $1"; failed=1; fi; }
fresh() {
  rm -rf "$user/Desktop/pb test"; mkdir -p "$user/Desktop/pb test/app"
  cp "$bin/PortableBrowser.exe" "$user/Desktop/pb test/"
  cp "$bin/fake_browser.exe" "$user/Desktop/pb test/app/chrome.exe"
  cp "$list" "$user/Desktop/pb test/"
}
d="$user/Desktop/pb test/data"; run="C:\\users\\$(id -un)\\Desktop\\pb test\\PortableBrowser.exe"
launch() { timeout 40 $wine "$run" "$@" >/dev/null 2>&1 & pid=$!; }
answer() { $wine "$bin/answer.exe" "$1" 15 2>/dev/null; }

echo "1. Delete the session; the browser restarts itself first"
fresh; launch 'https://example.com/?a=b c' --disable-encryption; answer yes; wait $pid
check "waited for the restarted browser" '[ -e "$d/late-write" ]'
check "cookies deleted in every profile" '[ ! -e "$d/Default/Network/Cookies" ] && [ ! -e "$d/Profile 1/Network/Cookies" ]'
check "tabs, site storage and site databases deleted" '[ ! -e "$d/Default/Sessions" ] && [ ! -e "$d/Default/Local Storage" ] && [ ! -e "$d/Default/IndexedDB/https_example.com_0.indexeddb.leveldb" ]'
check "cache and temp deleted" '[ ! -e "$d/Default/Cache" ] && [ ! -e "$d/ShaderCache" ] && [ ! -e "$d/temp" ]'
check "bookmarks, passwords, history and settings kept" '[ -e "$d/Default/Bookmarks" ] && [ -e "$d/Default/Login Data" ] && [ -e "$d/Default/History" ] && [ -e "$d/Default/Preferences" ] && [ -e "$d/Local State" ]'
check "extension data kept" '[ -e "$d/Default/IndexedDB/chrome-extension_abc_0.indexeddb.leveldb/1.log" ]'
check "question marked as answered" '[ ! -e "$d/ask-to-delete-session" ]'
check "link passed on, unsafe switch dropped" 'tr -d "\0" <"$d/commands.log" | grep -q "example.com/?a=b c" && ! tr -d "\0" <"$d/commands.log" | grep -q disable-encryption'

check "only the listed sites allowed" 'tr -d "\0" <"$d/commands.log" | grep -q -- "--allowed-sites=google.com,google.co.id,.*,+gstatic.com,.*,claude.ai,.*,+js.stripe.com --no-first-run"'

echo "2. Keep the session"
fresh; launch; answer no; wait $pid
check "cookies kept" '[ -e "$d/Default/Network/Cookies" ]'
check "cache deleted anyway" '[ ! -e "$d/Default/Cache" ]'
check "question marked as answered" '[ ! -e "$d/ask-to-delete-session" ]'

echo "3. Interrupted before the answer, as in a Windows shutdown"
fresh; launch; answer kill; wait $pid
check "question still open" '[ -e "$d/ask-to-delete-session" ] && [ -e "$d/Default/Network/Cookies" ]'
touch "$d/Default/Network/Trust Tokens"  # The stand-in browser never writes this file.
rm -f "$d/commands.log"; launch
check "asked before starting again" 'sleep 2; [ ! -e "$d/commands.log" ]'
answer yes; answer no; wait $pid
check "cleaned, then started" '[ ! -e "$d/Default/Network/Trust Tokens" ] && [ -e "$d/commands.log" ] && [ -e "$d/Default/Network/Cookies" ]'

echo "4. A second start while the browser is open"
fresh; launch; sleep 1; first=$pid; timeout 20 $wine "$run" https://second.example >/dev/null 2>&1
check "link handed to the open browser" 'sleep 0.5; tr -d "\0" <"$d/commands.log" | grep -q second.example'
answer no; wait $first

echo "5. The list of sites"
sites="$user/Desktop/pb test/allowed-sites.txt"
refused() { want=$2; launch; text=$(answer ok); wait $pid; check "$1" 'echo "$text" | grep -q "$want" && [ ! -e "$d/commands.log" ]'; }
fresh; rm "$sites"; refused "missing list: not started" "missing or can"
fresh; printf '# nothing\r\n\r\n' >"$sites"; refused "empty list: not started" "no sites in it"
fresh; printf 'claude.ai\nhttps://evil.example/\n' >"$sites"; refused "bad line: not started" "Line 2 of"
fresh; printf 'claude.ai --disable-encryption\n' >"$sites"; refused "extra switch in the list: not started" "Line 1 of"
fresh; printf '\357\273\277Claude.AI # note\r\n  +gstatic.com  \r\n' >"$sites"; launch; answer no; wait $pid
check "Notepad's file format read correctly" 'tr -d "\0" <"$d/commands.log" | grep -q -- "--allowed-sites=claude.ai,+gstatic.com --no-first-run"'

echo "6. Outside the user folder"
rm -rf "$WINEPREFIX/drive_c/pb"; mkdir -p "$WINEPREFIX/drive_c/pb/app"
cp "$bin/PortableBrowser.exe" "$WINEPREFIX/drive_c/pb/"; cp "$bin/fake_browser.exe" "$WINEPREFIX/drive_c/pb/app/chrome.exe"
timeout 20 $wine 'C:\pb\PortableBrowser.exe' >/dev/null 2>&1 & pid=$!; text=$(answer ok); wait $pid
check "refused, nothing written" 'echo "$text" | grep -q "into your user folder"' 
check "no data folder made" '[ ! -e "$WINEPREFIX/drive_c/pb/data" ]'

rm -rf "$user/Desktop/pb test" "$WINEPREFIX/drive_c/pb"
exit $failed
