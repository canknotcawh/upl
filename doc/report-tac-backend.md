# TAC và backend Jasmin

Báo cáo phần B của nhóm: sinh mã ba địa chỉ (TAC) và dịch sang bytecode JVM qua Jasmin. Mọi con số và output dưới đây chạy thật trên máy: gcc, OpenJDK 25.0.5.1, Jasmin 2.4 (`tools/jasmin.jar`), và các file mẫu trong `samples/`.

## 1. Biểu diễn TAC

### 1.1 Operand

`Operand` mô tả một toán hạng, khai báo trong `include/tac.h`:

| Trường | Ý nghĩa |
|---|---|
| `kind` | `OP_NONE`, `OP_VAR`, `OP_TEMP`, `OP_CONST`, `OP_LABEL` |
| `type` | `TY_INT` hoặc `TY_BOOL`, giữ kiểu xuyên suốt TAC |
| `id` | biến: slot của ký hiệu; temp: số temp; nhãn: số nhãn |
| `value` | hằng số nguyên (0/1 cho `bool`) |
| `name` | tên biến (trỏ vào bảng ký hiệu), hoặc tên hàm cho `CALL` |

Tiền tố `OP_` là bắt buộc: `LABEL` cũng là tên một toán tử quad, mà C không cho hai enumerator trùng tên.

### 1.2 Quad và bảng toán tử

`Quad { TacOp op; Operand arg1, arg2, result; }`, in ra theo đúng một dòng mỗi quad:

| Op | Dạng in | Ý nghĩa |
|---|---|---|
| `ASSIGN` | `    res = a1` | sao chép |
| `ADD` | `    res = a1 + a2` | cộng |
| `SUB` | `    res = a1 - a2` | trừ (và `-x` hạ thành `0 - x`) |
| `MUL` | `    res = a1 * a2` | nhân |
| `DIV` | `    res = a1 / a2` | chia nguyên |
| `MOD` | `    res = a1 % a2` | chia dư |
| `GT` `GE` `LT` `LE` `EQ` `NE` | `    res = a1 > a2` … | so sánh, `res` là `bool` |
| `LABEL` | `L0:` | nhãn, cột 0 |
| `GOTO` | `    goto L0` | nhảy không điều kiện |
| `IF_FALSE` | `    ifFalse a1 goto L0` | nhảy khi `a1 == 0` |
| `IF_TRUE` | `    if a1 goto L0` | nhảy khi `a1 != 0` (dùng cho `do/while`) |
| `PRINT` | `    print a1` | in giá trị |
| `PARAM` | `    param a1` | đối số tích lại cho `CALL` |
| `CALL` | `    res = call f, 2` | gọi hàm, `a2` là số đối số |

Prompt B1 chỉ nêu 11 toán tử (`ASSIGN ADD MUL GT GE EQ LABEL GOTO IF_TRUE IF_FALSE PRINT`). Các toán tử còn lại là phần mở rộng tối thiểu để biểu diễn đủ ngôn ngữ: UPL có `- / % < <= !=` nên cần `SUB DIV MOD LT LE NE`, và có gọi hàm nên cần `PARAM CALL`. Ba phép còn lại được hạ ngay trong TAC, không thêm op: `-x` thành `SUB 0, x`; `!x` thành `EQ x, 0`; `&&`/`||` thành nhãn + `ASSIGN` 0/1.

### 1.3 Định dạng văn bản

- Lệnh thụt 4 dấu cách, nhãn ở cột 0.
- Biến in `tên@id`, temp in `t<k>`, nhãn in `L<k>`, hằng in số thập phân.
- `tac_print` chỉ in quad, không in tiêu đề, nên `--tac` cho ra đúng phần thân `main`.

`samples/valid.tac` (chạy `./upl --tac samples/valid.upl`):

```text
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
```

### 1.4 Phân biệt biến cùng tên ở scope khác nhau

`id` của biến là `sym->slot`, không phải tên. `symbol_build` cấp slot bằng `scope->next_slot++` khi gặp khai báo (và reset `next_slot = 0` cho mỗi phương thức), nên hai biến cùng tên ở hai scope khác nhau có slot khác nhau, còn mọi lần dùng cùng một biến đều trỏ về cùng một `Sym`.

Ví dụ `tests/codegen/shadowing.upl` (một `x` ngoài, một `x` trong block, một `x` của `for`):

