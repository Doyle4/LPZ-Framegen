#!/bin/bash
# LPZ Lossless Builder: compila so o vkd3d-shader (DXBC -> SPIR-V) sem autotools. Roda no WSL.
#   ./build_vkd3d.sh native  -> ~/lpzb/vkd3d_native/lpz_dxbc (teste no PC)
#   ./build_vkd3d.sh wasm    -> builder/lpz_dxbc.js
set -e
MODE=${1:-native}
# release oficial (dl.winehq.org/vkd3d/source/vkd3d-2.2.tar.xz, ja traz os .h gerados do IDL) + vkd3d_min16.patch
# (0018: min16float do DXBC vira RelaxedPrecision no SPIR-V, para o psbc fazer a conta em fp16)
V=~/lpzb/vkd3d-2.2-lpz
if [ ! -d $V ]; then
  [ -d ~/lpzb/vkd3d-2.2 ] || (cd ~/lpzb && curl -sO https://dl.winehq.org/vkd3d/source/vkd3d-2.2.tar.xz && tar xf vkd3d-2.2.tar.xz)
  cp -r ~/lpzb/vkd3d-2.2 $V && (cd $V && patch -p1 < "$(cd "$(dirname "$0")" && pwd)/vkd3d_min16.patch")
fi
 H=~/lpzb/SPIRV-Headers/include; P=$(cd "$(dirname "$0")" && pwd)
O=~/lpzb/vkd3d_$MODE; mkdir -p $O/gen
cd $V
mkdir -p $O/perl; printf 'package JSON;
use JSON::PP ();
use Exporter qw(import);
our @EXPORT = qw(decode_json);
sub decode_json { JSON::PP::decode_json(@_) }
1;
' > $O/perl/JSON.pm   # o make_spirv pede o modulo JSON; o JSON::PP ja vem no perl
cp include/private/spirv_grammar.h $O/gen/ 2>/dev/null || perl -I$O/perl libs/vkd3d-shader/make_spirv include/private/spirv.core.grammar.json > $O/gen/spirv_grammar.h
echo '#define VKD3D_VCS_ID " (lpz)"' > $O/gen/vkd3d_version.h
cat > $O/gen/config.h <<'EOC'
#define PACKAGE_VERSION "2.2"
#define HAVE_SPIRV_UNIFIED1_SPIRV_H 1
#define HAVE_SPIRV_UNIFIED1_GLSL_STD_450_H 1
#define HAVE_BUILTIN_CLZ 1
#define HAVE_BUILTIN_CTZ 1
#define HAVE_BUILTIN_POPCOUNT 1
#define HAVE_BUILTIN_ADD_OVERFLOW 1
#define HAVE_SYNC_ADD_AND_FETCH 1
#define HAVE_SYNC_BOOL_COMPARE_AND_SWAP 1
#define HAVE_ATOMIC_EXCHANGE_N 1
#define HAVE_PTHREAD_H 1
#define HAVE_UNISTD_H 1
EOC
for f in preproc hlsl; do
  [ -f $O/gen/$f.tab.c ] || bison -d -o $O/gen/$f.tab.c libs/vkd3d-shader/$f.y
  [ -f $O/gen/$f.yy.c ] || flex -o $O/gen/$f.yy.c libs/vkd3d-shader/$f.l
done
SRC="libs/vkd3d-common/blob.c libs/vkd3d-common/debug.c libs/vkd3d-common/error.c libs/vkd3d-common/memory.c libs/vkd3d-common/string.c
 libs/vkd3d-shader/checksum.c libs/vkd3d-shader/d3d_asm.c libs/vkd3d-shader/d3dbc.c libs/vkd3d-shader/dxbc.c libs/vkd3d-shader/dxil.c
 libs/vkd3d-shader/fx.c libs/vkd3d-shader/glsl.c libs/vkd3d-shader/hlsl.c libs/vkd3d-shader/hlsl_codegen.c libs/vkd3d-shader/hlsl_constant_ops.c
 libs/vkd3d-shader/ir.c libs/vkd3d-shader/msl.c libs/vkd3d-shader/spirv.c libs/vkd3d-shader/tpf.c libs/vkd3d-shader/vkd3d_shader_main.c
 $O/gen/preproc.tab.c $O/gen/preproc.yy.c $O/gen/hlsl.tab.c $O/gen/hlsl.yy.c $P/lpz_dxbc.c"
FL="-O2 -include $O/gen/config.h -I$O/gen -Iinclude -Iinclude/private -Ilibs/vkd3d-shader -I$H -I$HOME/lpzb/Vulkan-Headers/include -DLIBVKD3D_SHADER_SOURCE -DVKD3D_DEBUG_ENV=VKD3D_SHADER_DEBUG -DNDEBUG -w"
if [ $MODE = native ]; then
  gcc $FL $SRC -DLPZ_DXBC_MAIN -lm -lpthread -o $O/lpz_dxbc && ls -la $O/lpz_dxbc && echo NATIVE_OK
else
  source ~/emsdk/emsdk_env.sh > /dev/null 2>&1
  emcc $FL $SRC -sMODULARIZE=1 -sEXPORT_NAME=LpzDxbc -sSINGLE_FILE=1 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=4194304 \
    -sEXPORTED_FUNCTIONS=_lpz_dxbc_to_spirv,_malloc,_free -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPU32 \
    -sENVIRONMENT=web,worker,node -o $P/../../../builder/lpz_dxbc.js && ls -la $P/../../../builder/lpz_dxbc.js && echo WASM_OK
fi
