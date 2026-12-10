#!/bin/bash
export MSYSTEM=UCRT64
export PATH=/ucrt64/bin:/usr/bin:/bin:$PATH
export TMPDIR=/tmp
cd /d/Users/liqih/Documents/deepseek-harness/default-workspace/MHGURecomp
make -j6 GAME=/e/Game/Windows-MHGURecomp/data PY=python3.exe SDL3=system FFMPEG=bundled VERSION=0.21.4-webdav > build-paste.log 2>&1
echo "EXIT=$?"
grep -aiE "error:" build-paste.log | head -5
ls -lh build/mhgurecomp.exe
