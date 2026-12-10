$ErrorActionPreference='Continue'
$env:MHGU_LANG='zh-Hans'
Set-Location 'E:\Game\Windows-MHGURecomp'
$p = Start-Process -FilePath 'E:\Game\Windows-MHGURecomp\mhgurecomp.exe' -WorkingDirectory 'E:\Game\Windows-MHGURecomp' -PassThru
Start-Sleep -Seconds 25
if ($p.HasExited) {
  Write-Output ('EXITED code=' + $p.ExitCode)
} else {
  Write-Output ('RUNNING pid=' + $p.Id)
  Stop-Process -Id $p.Id -Force
}