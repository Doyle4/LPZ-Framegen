#!/bin/bash
# LPZ Framegen - shaders que dependem do tamanho da saida, compilados para swapchain 2560x1440 (gfx1030 wave32, RADV
# com RADV_FORCE_FAMILY=navi21, como source/mihawk/compile.sh). So escreve os *_1440 e o down33: os binarios 4K nao mudam.
#   source/vg/out/vg_{maska,maskb,maskc,guard,blur}_1440.{bin,cache,txt}
#   source/mihawk/{rcas,ovmenu,down4k}_1440.{bin,cache,txt}, source/mihawk/down33.* (downsample do MihawkGen, taps 3,3)
# Depois: cd source/mihawk && python mk_kernel_k.py ../vg/out vg_guard_1440 GDK1440 guard_k_1440.h
# Rodar no WSL/Linux: bash source/shaders/compile1440.sh
set -e
SRC="$(cd "$(dirname "$0")/.." && pwd)"
T=$(mktemp -d)
cp -r "$SRC/vg" "$SRC/mihawk" "$SRC/shaders" "$T/"
sed -i 's/\r$//' "$T"/vg/*.comp "$T"/vg/common.glsl "$T"/mihawk/*.comp
export RADV_PERFTEST=cswave32 RADV_FORCE_FAMILY=navi21 VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/radeon_icd.json
D="-DOUT_W=2560 -DOUT_H=1440"
c() { # pasta nome spv bindings push spec
  RADV_DEBUG=shaders MESA_SHADER_CACHE_DISABLE=true python3 "$T/shaders/radvc.py" $3 $4 $5 "$6" > $1/$2.txt 2>&1
  python3 "$T/shaders/disasm2bin.py" $1/$2.txt $1/$2.bin > /dev/null
  RADVC_CACHE=$1/$2.cache python3 "$T/shaders/radvc.py" $3 $4 $5 "$6" > /dev/null 2>&1
  printf "%-16s %6s bytes  scratch=%s\n" $2 $(stat -c %s $1/$2.bin) $(grep -c 'scratch_' $1/$2.txt || true)
}
cd "$T/vg"
for X in vg_maska vg_maskb vg_maskc vg_guard vg_blur; do glslangValidator -V --target-env vulkan1.1 $D $X.comp -o $T/$X.spv > /dev/null; done
c "$SRC/vg/out" vg_maska_1440 $T/vg_maska.spv 0,2,2,2,7,7 8 ""
c "$SRC/vg/out" vg_maskb_1440 $T/vg_maskb.spv 7 8 ""
c "$SRC/vg/out" vg_maskc_1440 $T/vg_maskc.spv 7 8 ""
c "$SRC/vg/out" vg_guard_1440 $T/vg_guard.spv 0,2,2,2,2,2,2,7,7,3,7 8 ""
c "$SRC/vg/out" vg_blur_1440  $T/vg_blur.spv  2,2,7,7,3,2 8 ""
cd "$T/mihawk"
for X in rcas ovmenu down4k; do glslangValidator -V $D $X.comp -o $T/$X.spv > /dev/null; done
c "$SRC/mihawk" rcas_1440   $T/rcas.spv 3,3 4 ""
c "$SRC/mihawk" ovmenu_1440 $T/ovmenu.spv 3,7,7 0 ""
c "$SRC/mihawk" down4k_1440 $T/down4k.spv 3,3 0 ""
glslangValidator -V -DOVS=0.6667 overlay.comp -o $T/overlay.spv > /dev/null   # contador de FPS em 2/3 (pixels 4K -> 1440p)
c "$SRC/mihawk" overlay_1440 $T/overlay.spv 3 12 ""
c "$SRC/mihawk" down33 "$SRC/mihawk/nn_downsample.comp.spv" 1,3 8 "3,3"
rm -rf "$T"
