#!/bin/bash
# Debian 13. Use INCLUDE for an extracted development header directory.
# No libpng is linked by this client directly.
set -eu
here=$(dirname "$(realpath "$0")")
old=$(realpath "$1")
new=$(realpath "$2")
out=$3
inc=${INCLUDE:-/usr/include}
for api in gd qt cv; do
   case "$api" in
   gd) dep=(-DAPP_GD -l:libgd.so.3) ;;
   qt) dep=(-DAPP_QT -I"$inc/x86_64-linux-gnu/qt6" -l:libQt6Gui.so.6 -l:libQt6Core.so.6) ;;
   cv) dep=(-DAPP_CV -I"$inc/opencv4" -l:libopencv_imgcodecs.so.410 -l:libopencv_core.so.410) ;;
   esac
   mkdir -p "$out/$api"
   "${CXX:-g++}" -std=c++17 -Wall -Wextra -O3 -DNDEBUG -fPIC -I"$inc" \
       "$here/apps.cpp" "${dep[@]}" -ldl -o "$out/$api/encode"
   for tag in parent candidate; do
      lib=$old
      if [ "$tag" = candidate ]; then lib=$new; fi
      file=$out/$api/$tag
      printf '#!/bin/bash\nexport LD_LIBRARY_PATH=%q${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}\n' \
        "$lib" > "$file"
      printf 'exec %q "$@"\n' "$(realpath "$out/$api/encode")" >> "$file"
      chmod +x "$file"
   done
done
