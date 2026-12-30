#!/bin/sh
# Builds the launcher on Linux with MinGW-w64. usage: build.sh OUTPUT_FOLDER
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=$(mkdir -p "$1" && cd "$1" && pwd)
cd "$here"
flags="-std=c++20 -O2 -Wall -Wextra -Werror -municode -static -s"
x86_64-w64-mingw32-windres launcher.rc "$out/launcher.res.o"
x86_64-w64-mingw32-g++-posix $flags -mwindows launcher.cpp "$out/launcher.res.o" \
  -o "$out/PortableBrowser.exe" -lshell32
rm "$out/launcher.res.o"
# The launcher must not be able to touch the registry.
if x86_64-w64-mingw32-objdump -p "$out/PortableBrowser.exe" |
  grep -Ei 'ADVAPI32|SHLWAPI|ntdll|[[:space:]](Reg[A-Z]|SHReg|SHSetValue|WriteProfile|WritePrivateProfile)'; then
  echo "error: the launcher imports a registry function" >&2
  exit 1
fi
