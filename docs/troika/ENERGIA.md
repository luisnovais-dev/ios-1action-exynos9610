# Energia e clocks no troika

Clocks da CPU (medir e subir), escalonador e núcleos: [CPU.md](CPU.md).

Estado em 2026-12-27: **níveis 1 a 4 passaram no aparelho** ([ENERGIA-RESULTADOS.md](ENERGIA-RESULTADOS.md)); escritas não testadas. Código em `core/drivers/core/hakios.troika_pm.c`.
PMIC: S2MPU09 (`s2mpu09mfd` no device tree do aparelho, atrás do SPEEDY, que é do processador APM; fala-se com ele
por ACPM, `drivers/core/hakios.exynos_acpm.c`).

## Do device tree do aparelho (`live-fdt.dtb`, lido no computador)

| Item | Valor |
|---|---|
| Mailbox do APM (`acpm_ipc`) | 0x11900000 |
| SRAM do APM | 0x02039000, 0x15000 bytes; `initdata-base` 0x6F00 |
| `fvmap_offset` (`acpm`) | 0x6000 |
| Canais | PMIC 2; firmware 4; `acpm_dvfs` 5 (o código usa o 0 para DVFS, como no A50) |
| Domínios `cpufreq` | núcleos 0-3 (`cal-id` 0xb040002) e 4-7 (0xb040003) |
| BUCK2 `vdd_cpucl1`, BUCK3 `vdd_cpucl0` | 500000 a 1300000 uV |
| BUCK5 `vdd_g3d` | 500000 a 1200000 uV |

Não vêm do device tree, e sim do port do A50 (mesmo SoC e PMIC), a conferir no teste: os registradores de saída dos
bucks (0x1D, 0x1B, 0x21), o passo de 300 mV + 6,25 mV e os endereços das CMUs dos clusters.

## O que o boot-arg faz

| Argumento | Efeito |
|---|---|
| nada | nada: o driver não toca no hardware |
| `troika_pm=1` | **passivo**: tabela de canais do APM e tabela DVFS (frequências e tensões), lidas da SRAM. Nenhuma escrita |
| `troika_pm=2` | também lê registradores do PMIC (ID e saídas dos bucks). O pedido escreve na fila e no mailbox do APM (e esvazia respostas antigas); nenhum registrador do PMIC é escrito |
| `troika_pm=3` | também lê o `PLL_CON0` dos dois clusters na CMU |
| `troika_pm=4` | o nível 2, mais o plugin `fvp` copiado para a SRAM e anexado, e os três `GET` de DVFS ([FVP.md](FVP.md)). Sem leitura da CMU |
| `troika_pm=5` | **olhar o CP** (etapa 1 de [MODEM.md](MODEM.md)): lê PMU (`0x11860000`) e mailbox (`0x11920000`); nada escrito, sem SMC, sem `AP2CP_CFG`, sem memória do CP |
| `troika_pm=6` | **primeira página do CP** (etapa 1b de [MODEM.md](MODEM.md)): lê `TOC` em `0xF0000000` e `MEM` em `+0x2A0`, só leitura |
| `troika_pm=7` | **TOC da partição `modem`** (etapa 2a de [MODEM.md](MODEM.md)): lê 4 KiB pelo UFS e mostra TOC/`MEM`; precisa de `ufs_native=4` e `ufs_native_ref_fnv`, só leitura |
| `troika_pm=8` | **páginas da memória do CP** (etapa 1c de [MODEM.md](MODEM.md)): lê TOC/BOOT/MAIN/NV/VSS e mostra primeiras palavras e contagem não-zero, só leitura |
| `troika_pm=9` | **carga e verificação do CP** (etapa 2 de [MODEM.md](MODEM.md)): copia BOOT/MAIN/VSS do `modem_b`, zera NV, liga o domínio e pede o check ao mundo seguro; não inicia o CP; precisa de `ufs_native=4` e `ufs_native_ref_fnv` com `0x`; visto no aparelho: check aceito |
| `troika_pm=10` | **etapa 2 + início do CP** (etapa 3 de [MODEM.md](MODEM.md)): limpa mailbox/estado AP e zera o mapa IPC (magic 0), escreve `AP2CP_CFG=1`, espera `PHONE_START` (`0xC8`) e responde `INIT_END` (`0xC2`); visto no aparelho: CP em `status=1`, ainda sem `PHONE_START`; correção do magic (`0xBDBD` era modo download) pendente de reteste |
| `troika_pm_write=1` | desligado por padrão. Só destrava pedidos de **outros** drivers, dentro dos limites abaixo |

