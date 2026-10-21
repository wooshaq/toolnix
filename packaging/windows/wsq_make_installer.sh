#!/usr/bin/env bash
# WsQ: build the official NSIS installer from a populated target directory (MSYS2 UCRT64).
# Usage: packaging/windows/wsq_make_installer.sh <target-dir-containing-installer/>
set -euo pipefail

tgt=${1:?target dir required}
inst="${tgt}/installer"
nsi="${inst}/mkvtoolnix.nsi"

# MSYS2's makensis (3.13) doesn't accept forward slashes in !include/File paths
# ("translations/<Lang>.nsh", "../*.exe" -> not found); paths without a slash work.
# Convert those paths to backslashes in the build copy of the script only.
sed -i -e 's|"translations/|"translations\\|g' -e 's|"\.\./|"..\\|g' "${nsi}"
# The tools/ directory isn't shipped (see wsq_package.sh).
sed -i '/File \/r "\.\.\\tools"/d' "${nsi}"
grep -nE 'translations|File' "${nsi}" | head -14 || true

cd "${inst}"
makensis -V3 -DMINGW_PROCESSOR_ARCH=amd64 -DMTX_LINK_TYPE=shared "$(cygpath -w "${nsi}")"
ls -la "${inst}"/mkvtoolnix-64-bit-*-setup.exe
