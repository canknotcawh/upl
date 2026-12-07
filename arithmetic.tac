    a@0 = 10
    b@1 = 3
    t0 = a@0 - b@1
    print t0
    t1 = a@0 / b@1
    print t1
    t2 = a@0 % b@1
    print t2
    t3 = 0 - a@0
    t4 = b@1 * 2
    t5 = t3 + t4
    print t5
    t7 = a@0 < b@1
    t8 = t7 == 0
    t6 = t8
    ifFalse t8 goto L0
    t9 = a@0 >= b@1
    t6 = t9
L0:
    print t6
    t11 = a@0 != b@1
    t10 = t11
    if t11 goto L1
    t10 = 0
L1:
    print t10
