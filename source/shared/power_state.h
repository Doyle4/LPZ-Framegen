/* (0070) modo de repouso chegando: as flags de evento do sistema SceSystemStateMgrInfo / SceSystemStateMgrStatus dizem
 * quando o PS5 comeca a suspender. Mecanismo e mascara do PR #95 (melon0918, github.com/Lilpez/LPZ-Framegen/pull/95):
 * "trabalhando" = estado 1000 e nenhum dos bits 0x200000|0x400|0x200|0x100 no status. Testado por ele num Slim FW 12.00.
 * Diferenca nossa: FALHA ABERTO. Se as flags nao abrem ou nao leem (outro firmware), lpz_power_ok() responde 1 (como antes
 * do 0070) e o LPZ segue igual; o log diz uma vez o que abriu. */
#ifndef LPZ_POWER_STATE_H
#define LPZ_POWER_STATE_H
#include <stdint.h>
#include <stdio.h>
typedef intptr_t lpz_ef_t;
int sceKernelOpenEventFlag(lpz_ef_t *ef, const char *name);
int sceKernelPollEventFlag(lpz_ef_t ef, uint64_t bits, unsigned mode, uint64_t *result);
int sceKernelCloseEventFlag(lpz_ef_t ef);

static lpz_ef_t g_pw_ef[2]; static int g_pw_open;   /* 3 = as duas abriram */
static void lpz_power_open(FILE *log) {
  static const char *const names[2] = {"SceSystemStateMgrInfo", "SceSystemStateMgrStatus"};
  int rc[2];
  for (int i = 0; i < 2; i++) { rc[i] = sceKernelOpenEventFlag(&g_pw_ef[i], names[i]); if (!rc[i]) g_pw_open |= 1 << i; }
  if (log) fprintf(log, "repouso: flags do sistema info=%#x status=%#x (%s)\n", (unsigned)rc[0], (unsigned)rc[1],
                   g_pw_open == 3 ? "o LPZ se desliga antes de o PS5 suspender" : "nao abriram: segue como antes");
}
/* 1 = trabalhando (ou nao sabe), 0 = suspensao comecando/em curso */
static int lpz_power_ok(void) {
  if (g_pw_open != 3) return 1;
  uint64_t v[2] = {0, 0};
  for (int i = 0; i < 2; i++) {
    int rc = sceKernelPollEventFlag(g_pw_ef[i], UINT64_MAX, 2u, &v[i]);
    if (rc && !(i == 1 && (uint32_t)rc == 0x80020010u)) return 1;   /* status sem bit nenhum = EBUSY = 0; outro erro: nao sabe */
    if (rc) v[i] = 0;
  }
  /* (0071) rastro do test4 no FW 13.60: o status liga 0x40000 e depois 0x80000 cerca de 130 ms ANTES de o PS5 congelar o jogo;
   * 0x200000 (a mascara do PR #95) so aparece 20 ms DEPOIS do congelamento, tarde demais. Os dois primeiros entram na mascara */
  return (uint16_t)v[0] == 1000 && !(v[1] & (UINT64_C(0x200000) | UINT64_C(0x80000) | UINT64_C(0x40000) | UINT64_C(0x400) | UINT64_C(0x200) | UINT64_C(0x100)));
}
#endif
