#!/bin/sh
# audio_ref_build.sh - gcc build of nsaudio.c, its libraries and
# test_audio_dec, for recording port/test/media/audio_ref.txt
# (NetSurf legacy-Windows port; see port/tools/run_audio_tests.py).
#
#   sh port/tools/audio_ref_build.sh OUTDIR [TREE]
#
# TREE is avlibs (the default, the port's tree) or a copy of the
# untouched upstream sources
# (pristine).  For the port's tree, ns_c89.h is force-included and opus
# gets OPUS_FAST_INT64=0, as in the MSVC build (components.json); the
# pristine tree takes neither.  The libraries go into archives, so the
# link map (OUTDIR/test_audio_dec.map) shows which objects the decoder
# needs: that is where the components.json source lists came from.
R=$(cd "$(dirname "$0")/../.." && pwd)
S=${1:?usage: audio_ref_build.sh OUTDIR [TREE]}
TREE=${2:-avlibs}
T=$R/$TREE
CF="-O2 -std=gnu11 -w"
OPUSX=
if [ "$TREE" = avlibs ]; then
  CF="$CF -include ns_c89.h -I$R/port/include"
  OPUSX=-DOPUS_FAST_INT64=0
fi
mkdir -p "$S" && cd "$S" || exit 1
rm -rf obj lib; mkdir -p obj/ogg obj/vorbis obj/opus obj/mad obj/ns lib
O=$T/libogg-1.3.6; V=$T/libvorbis-1.3.7; P=$T/opus-1.6.1; M=$T/libmad-0.15.1b; D=$T/dr_libs
OGGI="-I$O/include -I$R/port/config/libogg"
fail=0
for f in bitwise framing; do gcc $CF $OGGI -c $O/src/$f.c -o obj/ogg/$f.o || fail=1; done
for f in $V/lib/*.c; do b=$(basename $f .c)
  case $b in barkmel|psytune|tone) continue;; esac
  gcc $CF $OGGI -I$V/include -I$V/lib -c $f -o obj/vorbis/$b.o || fail=1; done
PF="$CF -DOPUS_BUILD -DFIXED_POINT -DUSE_ALLOCA -DDISABLE_FLOAT_API $OPUSX -I$P/include -I$P/celt -I$P/silk -I$P/silk/fixed"
for f in $(sed -n '/^CELT_SOURCES = /,/^$/p' $P/celt_sources.mk | grep '\.c' | tr -d '\\') \
         $(sed -n '/^SILK_SOURCES = /,/^$/p' $P/silk_sources.mk | grep '\.c' | tr -d '\\') \
         $(sed -n '/^SILK_SOURCES_FIXED = /,/^$/p' $P/silk_sources.mk | grep '\.c' | tr -d '\\') \
         $(sed -n '/^OPUS_SOURCES = /,/^$/p' $P/opus_sources.mk | grep '\.c' | tr -d '\\'); do
  b=$(echo $f | tr '/' '_' | sed 's/\.c$//')
  gcc $PF -c $P/$f -o obj/opus/$b.o || fail=1; done
for f in bit decoder fixed frame huffman layer12 layer3 stream synth timer version; do
  gcc $CF -DFPM_64BIT -DHAVE_CONFIG_H -DNDEBUG -I$R/port/config/libmad -I$M -c $M/$f.c -o obj/mad/$f.o || fail=1; done
NSI="-I$R/port/include -I$D -I$M $OGGI -I$V/include -I$P/include"
gcc $CF -DFPM_64BIT $NSI -c $R/port/src/nsaudio/nsaudio.c -o obj/ns/nsaudio.o || fail=1
gcc $CF -I$D -c $R/port/src/nsaudio/drlibs_impl.c -o obj/ns/drlibs_impl.o || fail=1
for l in ogg vorbis opus mad; do ar rcs lib/lib$l.a obj/$l/*.o; done
gcc -O2 -I$R/port/include $R/port/test/test_audio_dec.c obj/ns/*.o -Llib -lvorbis -logg -lopus -lmad -lm \
  -Wl,-Map,test_audio_dec.map -o test_audio_dec || fail=1
echo build fail=$fail
