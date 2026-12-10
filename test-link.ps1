$ErrorActionPreference='SilentlyContinue'
Write-Output '=== test link from Windows side ==='
Set-Location 'D:\Users\liqih\Documents\deepseek-harness\default-workspace\MHGURecomp\build-env-artifacts\msys2\msys64\ucrt64\bin'
'int main(){return 0;}' | Out-File -Encoding ascii 'D:\temp_tl.c'
$env:PATH = 'D:\Users\liqih\Documents\deepseek-harness\default-workspace\MHGURecomp\build-env-artifacts\msys2\msys64\ucrt64\bin;' + $env:PATH
& 'D:\Users\liqih\Documents\deepseek-harness\default-workspace\MHGURecomp\build-env-artifacts\msys2\msys64\ucrt64\bin\gcc.exe' -o 'D:\temp_tl.exe' 'D:\temp_tl.c' 2>&1 | Select-Object -First 5
if (Test-Path 'D:\temp_tl.exe') { 'GCC LINK OK: ' + (Get-Item 'D:\temp_tl.exe').Length } else { 'GCC LINK FAILED' }
Write-Output '=== huorong process ==='
Get-Process | Where-Object { $_.ProcessName -match 'HipsTray|HipsDaemon|sysdiag|Huorong' } | Select-Object Id, ProcessName