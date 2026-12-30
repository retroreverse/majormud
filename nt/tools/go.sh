#!/bin/sh
# compile the named units (or all) for development, then summarise
cd "$(dirname "$0")/.."; python3 -B tools/cc.py --dev "$@" | grep -E 'FAIL|Error|Fatal'; tools/m.sh | tail -2 | grep 'LOST\|matching'
