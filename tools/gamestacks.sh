#!/bin/sh
# gamestacks.sh [seconds]: run the dev build, attach gdb after N seconds, print game thread stacks.
cd "$(dirname "$0")/.." || exit 1
./build/Superman64Recompiled roms/baserom.eu.z64 > build/run.log 2>&1 &
PID=$!
sleep "${1:-8}"
timeout 60 gdb -q -batch -p $PID -ex 'set pagination off' -ex 'thread apply all bt 40' > build/gdb.log 2>&1
kill $PID 2>/dev/null
python3 - <<'PY'
import re
t = open('build/gdb.log').read()
for blk in re.split(r'\n(?=Thread \d+ )', t):
    head = blk.split('\n')[0]
    if '[Game]' in head:
        print(head[:90])
        for l in blk.split('\n')[1:]:
            m = re.match(r'#(\d+)\s+(?:0x[0-9a-f]+ in )?(\S+)', l)
            if m and not m.group(2).startswith(('__', 'std::', 'moodycamel', 'execute_native', 'start_thread', 'run_thread_function', '_thread_func')):
                print('   ', m.group(1), m.group(2))
PY
