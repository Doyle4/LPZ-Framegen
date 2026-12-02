/* LPZ Framegen (0018): passo de NIR para os shaders do Lossless convertidos de DirectX (DXBC -> SPIR-V pelo vkd3d).
 *
 * O fxc compila "mul(vetor, matriz constante)" como quatro dp4 (um por componente do resultado). Em fp16 cada dp4 vira
 * multiplicacoes e somas horizontais escalares, que nao aproveitam as instrucoes empacotadas (2 x fp16) da GPU do PS5.
 * Os shaders SPIR-V originais fazem a mesma conta por colunas (fmul/ffma vetoriais). Este passo reconhece
 *   vecN(fdotK(x, C0), fdotK(x, C1), ...)   com o mesmo x e C constantes
 * (com ou sem o f2f32 que o mediump poe em volta de cada dot; os outros componentes do vec podem ser qualquer coisa,
 * basta haver 2 ou mais desses dots) e reescreve como
 *   C[.][0] * x.0 + C[.][1] * x.1 + ...     (ffma vetorial, por colunas)
 * Muda so a ordem das somas. Shaders sem esse padrao (todos os SPIR-V originais) ficam iguais. */
#ifndef LPZ_DOT_TO_FMA_H
#define LPZ_DOT_TO_FMA_H
#include "nir/nir.h"
#include "nir/nir_builder.h"

static bool lpz_dot_op(nir_op op, unsigned *k) {
   switch (op) {
   case nir_op_fdot2: *k = 2; return true;
   case nir_op_fdot3: *k = 3; return true;
   case nir_op_fdot4: *k = 4; return true;
   default: return false;
   }
}

/* o dot por tras de um componente do vec (opcionalmente dentro de um f2f32 escalar) */
static nir_alu_instr *lpz_dot_of(const nir_alu_src *s, int *wrap) {
   nir_instr *pi = nir_def_instr(s->src.ssa);
   if (pi->type != nir_instr_type_alu) return NULL;
   nir_alu_instr *a = nir_instr_as_alu(pi);
   unsigned k;
   if ((a->op == nir_op_f2f32 || a->op == nir_op_f2f16) && a->def.num_components == 1) {
      *wrap = a->op;
      pi = nir_def_instr(a->src[0].src.ssa);
      if (pi->type != nir_instr_type_alu) return NULL;
      a = nir_instr_as_alu(pi);
   } else {
      *wrap = -1;
   }
   return lpz_dot_op(a->op, &k) ? a : NULL;
}

static bool lpz_dot_to_fma_instr(nir_builder *b, nir_alu_instr *vec) {
   unsigned n = nir_op_infos[vec->op].num_inputs, k = 0, m = 0;
   if (n < 2 || n > 4) return false;
   /* componentes do vec que sao dot(x, constante) com o mesmo x; os outros ficam como estao */
   nir_alu_instr *dots[4] = {0}, *first = NULL;
   int wrap = -2, cs[4];
   for (unsigned i = 0; i < n; i++) {
      int w;
      nir_alu_instr *d = lpz_dot_of(&vec->src[i], &w);
      if (!d) continue;
      unsigned ki; lpz_dot_op(d->op, &ki);
      bool c0 = nir_src_is_const(d->src[0].src), c1 = nir_src_is_const(d->src[1].src);
      if (c0 == c1) continue;
      int ci = c0 ? 0 : 1;
      if (first) {
         const nir_alu_src *x = &d->src[1 - ci], *x0 = &first->src[1 - cs[0]];
         bool same = w == wrap && ki == k && d->def.bit_size == first->def.bit_size && x->src.ssa == x0->src.ssa;
         for (unsigned c = 0; same && c < k; c++) same = x->swizzle[c] == x0->swizzle[c];
         if (!same) continue;
      } else {
         first = d; wrap = w; k = ki;
      }
      dots[i] = d; cs[m] = ci; m++;
   }
   if (m < 2) return false;   /* um dot sozinho nao ganha nada */
   for (unsigned i = 0; i < n; i++) if (dots[i]) cs[i] = nir_src_is_const(dots[i]->src[0].src) ? 0 : 1;
   const nir_alu_src *x = &first->src[1 - (nir_src_is_const(first->src[0].src) ? 0 : 1)];
   unsigned bits = first->def.bit_size, idx[4];
   for (unsigned i = 0, j = 0; i < n; i++) if (dots[i]) idx[j++] = i;
   b->cursor = nir_before_instr(&vec->instr);
   nir_def *acc = NULL;
   for (unsigned c = 0; c < k; c++) {
      nir_const_value col[4];
      for (unsigned j = 0; j < m; j++) {
         const nir_alu_src *cc = &dots[idx[j]]->src[cs[idx[j]]];
         col[j] = nir_const_value_for_float(nir_src_comp_as_float(cc->src, cc->swizzle[c]), bits);
      }
      nir_def *cv = nir_build_imm(b, m, bits, col);
      nir_def *xc = nir_replicate(b, nir_channel(b, x->src.ssa, x->swizzle[c]), m);
      acc = acc ? nir_ffma(b, cv, xc, acc) : nir_fmul(b, cv, xc);
   }
   if (wrap == nir_op_f2f32) acc = nir_f2f32(b, acc);
   else if (wrap == nir_op_f2f16) acc = nir_f2f16(b, acc);
   if (acc->bit_size != vec->def.bit_size) return false;
   nir_scalar comp[4];
   for (unsigned i = 0, j = 0; i < n; i++)
      comp[i] = dots[i] ? nir_get_scalar(acc, j++) : nir_get_scalar(vec->src[i].src.ssa, vec->src[i].swizzle[0]);
   nir_def_replace(&vec->def, nir_vec_scalars(b, comp, n));
   return true;
}

static bool lpz_dot_to_fma(nir_shader *nir) {
   bool progress = false;
   nir_foreach_function_impl(impl, nir) {
      nir_builder b = nir_builder_create(impl);
      bool p = false;
      nir_foreach_block(block, impl) {
         nir_foreach_instr_safe(instr, block) {
            if (instr->type != nir_instr_type_alu) continue;
            nir_alu_instr *alu = nir_instr_as_alu(instr);
            if (alu->op == nir_op_vec2 || alu->op == nir_op_vec3 || alu->op == nir_op_vec4)
               p |= lpz_dot_to_fma_instr(&b, alu);
         }
      }
      progress |= nir_progress(p, impl, nir_metadata_control_flow);
   }
   return progress;
}

/* prepara o NIR logo depois do spirv_to_nir (variaveis -> SSA, constantes dobradas) e aplica o passo */
static void lpz_dot_to_fma_run(nir_shader *nir) {
   NIR_PASS(_, nir, nir_lower_global_vars_to_local);
   NIR_PASS(_, nir, nir_lower_vars_to_ssa);
   NIR_PASS(_, nir, nir_opt_copy_prop);
   NIR_PASS(_, nir, nir_opt_constant_folding);
   NIR_PASS(_, nir, nir_opt_cse);
   NIR_PASS(_, nir, nir_opt_dce);
   NIR_PASS(_, nir, lpz_dot_to_fma);
   NIR_PASS(_, nir, nir_opt_dce);
}
#endif