```text
$ ./upl --dump-sym --tac tests/codegen/shadowing.upl
scope program (depth 0)
  var x : int slot 0 [2:9]
  scope block (depth 1)
    var x : int slot 1 [4:13]
  scope for (depth 1)
    var x : int slot 2 [8:14]
    x@0 = 1
    x@1 = 2
    print x@1
    print x@0
    x@2 = 3
...
```

Ba biến `x` in ra `x@0`, `x@1`, `x@2` và không lẫn nhau. Nếu lấy tên làm khóa thì cả ba sẽ thành một biến.

### 1.5 Giữ thông tin kiểu

Mỗi `Operand` mang `type`, và `TacProgram` giữ thêm `temp_types[k]` cho từng temp. Kiểu được lấy từ đâu:

- biến: `sym->type`;
- hằng: `TY_INT` cho literal, `TY_BOOL` cho `true`/`false`;
- số học: `TY_INT` (semantic đã loại `bool` khỏi `+ - * / %`);
- so sánh, `!`, `&&`, `||`: `TY_BOOL`, nên temp kết quả mang `TY_BOOL`;
- `CALL`: kiểu trả về của hàm, lấy từ `expr->sym->type`.

Thông tin này cần cho backend: `print` chọn `println(I)V` hay `println(Z)V`, và để kiểm tra một temp không bị dùng sai kiểu. `TacProgram` phẳng không có danh sách hàm, nên thân hàm không được sinh và `CALL` chỉ giữ tên hàm cùng kiểu trả về.

## 2. Dịch TAC sang JVM

### 2.1 Bảng dịch

Mỗi quad sinh đúng một nhóm lệnh, đi qua `emit(delta)` để theo dõi độ sâu stack:

| Quad | Jasmin / JVM |
|---|---|
| `res = a1` | `iload a1` (hoặc `ldc`), `istore res` |
| `res = a1 + a2` | `iload a1`, `iload a2`, `iadd`, `istore res` |
| `-` `/` `%` | `isub` `idiv` `irem` |
| `*` | `imul` |
| `res = a1 < a2` | `iload a1`, `iload a2`, `if_icmplt C<k>t`, `iconst_0`, `goto C<k>e`, `C<k>t:`, `iconst_1`, `C<k>e:`, `istore res` |
| `>` `>=` `<=` `==` `!=` | `if_icmpgt` `if_icmpge` `if_icmple` `if_icmpeq` `if_icmpne` |
| `L<n>:` | nhãn `L<n>:` ở cột 0 |
| `goto L<n>` | `goto L<n>` |
| `ifFalse t goto L<n>` | `iload t`, `ifeq L<n>` |
| `if t goto L<n>` | `iload t`, `ifne L<n>` |
| `print v` (int) | `getstatic java/lang/System/out Ljava/io/PrintStream;`, `iload v`, `invokevirtual java/io/PrintStream/println(I)V` |
| `print v` (bool) | như trên, `println(Z)V` |
| `param v` | không sinh lệnh, giữ `v` vào danh sách chờ |
| `res = call f, n` | `iload` lần lượt `n` đối số, `invokestatic <Tên>/f(I...I)I`, `istore res` |

Nhãn so sánh đặt tên `C<k>t`/`C<k>e` với `k` tăng dần, nên không trùng `L<n>` của TAC kể cả khi biến của người dùng tên là `L0`.

### 2.2 Ví dụ nguyên một chương trình

Nguồn `samples/valid.upl`:

```text
begin
    int x = 1;
    int y = x + 1;
    bool bigger = y >= x;

    /* multi-line comment
       ignored by the lexer */
    if (y > x) then {
        print((x + 1) * 2);
    } else {
        print(x);
    }

    do {
        x = x + 1;
    } while (x > 3);

    for (int i = 0; i > 2; i = i + 1) {
        print(i);
    }
    print(bigger == bigger);
end
```

TAC: xem `samples/valid.tac` ở mục 1.3. Jasmin `samples/Valid.j` (do `./upl -o samples samples/valid.upl` sinh ra, 1644 byte):

```jasmin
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
    ...
    return
.end method
```

Chạy:

```text
$ ./upl -o samples samples/valid.upl
Generated: samples/Valid.class
$ java -cp samples Valid
4
true
```

Hai dòng `4` và `true` đúng như chương trình: nhánh `then` in `(1 + 1) * 2`, vòng `do` chạy một lần, vòng `for` không chạy vì `i > 2` sai ngay từ `i = 0`, và `bigger == bigger` in `true`.

### 2.3 Cách biểu diễn bool và quy ước in

