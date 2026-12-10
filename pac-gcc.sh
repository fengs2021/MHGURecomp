export PATH=/usr/bin:/ucrt64/bin:$PATH
export SSL_CERT_FILE=/etc/ssl/certs/ca-bundle.crt
pacman -S --noconfirm --needed mingw-w64-ucrt-x86_64-gcc 2>&1 | tail -20
echo '--- check ---'
ls -l /ucrt64/bin/gcc.exe 2>/dev/null || echo NONEGCC