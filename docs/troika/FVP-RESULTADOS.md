# Plugin `fvp` no aparelho (2026-12-27, 23:15 e 23:18)

Roteiro: `FVP.md`, branch `claude/optimistic-haibt-f89b9c` (565dfbc). Imagens (não publicar: levam o plugin da
Samsung), só pela RAM, `cpus=2 bootcpu=2`.

## Passo 1, só leitura (`acpm9610=1`, `a383e5ce…`): limpo
Canais do PMIC e do DVFS utilizáveis, fvmap lida, `pid 1 exited`, máx. 40 °C. [Log](logs/2026-12-27-fvp-1-console.log).

## Passo 2, carregar e anexar (`acpm9610=6`, `3d1a8ff0…`): anexou, sem travar
[Log](logs/2026-12-27-fvp-2-console.log).

- PMIC: BUCK2 (A73) 781250 uV, BUCK3 (A53) 762500 uV, BUCK5 (GPU) 581250 uV.
- 5120 bytes copiados para a SRAM +0x9000, 0 palavras diferentes; `attach` no canal 4 respondeu 0 e o descritor
  ficou `attached 1`.
- O DVFS **responde** (`result 0`), mas `GET` de cpucl0, cpucl1 e g3d devolve **0 kHz**, antes e depois. A leitura
  de frequência ainda não serve. Causa não investigada.
- Nada de frequência, tensão ou armazenamento foi alterado.

No kernel atual do `main` esses argumentos do A50 não têm efeito: o mesmo teste é `troika_pm=4` ([FVP.md](FVP.md)).
