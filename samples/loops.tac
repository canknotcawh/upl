    total@0 = 0
L0:
    t0 = total@0 + 1
    total@0 = t0
    t1 = total@0 > 3
    if t1 goto L0
    index1@1 = 0
L1:
    t2 = index1@1 >= 2
    ifFalse t2 goto L2
    t3 = total@0 + index1@1
    total@0 = t3
    print total@0
    t4 = index1@1 + 1
    index1@1 = t4
    goto L1
L2:
