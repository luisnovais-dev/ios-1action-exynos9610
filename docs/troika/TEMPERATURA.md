# Temperatura no troika

Estado em 2026-12-28: **a leitura funciona no aparelho com 2, 4, 7 e 8 núcleos**; sob carga de cerca de 90 s chegou a
56 °C ([SMP-RESULTADOS.md](SMP-RESULTADOS.md)). Os testes abaixo são em repouso. Depois deles o driver mudou: o sensor 1
já foi lido no aparelho ([log](logs/2026-12-27-gpu-9-console.log)); a parada a 85 °C nunca foi exercitada.

## Confirmado no aparelho

| Log | Núcleos | Sensores 0 e 2 |
|---|---|---|
| [tmu](logs/2026-12-27-tmu-console.log) | 2 (`bootcpu=2`) | 35,0 a 37,7 °C |
| [nucleos-4](logs/2026-12-27-nucleos-4-console.log) | 4 (`bootcpu=4`, A73) | 39,7 a 42,0 °C |
| [nucleos-7](logs/2026-12-27-nucleos-7-console.log) | 7 (`bootcpu=4`) | 40,0 a 43,0 °C |
| [nucleos-8](logs/2026-12-27-nucleos-8-console.log) | 8 (`bootcpu=0`) | 40,0 a 42,7 °C |

As execuções não partiram da mesma temperatura: a tabela **não** mede o custo de cada núcleo. A primeira partiu com a
bateria a 25,4 °C (imagem `9eed174df765a6055bf25821d1f09f7ae155ea1b781884cf853091fade7fbba2`).

Nos quatro logs:
- TMU já ligado pelo firmware: `CONTROL 0x9403`, two-point, **`hardware trip ARMED`** (bit 12, modo 4).
- Limites lidos: sensor 0 114/114 °C, sensor 1 124/114, sensor 2 125/115 (RISE7/RISE6, pelo mapa do 9810).
- `kern.hakios.thermal_max_mc` chega ao espaço de usuário.
- Sensores 3 a 7: sem leitura. A resolução é de cerca de 1 °C por código.
- Nenhuma parada por temperatura.

## Sensor 1: o -242,5 era erro do driver

`hakios.a50_tmu.c` lia o sensor 1 nos bits [24:16] do registrador 0x40. Os campos têm 9 bits e o do sensor 1 fica em
[17:9] (`tmu_temp_shift()` em `hakios.exynos_tmu.h`, do S9, mesmo bloco da Samsung). Lendo no deslocamento 16
sobram os 2 bits altos do campo: com código 2 a conta dá exatamente -242,5. Corrigido; vale também para o A50, onde
só 0 e 2 apareciam. **Não testado.** Esperado no próximo boot: `1=` com valor próximo dos outros dois.

## Qual sensor é o quê

Inferido do device tree do aparelho (nós `samsung,exynos9610-tmu`, propriedade `sensors` lida como máscara).
**Não medido.**

| Zona | `sensors` | Sensor | Limites do Android (°C): controle / `hot` |
|---|---|---|---|
| G3D (GPU) | 0x1 | 0 | 88 / 115 |
| LITTLE (A53) | 0x2 | 1 | 76 (primeiro alerta) / 115 |
| ISP (câmera) | 0x2 | 1 | 76 (primeiro alerta) / 115 |
| BIG (A73) | 0x4 | 2 | 83 / 115 |

Consequência se o mapa estiver certo: até a correção, **os A53 não eram vigiados** por software (o trip de hardware
continuava armado). A parada usa o maior dos sensores, então não depende do mapa.

## Proteção térmica

