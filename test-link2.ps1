$ErrorActionPreference='Continue'
$newTmp = 'D:\buildtmp'
if (-not (Test-Path $newTmp)) { New-Item -ItemType Directory -Path $newTmp -Force | Out-Null }
Write-Output ('TMPDIR: ' + $newTmp)
$env:TMP = $newTmp; $env:TEMP = $newTmp; $env:TMPDIR = $newTmp
'int main(){return 0;}' | Out-File -Encoding ascii 'D:\tl.c'
$gcc = 'D:\Users\liqih\Documents\deepseek-harness\default-workspace\MHGURecomp\build-env-artifacts\msys2\msys64\ucrt64\bin\gcc.exe'
Write-Output '=== gcc with TMPDIR=D:\buildtmp ==='
& $gcc -o 'D:\tl.exe' 'D:\tl.c' 2>&1 | Select-Object -First 6
if (Test-Path 'D:\tl.exe') { Write-Output ('LINK OK: ' + (Get-Item 'D:\tl.exe').Length) } else { Write-Output 'LINK FAILED' }