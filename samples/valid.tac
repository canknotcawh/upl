    x@0 = 1
    t0 = x@0 + 1
    y@1 = t0
    t1 = y@1 >= x@0
    bigger@2 = t1
    t2 = y@1 > x@0
    ifFalse t2 goto L0
    t3 = x@0 + 1
    t4 = t3 * 2
    print t4
    goto L1
L0:
    print x@0
L1:
L2:
    t5 = x@0 + 1
    x@0 = t5
    t6 = x@0 > 3
    if t6 goto L2
    i@3 = 0
L3:
    t7 = i@3 > 2
    ifFalse t7 goto L4
    print i@3
    t8 = i@3 + 1
    i@3 = t8
    goto L3
L4:
    t9 = bigger@2 == bigger@2
    print t9
