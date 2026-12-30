#!/bin/bash
# Checks that our patches fit the pinned upstream version, then tests them.
# Downloads only the Chromium files that our patches change.
# Usage: check.sh WORK_FOLDER   Needs: git, clang++, MinGW-w64, Wine, a display.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$1"; work=$(cd "$1" && pwd)
wine=${WINE:-wine}

echo "== Get upstream"
if [ ! -d "$work/upstream" ]; then
  git init -q "$work/upstream"
  git -C "$work/upstream" fetch -q --depth 1 \
    https://github.com/ungoogled-software/ungoogled-chromium-windows "$(cat "$here/upstream.txt")"
  git -C "$work/upstream" checkout -q FETCH_HEAD
  git -C "$work/upstream" submodule update -q --init --depth 1
fi
git -C "$work/upstream" checkout -q . && git -C "$work/upstream" clean -qfd
python3 "$here/scripts/apply.py" "$work/upstream" >/dev/null
version=$(cat "$work/upstream/ungoogled-chromium/chromium_version.txt")

echo "== Get the files that we change from Chromium $version"
rm -rf "$work/src"; mkdir "$work/src"; cd "$work/src"; git init -q .
changed=$(grep -h '^--- a/' "$here"/patches/*.patch | cut -c7- | sort -u)
headers='base/win/registry.h chrome/chrome_elf/nt_registry/nt_registry.h
  chrome/chrome_elf/nt_registry/nt_registry_functions.h
  chrome/chrome_elf/third_party_dlls/beacon.h'
for file in $changed $headers; do echo "$file"; done | xargs -P 8 -I FILE \
  curl -fsS --retry 3 --create-dirs -o FILE \
  "https://raw.githubusercontent.com/chromium/chromium/$version/FILE"
cp -r . "$work/original.tmp"; rm -rf "$work/original"; mv "$work/original.tmp" "$work/original"

echo "== Apply the upstream patches to those files, then ours"
only=(); for file in $changed; do only+=("--include=$file"); done
for root in "$work/upstream/ungoogled-chromium/patches" "$work/upstream/patches"; do
  grep -v '^\s*\(#\|$\)' "$root/series" | tr -d '\r' | while read -r patch; do
    case $patch in
      portable-browser/*) patch -p1 --forward --fuzz=0 --no-backup-if-mismatch -i "$root/$patch" ;;
      *) git apply "${only[@]}" "$root/$patch" ;;
    esac
  done
done

echo "== Site filter"
clang++ -std=c++20 -Wall -Wextra -Werror -I. "$here/patches/test/site_filter_test.cpp" -o "$work/site_filter_test"
"$work/site_filter_test" "$(tr -d '\r' <"$here/config/allowed-sites.txt" | grep -v '^\(#\|$\)' | paste -sd,)"

echo "== Registry"
compile() {
  (cd "$1" && x86_64-w64-mingw32-g++-posix -std=c++23 -O1 -static -DUNICODE -D_UNICODE -DNDEBUG \
    -D_WIN32_WINNT=0x0A00 -I"$here/patches/test/shim" -I. -include limits -include shim.h -Wno-attributes -Wno-unused-result \
    "$here/patches/test/registry_test.cpp" base/win/registry.cc \
    chrome/chrome_elf/nt_registry/nt_registry.cc chrome/chrome_elf/third_party_dlls/beacon.cc \
    -o "$2" -lntdll -lshlwapi)
}
compile "$work/src" "$work/registry_test.exe"
# The control uses the original registry code. beacon.cc needs more of Chromium.
cp chrome/chrome_elf/third_party_dlls/beacon.cc "$work/original/chrome/chrome_elf/third_party_dlls/"
compile "$work/original" "$work/registry_test_original.exe"
export WINEDEBUG=-all
$wine "$work/registry_test.exe"
if $wine "$work/registry_test_original.exe" >/dev/null; then
  echo "error: the registry test also passes without our patch" >&2; exit 1
fi

echo "== Launcher"
"$here/launcher/build.sh" "$work/bin"
for test in fake_browser:-mwindows answer:; do
  x86_64-w64-mingw32-g++-posix -std=c++20 -O1 -static -municode ${test#*:} \
    "$here/launcher/test/${test%%:*}.cpp" -o "$work/bin/${test%%:*}.exe"
done
"$here/launcher/test/run.sh" "$work/bin"
echo "== All checks passed"
