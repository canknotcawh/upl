# Đánh giá hiện trạng & kế hoạch hoàn thiện UPL compiler

Tài liệu này gồm hai phần: (1) đánh giá trung thực những gì repo `upl` đang có, dựa trên việc build và chạy thử thực tế; (2) kế hoạch phát triển từng giai đoạn để hoàn thiện các phần còn thiếu: **bảng ký hiệu, kiểm tra kiểu, báo lỗi ba tầng (từ vựng / cú pháp / ngữ nghĩa), sinh mã 3 địa chỉ, sinh dạng trung gian thứ hai, sinh Jasmin → bytecode JVM**, cùng hai tính năng cộng điểm **định nghĩa hàm và gọi hàm**.

---

## 1. Tóm tắt đánh giá

Repo hiện là một **front-end phân tích cú pháp hoàn chỉnh** (lexer + parser + AST + báo lỗi từ vựng/cú pháp), nhưng **chưa có tầng ngữ nghĩa và chưa có bất kỳ tầng sinh mã nào**. Nói cách khác: pipeline dừng ở AST và in ra cây.

| Hạng mục | Hiện trạng | Điểm (thang 10) |
|---|---|---|
| Từ vựng (lexer, token, vị trí, comment, literal) | Chạy đúng, có vị trí dòng/cột chính xác, phát hiện `a1b` đúng luật đề | **8.0** |
| Cú pháp (grammar, AST, phục hồi lỗi) | Đúng grammar, AST in được, phục hồi tại `;`; thiếu hàm/`return`; phục hồi còn thô | **7.0** |
| Bảng ký hiệu | Không có | **0** |
| Kiểm tra kiểu / ngữ nghĩa | Không có (chương trình sai ngữ nghĩa vẫn exit 0) | **0** |
| Mã 3 địa chỉ (TAC) | Không có | **0** |
| Dạng trung gian thứ hai | Không có | **0** |
| Sinh Jasmin → bytecode JVM | Không có | **0** |
| Định nghĩa hàm / gọi hàm (điểm cộng) | Không có, grammar chưa hỗ trợ | **0** |
| Kỹ nghệ: build, test, tài liệu | Tài liệu tốt; **`make` đang hỏng**; test chỉ chạy trên PowerShell | **4.0** |

**Kết luận:** nếu rubric chia đều 4 phần (phân tích từ vựng–cú pháp, ngữ nghĩa, sinh mã + IR + bytecode, điểm cộng hàm) thì hiện tại mới đạt khoảng **25–30%**. Tin tốt: phần khó nhất về mặt "công thức" (đếm dòng/cột, phục hồi lỗi, cấu trúc AST, tài liệu hợp đồng) đã xong và đúng hướng, nên các tầng còn lại chỉ là **thêm module**, không phải viết lại. Khối lượng còn lại ước tính **10–11 ngày công** (mục 12).

---

## 2. Những gì đang tốt — giữ nguyên, không viết lại

- **Tách lớp rõ ràng**: `lexer/lexer.l`, `parser/parser.y`, `parser/ast.[ch]`, `main.c`. Rất thuận lợi để chèn thêm tầng `semantic/`, `ir/`, `backend/`.
- **Vị trí nguồn chính xác**: `%locations` + `YY_USER_ACTION` tự đếm `scan_line`/`scan_column` (đúng cả với tab và comment nhiều dòng) thay vì phụ thuộc `yylineno`. Đây là điểm mạnh thật sự và là nền tảng cho báo lỗi ngữ nghĩa sau này.
- **Literal số nguyên có kiểm tra `ERANGE`**, comment `//`, `/* */` (kể cả lỗi chưa đóng comment — báo đúng vị trí mở comment).
- **Luật định danh đúng đề**: `VALID_ID` / `INVALID_ID` tách riêng, `begin2` là identifier, `a1b` bị từ chối.
- **Quản lý bộ nhớ có ý thức**: `%destructor` cho `char *` và `Ast *`, `ast_strdup` cho mỗi token (không trả con trỏ vào buffer `yytext`), `ast_free` đệ quy.
- **Phục hồi lỗi cú pháp** bằng `items: items error ';'` → báo được nhiều lỗi trong một lần chạy (đã kiểm chứng: `examples/invalid.upl` báo 3 lỗi).
- **Tài liệu tốt**: `doc/INTEGRATION_CONTRACT.md`, `doc/grammar.md`, `tests/parser/README.md`. Đây là chất liệu dùng lại gần như nguyên vẹn cho báo cáo.

---

## 3. Vấn đề phát hiện được (có kiểm chứng)

Mọi kết luận dưới đây đều từ lần chạy thật trên máy này (GCC 15.2, Flex, Bison, OpenJDK 25).

