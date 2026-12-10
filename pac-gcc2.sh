export PATH=/usr/bin:/ucrt64/bin:$PATH
export SSL_CERT_FILE=/etc/ssl/certs/ca-bundle.crt
pacman -S --noconfirm mingw-w64-ucrt-x86_64-gcc 2>&1 | tail -25
echo '--- gcc ---'
ls -l /ucrt64/bin/gcc.exe /ucrt64/bin/x86_64-w64-mingw32-gcc.exe 2>&1 | head -5