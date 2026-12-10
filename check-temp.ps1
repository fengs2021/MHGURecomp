$ErrorActionPreference='Continue'
$t = 'C:\Users\liqih\AppData\Local\Temp'
Write-Output '=== Temp dir info ==='
if (Test-Path $t) {
  $i = Get-Item $t -Force
  Write-Output ('Exists: ' + $i.FullName)
  Write-Output ('Attributes: ' + $i.Attributes)
  try { $acl = Get-Acl $t; Write-Output ('Owner: ' + $acl.Owner); $acl.Access | ForEach-Object { Write-Output ('  ' + $_.IdentityReference + ' : ' + $_.FileSystemRights) } } catch { Write-Output ('ACL err: ' + $_.Exception.Message) }
} else { Write-Output 'Temp MISSING' }
Write-Output '=== try write test ==='
try { $f = Join-Path $t ('probe_' + [guid]::NewGuid().ToString('N') + '.tmp'); New-Item -Path $f -ItemType File -Force -ErrorAction Stop | Out-Null; Write-Output 'WRITE OK'; Remove-Item $f -Force } catch { Write-Output ('WRITE FAIL: ' + $_.Exception.Message) }
Write-Output '=== TMP/TEMP env ==='
Write-Output ('TMP=' + $env:TMP)
Write-Output ('TEMP=' + $env:TEMP)