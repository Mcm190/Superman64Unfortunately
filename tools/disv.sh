#!/bin/sh
# disv.sh VRAM SIZE : disassemble a main-segment function by vram
here=$(dirname "$0")
s=$(( $1 - 0x80000400 + 0x1000 ))
exec "$here/../.venv/bin/python" -I "$here/dis.py" "$here/../roms/baserom.eu.z64" $(printf '%X' $s) $(printf '%X' $(( s + $2 )))
