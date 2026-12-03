.class public Valid
.super java/lang/Object

.method public static main([Ljava/lang/String;)V
    .limit stack 2
    .limit locals 15
    ldc 1
    istore 1
    iload 1
    ldc 1
    iadd
    istore 2
    iload 2
    istore 3
    iload 3
    iload 1
    if_icmpge C0t
    iconst_0
    goto C0e
C0t:
    iconst_1
C0e:
    istore 4
    iload 4
    istore 5
    iload 3
    iload 1
    if_icmpgt C1t
    iconst_0
    goto C1e
C1t:
    iconst_1
C1e:
    istore 6
    iload 6
    ifeq L0
    iload 1
    ldc 1
    iadd
    istore 7
    iload 7
    ldc 2
    imul
    istore 8
    getstatic java/lang/System/out Ljava/io/PrintStream;
    iload 8
    invokevirtual java/io/PrintStream/println(I)V
    goto L1
L0:
    getstatic java/lang/System/out Ljava/io/PrintStream;
    iload 1
    invokevirtual java/io/PrintStream/println(I)V
L1:
L2:
    iload 1
    ldc 1
    iadd
    istore 9
    iload 9
    istore 1
    iload 1
    ldc 3
    if_icmpgt C2t
    iconst_0
    goto C2e
C2t:
    iconst_1
C2e:
    istore 10
    iload 10
    ifne L2
    ldc 0
    istore 11
L3:
    iload 11
    ldc 2
    if_icmpgt C3t
    iconst_0
    goto C3e
C3t:
    iconst_1
C3e:
    istore 12
    iload 12
    ifeq L4
    getstatic java/lang/System/out Ljava/io/PrintStream;
    iload 11
    invokevirtual java/io/PrintStream/println(I)V
    iload 11
    ldc 1
    iadd
    istore 13
    iload 13
    istore 11
    goto L3
L4:
    iload 5
    iload 5
    if_icmpeq C4t
    iconst_0
    goto C4e
C4t:
    iconst_1
C4e:
    istore 14
    getstatic java/lang/System/out Ljava/io/PrintStream;
    iload 14
    invokevirtual java/io/PrintStream/println(Z)V
    return
.end method
