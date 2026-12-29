# CPU no troika: clocks, núcleos, escalonador

Estado em 2026-12-28: **o `troika_cpu` rodou no aparelho** (resultados abaixo). Nada disso é padrão: sem o argumento,
os clocks continuam os do bootloader. A tabela "Como está hoje" é a situação sem ele.

## Como está hoje

| Item | Situação | Fonte |
|---|---|---|
| Clock dos A53 | 1053 MHz a 762,5 mV; a tabela do chip vai a 2054 | visto, [ENERGIA-RESULTADOS.md](ENERGIA-RESULTADOS.md), [TABELA-DVFS.md](TABELA-DVFS.md) |
| Clock dos A73 | 1456 MHz a 781,25 mV; a tabela vai a 2704 | idem |
| Quem muda o clock | ninguém: fica o do bootloader. `GET` do `fvp` devolve 0 kHz | visto, [FVP.md](FVP.md) |
| Núcleos | 7 de 8 (`cpus=7 bootcpu=4`): o núcleo 0 fica com o loader, que vigia travamentos | [SMP.md](SMP.md) |
| 8 núcleos | partiram com `hello`; iOS com 8 não iniciado; sem vigia | [SMP.md](SMP.md) |
| Entrada dos A53 | 28 s depois do kernel (`small_cores_after=`) | código; no log do iOS a entrada não aparece |
| Escalonador | cada A53 é "secundário" de um A73: recebe thread quando os rápidos estão ocupados, e ela volta à fila a cada reescalonamento | código (`ml_pair_slow_processors`), linhas `is a slower core` nos logs |
| Thread que desenha | roda nos dois tipos de núcleo (`on cpus 0x7f`); até cerca de 49 ms de CPU por quadro em cena pesada | visto, log `ios-dvfs455` da sessão da GPU |
| Gargalo da fluidez | CPU: o tempo de GPU caiu de 32 para 13 ms e os quadros/s quase não mudaram | visto, GPU-RESULTADOS.md (branch da GPU) |
| Ociosidade | só `wfi`; nenhum núcleo ou cluster é desligado (com a sessão de energia) | código |
| Temperatura | nada reduz o clock; devolve ao loader a 85 °C (nunca visto) | [TEMPERATURA.md](TEMPERATURA.md) |

Na numeração do kernel com 7 núcleos, `cpu0` a `cpu3` são os A73 e `cpu4` a `cpu6` os A53.

## `troika_cpu`

Código: `core/drivers/core/hakios.troika_cpu.c`.

| Argumento | Efeito |
|---|---|
| nada | nada |
| `troika_cpu=1` | **só mede**. A cada 5 s (`troika_cpu_ms=`): MHz de cada núcleo, medido nele (cadeia de somas, uma por ciclo), uso, as duas PLLs e o sensor mais quente |
| `troika_cpu=2 troika_pm_write=1` | também sobe os clusters: A73 a `troika_cpu_big=` (1768, padrão, ou 1898) e A53 a `troika_cpu_lit=` (1456, padrão, ou 1326) |
| `troika_cpu=3 troika_pm_write=1` | **escalada até o máximo**, descrita abaixo |
| `troika_cpu_sleep=1` (com `troika_cpu=2`) | **tela apagada**: A73 a 728 e A53 a 403 MHz |
| `troika_cpu_temp=` | a partir deste valor (75; no máximo 80) os dois voltam ao clock do boot; sobem de novo 8 °C abaixo, no mínimo 10 s depois |

Método: o do `cpu9610=` do A50 (mesmo SoC e PMIC), porque o `SET` pelo ACPM não muda nada sem o preparo do Linux. Primeiro
a tensão (a da fvmap para o clock, mais 12,5 mV, escrita no BUCK2/BUCK3 pelo ACPM e lida de volta), depois a PLL na
CMU. Para descer, o contrário. Sem temperatura lida, fica o clock do boot.

