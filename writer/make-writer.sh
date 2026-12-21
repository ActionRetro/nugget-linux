#!/bin/bash
# make-writer.sh: NugWrite, the word processor (writer/), built in the
# macplus-build container on the SDK (userland/nugapp):
#   build/NugWrite      the Plus's and the Lisa's (68000, uClinux)
#   build/NugWrite-030  the 68030 and 68040 Macs' (glibc)
#   build/nwtest        (the host's: the formats tested, host/nwtest.c)
# The fonts are X11's Adobe 75-dpi bitmap fonts, made into build/*/nwfonts.h
# by mkfonts.py: from MacPorts' copies if they're here, else
# font-adobe-75dpi's sources, fetched once into build/fonts-src. Never
# committed. The 68000's set is smaller (the Plus's floppy, the Lisa's RAM).
set -e
cd "$(dirname "$0")"
mkdir -p build/small build/big
FD=/opt/local/share/fonts/75dpi
if [ ! -f $FD/timR12-ISO8859-1.pcf.gz ]; then
  FD=build/fonts-src
  if [ ! -f $FD/timR12.bdf ]; then
    mkdir -p build/fetch && (cd build/fetch &&
      curl -sLO https://www.x.org/releases/individual/font/font-adobe-75dpi-1.0.4.tar.xz &&
      tar -xf font-adobe-75dpi-1.0.4.tar.xz)
    mkdir -p $FD && cp build/fetch/font-adobe-75dpi-1.0.4/*.bdf $FD/
  fi
fi
SMALL=${SMALL_FONTS:-"THC:R,B,I,BI:10,12,14,18"}
BIG=${BIG_FONTS:-"THCN:R,B,I,BI:8,10,12,14,18,24"}
python3 mkfonts.py build/small/nwfonts.h $FD "$SMALL"
# (the 68030's: outline families too, writer/fonts.txt's, from Scosh/fonts --
# fetched once, only their folders)
SC=build/fetch/scosh
if [ ! -d $SC/fonts/serif/lora-ttf ]; then
  rm -rf $SC && mkdir -p build/fetch
  git clone -q --depth 1 --filter=blob:none --sparse https://github.com/Scosh/fonts.git $SC
  (cd $SC && git sparse-checkout set $(grep -v '^#' ../../../fonts.txt | tr '|' '\n' | grep = | cut -d= -f2 | xargs -n1 dirname | sort -u | sed 's|^|fonts/|'))
fi
python3 mkfonts.py build/big/nwfonts.h $FD "$BIG" fonts.txt ${OUTLINE_SIZES:-8,10,12,14,18,24} $SC/fonts
# (and their licenses, for the image: build/licenses)
rm -rf build/licenses && mkdir -p build/licenses
for d in $(grep -v '^#' fonts.txt | tr '|' '\n' | grep = | cut -d= -f2 | xargs -n1 dirname | sort -u); do
  for f in "$SC/fonts/$d"/*[Ll]icense* "$SC/fonts/$d"/LICENSE* "$SC/fonts/$d"/OFL.txt "$SC/fonts/$d"/COPYING; do
    [ -f "$f" ] && cp "$f" "build/licenses/$(basename $d)-$(basename "$f" | tr ' ' '_')"
  done
done
# (Roboto's and Hack's aren't in Scosh/fonts: Roboto's is Apache 2.0, the
# same text as Open Sans's; Hack's from its own repository, fetched once)
cp build/licenses/opensans-ascender-ttf-Apache_License.txt build/licenses/roboto-google-ttf-Apache_License.txt
[ -s build/fetch/hack-LICENSE.md ] || curl -sL https://raw.githubusercontent.com/source-foundry/Hack/master/LICENSE.md -o build/fetch/hack-LICENSE.md
cp build/fetch/hack-LICENSE.md build/licenses/hack-ttf-LICENSE.md
cp fonts.txt build/licenses/README
# the example documents (LibreOffice's own .odt files: examples/mkexamples.py;
# none without LibreOffice)
rm -rf build/examples && python3 examples/mkexamples.py build/examples
CORE="heap.c zip.c xml.c doc.c fonts.c layout.c render.c fmt.c rtf.c docx.c odt.c doc97.c doc97w.c"
APP="app.c view.c dlg.c files.c"
# the host's test program
cc -DNW_HOST -O1 -Wall -Wno-unused-function -Ibuild/big -o build/nwtest host/nwtest.c $CORE
docker run --rm -v macplus-xtools:/home/build/x-tools -v macplus-work:/home/build/work \
  -v "$PWD/..":/p -v "$PWD/../userland":/userland -v "$PWD/../src":/src macplus-build bash -c "
set -e
cd /p/writer
N=/p/userland/nugapp
CFLAGS='-I/p/writer -I/p/writer/build/small -Wall -Wno-unused-function' STACK=16384 \
  \$N/build-app.sh build/NugWrite $CORE $APP
CFLAGS='-I/p/writer -I/p/writer/build/big -Wall -Wno-unused-function' \
  /p/mac030/build-app-030.sh build/NugWrite-030 $CORE $APP
ls -l build/NugWrite build/NugWrite-030"