| # | Vấn đề | Bằng chứng | Ảnh hưởng |
|---|---|---|---|
| V1 | **`make` hỏng** | `make -n` → `make: *** No rule to make target 'ast.c', needed by 'upl'. Stop.` | Không build lại được từ source; chỉ còn binary `upl` cũ |
| V2 | Makefile trỏ sai đường dẫn | Makefile cần `ast.c`, `parser.y`, `ast.h` ở thư mục gốc; thực tế là `parser/ast.c`, `parser/parser.y`, `lexer/lexer.l`; thiếu `-Iparser` | Cùng nguyên nhân V1 |
| V3 | Bản sao file sinh trùng lặp | `parser/parser.tab.c` và `parser.tab.c` giống nhau từng byte (md5 `06ebf532…`) | Rối, dễ sửa nhầm file, dễ commit nhầm |
| V4 | **Không có kiểm tra ngữ nghĩa** | `print(y)` với `y` chưa khai báo → `Parse successful`, exit 0. `int x` khai báo 2 lần → exit 0. `bool b = x + 1;` (int gán cho bool) → exit 0. `x = 5 > 3;` (bool gán cho int) → exit 0 | Mất toàn bộ điểm phần ngữ nghĩa |
| V5 | **Lỗi từ vựng bị nhân đôi thành lỗi cú pháp** | `int a1b = 0;` → in cả `Lexical error at 2:9: identifier 'a1b' …` **và** `Syntax error at 2:9: unexpected INVALID, expecting IDENTIFIER`. Tương tự với `-`, `/`, `<`, comment chưa đóng | Người dùng thấy 2 lỗi cho 1 sai sót; số đếm lỗi sai; báo cáo khó đọc |
| V6 | **Thiếu toán tử/literal cần cho sinh mã** | `int x = 5 - 3;` → `Lexical error: unexpected character '-'`; `/`, `%`, `<`, `<=`, `!=`, `!`, `&&`, `\|\|`, `true`, `false` đều chưa có | Không viết được vòng lặp giảm, không demo được `isub`/`idiv`/`irem`, không có literal bool dù `bool` là kiểu của đề |
| V7 | AST không lưu vị trí | `parser/ast.h`: chỉ có `kind/text/integer/left/middle/right/next` | Không thể báo lỗi ngữ nghĩa trỏ đúng `line:col` |
| V8 | Không có hàm/`return` | `MAX` của grammar là `begin … end` + statement | Mất điểm cộng; và vì nó ảnh hưởng AST + ngữ nghĩa + TAC + codegen nên **phải làm sớm**, không để cuối |
| V9 | Test chỉ có PowerShell | `tests/parser/run-tests.ps1` | Không chạy được trên Linux/macOS; không có test nào cho ngữ nghĩa và codegen |
| V10 | Chi tiết gây nhiễu | `%destructor { if ($$ != ast_root) ast_free($$); } program` — so sánh vô nghĩa vì `ast_root` được gán trong action; `yylineno` khai báo nhưng không dùng (đã có `scan_line`) | Dễ hiểu nhầm khi bảo trì; rủi ro double-free tiềm ẩn khi sửa parser |
| V11 | Literal nhận tới `LONG_MAX` nhưng đích là JVM `int` | `lexer.l` kiểm tra `ERANGE` theo `long` | Sinh mã sẽ tràn; cần kiểm tra ngữ nghĩa `int32` (E12) |
| V12 | Warning khi build | `scanner.c: 'input' defined but not used`, `'yyunput' defined but not used` | Cần `%option noinput nounput` để build sạch `-Wall -Wextra -pedantic` |

**Không có** vấn đề rò rỉ bộ nhớ rõ ràng ở luồng thành công: `ast_root` được `ast_free` trong `main.c`.

---

## 4. Kiến trúc đích

```
                       ┌──────────────────────────────────────────┐
  file .upl ──────────►│ lexer/lexer.l (Flex)                     │
                       │  → token + yylloc + lỗi từ vựng (L*)     │
                       └──────────────────┬───────────────────────┘
                                          ▼
                       ┌──────────────────────────────────────────┐
                       │ parser/parser.y (Bison)                  │
                       │  → AST (có line/col) + lỗi cú pháp (S*)  │
                       └──────────────────┬───────────────────────┘
                                          ▼
                       ┌──────────────────────────────────────────┐
                       │ semantic/: bảng ký hiệu + kiểm tra kiểu  │
                       │  → AST đã gán Sym* (slot, type)          │
                       │  → lỗi ngữ nghĩa (E*), cảnh báo (W*)     │
                       └──────────────────┬───────────────────────┘
                                          ▼
                       ┌──────────────────────────────────────────┐
                       │ ir/tac.c: AST → mã 3 địa chỉ (quadruple) │
                       │  → .tac text (--dump-tac)                │
                       └──────────────────┬───────────────────────┘
                                          ▼
                       ┌──────────────────────────────────────────┐
                       │ ir/linear.c: TAC → CFG + stack IR        │
                       │  basic block, temp → slot, mã ngăn xếp   │
                       │  → .ir text (--dump-ir)                  │
                       └──────────────────┬───────────────────────┘
                                          ▼
                       ┌──────────────────────────────────────────┐
                       │ backend/jasmin.c: stack IR → UplProgram.j│
                       └──────────────────┬───────────────────────┘
                                          ▼
                    jasmin.jar  ──►  UplProgram.class  ──►  java UplProgram
```

Cấu trúc thư mục sau khi hoàn thiện:

```
main.c                  điều phối CLI: --dump-ast --dump-sym --dump-tac --dump-ir
                        --emit-jasmin -o --run-tac --max-errors=N
diag/diag.[ch]          module chẩn đoán dùng chung cho cả 4 tầng (mục 8)
lexer/lexer.l           (giữ, bổ sung token mới)
parser/parser.y         (giữ, bổ sung hàm/return/toán tử)
parser/ast.[ch]         (giữ, thêm line/col và Sym*)
semantic/symbol.[ch]    bảng ký hiệu (scope stack + hash table)
semantic/type.[ch]      kiểu: int, bool, error
semantic/sema.c         hai lượt: thu thập chữ ký hàm → kiểm tra toàn bộ
ir/tac.[ch]             quadruple, sinh temp/label, in dạng text
ir/tac_exec.c           (tuỳ chọn nhưng rất nên) thông dịch TAC để đối chiếu
ir/linear.[ch]          CFG + stack IR, cấp slot, tính .limit stack
backend/jasmin.[ch]     phát sinh .j
tools/jasmin.sh         tải/kiểm tra sha256 + gọi jasmin.jar
tests/run_tests.py      runner golden test cho cả 4 tầng
```

Quy ước: các tầng sau **chỉ đọc AST**, không sửa AST, trừ `semantic` (gắn `Sym *`). Không tầng nào gọi ngược về lexer/parser.

---

## 5. Bổ sung ngôn ngữ (bắt buộc, làm ở giai đoạn 1)

Sinh mã cho JVM mà không có `-`, `/`, `<`, `true/false` thì demo rất yếu. Chốt bộ ngôn ngữ đích:

### 5.1 Grammar mở rộng

```text
program        ::= "begin" (funcdef | item)* "end"
funcdef        ::= type IDENTIFIER "(" [param ("," param)*] ")" block
param          ::= type IDENTIFIER
statement      ::= block | assign | if | do | for | print | "return" expression ";"
assign         ::= IDENTIFIER "=" expression ";"

expression     ::= or_expr
or_expr        ::= and_expr ("||" and_expr)*
and_expr       ::= equality ("&&" equality)*
equality       ::= relational (("==" | "!=") relational)*
relational     ::= additive (("<" | "<=" | ">" | ">=") additive)*
additive       ::= term (("+" | "-") term)*
term           ::= unary (("*" | "/" | "%") unary)*
unary          ::= ("!" | "-") unary | primary
primary        ::= INTEGER | "true" | "false" | IDENTIFIER
                 | IDENTIFIER "(" [expression ("," expression)*] ")"
                 | "(" expression ")"
```

Quyết định ngữ nghĩa cần ghi rõ trong báo cáo:

- So sánh cho kết quả `bool`; `&&`, `||` chỉ nhận `bool` (đánh giá ngắn mạch).
- `==`/`!=` cho cả `int` và `bool`; `+ - * / %` chỉ cho `int`.
- Không có chuyển kiểu ngầm (không coi `int != 0` là `bool`) — đơn giản và dễ chấm đúng.
- Hàm chỉ khai báo ở mức ngoài cùng, nằm trong `begin … end`, xen kẽ với khai báo/lệnh nhưng không lồng trong block; **không overload**; gọi được trước định nghĩa (nhờ lượt thu thập chữ ký).
- Mọi hàm phải có kiểu trả về `int`/`bool` (chưa cần `void`); thân hàm phải kết thúc bằng `return`.
- `bool` được biểu diễn bằng `int` 0/1 trong bytecode.

### 5.2 Thay đổi AST

```c
typedef enum {
    /* cũ */ AST_PROGRAM, AST_BLOCK, AST_DECL, AST_ASSIGN, AST_IF, AST_DO_WHILE,
    AST_FOR, AST_FOR_TAIL, AST_PRINT, AST_BINARY, AST_IDENTIFIER, AST_INTEGER,
    /* mới */ AST_FUNC, AST_PARAM, AST_CALL, AST_RETURN, AST_UNARY, AST_BOOL_LITERAL
} AstKind;

struct Ast {
    AstKind kind;
    char *text;
    long integer;
    int line, col;        /* MỚI: vị trí token bắt đầu của nút */
    struct Sym *sym;      /* MỚI: sema gán cho IDENTIFIER / DECL / CALL */
    Ast *left, *middle, *right, *next;
};
```

`ast_make` đổi thành `ast_make(kind, text, line, col, left, middle, right)` (và `ast_integer`/`ast_bool` nhận thêm `line, col`). Toàn bộ action trong `parser.y` phải truyền `@$.first_line, @$.first_column` — đây là thay đổi cơ học, làm sớm để khỏi phải sửa hai lần.

`AST_FUNC` và `AST_PARAM` theo quy ước của `AST_DECL`: `text` là kiểu, `left` là node định danh; `AST_FUNC.middle` là danh sách tham số, `AST_FUNC.right` là thân hàm. `AST_CALL.left` là danh sách đối số, `AST_RETURN.left` là biểu thức trả về.

---

## 6. Bảng ký hiệu

**Mô hình:** cây scope (mỗi block một scope, mỗi thân hàm một scope chứa tham số), scope được giữ lại sau khi duyệt để `--dump-sym` in được toàn bộ; mỗi scope là một hash table nối kết.

```c
typedef enum { SYM_VAR, SYM_FUNC } SymKind;
typedef enum { TY_INT, TY_BOOL, TY_ERROR } Type;   /* TY_ERROR: chống lan lỗi */

typedef struct Param { Type type; struct Param *next; } Param;

typedef struct Sym {
    const char *name;
    SymKind kind;
    Type type;        /* kiểu biến, hoặc kiểu trả về của hàm */
    Param *params;    /* NULL nếu là biến */
    int slot;         /* JVM local slot, -1 = chưa cấp */
    int line, col;    /* nơi khai báo, dùng cho W01/E02 */
    int initialized;
    struct Sym *next;
} Sym;

typedef struct Scope {
    Sym *bucket[97];
    struct Scope *parent;
    int depth;
} Scope;

Scope *scope_create(Scope *parent, const char *label);   /* giữ cây scope để in --dump-sym */
Sym   *scope_define(Scope *scope, const char *name, SymKind kind, Type type, int line, int col);
Sym   *scope_lookup(const Scope *scope, const char *name);        /* đi ngược lên tổ tiên */
Sym   *scope_lookup_local(const Scope *scope, const char *name);  /* chỉ scope hiện tại → E02 */
void   symbol_build(Ast *program);   /* lượt 1: chữ ký hàm; lượt 2: thân hàm và item */
void   symbol_print(const Scope *scope, int depth);
```

Quy tắc:

1. Khai báo trùng trong **cùng** scope → `E02`.
2. Che khuất ở scope con → hợp lệ, cảnh báo `W01` (không phạt điểm nhưng thể hiện hiểu biết).
3. Tên hàm nằm ở namespace toàn cục dùng chung với biến; trùng tên → `E02`.
4. Biến dùng trước khi khai báo → `E01` (nhờ lookup theo thứ tự duyệt AST, không cần phân tích luồng dữ liệu).
5. Slot được cấp **một lần** trong `semantic` và ghi vào `Sym`; backend chỉ đọc lại → không bao giờ lệch slot giữa các tầng.
6. Slot đếm theo **phương thức**, không theo scope: scope con khởi tạo `next_slot` từ scope cha và đẩy giá trị lớn nhất trở lại sau khi duyệt xong, nên biến trong các block anh em không bao giờ trùng slot; scope hàm reset về 0 để tham số chiếm slot 0..n-1.

---

## 7. Kiểm tra kiểu

Bảng luật kiểu (đủ để chấm và đủ để sinh mã):

| Cấu trúc | Luật | Mã lỗi |
|---|---|---|
| `int`/`bool` khai báo có khởi tạo | `type(init) == type(khai báo)`, không ngầm chuyển | `E03` |
| Gán `x = e` | `x` phải tồn tại; `type(e) == type(x)` | `E01`, `E10` |
| `+ - * / %` | `int × int → int` | `E03` |
| `< <= > >=` | `int × int → bool` | `E03` |
| `== !=` | `int×int` hoặc `bool×bool → bool` | `E03` |
| `&& \|\|` | `bool × bool → bool` | `E03` |
| `!` | `bool → bool` | `E03` |
| unary `-` | `int → int` | `E03` |
| điều kiện `if`/`while`/`for` | phải là `bool` | `E04` |
| `print(e)` | `int` hoặc `bool` | `E03` |
| gọi `f(args)` | `f` tồn tại, đúng số lượng, đúng kiểu từng tham số | `E05`, `E06`, `E07` |
| `return e` | `e` cùng kiểu trả về của hàm; chỉ trong thân hàm | `E08`, `E11` |
| cuối thân hàm | phải kết thúc bằng `return` | `E09` |
| literal | nằm trong `int32` | `E12` |

Thiết kế chống "bão lỗi": khi một biểu thức đã lỗi, trả về `TY_ERROR`; mọi phép toán có toán hạng `TY_ERROR` trả `TY_ERROR` **không báo thêm lỗi**. Nhờ vậy `print(undeclared + 1 * 2)` chỉ sinh **một** lỗi.

Hàm kiểm tra dạng:

```c
Type sema_expr(Ast *e);                 /* trả kiểu, đã báo lỗi bên trong */
void sema_stmt(Ast *s);
void sema_decl(Ast *d);
void sema_func(Ast *f);                 /* scope mới, define params, rồi sema body */
```

Hai lượt trong `sema_check`: **lượt 1** (`symbol_build`) đăng ký chữ ký hàm và khai báo biến (báo `E02`), **lượt 2** kiểm tra từng item và từng thân hàm.

Hai quy tắc cài đặt cần ghi rõ trong báo cáo:

- `E09` dùng heuristic: câu lệnh cuối của thân hàm phải là `return`, hoặc `if` có `else` mà **cả hai** nhánh đều kết thúc bằng `return` (đệ quy qua block).
- `E12` chỉ chặn literal dương `> INT_MAX` vì lexer chỉ sinh số không âm; do đó `-2147483648` bị từ chối dù về lý thuyết vừa `int32`. Đây là hạn chế đã biết, ghi trong báo cáo.

---

## 8. Báo lỗi: một module chẩn đoán cho cả ba tầng

Hiện tại mỗi tầng tự `fprintf`. Thay bằng:

```c
typedef enum { DIAG_LEX, DIAG_SYNTAX, DIAG_SEMANTIC, DIAG_WARNING } DiagKind;

void diag_error(DiagKind kind, int line, int col, const char *code,
                const char *fmt, ...);
void diag_note(int line, int col, const char *fmt, ...);   /* "declared here" */
int  diag_count(DiagKind kind);
void diag_summary(const char *path);
```

Định dạng đầu ra (một dòng, có mã lỗi để test golden ổn định):

```
examples/bad.upl:4:13: error [E03]: type mismatch in initializer: expected bool, got int
    4 |     bool b = x + 1;
      |                ^
```

Bộ mã lỗi (chốt trước để test không phải sửa):

| Mã | Tầng | Tình huống |
|---|---|---|
| `L01` | từ vựng | ký tự không hợp lệ |
| `L02` | từ vựng | định danh sai luật (`a1b`) |
| `L03` | từ vựng | literal vượt miền `long` |
| `L04` | từ vựng | comment khối chưa đóng |
| `S01` | cú pháp | token không mong đợi (lỗi chung) |
| `S02` | cú pháp | thiếu `;` |
| `S03` | cú pháp | thiếu `then` |
| `S04` | cú pháp | thiếu toán hạng trong biểu thức |
| `S05` | cú pháp | hết file giữa chương trình |
| `E01` | ngữ nghĩa | biến chưa khai báo |
| `E02` | ngữ nghĩa | khai báo trùng |
| `E03` | ngữ nghĩa | sai kiểu trong biểu thức/khởi tạo/print |
| `E04` | ngữ nghĩa | điều kiện không phải `bool` |
| `E05` | ngữ nghĩa | hàm chưa khai báo |
| `E06` | ngữ nghĩa | sai số lượng tham số |
| `E07` | ngữ nghĩa | sai kiểu tham số |
| `E08` | ngữ nghĩa | `return` sai kiểu |
| `E09` | ngữ nghĩa | hàm không kết thúc bằng `return` |
| `E10` | ngữ nghĩa | gán sai kiểu |
| `E11` | ngữ nghĩa | `return` ngoài hàm |
| `E12` | ngữ nghĩa | literal vượt `int32` |
| `W01` | cảnh báo | biến bị che khuất |
| `W02` | cảnh báo | biến không dùng |
| `W03` | cảnh báo | mã không thể tới sau `return` |

**Sửa V5 (nhân đôi lỗi)** — cách gọn nhất, không đụng grammar: thêm cờ `static int lex_error_pending` trong `lexer.l`; đặt `1` ngay trước mỗi `return INVALID;`. Trong `yyerror`, nếu `lex_error_pending` thì `lex_error_pending = 0; return;` (không in, không đếm). Kết quả: `int a1b = 0;` chỉ còn **một** lỗi `L02`. Vẫn giữ `error ';'` để parser hồi phục và báo được các lỗi phía sau.

Bổ sung: `--max-errors=N` (mặc định 20) để tránh xả lỗi; exit code `0` = không lỗi, `1` = có lỗi, `2` = lỗi dùng CLI.

---

## 9. Sinh mã 3 địa chỉ (TAC)

### 9.1 Biểu diễn

Quadruple (`op, arg1, arg2, result`), temp `t0, t1, …`, label `L0, L1, …`, tham số `p0, p1, …` theo quy ước của sách Dragon Book:

```c
typedef enum {
    TAC_COPY, TAC_BINOP, TAC_UNOP, TAC_LABEL, TAC_GOTO, TAC_IF_FALSE,
    TAC_PARAM, TAC_CALL, TAC_RETURN, TAC_PRINT, TAC_FUNC_END
} TacOp;

typedef struct Tac {
    TacOp op;
    char op_name[4];      /* "+", "-", "*", "/", "%", "<", "==", "&&" … */
    char *a1, *a2, *res;  /* tên biến/temp/label, hoặc literal dạng chuỗi */
    struct Tac *next;
} Tac;

char *tac_new_temp(void);
char *tac_new_label(void);
Tac  *tac_emit(TacOp op, const char *opname, const char *a1, const char *a2, const char *res);
```

Mỗi hàm sinh một danh sách quad riêng; `main` là hàm ẩn chứa các item top-level.

### 9.2 Luật sinh cho từng cấu trúc

| Cấu trúc | TAC |
|---|---|
| `int x = e;` | `x = <e>` |
| `x = e;` | `x = <e>` |
| `a + b`, `a * b` … | `t = a op b` |
| `-a`, `!a` | `t = op a` |
| `a < b` | `t = a < b` |
| `a && b` | `t = a && b` mở rộng thành `if a == 0 goto Lfalse; t = b; goto Lend; Lfalse: t = 0; Lend:` |
| `if (c) then B1 else B2` | `if c == 0 goto Lelse; <B1>; goto Lend; Lelse: <B2>; Lend:` |
| `do B while (c);` | `Lbody: <B>; if c != 0 goto Lbody;` |
| `for (init; c; upd) B` | `<init>; Lhead: if c == 0 goto Lend; <B>; <upd>; goto Lhead; Lend:` |
| `print(e)` | `t = <e>; print t` |
| `return e` | `t = <e>; return t` |
| `f(a, b)` | `param a; param b; t = call f, 2` |

### 9.3 Ví dụ đầy đủ (dùng cho báo cáo)

Nguồn:

```text
begin
    int a = 3;
    int b = 4;
    if (a < b) then { a = a + b; } else { a = a - b; }
    print(a);
end
```

TAC (`--dump-tac`):

```text
func main:
    a = 3
    b = 4
    t0 = a < b
    if t0 == 0 goto L1
    t1 = a + b
    a = t1
    goto L2
L1:
    t2 = a - b
    a = t2
L2:
    print a
```

### 9.4 Thông dịch TAC (rất nên làm — 0,5 ngày)

`--run-tac` chạy trực tiếp danh sách quad: mảng giá trị theo tên, bảng label → chỉ số. Lợi ích lớn: tách lỗi **ngữ nghĩa sinh mã** khỏi lỗi **JVM**, và cho phép so sánh output `--run-tac` với output `java` trên cùng bộ test (đối chiếu chéo, cực kỳ thuyết phục khi bảo vệ).

---

## 10. Dạng trung gian thứ hai: CFG + mã ngăn xếp

TAC là dạng "ba địa chỉ" kiểu thanh ghi; JVM là máy ngăn xếp. Bước hạ cấp (lowering) giữa hai dạng chính là phần được điểm của mục "sinh ra dạng trung gian khác".

### 10.1 Nội dung bước này

1. **Tách basic block**: cắt tại mỗi `label`, sau mỗi `goto`/`if … goto`/`return`.
2. **Dựng CFG**: cạnh `pred`/`succ` giữa các block → dùng để vẽ hình trong báo cáo, phát hiện block không có tiền nhiệm (dead code), và lan truyền độ sâu ngăn xếp.
3. **Cấp slot**: tham số → 0..n-1, biến cục bộ → tiếp theo, temp → tiếp theo (cấp phát "ngây thơ" một slot cho mỗi temp; đủ tốt cho đồ án, dễ giải thích).
4. **Hạ mỗi quad thành chuỗi lệnh ngăn xếp** với tập lệnh nhỏ, độc lập JVM:

| Lệnh IR2 | Ý nghĩa |
|---|---|
| `push k` | đẩy hằng |
| `load s` / `store s` | đọc/ghi slot |
| `add sub mul div rem` | số học |
| `lt le gt ge eq ne` | so sánh → đẩy 0/1 |
| `and or not` | logic (đã hạ ngắn mạch ở TAC nên chỉ còn `and`/`or` không ngắn mạch) |
| `branch L` / `branch_false s L` | rẽ nhánh |
| `label L` | nhãn |
| `call name argc` / `ret` / `ret_void` | gọi/trả về |
| `print_i s` / `print_b s` | in |

5. **Tính `.limit stack`** bằng mô phỏng độ sâu ngăn xếp trên từng block (max trên mọi đường đi, có xử lý merge tại điểm hội tụ) và `.limit locals` = số slot lớn nhất.

