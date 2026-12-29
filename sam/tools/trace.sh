#!/bin/sh
# Names for the addresses of a "[SAM] trace" line:  sam/tools/trace.sh < flycast.log
elf=${ELF:-$(dirname "$0")/../../build/sam/dc/sam.elf}
grep -a "SAM\] trace" | tail -${N:-1} | sed 's/.*trace//' | tr ' ' '\n' | grep . | xargs sh-elf-addr2line -Cfpse "$elf"
