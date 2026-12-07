# Cách chạy và nơi ghi file

Tài liệu này ghi lại các lệnh chạy compiler và chỗ nó ghi ra file. Định dạng log,
bảng tuỳ chọn đầy đủ và các suite kiểm thử nằm ở `README.md`.

## 1. Build

Cần GCC, Flex, Bison, GNU Make và một JDK (Java 8 trở lên). Jasmin 2.4 đã có trong
`tools/jasmin.jar`; đặt `UPL_JASMIN_JAR` nếu muốn dùng jar ở chỗ khác.

```sh
make        # tạo ./upl (upl.exe trên Windows)
make clean  # xoá ./upl, scanner.c và parser/parser.tab.* rồi build lại từ đầu
```

## 2. Ba cách xuất file

| Lệnh | Nơi ghi | Tên file |
|---|---|---|
| `./upl test01.upl` | `out/tac`, `out/jasmin`, `out/log` trong thư mục đang đứng | `test01.*` |
| `./upl --beside test01.upl` | ngay cạnh file nguồn, không thư mục con | `test01.*` |
| `./upl -o DIR test01.upl` | `DIR/ast`, `DIR/tac`, `DIR/jasmin`, `DIR/log` | `Test01.*` (viết hoa chữ đầu) |

Cả ba cách đều ghi bốn loại: TAC, Jasmin (`.j`), lớp bytecode (`.class`) và log
(`.log`). Riêng `-o DIR` ghi thêm AST.

### 2.1 Ghi vào `out/` (mặc định)

Đây là cách chạy thường dùng: không thêm cờ nào thì mọi file ra `out/`.

```sh
./upl examples/valid.upl
# out/tac/valid.tac
# out/jasmin/valid.j
# out/jasmin/valid.class
# out/log/valid.log
java -cp out/jasmin valid      # in ra 4 và true
```

`out/` được tạo tự động trong thư mục đang đứng, không phải thư mục chứa nguồn, và
được dùng lại giữa các lần chạy. Mỗi file nguồn cho một bộ `<tên>.*`; hai file
khác thư mục mà trùng tên sẽ ghi đè nhau trong `out/`.

### 2.2 Ghi cạnh nguồn theo đề bài (`--beside`)

```sh
./upl --beside test01.upl      # test01.tac, test01.j, test01.class, test01.log
java -cp . test01
```

Cờ này ghi vào thư mục của file nguồn dù đang đứng ở đâu, và không tạo thư mục
con. Nó chỉ dùng được một mình: ghép với `-o`, `--emit-j`, `--pass-stats`,
`--no-output` hay các tuỳ chọn dump IR sẽ bị từ chối với exit status 2.

Tên file bắt đầu bằng chữ số (ví dụ `1a.upl`) thì lớp phải là `Upl1a`, nên cả bốn
file mang tên `Upl1a.*`.

### 2.3 Ghi vào thư mục tự chọn (`-o DIR`)

```sh
./upl -o out examples/valid.upl
java -cp out/jasmin Valid      # chú ý: tên lớp viết hoa chữ đầu
```

`-o` dùng quy tắc tên lớp cũ là viết hoa chữ đầu, khác với `out/` mặc định và
`--beside` (giữ nguyên tên file nguồn).

## 3. Đọc kết quả

- Exit status: `0` biên dịch được; `1` chương trình bị từ chối vì lỗi nguồn
  (LEX/SYN/SEM); `2` lỗi dùng lệnh, thiếu jar Jasmin hoặc lỗi nội bộ.
- Log là JSON UTF-8 với đúng 5 trường `source`, `status`, `errors`, `symbols`,
  `tac`; mỗi lỗi có đúng `code`, `line` (1-based hoặc `null`) và `message`.
- Khi biên dịch lỗi, chỉ log được ghi; `.tac`, `.j`, `.class` của lần chạy trước
  vẫn còn nguyên. Muốn chắc chắn không lẫn kết quả cũ thì xoá `out/` trước khi chạy.
- `tac` là `null` khi lỗi và là mảng bộ 4 khi thành công; `symbols` là `null` nếu
  chưa dựng được bảng ký hiệu (lỗi từ giai đoạn trước phân tích ngữ nghĩa).

## 4. Xem nhanh mà không ghi file

```sh
./upl --no-output examples/valid.upl     # in AST
./upl --tac examples/valid.upl           # in TAC
./upl --dump-ir stack examples/valid.upl # in Stack IR
```

## 5. Chạy test

```sh
make test     # 140 case front-end
make check    # toàn bộ: front-end, codegen, runtime, opt, cfg, ir, optimization, output
```