| Camada | Estado |
|---|---|
| Software: 3 leituras seguidas (2 s cada) no limite ou acima devolvem ao loader | troika em **85 °C** no SoC (`tmu_stop=85`) e **60 °C** na bateria (`tmu_batt_stop=60`; aviso aos 45 °C); o código da bateria é novo e **o teste no aparelho aguarda autorização**; nunca visto disparar |
| Redução de clock | GPU com `mali_gov=1` (`mali_gov_temp`, 75 °C); CPU com `troika_cpu=4` (teto desce a partir de 75 °C, [CPU.md](CPU.md#clock-por-carga-troika_cpu4-troika_pm_write1)) |
| Hardware: trip do TMU | **armado** pelo firmware; limiar exato e efeito não testados |
| Fim por tempo (`loader_return_after=120`) | ativo nos testes |

Limitações da parada por software:
- morre junto com o kernel; travado, resta o hardware (114 °C ou mais);
- se todas as leituras falharem no meio da execução, não dispara;
- a parada do `a50_tmu` salva o `/var` e recolhe GPU, Wi-Fi e DSP antes de voltar ao loader (como o `exynos_tmu` e o `thermal.c` já faziam);
- a temperatura da bateria é lida a cada 5 s pelo `s2mu106` e vista pelo `a50_tmu` a cada 2 s; o vigia é uma thread e **não roda com o aparelho dormindo**;
- a parada aos 60 °C encerra o iOS, mas **não desliga a carga** (o carregador continua como estava).

O `mkimage.sh` do troika acrescenta `tmu9610=3 tmu_stop=85` mesmo quando recebe argumentos à mão; um valor dado
explicitamente é mantido.

## Próximo teste (sem carga)

A parte do sensor 1 já passou (topo da página).

    cd core
    make troika_defconfig && LC_ALL=C make kernel
    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika.img
    fastboot boot xnu-troika.img

A linha `mkimage.sh: boot-args:` deve conter `tmu9610=3 tmu_log=5 tmu_stop=85`. No log
(`grep -E "a50_tmu|thermal_"`), o esperado é `0=`, `1=` e `2=` entre 30 e 50 °C. Se `1=` vier absurdo ou a parada
disparar com o aparelho frio, anote a linha e volte ao kernel anterior.

Passa se: `1=` fica a poucos graus de `0=` e `2=`, `thermal_max_mc` acompanha o maior dos três e a execução vai até o
fim sem `TOO HOT`. Aparelho frio, na mão, bateria carregada.

## Teste sob carga por cluster (plano)

O `hello_burn=N` ([SMP.md](SMP.md)) gera carga, mas não escolhe o cluster. Para o mapa de sensores é preciso: ocupar um número escolhido de núcleos por um
tempo limitado e permitir escolher o cluster (A53 ou A73). Sem isso não se pode confirmar o mapa acima.

1. Antes: o próximo teste acima mostra os três sensores.
2. Aparelho frio, fora da capa, sem carregador, na mão; `loader_return_after=60`; `tmu_poll=500 tmu_log=1
   tmu_stop=75` (parada em cerca de 1,5 s).
3. Um núcleo A53 por 30 s; depois um A73; depois 2, 4 e 8, um boot por passo. Só avance se o passo anterior ficou
   abaixo de 65 °C.
4. O sensor que mais sobe em cada caso identifica o cluster.
5. Segurar o power se a tela congelar ou o aparelho esquentar ao toque.

## Redução de clock

A GPU ([resultados](GPU-RESULTADOS.md)) e a CPU, com `troika_cpu=4` ([CPU.md](CPU.md)), reduzem o clock pela
temperatura; sem esses argumentos não há redução, só a parada a 85 °C. Uso longo não foi medido. A temperatura da
bateria é lida pelo termistor do ADC ([CARGA.md](CARGA.md#temperatura-da-bateria),
[BATERIA.md](BATERIA.md#a-temperatura-da-célula-termistor)) e vigiada pelo `a50_tmu` (aviso 45 °C, parada 60 °C);
esse vigia e a parada ainda não foram vistos no aparelho.

## Por que o primeiro boot mostrava -273000

1. `troika.config` deixava o driver fora (`# CONFIG_HAKIOS_A50_TMU is not set`).
2. Faltava o argumento `tmu9610=N`, sem o qual o driver não faz nada.
3. O driver não se registrava em `hakios.thermal_provider.c`, de onde vem o `kern.hakios.thermal_max_mc` que o `hello`
   imprime.

## Se a temperatura sumir

| Última mensagem `a50_tmu` | Causa | Próximo passo |
|---|---|---|
| nenhuma | imagem sem o argumento ou kernel antigo | refazer `troika_defconfig` e o kernel |
| `the gate is forced shut` | relógio do bloco fechado | abrir em `CMU_PERI + 0x2024` (escrita, não implementada) |
| `the block is not running` | TMU não ligado pelo firmware | iniciar por ACPM (`acpm_tmu`, canal 7) ou direto, como o S9 |
| `NO sensor reads` | códigos zerados | anotar `CONTROL` e `STATUS` |