Ví dụ `--dump-ir` cho chương trình ở mục 9.3:

```text
func main (locals=4):
  BB0:
    push 3
    store 0          ; a
    push 4
    store 1          ; b
    load 0
    load 1
    lt
    store 2          ; t0
    load 2
    branch_false L1
    load 0
    load 1
    add
    store 0
    branch L2
  BB1 (L1):
    load 0
    load 1
    sub
    store 0
  BB2 (L2):
    print_i 0
    ret_void
```

Lợi ích sư phạm: IR2 gần như 1-1 với Jasmin, nên khi bytecode sai, so `.ir` với `.j` là khoanh được vùng lỗi ngay; đồng thời chứng minh được "từ mã 3 địa chỉ sinh ra dạng trung gian khác" một cách rõ ràng, có hình vẽ CFG.

---

## 11. Sinh Jasmin → bytecode JVM

### 11.1 Khung file `.j`

```jasmin
.class public UplProgram
.super java/lang/Object

.method public static main([Ljava/lang/String;)V
    .limit stack 4
    .limit locals 2
    ; ... thân chương trình ...
    return
.end method

.method public static fib(I)I
    .limit stack 3
    .limit locals 1
    ; ...
    ireturn
.end method
```

Quy ước ánh xạ:

| UPL | JVM |
|---|---|
| `int` | `I` |
| `bool` | `I` (0/1), descriptor tham số cũng là `I` |
| biến/temp | local slot, `iload`/`istore` |
| `+ - * / %` | `iadd isub imul idiv irem` |
| `< <= > >=` | `if_icmplt/le/gt/ge` + nhãn sinh 0/1 |
| `== !=` | `if_icmpeq/ne` + nhãn sinh 0/1 |
| `!` | `ifeq`/`ifne` + nhãn sinh 0/1 |
| `&& \|\|` | đã hạ ngắn mạch ở TAC → chỉ còn nhãn + `ifeq` |
| `if/do/for` | nhãn `L…`, `goto`, `ifeq` |
| `print e` (int) | `getstatic java/lang/System/out Ljava/io/PrintStream;` + `iload s` + `invokevirtual java/io/PrintStream/println(I)V` |
| `print e` (bool) | rẽ nhánh theo giá trị rồi `ldc "true"` / `ldc "false"` + `println(Ljava/lang/String;)V` |
| `f(a,b)` | `invokestatic UplProgram/f(II)I` (đối số đẩy theo thứ tự) |
| `return e` | `iload s; ireturn` |
| `main` kết thúc | `return` |

Sinh so sánh (ví dụ `a < b`):

```jasmin
    iload 0
    iload 1
    if_icmplt Ltrue
    iconst_0
    goto Lend
Ltrue:
    iconst_1
Lend:
```

### 11.2 Ví dụ đầy đủ: đệ quy (điểm cộng, dùng làm demo)

Nguồn:

```text
begin
    print(fib(10));
end

int fib(int n) {
    if (n < 2) then { return n; } else { return fib(n - 1) + fib(n - 2); }
}
```

Jasmin sinh ra:

```jasmin
.class public UplProgram
.super java/lang/Object

.method public static main([Ljava/lang/String;)V
    .limit stack 4
    .limit locals 1
    getstatic java/lang/System/out Ljava/io/PrintStream;
    ldc 10
    invokestatic UplProgram/fib(I)I
    invokevirtual java/io/PrintStream/println(I)V
    return
.end method

.method public static fib(I)I
    .limit stack 3
    .limit locals 2
    iload 0
    ldc 2
    if_icmplt L2
    iconst_0
    goto L3
L2:
    iconst_1
L3:
    ifeq L0
    iload 0
    ireturn
    goto L1
L0:
    iload 0
    ldc 1
    isub
    invokestatic UplProgram/fib(I)I
    iload 0
    ldc 2
    isub
    invokestatic UplProgram/fib(I)I
    iadd
    ireturn
L1:
    iconst_0
    ireturn
.end method
```

Kết quả chạy: `55`.

### 11.3 Toolchain

`jasmin` chưa có trên máy này, nhưng đã kiểm chứng: tải `jasmin-2.4.zip` (sha256 `eaa10c68cec68206fd102e9ec7113739eccd790108a1b95a6e8c3e93f20e449d`), lấy `jasmin-2.4/jasmin.jar`, và **`java -jar jasmin.jar Hello.j` chạy tốt trên OpenJDK 25** (đã assemble và chạy "hello from jasmin"). Vậy rủi ro JVM mới không tương thích Jasmin cũ là **không có**.

Đặt jar trong `.tools/jasmin/jasmin.jar` (đã nằm trong `.tools/` được gitignore — không commit binary). Target Makefile:

```make
JASMIN = .tools/jasmin/jasmin.jar
JASMIN_URL = https://downloads.sourceforge.net/project/jasmin/jasmin/jasmin-2.4/jasmin-2.4.zip
JASMIN_SHA = eaa10c68cec68206fd102e9ec7113739eccd790108a1b95a6e8c3e93f20e449d

$(JASMIN):
	@mkdir -p .tools/jasmin
	curl -sSL -o /tmp/jasmin-2.4.zip $(JASMIN_URL)
	echo "$(JASMIN_SHA)  /tmp/jasmin-2.4.zip" | sha256sum -c -
	unzip -p /tmp/jasmin-2.4.zip jasmin-2.4/jasmin.jar > $@

jasmin: $(JASMIN)

run: upl
	mkdir -p build
	./upl --emit-jasmin -o build/UplProgram.j $(FILE)
	java -jar $(JASMIN) -d build build/UplProgram.j
	java -cp build UplProgram
```

