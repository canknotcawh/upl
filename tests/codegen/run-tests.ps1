$ErrorActionPreference = "Stop"

$root = (Resolve-Path (Join-Path $PSScriptRoot "../..")).Path
Set-Location $root

$passed = 0
$failed = 0

Get-ChildItem -Path (Join-Path $PSScriptRoot "*.upl") | Sort-Object Name | ForEach-Object {
    $name = $_.BaseName
    $class = ($name -replace "[^A-Za-z0-9_]", "")
    if ($class.Length -eq 0) { $class = "UplProgram" }
    $class = $class.Substring(0, 1).ToUpper() + $class.Substring(1)
    if ($class -match "^[0-9]") { $class = "Upl" + $class }

    $temp = Join-Path ([System.IO.Path]::GetTempPath()) ("upl-" + $name + "-" + [guid]::NewGuid().ToString("N"))
    New-Item -ItemType Directory -Path $temp | Out-Null

    $output = ""
    $status = 1
    & (Join-Path $root "upl") -o $temp $_.FullName | Out-Null
    if ($LASTEXITCODE -eq 0) {
        $output = (& java -cp (Join-Path $temp 'jasmin') $class 2>$null) -join "`n"
        $status = $LASTEXITCODE
    }

    $expected = (Get-Content -Raw (Join-Path $PSScriptRoot ($name + ".expected"))) -replace "`r`n", "`n"
    $expected = $expected.TrimEnd("`n")

    if ($status -eq 0 -and $output -ceq $expected) {
        Write-Output ("PASS " + $name)
        $passed++
    } else {
        Write-Output ("FAIL " + $name)
        $failed++
    }
    Remove-Item -Recurse -Force $temp
}

Write-Output ("{0} passed, {1} failed" -f $passed, $failed)
if ($failed -ne 0) { exit 1 }
