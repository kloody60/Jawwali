#!/bin/bash
# Builds bin/jawwali-aac.dll: from an MSYS2 UCRT64 shell, bash build.sh
# Needs: pacman -S mingw-w64-ucrt-x86_64-{gcc,fdk-aac}. With "sample" it also writes test/tone.eld, the sound the test decodes.
set -e; cd "$(dirname "$0")"
gcc -O2 -shared -static -s -o ../bin/jawwali-aac.dll aac.c -lfdk-aac -lstdc++ -lm
if [ "$1" = sample ]; then gcc -O2 -static -o /tmp/tone.exe tone.c -lfdk-aac -lstdc++ -lm; /tmp/tone.exe ../test/tone.eld; rm /tmp/tone.exe; fi
ls -la ../bin/jawwali-aac.dll