Kiểm chứng khi bảo vệ: `javap -c build/UplProgram.class` để chứng minh `upl` thật sự sinh bytecode, không phải gọi `javac`.

### 11.4 Hạn chế cần ghi vào báo cáo

- `int` là 32 bit; literal vượt miền bị chặn ở `E12` (V11).
- Chia cho 0 → `ArithmeticException` lúc chạy (không kiểm tra tĩnh); hoặc thêm guard `if b == 0` ở TAC nếu muốn.
- Cấp phát slot cho temp là "ngây thơ" (không tái sử dụng) → `.limit locals` lớn hơn cần thiết; nêu như hướng tối ưu.
- Chưa có mảng, chuỗi, `void`, `break/continue`.

---

## 12. Kế hoạch theo giai đoạn

Ước tính cho **1 người**; ghi chú song song hoá ở cuối.

> **Trạng thái (2026-11-16):** GĐ0–GĐ3 đã xong — `make test` chạy 34 ca. Cụ thể: build sạch; token `true`/`false` + bộ toán tử `- / % < <= != ! && ||`; `line/col` trong mọi node AST (`[dòng:cột]`); grammar có `funcdef`/`param`/gọi hàm/`return`; `diag/` in chẩn đoán dạng `file:dòng:cột: error [mã]: ...` kèm dòng nguồn và dấu `^`; `semantic/symbol.[ch]` dựng cây scope, cấp slot theo phương thức và điền `Ast->sym`; `--dump-sym` in bảng ký hiệu; `semantic/type.[ch]` + `semantic/sema.c` báo đủ `E01`–`E12` với `TY_ERROR` chống bão lỗi và có test riêng cho từng mã. Bước tiếp theo là GĐ4: sinh mã 3 địa chỉ (`ir/tac.[ch]`, `--dump-tac`) và trình thông dịch TAC để đối chiếu.

### Giai đoạn 0 — Sửa nền móng (0,5 ngày) — **làm ngay**

- Sửa `Makefile`: `-Iparser`, đường dẫn `parser/ast.c`, `parser/parser.y`, `lexer/lexer.l`, sinh `parser/parser.tab.c` (không sinh bản gốc trùng lặp).
- Xoá `parser.tab.c`/`parser.tab.h` bản sao ở gốc; giữ `.gitignore` cho file sinh.
- `%option noinput nounput` trong `lexer.l` → build sạch warning (V12).
- Bỏ `%destructor … program` vô nghĩa (V10).
- Thêm `make test` chạy `python3 tests/run_tests.py` (thay PowerShell, V9).
- **Nghiệm thu:** `make clean && make` không warning, `./upl examples/valid.upl` in AST, `make test` xanh.

### Giai đoạn 1 — Ngôn ngữ & AST (1,5 ngày)

- Thêm token `TRUE FALSE`, `MINUS SLASH PERCENT LT LE NE NOT ANDAND OROR RETURN`.
- Grammar mới (mục 5.1); grammar hàm + `return`; gọi hàm là `primary`.
- `Ast` thêm `line/col` và `Sym *sym`; cập nhật toàn bộ action + `ast_print` + `ast_free`.
- `doc/grammar.md` cập nhật; thêm `examples/functions.upl`, `examples/arithmetic.upl`.
- **Nghiệm thu:** parse được chương trình có hàm đệ quy, AST in ra có `Function`, `Call`, `Return`, `BoolLiteral`; test cũ vẫn xanh.

### Giai đoạn 2 — Chẩn đoán + bảng ký hiệu (1,5 ngày)

- `diag/` (mục 8), chuyển `lexer.l`/`parser.y` sang dùng `diag_error` với mã `L*`/`S*`; sửa nhân đôi lỗi (V5).
- `semantic/symbol.[ch]` (mục 6), cấp slot, `--dump-sym` in bảng ký hiệu theo scope (dùng làm hình trong báo cáo).
- **Nghiệm thu:** `int a1b = 0;` → đúng 1 lỗi `L02`; `--dump-sym` hiển thị scope/biến/slot; `print(y)` báo `E01`.

### Giai đoạn 3 — Kiểm tra kiểu (1,5 ngày)

- `semantic/type.[ch]`, `semantic/sema.c`: hai lượt, toàn bộ bảng luật mục 7, `TY_ERROR` chống bão lỗi.
- Bổ sung `tests/semantic/{valid,invalid}` cho từng mã `E*` (ít nhất 14 ca).
- **Nghiệm thu:** 4 chương trình sai ngữ nghĩa ở V4 đều bị từ chối với đúng mã và đúng `line:col`; toàn bộ `examples/valid.upl` vẫn qua.

### Giai đoạn 4 — Mã 3 địa chỉ (1,5 ngày)

- `ir/tac.[ch]`: quad + sinh temp/label, luật mục 9.2, `--dump-tac`.
- `ir/tac_exec.c`: `--run-tac` (mục 9.4).
- **Nghiệm thu:** TAC của 5 chương trình mẫu chạy bằng `--run-tac` cho output đúng bằng kỳ vọng tay; `--dump-tac` khớp ví dụ mục 9.3.

### Giai đoạn 5 — CFG + stack IR (1 ngày)

- `ir/linear.[ch]`: basic block, CFG, cấp slot, hạ quad → lệnh ngăn xếp, tính `.limit stack`/`.limit locals`, `--dump-ir`.
- **Nghiệm thu:** `--dump-ir` khớp ví dụ mục 10.1; mọi block đều có tiền nhiệm (trừ entry); độ sâu ngăn xếp tính được cho cả `fib`.

### Giai đoạn 6 — Jasmin & bytecode (2 ngày)

