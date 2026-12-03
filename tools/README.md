# Jasmin toolchain

The backend emits Jasmin assembly and `jasmin.jar` assembles it into a JVM
`.class` file. The jar is a binary and is not committed to this repository.

## Install

Download `jasmin-2.4.zip`:

<https://downloads.sourceforge.net/project/jasmin/jasmin/jasmin-2.4/jasmin-2.4.zip>

Check the archive, then put `jasmin-2.4/jasmin.jar` at `tools/jasmin.jar`:

```sh
sha256sum jasmin-2.4.zip
# eaa10c68cec68206fd102e9ec7113739eccd790108a1b95a6e8c3e93f20e449d
unzip -j jasmin-2.4.zip jasmin-2.4/jasmin.jar -d tools/
```

`tools/jasmin.jar` holds only the jar, so `git status` stays clean once
`tools/jasmin.jar` is ignored. Verified on OpenJDK 25: `spike/run.sh` assembles
and runs `spike/Hello.j` and prints `9`.

## Use

```sh
./spike/run.sh          # POSIX shell
./spike/run.ps1          # PowerShell
```

Both scripts run, from the repository root:

```sh
java -jar tools/jasmin.jar -d spike/out spike/Hello.j
java -cp spike/out Hello
```
