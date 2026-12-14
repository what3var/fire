#!/bin/sh
# The lifeline of forge and the VM (native/base/fire_lifeline.h): see steps. Arguments: forge, fire, the output folder.
FORGE=$1; FIRE=$2; OUT=$3
# a process that runs (not one that has ended and waits for its parent)
alive() { [ -r /proc/$1/stat ] && ! sed 's/.*) //' /proc/$1/stat | grep -q '^[ZX]'; }
# waits until the processes are gone (at most 10 s): 0 when they are
gone() {
    i=0
    while [ $i -lt 100 ]; do
        any=0
        for p in "$@"; do if alive $p; then any=1; fi; done
        [ $any = 0 ] && return 0
        sleep 0.1; i=$((i + 1))
    done
    return 1
}
# waits until the report has a line (at most 30 s: forge compiles first)
reported() {
    i=0
    while [ $i -lt 300 ]; do [ -s "$1" ] && return 0; sleep 0.1; i=$((i + 1)); done
    return 1
}
printf '#import "time"\nprint("up")\nwhile (true) { Sleep(20) }\n' > $OUT/loop.fire
"$FORGE" bytecode $OUT/loop.fire -o $OUT/loop.fbc > $OUT/bytecode.out 2>&1 || { echo "FAIL bytecode"; cat $OUT/bytecode.out; exit 1; }

# 1: forge run - forge and the VM it started watch the owner
sleep 600 > /dev/null 2>&1 &
OWNER=$!
: > $OUT/r1.pids
FIRE_OWNER_PID=$OWNER FIRE_PROCESS_REPORT=$OUT/r1.pids "$FORGE" run $OUT/loop.fire > $OUT/r1.out 2>&1 &
FORGEPID=$!
reported $OUT/r1.pids || echo "FAIL forge run: the VM did not record itself"
VM=$(head -1 $OUT/r1.pids | cut -d' ' -f1)
STAMP=$(head -1 $OUT/r1.pids | cut -d' ' -f2)
[ "$STAMP" = "$(sed 's/.*) //' /proc/$VM/stat | cut -d' ' -f20)" ] || echo "FAIL forge run: the stamp of the VM is not its start time"
alive $VM && alive $FORGEPID || echo "FAIL forge run: not running"
kill -9 $OWNER
gone $VM $FORGEPID || { echo "FAIL forge run: still running"; kill -9 $VM $FORGEPID 2>/dev/null; }
wait $FORGEPID; CODE=$?
alive $VM || echo "forge run: forge $CODE, the VM gone"

# 2: fire run alone (no forge in between, no PR_SET_PDEATHSIG of forge): the VM's own watcher
sleep 600 > /dev/null 2>&1 &
OWNER=$!
FIRE_OWNER_PID=$OWNER "$FIRE" run $OUT/loop.fbc > $OUT/r2.out 2>&1 &
VM=$!
sleep 1
alive $VM || echo "FAIL fire run: not running"
kill -9 $OWNER
gone $VM || { echo "FAIL fire run: still running"; kill -9 $VM 2>/dev/null; }
wait $VM; echo "fire run: $?"

# 3: without the variable nothing changes
sleep 600 > /dev/null 2>&1 &
OWNER=$!
"$FIRE" run $OUT/loop.fbc > $OUT/r3.out 2>&1 &
VM=$!
sleep 1
kill -9 $OWNER
sleep 1
if alive $VM; then echo "no owner: runs on"; else echo "FAIL no owner: ended"; fi
kill -9 $VM 2>/dev/null; wait $VM 2>/dev/null

# 4: an owner that has ended already
sh -c 'exit 0' &
DEAD=$!
wait $DEAD
FIRE_OWNER_PID=$DEAD "$FIRE" run $OUT/loop.fbc > $OUT/r4.out 2>&1 &
VM=$!
gone $VM || { echo "FAIL owner gone already: still running"; kill -9 $VM 2>/dev/null; }
wait $VM; echo "owner gone already: $?"
exit 0
