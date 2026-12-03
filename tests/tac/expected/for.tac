    sum@0 = 0
    i@1 = 0
L0:
    t0 = i@1 > 2
    ifFalse t0 goto L1
    t1 = sum@0 + i@1
    sum@0 = t1
    t2 = i@1 + 1
    i@1 = t2
    goto L0
L1:
    print sum@0
