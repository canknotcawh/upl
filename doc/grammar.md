# UPL grammar used by the demo

The grammar is expressed in a compact EBNF-like notation. `*` means zero or more repetitions and `{ ... }` denotes a block.

```text
program       ::= "begin" top-item* "end"
top-item      ::= funcdef | item
funcdef       ::= type identifier "(" [param ("," param)*] ")" block
param         ::= type identifier
item          ::= declaration ";" | statement
declaration   ::= type identifier ["=" expression]
type          ::= "int" | "bool"
statement     ::= block
                | identifier "=" expression ";"
                | "if" "(" expression ")" "then" block ["else" block]
                | "do" block "while" "(" expression ")" ";"
                | "for" "(" [for-init] ";" [expression] ";" [assignment] ")" block
                | "print" "(" expression ")" ";"
                | "return" expression ";"
block         ::= "{" item* "}"
for-init      ::= declaration-without-semicolon | assignment-without-semicolon
expression    ::= or-expr
or-expr       ::= and-expr ("||" and-expr)*
and-expr      ::= equality ("&&" equality)*
equality      ::= relational (("==" | "!=") relational)*
relational    ::= additive (("<" | "<=" | ">" | ">=") additive)*
additive      ::= term (("+" | "-") term)*
term          ::= unary (("*" | "/" | "%") unary)*
unary         ::= ("!" | "-") unary | primary
primary       ::= integer | "true" | "false" | identifier
                | identifier "(" [expression ("," expression)*] ")"
                | "(" expression ")"
```

Function definitions are top-level items: they live inside `begin ... end`, may be interleaved with declarations and statements in any order, and cannot be nested inside a block. `return` always carries an expression, and calls are ordinary primary expressions, so `fib(n - 1) + fib(n - 2)` parses as one expression.

The grammar establishes the precedence ladder structurally: `* / %` above `+ -`, arithmetic above comparisons, comparisons above `&&`, and `||` lowest. Unary `-` and `!` bind tighter than every binary operator. Chained comparisons such as `a < b < c` are accepted syntactically and become a type error once semantic analysis exists.

This demo accepts the assignment's sample by requiring braces around `if`, loop, and `for` bodies, and by ending declarations, assignments, `print` and `return` with `;`.
