#!/bin/bash
set -euo pipefail
export PATH="$PSPDEV/bin:/usr/bin:/bin"
out=.build/latest/psp
mkdir -p "$out"
cp Makefile main.c exports.exp charge_logic.h charge_logic.c "$out/"
gcc -std=c99 -O1 -g -Wall -Wextra -Werror -fsanitize=undefined,address -fno-omit-frame-pointer -fno-pie -no-pie tests/test_charge_logic.c charge_logic.c -o .build/latest/host
.build/latest/host
(
    cd "$out"
    make -s -B CC='psp-gcc -fstack-usage'
    test -z "$(psp-nm -u gochargelimit.elf)"
    psp-size gochargelimit.elf
    sha256sum gochargelimit.prx
)
"${PYTHON:-python3}" tests/psp_smoke.py "$out/gochargelimit.elf" "$@"
CHARGE_PRX="$out/gochargelimit.prx" "${PYTHON:-python3}" tests/psp_smoke.py "$out/gochargelimit.elf" "$@"
