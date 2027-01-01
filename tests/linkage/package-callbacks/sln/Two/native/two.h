#ifndef TWO_H
#define TWO_H
/* a native that calls back into the program */
FIRE_FN Value two_call(Value f) {
    OwnList list;
    ownListInit(&list, poolMark(), NULL);
    callLam(f, 0, NULL, &list);
    leave(&list);
    return Undef();
}
#endif
