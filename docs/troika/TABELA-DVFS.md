# Tabela de clock e tensão deste aparelho (ACPM fvmap)

Lida em 2026-12-27 com `acpm_soc=9610 acpm9610=1` (passivo: nenhum pedido ao APM). Imagem
`8fc3f9a7747ede49b28b9d8296bd2ef8f08b492cbac9e4dd6daa45501f5a9cd9`, kernel do 2f7fb5e
(`claude/friendly-nash-516397`). [Log](logs/2026-12-27-tabela-dvfs-console.log).

Os valores são **deste chip**. Não mostram a tensão em que o bootloader deixou a GPU (teste 2 da GPU) e não autorizam
subir clocks. O driver da GPU só escreve tensão no troika com `mali_climb` e `mali_gov=1` ([GPU.md](GPU.md#subir-o-clock-mali_climb)).

## cpucl0 (A53)

| Nível | MHz | mV |
|---|---|---|
| 0 | 2054 | 1293.75 |
| 1 | 1950 | 1225 |
| 2 | 1846 | 1118.75 |
| 3 | 1742 | 1056.25 |
| 4 | 1638 | 1000 |
| 5 | 1534 | 943.75 |
| 6 | 1456 | 906.25 |
| 7 | 1326 | 850 |
| 8 | 1222 | 818.75 |
| 9 | 1118 | 781.25 |
| 10 | 1053 | 762.5 |
| 11 | 910 | 718.75 |
| 12 | 806 | 687.5 |
| 13 | 702 | 656.25 |
| 14 | 598 | 631.25 |
| 15 | 403 | 581.25 |

## cpucl1 (A73)

| Nível | MHz | mV |
|---|---|---|
| 0 | 2704 | 1181.25 |
| 1 | 2600 | 1181.25 |
| 2 | 2496 | 1181.25 |
| 3 | 2314 | 1181.25 |
| 4 | 2210 | 1137.5 |
| 5 | 2184 | 1093.75 |
| 6 | 2080 | 1050 |
| 7 | 1976 | 993.75 |
| 8 | 1898 | 950 |
| 9 | 1768 | 906.25 |
| 10 | 1664 | 862.5 |
| 11 | 1508 | 800 |
| 12 | 1456 | 781.25 |
| 13 | 1352 | 750 |
| 14 | 1248 | 718.75 |
| 15 | 1144 | 700 |
| 16 | 1040 | 681.25 |
| 17 | 936 | 662.5 |
| 18 | 832 | 643.75 |
| 19 | 728 | 618.75 |

## g3d (Mali-G72)

| Nível | MHz | mV |
|---|---|---|
| 0 | 1053 | 950 |
| 1 | 949 | 856.25 |
| 2 | 839 | 781.25 |
| 3 | 764 | 743.75 |
| 4 | 683 | 700 |
| 5 | 572 | 656.25 |
| 6 | 546 | 650 |
| 7 | 455 | 612.5 |
| 8 | 385 | 587.5 |
| 9 | 338 | 581.25 |
| 10 | 260 | 581.25 |
