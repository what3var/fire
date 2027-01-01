#ifndef SCREEN_H
#define SCREEN_H
/* A native that waits in the system and may call back from there. (The lambda keeps the VM from letting the others run during the whole call, as the windows package does.) */
FIRE_FN Value screen_show(Value ms, Value f) {
    OwnList list;
#ifdef FIRE_RT_AWAY
    bool away = fire_awayCall();
#endif
    fire_plat_sleepMs(ms.i);
    if (f.kind == K_Lambda) {
        ownListInit(&list, poolMark(), NULL);
        callLam(f, 0, NULL, &list);
        leave(&list);
        fire_plat_sleepMs(ms.i);
    }
#ifdef FIRE_RT_AWAY
    fire_backCall(away);
#endif
    return Undef();
}
#endif