- `bool` dùng chung `I` với `int`: `true` là 1, `false` là 0; khai báo không khởi tạo lưu 0.
- So sánh sinh 0/1 bằng nhãn, nên `bool` luôn là số nguyên 0 hoặc 1 trên stack, đúng như JVM quy định cho `boolean`.
- `print` giữ kiểu trong `Operand`: temp `TY_BOOL` (kết quả so sánh, `!`, `&&`, `||`, biến `bool`) in bằng `println(Z)V` và JVM in ra `true`/`false`; temp `TY_INT` in bằng `println(I)V`.
- Hệ quả: `print(bigger)` in `true`, không in `1`. Bản thân giá trị lưu trong slot vẫn là 0/1, chỉ lớp in đổi cách hiển thị.
- `&&`/`||` ngắn mạch ngay trong TAC (nhãn + `ifFalse`/`if`) nên backend chỉ thấy phép gán, không cần lệnh đặc biệt.

## 3. Ánh xạ slot

### 3.1 Slot 0 là args

`main` có descriptor `([Ljava/lang/String;)V`, nên slot 0 chứa mảng `args` do JVM truyền vào. Backend không dùng slot 0 cho biến hay temp; slot đầu tiên được cấp là 1.

### 3.2 Quy tắc cấp slot

- Biến được đánh khóa theo `sym->slot` (id trong `Operand`), temp theo số temp; hai không gian khóa riêng nhưng dùng chung bộ đếm slot.
- Lần xuất hiện đầu tiên của một khóa nhận slot kế tiếp, bắt đầu từ 1; mỗi giá trị chiếm đúng 1 slot (`int` và `bool` đều 4 byte).
- Không tái sử dụng slot: `.limit locals` bằng số slot đã cấp. Nhờ vậy bản dịch dễ đọc và dễ đối chiếu với TAC, đổi lại chương trình dài tốn slot (xem mục 3.4).
- `.limit locals` lấy từ bộ đếm này, không hard-code; nếu thiếu, JVM báo lỗi khi nạp lớp.

### 3.3 Vì sao khởi tạo mặc định bằng 0

UPL không có biến "chưa xác định": khai báo không có khởi tạo vẫn phải đọc được. TAC sinh `x@id = 0` ngay tại chỗ khai báo, với kiểu của biến (nên `bool b;` là `b@id = 0`, tức `false`), thay vì dựa vào giá trị rác của slot. Nhờ vậy chương trình chạy xác định, không phụ thuộc lần chạy trước, và không cần lệnh kiểm tra riêng ở backend.

### 3.4 Bảng ánh xạ của chương trình có scope lồng nhau

`tests/codegen/shadowing.upl` với ba biến `x` (mục 1.4) cho bảng:

| Khóa | Slot | Ghi chú |
|---|---|---|
| `args` | 0 | JVM truyền vào, không dùng |
| `x@0` | 1 | `x` ở scope chương trình |
| `x@1` | 2 | `x` trong block lồng |
| `x@2` | 3 | `x` của `for` |
| `t0` | 4 | temp của điều kiện `for` |
| `t1` | 5 | temp của phép cộng trong thân `for` |

`.limit locals 6` (slot 0 đến 5) và `.limit stack 2`, đúng như `shadowing` trong bảng kiểm ở mục 4.2. Cùng một tên `x` nhưng ba slot khác nhau, nên block lồng và vòng `for` không ghi đè biến ngoài; chương trình in `2 1 3 1`.

Chương trình dài: bản stress 300 lệnh `print(1 + 2);` cấp 300 temp, `.limit locals 301`, và JVM vẫn nạp chạy đúng (`javap` báo `locals=301`) vì Jasmin tự phát lệnh `wide` khi slot vượt 255.

## 4. Quản lý operand stack

### 4.1 Cách theo dõi độ sâu

- Mọi lệnh sinh ra đều đi qua `emit(gen, delta, text)`: cộng `delta` vào `depth`, cập nhật `max_depth`, báo lỗi nếu `depth` âm.
- Sau mỗi quad, `generate` kiểm tra `depth == 0`; lệch nghĩa là quad sinh thừa hoặc thiếu giá trị.
- `jasmin_emit` chạy hai lượt: lượt đầu với `out = NULL` chỉ để đo `max_depth` và số slot, rồi mới in `.limit stack`/`.limit locals` và chạy lại để ghi thân lệnh.
- `param` không đẩy giá trị lên stack ngay mà tích vào danh sách chờ, nên sau mỗi quad `depth` vẫn về 0; `CALL` đẩy đủ đối số rồi `invokestatic`, kiểm tra số đối số khớp (`J07`).
- Nhảy và nhãn: mỗi đích nhảy ghi lại độ sâu tại đó, nhãn khôi phục độ sâu ấy. Cần vậy vì hai nhánh của phép so sánh cùng để 1 giá trị trên stack nhưng chỉ một nhánh chạy; nếu cộng tuyến tính cả hai thì gặp lỗi thật `upl: internal error [J08]: operand stack holds 1 value(s) after quad 3` (lần đầu chạy `./upl -o out examples/valid.upl`).

