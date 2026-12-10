#!/bin/bash
export PATH=/ucrt64/bin:/usr/bin:/bin:$PATH
export TMPDIR=/tmp
cd /d/Users/liqih/Documents/deepseek-harness/default-workspace/MHGURecomp
clang -O1 -o test_zip.exe test_zip.c -lz 2>&1 | head -8
ls -l test_zip.exe 2>/dev/null && echo BUILD_OK
