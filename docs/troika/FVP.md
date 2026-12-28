# Plugin `fvp` do ACPM no troika

Estado em 2026-12-27: **preparado no computador; nada disto foi testado no aparelho.**

O `fvp` é o intermediário do canal DVFS do APM (o processador de energia). O Linux o carrega no boot; o bootloader
não. Sem ele, perguntar uma frequência trava o APM até o reboot (visto no A50). O binário é da Samsung: sai do
**seu** boot de fábrica e não vai para o git.

- O `boot_stock.img` do troika tem os mesmos 5120 bytes do A50 (SHA-256 conferido por `tools/a50-fvp.py`).
- O device tree do troika tem os mesmos endereços do A50: mailbox `0x11900000`, SRAM `0x02039000` + `0x15000`,
  initdata `+0x6F00`.
- O driver (`core/drivers/core/hakios.exynos_acpm.c`) já está no kernel do troika; sem `acpm_soc=9610` não faz nada
  neste aparelho.

## Preparar

    cd core
    python3 tools/a50-fvp.py /caminho/troika/boot/boot_stock.img
    git update-index --skip-worktree drivers/core/hakios.exynos9610_fvp.h
    make troika_defconfig && LC_ALL=C make kernel

`git status` não deve mostrar o header. Para voltar ao placeholder:
`git update-index --no-skip-worktree drivers/core/hakios.exynos9610_fvp.h && git checkout drivers/core/hakios.exynos9610_fvp.h`.

## Testar, em dois passos

Só pela RAM (`fastboot boot`), aparelho frio. Dar argumentos ao `mkimage.sh` substitui os do `.config`, por isso
a linha inteira:

Dois núcleos (já testados no aparelho, [PRIMEIRO-BOOT.md](PRIMEIRO-BOOT.md)) para o loader ficar no núcleo 0
vigiando: se o kernel travar, ele mostra o log (`THE KERNEL HUNG`). Um APM morto não trava o kernel por si só.

**1. Só leitura** (nenhum pedido ao APM):

    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika-acpm1.img \
        cpus=2 bootcpu=2 psci_low=0xDA400000 tmu9610=3 tmu_log=5 exynos_keys=2 acpm_soc=9610 acpm9610=1

Ler o log pelo TWRP ([BOOT.md](BOOT.md)), `grep acpm`. Esperado: `acpm: firmware "..." built "..."`, as linhas
`acpm: channel N`, `the PMIC's channel usable, DVFS's usable` e os níveis `acpm: fvmap: ...`. Se aparecer
`no firmware's table` ou `not used`, **parar** e guardar o log.

**2. Carregar e anexar o plugin**, só depois do passo 1 limpo:

    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika-fvp.img \
        cpus=2 bootcpu=2 psci_low=0xDA400000 tmu9610=3 tmu_log=5 exynos_keys=2 acpm_soc=9610 acpm9610=6

Este passo escreve: copia o plugin para a SRAM do APM, manda o `attach` e toca a campainha do mailbox. Não grava
nada no armazenamento, e não muda frequência nem tensão.

| No log (`grep -E "acpm"`) | Significado |
|---|---|
| `acpm: 9610: BUCK2 ... uV` (e BUCK3, BUCK5) | o PMIC responde |
| `acpm: plugin N: id 2, base 0x9000, ... attached 0` | o lugar do `fvp` é o esperado |
| `acpm: fvp: 5120 bytes copied to SRAM +0x9000, 0 words differ` | cópia conferida |
| `acpm: fvp: attach ... : 0, ... attached 1` | **objetivo** |
| `acpm: 9610: GET cpucl0 ... (result 0)` (e cpucl1, g3d) | o DVFS responde |
| `fvp: no plugin built in` | o header ainda é o placeholder, ou o kernel é antigo |
| `fvp not attached: channel 0 is not asked` | o plugin não foi anexado; a linha anterior diz por quê |

Se travar, segure o power. A SRAM do APM se perde no reinício.

**Não usar** `acpm9610=2` a `5` (perguntam o DVFS antes do plugin) nem `7` ou `cpu9610=` (sobem os clocks): subir
clocks fica para depois de ver a [temperatura](TEMPERATURA.md) acompanhar a carga.

## Testado no computador

- `python3 core/tools/a50-fvp-test.py` (dados inventados; confere também que o header do repositório é o placeholder).
- `tools/a50-fvp.py` no `boot_stock.img` do troika: encontrou e conferiu o plugin.
- Kernel inteiro compilado e ligado com o plugin (`make troika_defconfig`, `make kernel JOBS=2`; o kernel contém os
  5120 bytes conferidos) e as duas imagens dos passos 1 e 2 geradas.
