.class public Loops
.super java/lang/Object

.method public static main([Ljava/lang/String;)V
    .limit stack 2
    .limit locals 8
    ldc 0
    istore 1
L0:
    iload 1
    ldc 1
    iadd
    istore 2
    iload 2
    istore 1
    iload 1
    ldc 3
    if_icmpgt C0t
    iconst_0
    goto C0e
C0t:
    iconst_1
C0e:
    istore 3
    iload 3
    ifne L0
    ldc 0
    istore 4
L1:
    iload 4
    ldc 2
    if_icmpge C1t
    iconst_0
    goto C1e
C1t:
    iconst_1
C1e:
    istore 5
    iload 5
    ifeq L2
    iload 1
    iload 4
    iadd
    istore 6
    iload 6
    istore 1
    getstatic java/lang/System/out Ljava/io/PrintStream;
    iload 1
    invokevirtual java/io/PrintStream/println(I)V
    iload 4
    ldc 1
    iadd
    istore 7
    iload 7
    istore 4
    goto L1
L2:
    return
.end method
