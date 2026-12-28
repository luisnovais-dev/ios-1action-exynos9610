# Plugin `fvp` do ACPM no troika

Estado em 2026-12-27: **no aparelho o `fvp` anexa, mas `GET` devolve 0 kHz** ([FVP-RESULTADOS.md](FVP-RESULTADOS.md),
[ENERGIA-RESULTADOS.md](ENERGIA-RESULTADOS.md)). O roteiro abaixo é o de antes dos testes.

O `fvp` é o intermediário do canal DVFS do APM (o processador de energia). O Linux o carrega no boot; o bootloader
não. Sem ele, perguntar uma frequência trava o APM até o reboot (visto no A50). O binário é da Samsung: sai do
**seu** boot de fábrica e não vai para o git.

- O `boot_stock.img` do troika tem os mesmos 5120 bytes do A50 (SHA-256 conferido por `tools/a50-fvp.py`).
- O device tree do troika tem os mesmos endereços do A50: mailbox `0x11900000`, SRAM `0x02039000` + `0x15000`,
  initdata `+0x6F00`.
- No troika quem manda no ACPM é o `troika_pm` ([ENERGIA.md](ENERGIA.md)): os argumentos `acpm9610=` e `acpm_soc=` do
  A50 **não fazem nada** aqui. O `fvp` é o nível `troika_pm=4`.

## Preparar

    cd core
    python3 tools/a50-fvp.py /caminho/troika/boot/boot_stock.img
    git update-index --skip-worktree drivers/core/hakios.exynos9610_fvp.h
    make loader-open hello
    make troika_defconfig && LC_ALL=C make kernel

`git status` não deve mostrar o header. Para voltar ao placeholder:
`git update-index --no-skip-worktree drivers/core/hakios.exynos9610_fvp.h && git checkout drivers/core/hakios.exynos9610_fvp.h`.

## Testar, em três passos

Só pela RAM (`fastboot boot`), aparelho frio, na mão. Cada passo só depois do anterior limpo. O `mkimage.sh` junta o
argumento dado aos da configuração; confira a linha `mkimage.sh: boot-args:`. Dois núcleos deixam o loader vigiando.

    for n in 1 2 4; do
        devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika-pm$n.img \
            cpus=2 bootcpu=2 psci_low=0xDA400000 troika_pm=$n
    done

| Passo | Imagem | O que faz |
|---|---|---|
| 1 | `xnu-troika-pm1.img` | só lê a SRAM do APM; nenhum pedido ([ENERGIA.md](ENERGIA.md), "Primeiro teste") |
| 2 | `xnu-troika-pm2.img` | lê registradores do PMIC por ACPM |
| 3 | `xnu-troika-pm4.img` | o do passo 2, mais: copia o `fvp` para a SRAM, manda o `attach` e pergunta as três frequências |

Ler o log pelo TWRP ([BOOT.md](BOOT.md)) e filtrar `grep -E "troika_pm|acpm"`. No passo 3:

| No log | Significado |
|---|---|
| `troika_pm: level 4 (fvp attach; no rate or voltage set)` | o nível certo rodou |
| `acpm: plugin N: id 2, base 0x9000, ... attached 0` | o lugar do `fvp` é o esperado |
| `acpm: fvp: 5120 bytes copied to SRAM +0x9000, 0 words differ` | cópia conferida |
| `acpm: fvp: attach ... : 0, ... attached 1` | **objetivo** |
| `acpm: fvp: GET cpucl0 ... kHz (0; ...)` (e cpucl1, g3d) | o DVFS responde |
| `fvp: no plugin built in` | o header ainda é o placeholder, ou o kernel é antigo |
| `troika_pm: refused: ...` | o bloqueio recusou um pedido; anotar a linha |

Se travar, segure o power. A SRAM do APM se perde no reinício.

O passo 3 escreve na SRAM, na fila e no mailbox do APM. Não grava no armazenamento e não muda frequência nem tensão:
o bloqueio libera só o `attach` (nível 4) e o `GET` com o plugin anexado; escritas continuam exigindo
`troika_pm_write=1`, que **não** se usa aqui. Subir clocks fica para depois de ver a [temperatura](TEMPERATURA.md)
acompanhar a carga.

## O que já se sabe do aparelho

Com as imagens antigas (`acpm9610=1/6`, antes do `troika_pm`), o plugin foi copiado e anexado sem travar
([FVP-RESULTADOS.md](FVP-RESULTADOS.md)). O `GET` do DVFS respondeu com **0 kHz** nos três domínios. Hipótese, não
confirmada: o plugin só devolve uma frequência que alguém já pediu a ele (no A50, um `SET` sem o preparo do Linux
também não muda nada). Então o `GET` não serve para ler a frequência atual; para isso, ler o PLL na CMU
(`troika_pm=3`, [ENERGIA.md](ENERGIA.md)). Com `troika_pm=4` o resultado no aparelho foi o mesmo: anexou e o `GET`
devolveu 0 kHz; com `troika_pm=3` o PLL deu A53 1053 MHz e A73 1456 MHz ([ENERGIA-RESULTADOS.md](ENERGIA-RESULTADOS.md)).

## Testado no computador

- Kernel do `main` compilado com o nível 4 e as três imagens geradas.

- `core/tools/troika-pm-test.sh`: o bloqueio (attach só no nível 4, `GET` só com o plugin, escritas como antes) e o que
  cada nível lê.
- `core/tools/a50-fvp-test.py` (dados inventados; confere também que o header do repositório é o placeholder).
- `tools/a50-fvp.py` no `boot_stock.img` do troika: encontrou e conferiu o plugin.