| Cluster | Clock | Tensão pedida | Aumento |
|---|---|---|---|
| A73 | 1768 MHz | 918,75 mV | +21 % |
| A73 | 1898 MHz | 962,5 mV | +30 % |
| A53 | 1456 MHz | 918,75 mV | +38 % |

A troca da PLL usa P=3 (o do bootloader) e precisa de `PLL_CON2 = 0x30000003` enquanto trava, como a da GPU: com o
`0x10000001` do boot a PLL nunca indica "estável" (visto, duas tentativas; o driver voltou sozinho ao boot).
`troika_cpu_step=N` escolhe o par de clocks do degrau N da escalada (2: 1898/1638; 5: 2314/1950).

## Escalada (`troika_cpu=3`)

Como o `mali_climb` da GPU. Um processo de cálculo por núcleo, que confere o próprio resultado, primeiro nos clocks
do boot e depois a cada `troika_cpu_step_s=` (30) segundos um degrau: A73/A53 em 1768/1456, 1898/1638, 2080/1742,
2184/1846, 2314/1950, 2496/2054, 2600/2054 e 2704/2054 MHz. Cada degrau registra o clock medido, o trabalho feito em
relação ao do boot e a temperatura. Resultado errado, tensão ou PLL que não pega, ou `troika_cpu_temp=` (no máximo
80): volta aos clocks do boot e termina. Se travar, a última linha `troika_cpu: climb:` diz o degrau.

No topo a tensão é a da tabela do chip (A73 1181,25 mV, A53 1293,75 mV), sem folga, porque o bloqueio de escritas não
passa do maior valor da tabela. O divisor do barramento de cada cluster sobe o bastante para ele não passar de
950 MHz; os valores do fabricante para isso não foram conferidos. São clocks acima dos que o Android costuma usar
neste SoC (conhecimento geral, não conferido neste aparelho).

Passar na escalada não basta para o uso diário: o clock ainda é fixo. Falta o clock por carga e a redução por
temperatura em degraus.

## Clock baixo com a tela apagada (`troika_cpu_sleep=1`)

A cada 100 ms o driver pergunta `hakios_panel_is_on()` (branch da sessão de sono, [SONO.md](SONO.md)). Com a tela
apagada os dois clusters vão a A73 728 e A53 403 MHz, os degraus baixos da tabela do chip; ao acender, voltam. **Só a
frequência muda**: a tensão fica a do boot, sem escrita no PMIC. Assim não há tensão abaixo da de fábrica, e um reinício
com a tela apagada não a herda. Baixar a tensão economizaria mais e fica para depois de medir.
`troika_cpu_big=0 troika_cpu_lit=0` mantém o clock do boot com a tela acesa. Quanto isso poupa de bateria não foi medido.

## Resultados no aparelho (2026-12-28)

Uma execução cada, só `fastboot boot`. MHz medido no próprio núcleo. Os logs filtrados (só as linhas `troika_cpu`,
`fps: cpu` e da temperatura) estão em [logs/](logs/), `2026-12-28-cpu-*`.

**Clock de hoje** ([medir](logs/2026-12-28-cpu-medir.log)): A73 1454 MHz, A53 1052 MHz, nos 7 núcleos.

**Carga total, 7 núcleos a 100%** ([carga](logs/2026-12-28-cpu-carga.log), [escalada](logs/2026-12-28-cpu-escalada7.log)),
30 s por degrau, resultado dos cálculos conferido:

| A73 / A53 | Trabalho (A73 / A53, sobre o boot) | Sensor mais quente | Resultado |
|---|---|---|---|
| 1768 / 1456 | 119% / 134% | 63 °C (67 °C em cerca de 75 s no teste de carga) | passou |
| 1898 / 1638 | 122% / 144% | 68 °C | passou |
| 2080 / 1742 | | 80 °C em 26 s | parado pelo limite, sem erro |

**Carga em 2 núcleos** (um A73 e um A53, `troika_cpu_cores=0x11`, [log](logs/2026-12-28-cpu-escalada2.log)):

