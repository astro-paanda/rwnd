#!/usr/bin/env bash
# Builds dist/Rwnd.exe on Linux. Needs mono-devel, binutils-mingw-w64-x86-64, python3 with pip, and node.
set -euo pipefail
cd "$(dirname "$0")"
V="$(tr -d '[:space:]' < VERSION)"; [[ "$V" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "VERSION must look like 1.2.0"; exit 1; }
mkdir -p build/web dist
# Microsoft's WebView2 files, checked against the ones this app was tested with
if [ ! -f build/web/ok ]; then
  python3 -m pip download -q pywebview==6.2.1 --no-deps -d build/web
  python3 -c "import zipfile,glob;zipfile.ZipFile(glob.glob('build/web/*.whl')[0]).extractall('build/web')"
  ( cd build/web/webview/lib && sha256sum -c ../../../../webview2.sha256 )
  touch build/web/ok
fi
L=web/webview/lib
python3 page.py
sed "s/@SHORT@/${V%.0}/g" win/shim.js > build/shim.js
node --check build/page.js; node --check build/shim.js
for f in App.cs Bridge.cs Sys.cs Update.cs app.rc; do sed "s/@VERSION@/$V/g;s/@COMMA@/${V//./,}/g" "win/$f" > "build/$f"; done
cp win/rwnd.ico win/app.manifest build/
printf '#!/bin/sh\nfor a;do l="$a";done;cat "$l"\n' > build/pp.sh; chmod +x build/pp.sh
cd build
x86_64-w64-mingw32-windres --preprocessor="$PWD/pp.sh" app.rc -O res -o app.res
mcs -sdk:4.8 -target:winexe -platform:x64 -optimize+ -nowarn:0649 -win32res:app.res -out:../dist/Rwnd.exe App.cs Bridge.cs Sys.cs Update.cs \
  -r:$L/Microsoft.Web.WebView2.Core.dll -r:$L/Microsoft.Web.WebView2.WinForms.dll -r:System.Windows.Forms.dll -r:System.Drawing.dll -r:System.Web.Extensions.dll -r:System.Core.dll \
  -res:index.html,index.html -res:shim.js,shim.js -res:rwnd.ico,rwnd.ico \
  -res:$L/Microsoft.Web.WebView2.Core.dll,Microsoft.Web.WebView2.Core.dll -res:$L/Microsoft.Web.WebView2.WinForms.dll,Microsoft.Web.WebView2.WinForms.dll -res:$L/runtimes/win-x64/native/WebView2Loader.dll,WebView2Loader.dll
echo "Built dist/Rwnd.exe (version $V)"