- `backend/jasmin.[ch]`: phát sinh `.j` theo mục 11.1, `--emit-jasmin -o`.
- Thêm target `jasmin`/`run` (mục 11.3); thử `examples/functions.upl` (đệ quy) trước.
- Xử lý lỗi verification của JVM (thường do `.limit stack`/`locals` thiếu → đã có `--dump-ir` để khoanh vùng).
- **Nghiệm thu:** `./upl --emit-jasmin -o build/UplProgram.j examples/functions.upl && java -jar .tools/jasmin/jasmin.jar -d build build/UplProgram.j && java -cp build UplProgram` in `55`; `javap -c` thấy `invokestatic`.

### Giai đoạn 7 — Test, tài liệu, demo (1 ngày)

- `tests/run_tests.py`: golden cho từ vựng/cú pháp/ngữ nghĩa/TAC/IR/Jasmin + so sánh `--run-tac` với `java`.
- Cập nhật `README.md`, `doc/grammar.md`, thêm `doc/IR.md` (bảng quad + lệnh IR2).
- Kịch bản demo 6 lệnh; chụp `javap`; vẽ pipeline + CFG.

**Tổng: ~10,5 ngày công.**

Song song hoá cho nhóm 2 người: người A làm GĐ1 + GĐ4 + GĐ6 (front-end mở rộng → TAC → Jasmin); người B làm GĐ2 + GĐ3 + GĐ5 (chẩn đoán, ký hiệu, kiểu, CFG). Giao diện chốt trước là `Ast` mới + `Sym`; GĐ5 chờ GĐ4 xong, GĐ6 chờ GĐ5.

---

## 13. Chiến lược kiểm thử

`tests/run_tests.py` (Python 3, có sẵn trên máy) với 4 nhóm:

| Nhóm | Cách kiểm | Số ca tối thiểu |
|---|---|---|
| `lexical/` | so khớp mã `L*` + `line:col`, exit code | 6 |
| `syntax/` | so khớp mã `S*` + `line:col`, chương trình hợp lệ phải exit 0 | 8 |
| `semantic/` | so khớp mã `E*` + `line:col`, đúng 1 lỗi/ca (chống bão lỗi) | 16 |
| `codegen/` | file `.expected` = output của `java`; đồng thời so với `--run-tac` | 10 |

Nguyên tắc: so **mã lỗi + vị trí**, không so toàn bộ chuỗi thông điệp (Bison đổi wording giữa các phiên bản); với codegen, so **stdout chính xác**. Thêm một ca "tệp lớn" (khoảng 100 dòng, nhiều hàm) để kiểm giới hạn slot/ngăn xếp.

---

## 14. Rủi ro và cách xử lý

| Rủi ro | Khả năng | Cách xử lý |
|---|---|---|
| Lỗi verification JVM (`Inconsistent stack height`, `Bad local variable`) | Cao ở lần chạy Jasmin đầu | `--dump-ir` + tính `.limit` từ mô phỏng; thử từng chương trình nhỏ trước |
| `jasmin` không có / mạng chặn | Trung bình | jar đã kiểm chứng chạy trên JDK 25; gói vào `.tools/` với sha256; dự phòng: `apt install jasmin-sable` (2.5.0 có trong repo Ubuntu) |
| Phình phạm vi (mảng, chuỗi, `void`, `break`) | Cao | Đóng băng grammar ở GĐ1, ghi rõ "không hỗ trợ" trong báo cáo |
| Sửa `ast_make` lan rộng (~37 action) | Chắc chắn | Làm một lần ngay GĐ1, dùng `@$` của Bison, không sửa rải rác |
| Phục hồi lỗi phức tạp khi thêm `return`/hàm | Trung bình | Giữ nguyên chiến lược `error ';'` ở mức item; chỉ thêm `error '}'` cho thân hàm nếu cần |
| Bão lỗi ngữ nghĩa | Trung bình | `TY_ERROR` lan truyền im lặng (mục 7) + `--max-errors` |

---

## 15. Checklist báo cáo / bảo vệ

- [ ] Hình pipeline 6 tầng (mục 4) và sơ đồ scope của bảng ký hiệu (`--dump-sym`).
- [ ] Bảng mã lỗi `L*/S*/E*/W*` + ảnh chụp màn hình một lỗi có caret.
- [ ] Ví dụ TAC (mục 9.3) và IR2 + CFG (mục 10.1) của **cùng một** chương trình → thể hiện rõ bước hạ cấp.
- [ ] File `.j` của `fib` + `javap -c` chứng minh bytecode thật.
- [ ] Bảng so sánh output `--run-tac` và `java` trên 10 chương trình (đối chiếu chéo).
- [ ] Nêu hạn chế (mục 11.4) và hướng phát triển (tối ưu slot, `void`, mảng).
- [ ] Kịch bản demo:
  ```sh
  make
  ./upl --dump-ast examples/functions.upl
  ./upl --dump-sym examples/functions.upl
  ./upl --dump-tac examples/functions.upl
  ./upl --dump-ir  examples/functions.upl
  make run FILE=examples/functions.upl
  ```

---

## 16. Việc nên làm trong buổi đầu tiên

1. Sửa `Makefile` + `%option noinput nounput` (V1, V2, V12) — nửa giờ, mở khoá mọi việc sau.
2. Chuyển test sang `tests/run_tests.py`, thêm `make test`.
3. Sửa nhân đôi lỗi từ vựng (V5) — ~20 dòng, cải thiện ngay chất lượng báo lỗi.
4. Thêm `true/false`, `-`, `/`, `%`, `<`, `<=`, `!=`, `!` (V6) — để các giai đoạn sau có đủ "nguyên liệu" demo.

Bốn việc này không phụ thuộc nhau và đều nhỏ; xong là repo ở trạng thái build sạch, test tự động, sẵn sàng cho tầng ngữ nghĩa.
