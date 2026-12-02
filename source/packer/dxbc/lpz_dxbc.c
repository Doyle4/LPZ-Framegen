/* LPZ Lossless Builder: converte um shader DirectX (DXBC/SM5) do Lossless.dll em SPIR-V com o vkd3d-shader (LGPL-2.1,
 * Wine), para versoes do Lossless Scaling que nao trazem mais os shaders Vulkan (issue #43). Roda no navegador (WASM).
 *   lpz_dxbc_to_spirv(dxbc, n, out, cap) -> tamanho do SPIR-V em bytes, ou negativo (erro do vkd3d / nao coube) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vkd3d_shader.h"

int lpz_dxbc_to_spirv(const void *dxbc, int n, void *out, int cap) {
  struct vkd3d_shader_spirv_target_info spv = {0};
  struct vkd3d_shader_compile_info ci = {0};
  struct vkd3d_shader_code code = {0};
  char *msg = NULL;
  spv.type = VKD3D_SHADER_STRUCTURE_TYPE_SPIRV_TARGET_INFO;
  spv.environment = VKD3D_SHADER_SPIRV_ENVIRONMENT_VULKAN_1_0;
  ci.type = VKD3D_SHADER_STRUCTURE_TYPE_COMPILE_INFO;
  ci.next = &spv;
  ci.source.code = dxbc; ci.source.size = (size_t)n;
  ci.source_type = VKD3D_SHADER_SOURCE_DXBC_TPF;
  ci.target_type = VKD3D_SHADER_TARGET_SPIRV_BINARY;
  ci.log_level = VKD3D_SHADER_LOG_NONE;
  int r = vkd3d_shader_compile(&ci, &code, &msg);
  vkd3d_shader_free_messages(msg);
  if (r < 0) return r < -1000 ? r : r - 1000;      /* -1000 - codigo do vkd3d */
  int sz = (int)code.size;
  if (sz > cap) { vkd3d_shader_free_shader_code(&code); return -1; }
  memcpy(out, code.code, code.size);
  vkd3d_shader_free_shader_code(&code);
  return sz;
}

#ifdef LPZ_DXBC_MAIN
/* teste no PC: lpz_dxbc in.dxbc out.spv */
int main(int argc, char **argv) {
  if (argc < 3) return 2;
  FILE *f = fopen(argv[1], "rb"); if (!f) return 3;
  static unsigned char in[1 << 22], out[1 << 22];
  int n = (int)fread(in, 1, sizeof in, f); fclose(f);
  if (argc > 3) {   /* lpz_dxbc in.dxbc - asm: desmonta (diagnostico) */
    struct vkd3d_shader_compile_info ci = {0}; struct vkd3d_shader_code code = {0}; char *msg = NULL;
    ci.type = VKD3D_SHADER_STRUCTURE_TYPE_COMPILE_INFO; ci.source.code = in; ci.source.size = n;
    ci.source_type = VKD3D_SHADER_SOURCE_DXBC_TPF; ci.target_type = VKD3D_SHADER_TARGET_D3D_ASM;
    if (vkd3d_shader_compile(&ci, &code, &msg) < 0) return 1;
    fwrite(code.code, 1, code.size, stdout); return 0;
  }
  int r = lpz_dxbc_to_spirv(in, n, out, sizeof out);
  if (r < 0) { fprintf(stderr, "erro %d\n", r); return 1; }
  f = fopen(argv[2], "wb"); fwrite(out, 1, r, f); fclose(f);
  return 0;
}
#endif
