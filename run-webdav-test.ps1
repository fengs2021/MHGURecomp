$ErrorActionPreference='Continue'
Set-Location 'D:\Users\liqih\Documents\deepseek-harness\default-workspace\MHGURecomp'
'test save data for webdav' | Out-File -Encoding ascii 'D:\test_save.bin'
Write-Output '=== PUT test ==='
& '.\test_webdav.exe' 'http://127.0.0.1:18080/dav/MHGU' 'test' 'test123' 'D:\test_save.bin' 'system'
Write-Output ('exit=' + $LASTEXITCODE)