### Escritas

Todo pedido ACPM passa por `hakios_troika_pm_check`. Sem `troika_pm_write=1`, só passam leituras do PMIC e o STOP
antes de desligar. Com ele, passam também:

- tensão de BUCK2, 3 ou 5, se estiver **ao mesmo tempo** na faixa do device tree e entre a menor e a maior tensão da
  tabela DVFS daquele domínio, lida do aparelho;
- frequência DVFS, se for exatamente uma linha da tabela do domínio.

Sem ele passam ainda o `attach` do plugin `fvp` (só com `troika_pm=4`) e o `GET` de DVFS com o plugin já anexado.
Todo o resto é recusado (`troika_pm: refused: ...`): LDOs, outros registradores, `GET` antes do plugin e outros
plugins. No A50, um `GET` antes do `fvp` deixou o APM sem responder. No troika, os argumentos do A50 (`acpm9610`,
`cpu9610`, `cpufreq_*`) não têm efeito. O bloqueio não cobre quem escreve direto na CMU (o driver da Mali, por
exemplo).

## Primeiro teste: `troika_pm=1`

Imagem preparada em 2026-12-27 (fora do git: leva o ramdisk e o device tree do aparelho), ainda não rodada:
`core/xnu-troika-pm1.img` no worktree `epic-diffie-8d5c42`, SHA-256
`590d941bbbf09dcb35d016e286537ea3dbee74d06dd4163f08fc0945425c8417`; volta ao loader em 120 s.

    fastboot boot core/xnu-troika-pm1.img

Antes, no computador: `core/tools/troika-pm-test.sh` testa o bloqueio de escritas e o que cada nível lê (passou).

Aparelho frio, teste curto, na mão. `tmu9610=3` já vem na configuração.

Para refazer a imagem:

    cd core
    make loader-open hello
    make troika_defconfig && LC_ALL=C make kernel
    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika-pm1.img tmu9610=3 tmu_log=5 troika_pm=1

Os argumentos dados ao `mkimage.sh` entram por cima dos do defconfig, pelo nome (desde o commit 9729f3c). Confira a linha
`mkimage.sh: boot-args:`. Depois, ler o log pelo TWRP ([BOOT.md](BOOT.md)) e filtrar:

    grep -E "troika_pm|acpm:|a50_tmu"

| Esperado | Significado |
|---|---|
| `troika_pm: level 1` | o driver rodou |
| `acpm: firmware "..." built "..."; N channels` | a tabela do APM está onde o device tree diz |
| `troika_pm: cpucl0 ... level N: kHz, uV` (idem `cpucl1`, `g3d`) | tabelas do próprio aparelho |
| `troika_pm: done` | terminou |

| Se | Então |
|---|---|
| `no firmware's table` | o endereço ou a versão do firmware difere; o dump que vem junto é o que anotar |
| `fvmap: ... not a table` | o mapa não está em `base + 0x6000`; anotar as linhas de `plugin` |
| o log para depois de `level 1` | o acesso à SRAM travou; não repetir, anotar |

Só depois de o nível 1 dar certo: `troika_pm=2`, e em outra execução `troika_pm=3`. No nível 2, a tensão decodificada
de cada buck deve cair dentro da tabela do domínio; se não cair, o registrador ou o passo do A50 não vale aqui. O nível
3 lê a CMU do cluster A73, que com os A73 desligados pode estar sem energia: rodar com eles ligados (8 núcleos já
funcionam, [PRIMEIRO-BOOT.md](PRIMEIRO-BOOT.md)). A linha `reading CMU` sai antes do acesso, para identificar um
travamento.

## Depois

Subir clocks só com as três leituras conferidas e a temperatura acompanhando a carga ([TEMPERATURA.md](TEMPERATURA.md)).
Com `troika_cpu=4` a CPU reduz o clock pela temperatura ([CPU.md](CPU.md)); sem ele, só há o desligamento por software a 85 °C ([TEMPERATURA.md](TEMPERATURA.md)).
