#!/bin/sh
# Renders the GitHub social preview from og-preview.html next to this script.
# Needs Google Chrome; the fonts and logo are read from the wiki's 40C3 assets.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
chrome="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"

"$chrome" --headless=new --hide-scrollbars --allow-file-access-from-files \
  --force-device-scale-factor=2 --window-size=1280,640 \
  --virtual-time-budget=4000 \
  --screenshot="$here/og-preview.png" "file://$here/og-preview.html"
sips -s format png "$here/og-preview.png" --out "$here/og-preview.png" >/dev/null
ls -l "$here/og-preview.png"