| A73 / A53 | Trabalho | Sensor | Resultado |
|---|---|---|---|
| 1768 / 1456 | 121% / 138% | 49 °C | passou |
| 1898 / 1638 | 130% / 155% | 51 °C | passou |
| 2080 / 1742 | 142% / 165% | 54 °C | passou |
| 2184 / 1846 | 149% / 175% | 57 °C | passou |
| 2314 / 1950 | 158% / 185% | 62 °C | passou |
| 2496 / 2054 | 171% / 195% | 66 °C | passou |
| 2600 / 2054 | 178% / 195% | 71 °C | passou |
| 2704 / 2054 | | | **travou na troca** (corrupção de memória), reiniciou sozinho |

**iOS** (GPU com `mali_gov=1` até 338 MHz, o mesmo roteiro de toques pela USB; só segundos com movimento):

| A73 / A53 | CPU por quadro, thread de desenho (mediana) | Quadros desenhados/s (mediana) | Sensor mais quente | Log |
|---|---|---|---|---|
| 1456 / 1053 (hoje) | 27,9 ms | 20 | 58 °C | [log](logs/2026-12-28-cpu-ios-hoje.log) |
| 1898 / 1638 | 22,2 ms (-20%) | 20 | 71 °C | [log](logs/2026-12-28-cpu-ios-1898.log) |
| 2314 / 1950 | 22,8 ms | 22 | **88 °C**, voltou ao boot várias vezes | [log](logs/2026-12-28-cpu-ios-2314.log) |

As cenas não são idênticas entre boots (segundos com movimento: 133, 167, 128), então os números são indicativos.
Os quadros por segundo quase não mudaram: por que, não se sabe. Ninguém olhou a tela nestes testes.

**Tela apagada** (`troika_cpu_sleep=1`, `button lock` pela USB, [log](logs/2026-12-28-cpu-ios-sono.log)): os clusters
foram a 403 e 728 MHz medidos e voltaram a 1053 e 1456, duas vezes apagando e uma acendendo (a execução terminou com a
segunda). Com a tela apagada os núcleos ainda apareceram muito ocupados (38 a 100%): o motivo não se sabe, e a economia
de bateria não foi medida.

## Para o uso diário

| Clock | Situação |
|---|---|
| 1898 / 1638 | melhor candidato: passou com carga total por 30 s e no iOS, até 71 °C |
| 2080 a 2314 | só rajadas: esquenta demais com carga total, e no iOS a 2314 chegou a 88 °C |
| 2496 a 2600 | passou só com 2 núcleos por 30 s, sem folga de tensão |
| 2704 | não funciona |

**Problema de segurança visto:** a 2314 MHz o sensor passou dos 85 °C do `tmu_stop`, porque a temperatura é lida a cada
2 s (`tmu_poll=`) e a parada exige 3 leituras seguidas. Não usar acima de 1898 sem `tmu_poll=500` e redução em degraus.

Não provado: uso longo, jogo, consumo de bateria, aparelho na capa ou carregando.

## Clock por carga (`troika_cpu=4 troika_pm_write=1`)

A cada 100 ms cada cluster segue a carga do seu núcleo mais ocupado (sobe na hora; desce um degrau após meio segundo
de folga), sob um teto que segue o sensor mais quente: um degrau a menos a cada 300 ms a partir de 75 °C
(`troika_cpu_temp=`), no máximo 1898/1638 a partir de 80 e os clocks do boot a partir de 83. O `tmu_poll` passa a 100 ms
e a parada a 85 °C exige pelo menos 1,5 s de leituras. `troika_cpu_sleep=1` vale aqui também. Teto padrão: **2314/1950**
(`troika_cpu_big=`, `troika_cpu_lit=`).

A fvmap dá a mesma tensão (1181,25 mV) a 2314, 2496, 2600 e 2704 MHz: acima de 2314 o clock sobe sem a tensão subir.

