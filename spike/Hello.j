.class public Hello
.super java/lang/Object

.method public static main([Ljava/lang/String;)V
    .limit stack 3
    .limit locals 1
    getstatic java/lang/System/out Ljava/io/PrintStream;
    iconst_1
    iconst_2
    iadd
    iconst_3
    imul
    invokevirtual java/io/PrintStream/println(I)V
    return
.end method
