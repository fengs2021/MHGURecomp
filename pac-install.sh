export PATH=/usr/bin:/ucrt64/bin:$PATH
export SSL_CERT_FILE=/etc/ssl/certs/ca-bundle.crt
pacman -Sy --noconfirm 2>&1 | tail -5
pacman -S --noconfirm --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-sdl3 mingw-w64-ucrt-x86_64-ffmpeg 2>&1 | tail -30