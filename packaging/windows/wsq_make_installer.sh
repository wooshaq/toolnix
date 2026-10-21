#!/usr/bin/env bash
# WsQ: build the official NSIS installer from a populated target directory (MSYS2 UCRT64).
# Usage: packaging/windows/wsq_make_installer.sh <target-dir-containing-installer/>
set -euo pipefail

tgt=${1:?target dir required}
inst="${tgt}/installer"
nsi="${inst}/mkvtoolnix.nsi"

# MSYS2's makensis (3.13) can't find the sub-directory include "translations/<Lang>.nsh"
# (includes from the script's own directory work). Point the include at an absolute
# Windows path with backslashes; only the build copy of the script is changed.
inst_win=$(cygpath -w "${inst}")
inst_win_esc=${inst_win//\\/\\\\}
sed -i "s|!include \"translations/\${LANGLOAD}.nsh\"|!include \"${inst_win_esc}\\\\translations\\\\\${LANGLOAD}.nsh\"|" "${nsi}"
grep -n 'translations' "${nsi}" | head -3

cd "${inst}"
makensis -V3 -DMINGW_PROCESSOR_ARCH=amd64 -DMTX_LINK_TYPE=shared "$(cygpath -w "${nsi}")"
ls -la "${inst}"/mkvtoolnix-64-bit-*-setup.exe