### 4.2 Vì sao max stack = 2

TAC là ba địa chỉ: mỗi quad chỉ có hai toán hạng nguồn và một kết quả, và kết quả được `istore` ngay. Mọi biểu thức con đã nằm trong temp, nên không có cây biểu thức trên stack JVM; độ sâu lớn nhất chỉ là 2, gồm:

- hai toán hạng trước `iadd`/`if_icmpXX`;
- `getstatic` + một giá trị khi `print`;
- `iload` đối số + đối số thứ hai của `CALL`.

Đo thật trên cả 22 ca `tests/codegen/` và 2 mẫu, tất cả đều `.limit stack 2`:

```text
arithmetic: 2 11      bool_compare: 2 10    bool_loop: 2 5
bool_values: 2 4      comparisons: 2 9      declaration_order: 2 5
deep_expression: 2 11 do_while: 2 4         for_loop: 2 6
for_no_init: 2 4      if_bool_var: 2 4       if_else: 2 5
if_no_else: 2 4       logic_loop: 2 8        logic_precedence: 2 11
logic: 2 9            mixed_control: 2 9     negated_loop: 2 5
nested_condition: 2 7 nested_loops: 2 9      precedence: 2 13
shadowing: 2 6
```

(cột đầu là `.limit stack`, cột sau là `.limit locals`)

Nếu `.limit stack` nhỏ hơn đỉnh thật, JVM từ chối nạp lớp: đã gặp `java.lang.VerifyError: ... Stack size too large` khi thử `.limit stack 2` cho chương trình cần 3 ở bước dựng backend.

### 4.3 Kiểm chứng bằng javap

```text
$ javap -c -v samples/Valid.class
  minor version: 3
  major version: 45
  public static void main(java.lang.String[]);
    descriptor: ([Ljava/lang/String;)V
    flags: (0x0009) ACC_PUBLIC, ACC_STATIC
      stack=2, locals=15, args_size=1

$ javap -c -v samples/Loops.class
  minor version: 3
  major version: 45
      stack=2, locals=8, args_size=1

$ javap -c samples/Loops.class
  public static void main(java.lang.String[]);
    Code:
         0: ldc           #10                 // int 0
         2: istore        1
         4: iload         1
         6: ldc           #9                  // int 1
         8: iadd
         9: istore        2
        11: iload         2
        13: istore        1
```

`stack=2, locals=15` khớp đúng `.limit stack 2`/`.limit locals 15` trong `samples/Valid.j`, và `stack=2, locals=8` khớp `samples/Loops.j`. Jasmin 2.4 phát lớp phiên bản 45.3; JDK 25 nạp và chạy bình thường, nên không cần `javac` ở bất kỳ bước nào.

## Phụ lục: file mẫu

`doc/report-tac-backend.md` chỉ có bốn mục theo yêu cầu; phần này ghi lại `samples/`, nơi giữ đúng bốn dạng cho hai chương trình:

| Chương trình | `.upl` | `.tac` | `.j` | `.class` |
|---|---|---|---|---|
| `valid` | `samples/valid.upl` | `samples/valid.tac` | `samples/Valid.j` | `samples/Valid.class` |
| `loops` | `samples/loops.upl` | `samples/loops.tac` | `samples/Loops.j` | `samples/Loops.class` |

Tên lớp của `samples/` do `jasmin_class_name` sinh ra khi biên dịch bằng `-o samples`: viết hoa chữ đầu, nên file lớp là `Valid.class`/`Loops.class`. Chế độ mặc định (`./upl <file>`) và `--beside` thì giữ nguyên tên file, nên `examples/valid.upl` cho lớp `valid` và chạy bằng `java -cp . valid` (xem `doc/RUN.md`). Muốn chạy bản trong `samples/`:

```text
$ java -cp samples Valid
4
true
$ java -cp samples Loops
```

`loops` không in gì, và đó là kết quả đúng: `do` chạy một lần rồi `total > 3` sai, còn `for` có điều kiện `index1 >= 2` sai ngay từ `index1 = 0`. TAC và `.j` của nó vẫn cho thấy đủ cách hạ `do/while` và `for`.
