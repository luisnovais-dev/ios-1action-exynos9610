# Controle de carga (estudo)

**Nada disto está implementado e nenhum registrador de carregador é escrito.** Escrever exige o OK do usuário, com os
limites ditos antes. A detecção do cabo (só leitura) está em [BATERIA.md](BATERIA.md#o-cabo).

Fontes: `s2mu106_charger.c`, `s2mcs02_charger.c`, `s2mu00x_battery.c` e os device trees `exynos9610*battery_data.dtsi`
do kernel da Motorola ([vizPilot](https://github.com/vizPilot/kernel_motorola_exynos9610), `twelve`), lidos e não
copiados. **Os valores são os da árvore publicada; falta conferir com o device tree do próprio aparelho.**

## Situação (28/12)

**Visto no aparelho** (um boot pela RAM, cabo num computador, imagem SHA-256
`e645656b0f4e537cbee5afc23657c44353f10780cfbff36c1378bde7d8417c6d`,
[log](logs/2026-12-28-cabo-carregador.log)):

| O que | Valor | Leitura |
|---|---|---|
| cabo | 0x0E=0x05, MUIC 0x4E=0x03 | conectado, fonte boa |
| estado | 0x0E bits 7:5 = 0, 0x0F=0x02 | não carrega; fim de carga (o driver diz `full`) |
| bateria | 86,46%, 4198 mV, -9 mA | nível cru do medidor |
| tensão final (0x1D=0x3C) | 4200 mV | abaixo dos 4400 mV da árvore da Motorola |
| limite de entrada (0x19=0x2E) | 1200 mA | acima dos 500 mA que a Motorola usa em porta de computador |
| carga rápida (0x1F=0x17) | 1200 mA | se o campo for o byte inteiro (não conferido) |
| S2MCS02 | não respondeu em 0x07 | motivo desconhecido |

**Só compila ou não testado:** o ícone de carga no iOS (a captura de tela foi feita ainda no logo), puxar e recolocar o
cabo, carregador de parede.

O despejo somente leitura dos registradores dos dois carregadores sai no início do boot e de novo quando o cabo
entra ou sai, com os campos de limite de entrada, tensão final, carga rápida e fim de carga decodificados no log,
e o S2MCS02 é perguntado registrador a registrador, sem parar no primeiro que não responde. É esse despejo
repetido sob condições nomeadas, cabo de computador e de parede, depois de desligar por completo e depois do
TWRP, que vai dizer quem define os valores; uma fotografia só, como a de 28/12, não distingue bootloader, padrão
do chip e o que o último sistema deixou.

## Temperatura da bateria: nada é garantido

- O kernel só lê o termistor da célula com `s2mu106_adc=1`, desligado por padrão e **ainda não visto no
  aparelho** ([BATERIA.md](BATERIA.md#validação-contra-o-twrp-fila-pronta-em-2026-12-31-ainda-não-rodada)).
  Numa imagem normal a temperatura da bateria continua desconhecida, e nada vigia nem para sobre a leitura
  quando ela é pedida.
- A imagem do troika usa `hakios.a50_tmu.c`, que só olha o SoC. O `tmu_batt_stop` é de `hakios.exynos_tmu.c`, que
  não entra neste kernel: **não há parada por bateria quente**.
- O que o S2MU106 e o S2MCS02 fazem sozinhos com a bateria fora da faixa **não se sabe**. No kernel da Motorola a
  redução por temperatura está na árvore de dados da bateria, lida por software; não conte com o chip.
- Um vigia em software não roda com o aparelho dormindo.

Enquanto isso não for resolvido, não deixar o aparelho carregando no iOS sem alguém por perto. Encerrar o iOS não
garante que a carga pare.

## Investigação pendente (quando o usuário pedir)

1. **Quem define os valores do carregador** (os 4200 mV, os 1200 mA). Nosso kernel não escreve neles. Falta saber se é
   o bootloader, o padrão do chip ou o que o último Android deixou, e se os 4200 mV explicam o `full` com 86%.
   Comparar a leitura depois de desligar por completo, depois do Android, no computador e na parede.
2. **O que o hardware faz sozinho se a bateria esquentar**, com o watchdog sem ser limpo e com o aparelho dormindo.
3. **Ler o termistor** (ADC do SoC, canal 1) e conferir contra o TWRP; só depois reagir, avisar acima de 45 °C
   e encerrar aos 60 °C. A leitura existe atrás de `s2mu106_adc=1`; a reação, não.
4. **Reduzir ou cortar a carga** escrevendo no carregador, só com o OK do usuário e os limites ditos antes.

## As peças
| Peça | Onde | Papel |
|---|---|---|
| S2MU106, carregador | `i2c_1`, 0x3D | carregador principal (buck), limite de entrada, tensão final |
| S2MCS02 | `i2c_1`, 0x41 | carregador em paralelo, ligado só em carga alta |
| S2MU106, medidor | `i2c_0`, 0x3B | tensão, corrente, nível |
| termistor da bateria | ADC do SoC, canal 1 | temperatura da célula (**não lido pelo nosso kernel**) |

## Registradores do S2MU106 (carregador)
| Registrador | Campo | Conta |
|---|---|---|
| 0x18 | modo | carregando, só buck, desligado ou OTG |
| 0x19 | limite de entrada USB | `mA = n * 25 + 50` |
| 0x1D | tensão final (bits 6:0) | `mV = 3900 + n * 5` |
| 0x1F | corrente de carga rápida | `mA = (n + 1) * 50` |
| 0x22 | corrente de fim de carga | `mA = n * 25 + 100` |
| 0x24 | watchdog | limpar periodicamente |
| 0x25 | temporizador de carga rápida | a Motorola usa 16 h |

No S2MCS02: 0x52 corrente de carga, 0x61 limite de entrada, 0x60 liga o carregador.

## Limites que a Motorola usa no troika
| Limite | Valor |
|---|---|
| tensão final | 4400 mV (4200 mV fora de 0 a 45 °C) |
| corrente máxima de entrada e de carga | 2000 mA |
| porta de computador (SDP) | 500 mA |
| carregador de parede (DCP) | 2000 mA |
| carga em degrau | acima de 4200 mV, a árvore base reduz a corrente |
| bateria fria / quente | sem carga abaixo de -20 °C e acima de 60 °C |
| faixas intermediárias | 0 a 15 °C: corrente reduzida; acima de 45 °C: reduzida e 4200 mV |

## Proposta, em etapas
1. **Só leitura (testado no cabo de computador; falta a parede e o S2MCS02):** despejar 0x0E a 0x25 do carregador e os principais do S2MCS02 para
   saber o que o bootloader deixa configurado, no cabo do computador e na parede.
2. **Temperatura da célula:** ler o termistor no ADC. Sem isso não há proteção térmica nossa.
3. **Primeira escrita (pede OK):** só o limite de entrada (0x19), no máximo 500 mA em porta de computador e 1500 mA em
   carregador de parede. Não muda tensão nem corrente de carga, não liga o S2MCS02, e um reinício completo restaura.
4. **Depois, se for preciso:** corrente de carga até 1500 mA e tensão final nunca acima de 4350 mV (abaixo dos 4400 mV
   da Motorola), com corte fora de 15 a 45 °C.

Hoje o carregador funciona sozinho com o que o bootloader deixou. Se isso for seguro e suficiente, a melhor escolha é
não escrever nada. O que acontece sem o watchdog limpo e fora da faixa de temperatura ainda não se sabe.

## Visto no aparelho (2026-12-28)

`xnu-troika-ios3-cabo.img` (SHA-256 `e645656b…`) por `fastboot boot`, no cabo do computador
([log](logs/2026-12-28-cabo-usb.log)). Nada foi escrito no carregador.

- O kernel viu o cabo (`cable: in`) e o iOS mostrou 86% com o raio de carregando (captura pela USB, não publicada).
- O kernel informou `full, on the cable` com 86%, 4198 mV e -6 mA.
- O carregador respondeu em 0x0E–0x25; o S2MCS02 não respondeu (`no answer at 0x7`).
- **Leitura pelas fórmulas acima, não conferida:** `0x1D=0x3c` é tensão final de 4200 mV, o que explicaria o "cheio" em
  4198 mV; `0x19=0x2e` seria limite de entrada de 1200 mA, acima dos 500 mA de porta de computador.
- Tirar e recolocar o cabo: **inconclusivo**. O Mac viu a porta sumir e voltar (24 s), e menos de 1 minuto depois o
  aparelho estava no fastboot, antes dos 600 s. O mantenedor confirmou que ele **reiniciou sozinho**, sem tocar em
  botão. O log desse boot não foi lido; a causa não se sabe (um boot só, não repetido).
- A temperatura da bateria não é lida por nenhum software nosso.

**Segunda tentativa da troca do cabo (2026-12-28, mesma imagem):** passou. Com o iOS rodando, o cabo ficou fora por
cerca de 14 s; o kernel registrou `cable: out` e depois `cable: in`, a carga voltou e o aparelho **não reiniciou**
([log](logs/2026-12-28-cabo-troca-usb.log)). O reinício da primeira tentativa não se repetiu e segue sem causa. Se o
iOS mudou o ícone com o cabo fora não foi capturado (a porta USB some junto).

## Pendência: temperatura da bateria (adiada)

Decisão do mantenedor em 2026-12-28: **implementar depois**. Em 2026-12-31 a leitura entrou atrás de
`s2mu106_adc=1`, desligada por padrão, reaproveitada do commit pendente `ce683ff` da branch antiga
`claude/carga-s2mu106`, que não é ancestral da `main` e que ligava leitura, aviso e parada em toda imagem; aqui
só a leitura foi aproveitada, com código no trilho tratado como sensor quebrado. **Nada vigia a temperatura da
bateria**, acordado ou dormindo, e não se sabe o que o carregador faz sozinho se ela esquentar. Não deixar o
aparelho carregando no iOS sem alguém por perto.

Nesta ordem:

1. Ler o termistor (ADC do SoC, canal 1) no aparelho e conferir contra o `temp` do TWRP, na fila de
   [BATERIA.md](BATERIA.md#validação-contra-o-twrp-fila-pronta-em-2026-12-31-ainda-não-rodada).
2. Avisar acima de 45 °C e encerrar a execução do iOS aos 60 °C (isso não garante que a carga pare), só com a
   leitura conferida e com confirmações sobre amostras novas.
3. Só com autorização à parte, e com os valores ditos antes, reduzir ou cortar a carga escrevendo no carregador.

Um vigia por software não roda com o aparelho dormindo.
