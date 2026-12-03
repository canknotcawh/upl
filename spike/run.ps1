$ErrorActionPreference = "Stop"
Set-Location (Join-Path $PSScriptRoot "..")
java -jar tools/jasmin.jar -d spike/out spike/Hello.j
java -cp spike/out Hello
