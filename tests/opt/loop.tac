    i@0 = 0
    sum@1 = 0
L0:
    t0 = 2 * 3
    t1 = sum@1 + t0
    sum@1 = t1
    t2 = i@0 + 1
    i@0 = t2
    t3 = 10 / 2
    t4 = i@0 < t3
    if t4 goto L0
    print sum@1