| Teste | Teto | Resultado |
|---|---|---|
| Estresse, 7 núcleos a 100% por cerca de 7 min ([log](logs/2026-12-28-cpu-gov-estresse.log)) | 2600/2054 | sem erro; pico de 80 °C no início, depois 67 a 75 °C alternando entre 1456 e 1768 MHz |
| iOS ([log](logs/2026-12-28-cpu-gov-ios-2600-queda1.log)) | 2600/2054 | **o `launchd` morreu (SIGBUS)** 3 s após ligar; o aparelho reiniciou sozinho |
| iOS, mesma imagem ([log](logs/2026-12-28-cpu-gov-ios-2600-queda2.log)) | 2600/2054 | a mesma queda após cerca de 4 min, com os A73 quase sempre em 2496 e 2600 |
| iOS ([log](logs/2026-12-28-cpu-gov-ios-2314.log)) | 2314/1950, 300 µs para a tensão | sem queda; CPU por quadro 19,6 ms (hoje 27,9: -30%), 18 quadros/s, pico de 81 °C |

Uma execução de cada, de poucos minutos. No iOS os A53 quase não saíram de 1053 MHz: a carga fica nos A73. A escalada
com 2 núcleos passou em 2600 porque só fazia contas inteiras; não vale como prova para o sistema. Não se sabe se a
queda é só do clock acima de 2314 (a imagem que passou também mudou o tempo de espera da tensão).

### Por que os quadros por segundo não sobem

Os logs de 2026-12-28 apontam **dois limitantes ao mesmo tempo**, e não um: o tempo de GPU por quadro e o da thread de
desenho. A comparação abaixo é entre os segundos com pelo menos um quadro (`fps: cpu`), usando a mediana:

| Log | GPU por quadro | Thread de desenho |
|---|---|---|
| [CPU hoje](logs/2026-12-28-cpu-ios-hoje.log) | 30,4 ms | 27,4 ms |
| [CPU governador 2314](logs/2026-12-28-cpu-gov-ios-2314.log) | 30,3 ms | 20,3 ms |
| [GPU 338 MHz](logs/2026-12-28-ios-dvfs338-usb.log) | 32,1 ms | 31,3 ms |
| [GPU 1053 MHz](logs/2026-12-28-ios-dvfs1053-usb.log) | 13,6 ms | 33,0 ms |

Nos testes de CPU, a GPU ficou em `mali_gov=1` sem `mali_gov_max`, isto é, no teto padrão de 338 MHz: quando a thread de
desenho caiu, a GPU continuou levando cerca de 30 ms por quadro e virou o limitante. Nos testes de GPU, o
`mali_gov_max=1053` baixou a GPU para 13,6 ms, mas a CPU ficou nos clocks do boot (sem `troika_cpu=4`) e a thread de
desenho levou 33 ms. **Nenhum teste teve os dois rápidos ao mesmo tempo.** Os quadros/s das tabelas acima e de
[GPU-RESULTADOS.md](GPU-RESULTADOS.md) quase não mudaram nesses testes.

Hipótese, ainda **não testada no aparelho**: os quadros/s só sobem com o governador de CPU e o de GPU juntos, por
exemplo `troika_cpu=4 troika_pm_write=1 mali_gov=1 mali_gov_max=1053 mali_uv_most=950000`, com o mesmo roteiro de toques
e `fps_log=1`. Se mesmo assim não subirem, o limitante seguinte estará fora desses dois tempos (espera de troca, timer do
CoreAnimation ou outra thread).

## O que falta

- Uso longo do clock por carga (só minutos até aqui) e torná-lo padrão.
- Medir bateria e temperatura em uso longo a 1898 / 1638.
- Testar os governadores de CPU e GPU juntos (a hipótese acima) e ver se os quadros/s sobem; depois, prender a thread de
  desenho aos A73 e testar `fb_rt=1`. `fb_cpu=N` e `fb_rt=1` já existem no framebuffer (`MiniIOMobileFramebuffer.cpp`),
  mas nenhum dos dois foi testado no troika: `fb_cpu` prende a thread de swaps do `backboardd` ao CPU lógico N (no
  troika, 0 a 3 são os A73), e `fb_rt=1` a deixa em tempo real. Saber por que há carga com a tela apagada.
- 8º núcleo.
