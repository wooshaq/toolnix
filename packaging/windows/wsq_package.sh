#!/usr/bin/env bash
# WsQ: packaging for an MSYS2 (UCRT64, shared Qt6) build of MKVToolNix.
# Mirrors the layout produced by the official populate_installer_dir.sh (which targets MXE),
# then builds the official NSIS installer and a portable zip.
#
# Usage (from the source root, inside the MSYS2 UCRT64 shell, after a successful build):
#   packaging/windows/wsq_package.sh <output-dir>

set -euo pipefail

src_dir=$(pwd)
out_dir=${1:?output dir required}
tgt=${out_dir}/MKVToolNix
version=$(awk -F'"' '/^!define PRODUCT_VERSION "/ { print $2 }' packaging/windows/installer/mkvtoolnix.nsi)
version=${version%.0}
mingw_bin=/ucrt64/bin

rm -rf "${tgt}"
mkdir -p "${tgt}"/{data/sounds,doc/licenses,locale/libqt}

echo "== Copying program files"
cp -R packaging/windows/installer "${tgt}/"
cp src/*.exe src/mkvtoolnix-gui/*.exe packaging/windows/installer/*.url "${tgt}/"
cp share/icons/windows/mkvtoolnix-gui.ico "${tgt}/installer/"
# WsQ: the developer dump tools (bluray_dump, ebml_validator, hevcc_dump, xyzvc_dump) are not
# shipped - not needed for normal use and they trigger Bitdefender's "Ulise" heuristic.

cp src/mkvtoolnix-gui/qt_resources.rcc "${tgt}/data/"
cp share/sounds/*.webm "${tgt}/data/sounds/"
cp -R examples "${tgt}/"
rm -rf "${tgt}/examples/stylesheets"

cp README.md "${tgt}/doc/README.txt"
cp COPYING "${tgt}/doc/COPYING.txt"
cp NEWS.md "${tgt}/doc/NEWS.txt"
cp doc/command_line_references.html "${tgt}/doc/"
cp doc/licenses/*.txt "${tgt}/doc/licenses/"

echo "== Copying translations"
for mo in po/*.mo; do
  lang=$(basename "${mo}" .mo)
  mkdir -p "${tgt}/locale/${lang}/LC_MESSAGES"
  cp "${mo}" "${tgt}/locale/${lang}/LC_MESSAGES/mkvtoolnix.mo"
done

qt_tr=$(qmake6 -query QT_INSTALL_TRANSLATIONS)
qt_plugins=$(qmake6 -query QT_INSTALL_PLUGINS)
for qm in "${qt_tr}"/qtbase_*.qm; do
  [[ -f ${qm} ]] || continue
  lang=$(basename "${qm}" .qm); lang=${lang#qtbase_}
  cp "${qm}" "${tgt}/locale/libqt/qt_${lang}.qm"
done
if [[ -d po/qt6 ]]; then
  for ts in po/qt6/*.ts; do
    lang=$(basename "${ts}" .ts); lang=${lang#qt_}
    lrelease-qt6 -silent "${ts}" -qm "${tgt}/locale/libqt/qt_${lang}.qm" || lrelease -silent "${ts}" -qm "${tgt}/locale/libqt/qt_${lang}.qm"
  done
fi

echo "== Copying Qt plugins"
mkdir -p "${tgt}/plugins"
# WsQ: no "multimedia" plugin - it is MSYS2's FFmpeg backend, which drags in ~75 codec/network
# DLLs (incl. OpenSSL) only for the job-finished sound. Without it the sound is silently skipped.
for d in iconengines imageformats platforms styles tls; do
  if [[ -d ${qt_plugins}/${d} ]]; then cp -R "${qt_plugins}/${d}" "${tgt}/plugins/"; fi
done
rm -f "${tgt}"/plugins/platforms/{qminimal,qoffscreen}.dll
# TLS for the update check via Windows' own Schannel; drop the OpenSSL-based backends.
rm -f "${tgt}"/plugins/tls/{qopensslbackend,qcertonlybackend}.dll
printf '[Paths]\nPlugins=./plugins\n' > "${tgt}/qt.conf"

echo "== Resolving DLL dependencies"
declare -A seen=()
queue=()
while IFS= read -r -d '' f; do queue+=("${f}"); done < <(find "${tgt}" \( -name '*.exe' -o -name '*.dll' \) -print0)
while ((${#queue[@]})); do
  f=${queue[0]}; queue=("${queue[@]:1}")
  while read -r dll; do
    key=${dll,,}
    [[ -n ${seen[$key]:-} ]] && continue
    seen[$key]=1
    if [[ -f ${mingw_bin}/${dll} ]]; then
      cp "${mingw_bin}/${dll}" "${tgt}/"
      queue+=("${tgt}/${dll}")
    fi
    # anything not in ${mingw_bin} is a Windows system DLL
  done < <(objdump -p "${f}" | awk '/DLL Name:/ { print $3 }')
done

echo "== Stripping"
# Only our own executables. Third-party DLLs from MSYS2 are shipped byte-identical to the
# packaged originals (already stripped) so their hashes stay known to AV reputation services.
find "${tgt}" -maxdepth 2 -name '*.exe' -exec strip --strip-unneeded {} + 2>/dev/null || true

echo "== Smoke test"
"${tgt}/mkvmerge.exe" --version
"${tgt}/mkvinfo.exe" --version
"${tgt}/mkvextract.exe" --version
"${tgt}/mkvpropedit.exe" --version

echo "== Building installer"
"${src_dir}/packaging/windows/wsq_make_installer.sh" "${tgt}"
cd "${tgt}/installer"
mv mkvtoolnix-64-bit-*-setup.exe "${out_dir}/mkvtoolnix-64-bit-${version}-WsQ-setup.exe"

echo "== Building portable zip"
cd "${out_dir}"
rm -rf portable && mkdir portable && cp -R "${tgt}" portable/mkvtoolnix
rm -rf portable/mkvtoolnix/installer
touch portable/mkvtoolnix/data/portable-app
(cd portable && zip -qr9 "../mkvtoolnix-64-bit-${version}-WsQ-portable.zip" mkvtoolnix)
rm -rf portable

ls -la "${out_dir}"
