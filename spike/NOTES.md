# Spike Jasmin: kết quả đo trên máy (OpenJDK 25.0.5.1, jasmin.jar 2.4)

Lệnh: `./spike/run.sh`

```text
Generated: spike/out/Hello.class
9
```

`javap -c -v spike/out/Hello.class`:

```text
public class Hello
  minor version: 3
  major version: 45
      stack=3, locals=1, args_size=1
         8: invokevirtual #7                  // Method java/io/PrintStream/println:(I)V
```

- Class file mặc định của Jasmin 2.4 là **45.3** (Java 1.1); `.limit stack` và
  `.limit locals` đi thẳng vào `max_stack`/`max_locals`.
- `.limit locals 1` đúng cho `main([Ljava/lang/String;)V`: slot 0 là `args`.

## `.limit stack` phải tính cả đối tượng nhận lệnh

Bản đầu tiên dùng `.limit stack 2` và chạy thất bại:

```text
Error: Unable to initialize main class Hello
Caused by: java.lang.VerifyError: (class: Hello, method: main signature: ([Ljava/lang/String;)V) Stack size too large
```

Nguyên nhân: `getstatic` đẩy `System.out` **rồi** mới đẩy hai toán hạng, nên đỉnh
ngăn xếp là 3 (`getstatic` + `iconst_1` + `iconst_2`). Đổi thành
`.limit stack 3` là chạy. Bài học cho backend: `max_stack` = đỉnh lớn nhất gồm cả
`objectref` của lời gọi, không chỉ số toán hạng.

## Chỉ thị `.bytecode`

Jasmin 2.4 **có** hỗ trợ `.bytecode <major>.<minor>`, nhưng chỉ được đặt **trước**
`.class`; đặt sau `.class` thì:

```text
S49.j:3: Warning - Syntax error.
.bytecode
          ^
```

Đặt trước `.class` thì `javap -v` cho `major version: 49, minor version: 0`.

## Nhánh và stackmap frame

Cùng một thân hàm có `if_icmplt`/`goto`:

| Phiên bản | Kết quả |
|---|---|
| 45.3 (mặc định) | in `1`, exit 0 |
| `.bytecode 49.0` | in `1`, exit 0 |
| `.bytecode 52.0` | `VerifyError: Expecting a stackmap frame at branch target 12` |

Vậy với mã có nhãn, **50.0 trở lên cần `StackMapTable` mà Jasmin không sinh ra**.
Chọn phát `.bytecode 49.0` ở đầu file `.j` để JDK 25 dùng bộ kiểm tra kiểu cũ.

## Ghi chú

- `spike/run.ps1` chưa chạy được trên Linux này; chỉ `spike/run.sh` đã chạy.
- `tools/jasmin.jar` (sha256 `090016d6d934c357e406d889a18a04a22d01e6424024c3ce147ede425e192335`)
  giải nén từ `jasmin-2.4.zip` (sha256 `eaa10c68…e449d`); zip không lưu trong repo.
