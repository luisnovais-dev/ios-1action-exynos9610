# GPU do troika: resultados no aparelho

O roteiro (`GPU.md`) está na branch `claude/friendly-nash-516397`.

## Teste 1, só leitura (`mali=1`), 2026-12-27 23:05: passou
Imagem `41aa58123e97a8e8fa72a6051123c59526d9978557dbf4ffa62a24c8b3599598` (2f7fb5e).
[Log](logs/2026-12-27-gpu-1-console.log).

- Domínio G3D **ligado** (configuração 0xf, status 0x3000f).
- PLL_G3D **enabled, stable, 260 MHz** (M 160, P 4, S 2); a G3D está na PLL.
- Os registradores da GPU não foram lidos. A tabela deste chip pede 581,25 mV em 260 MHz
  ([TABELA-DVFS.md](TABELA-DVFS.md)); a tensão deixada pelo bootloader ainda não foi medida (teste 2).

## Teste 2 (`mali=1 mali_acpm=1 acpm_soc=9610`), 23:10: passou
Imagem `d54e6369aa5e525e456aa6f249bc67e7169be0f13f2a18ea94468f9e587bf13e` (fe508d4).
[Log](logs/2026-12-27-gpu-2-console.log).

- O APM respondeu pelo ACPM, sem plugin `fvp`.
- **BUCK5 (vdd_g3d): CTRL 0x98, OUT 0x2d = 581 mV**, igual ao nível de 260 MHz da tabela deste chip.
- Condições do teste 3 (domínio ligado, PLL estável) atendidas. O teste 3 ainda não rodou.

## Teste 3 (`mali=4 mali_troika=1`), 23:22: passou
Imagem `ba894bab461bf13d358793462521c15d69f88a35e63e87f1511220db6840f7ff` (core/ igual ao de c1931f8; também com os
argumentos do defconfig e `tmu9610=3`). [Log](logs/2026-12-27-gpu-3-console.log).

- **GPU_ID 0x62210010** (arquitetura 6.2, r0p1): 3 núcleos de shader (0x7), 1 tiler, 1 L2.
- MMU_FEATURES 0x2830; espaços de endereço 0xff; slots de job 0x7.
- `came up to step 4 of 9`. Nada escrito na alimentação nem no clock. Máx. 40 °C.

## Testes 4 e 5 (`mali=9 mali_troika=1`), 23:34: **passaram**
Imagem `87fa148e68bd12892e43a4ed472b84f7b7100a35e4bfe49b453531c48102c28f` (kernel do teste 3).
[Log](logs/2026-12-27-gpu-9-console.log).

- Reset e L2, 3 shaders e tiler ligados.
- Trabalho em modo identidade e outro pelas tabelas de páginas da GPU: `the GPU ran it` nos dois.
- `came up to step 9 of 9`; HakiosMali iniciado. 0 jobs de programas (não há userspace que desenhe). Máx. 41,7 °C.
- Ainda não provado: desenhar de verdade (precisa do iOS). O clock continua em 260 MHz.
