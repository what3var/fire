#ifndef RING_H
#define RING_H
/* What a window does with its handlers (packages/windows/native/fire_bridge_windows.h), without a window: a handler is called as a member of the main program's group,
 * the loop's switch point gives those that waited their turn, and a wait of the loop lets the other threads run. */
FIRE_FN Value ring_call(Value f, Value n) {
    OwnList list;
    ownListInit(&list, poolMark(), NULL);
    if (!fire_groupCall(f, 1, &n)) callLam(f, 1, &n, &list);
    leave(&list);
    return Undef();
}
FIRE_FN Value ring_tick(void) { fire_groupRun(); return Undef(); }
FIRE_FN Value ring_rest(Value ms) { (void)fire_frameWait((double)ms.i / 1000.0); return Undef(); }
#endif
