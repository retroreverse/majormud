#!/bin/sh
# match.py and the other tools here; PY names a python3 that has the capstone module
exec "${PY:-python3}" -B "$(dirname "$0")/${T:-match}.py" "$@"
