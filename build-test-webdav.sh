#!/bin/bash
export PATH=/ucrt64/bin:/usr/bin:/bin:$PATH
export TMPDIR=/tmp
cd /d/Users/liqih/Documents/deepseek-harness/default-workspace/MHGURecomp
clang -O1 -o test_webdav.exe test_webdav.c -lwinhttp 2>&1 | head -10
ls -l test_webdav.exe 2>/dev/null && echo BUILD_OK || echo BUILD_FAIL
