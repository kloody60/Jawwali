#!/bin/bash
# Builds bin/jawwali-airplay.exe (one file, no DLLs) with MSYS2's UCRT64 gcc:
#   from an MSYS2 UCRT64 shell, bash build.sh
# Needs: pacman -S mingw-w64-ucrt-x86_64-{gcc,libplist,openssl}
set -e
cd "$(dirname "$0")"
L=uxplay/lib; O=$(mktemp -d); trap 'rm -rf "$O"' EXIT
F="-O2 -DSTANDALONE -DNOHOLD -DPLIST_210 -DPLIST_230 -DLIBPLIST_STATIC -DOPENSSL_API_COMPAT=0x10101000L -I$L -I$L/playfair -I$L/fairplay_v2 -I$L/llhttp -I$L/mdnsd"
for f in $L/*.c $L/playfair/*.c $L/fairplay_v2/*.c $L/llhttp/*.c $L/mdnsd/*.c main.c; do echo "$f"; done |
  xargs -P 8 -I{} sh -c 'gcc '"$F"' -c "{}" -o "'"$O"'/$(echo "{}" | tr / _).o" || exit 255'
windres about.rc -O coff -o "$O/about.o"
gcc -static -s -o ../bin/jawwali-airplay.exe "$O"/*.o -lplist-2.0 -lcrypto -lws2_32 -lwsock32 -liphlpapi -lcrypt32 -lbcrypt -ladvapi32 -luser32 -lgdi32 -lpthread -lstdc++ -lm
ls -la ../bin/jawwali-airplay.exe
