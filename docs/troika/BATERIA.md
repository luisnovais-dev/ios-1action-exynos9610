# Bateria: medidor do S2MU106

Driver: `core/drivers/power/hakios.s2mu106.c` (contas em `hakios.s2mu106_conv.h`, teste no computador em
`core/tools/s2mu106-conv-test.sh`). Em 2026-12-27 o teste passou e o kernel do troika compilou com o driver.
**No aparelho (2026-12-28) o medidor respondeu:
99,53 %, 4358 mV, -14 mA, sem carregar ([log](logs/2026-12-28-04-bateria-console.log)). Os valores não foram comparados
com o Android no mesmo momento.**
**Leitura periódica e fonte de energia rodaram no aparelho** (2026-12-28, rodada da App Store, imagem
completa-2): o log mostra `s2mu106: step 5: reporting every 5 s` e leituras `changed:` ao longo da sessão,
de 40,77 % a 38,94 %, com tensão e corrente variando e estado de carga alternando; a tela do iOS mostrava
39 % com ícone de carregando, batendo com o medidor. O [ESTADO.md](ESTADO.md) estava certo; este documento
estava atrasado. A linha `HakiosBattery: the battery's power source is up` não apareceu no log capturado,
então a fonte de energia está provada pela tela, não por essa linha.

## O ícone de bateria do iOS
`s2mu106=1` está no `CONFIG_BOOTARGS` do troika, então toda imagem feita com o `mkimage.sh` liga o driver
(`s2mu106=0` desliga). Sem ele não existe o serviço `HakiosBattery`, o ícone sai vazio e o log diz
`hakios: battery: SOC=-1% battery=0`. A mensagem `battery level from QG` do SpringBoard é só o nome do gancho,
herdado do redwood: ele lê `kern.hakios.battery_*` enquanto não há `HakiosBattery`. Não usar `battery=1`, que é o
caminho do redwood (cache do carregador Qualcomm).

No boot do iOS, esperar `s2mu106: now:` e `HakiosBattery: the battery's power source is up`.

## O que faz e o que não faz
Lê o medidor (0x3B em `i2c@13830000`, pinos gpp0-0 SDA e gpp0-1 SCL, pelo device tree do aparelho) a cada 5 s e
entrega a `hakios_battery_report()`, que publica `kern.hakios.battery_*` e a fonte de energia `HakiosBattery`.

- **Somente leitura.** Nada de carga. Não toca no gpa2-1 (IRQ do chip).
- Escreve só o necessário para usar o barramento (função dos pinos gpp0-0/1 e registradores do I2C_0).
- Uma exceção, **desligada por padrão**: `s2mu106_temp=1` escreve o seletor de saída do medidor (registrador 0x0C),
  lê a temperatura e devolve o valor anterior.

| Valor | Registrador | Conta |
|---|---|---|
| tensão | 0x04 | `r * 1000 / 8192` mV |
| corrente | 0x06, com sinal | `r * 1000 / 4096` mA; no chip negativo é carregando, no driver é invertido (positivo = carregando) |
| nível | 0x08, com sinal | `r * 100 / 16384` %, limitado a 0..100 |
| temperatura do chip | 0x0A com 0x0C = 0x18, com sinal | `r / 256` °C |

Os fatos vêm de `drivers/power/supply/s2mu106_fuelgauge.c` do kernel da Motorola
([vizPilot](https://github.com/vizPilot/kernel_motorola_exynos9610), `twelve`), lido e não copiado.

### Limites conhecidos
- **A temperatura da célula só com `s2mu106_adc=1`, e ainda não vista no aparelho.** O Android usa o termistor da
  bateria (`battery_thermistor`, canal 1 do ADC do SoC, NCP15XH103). A leitura dele existe atrás desse argumento,
  desligada por padrão, com o código cru no log e código no trilho tratado como sensor quebrado, não como
  temperatura; sem o argumento, o ADC não é tocado e o que pode sair é o sensor interno do S2MU106, que não é a
  célula. Nada vigia nem para sobre essa leitura: ela entra na validação contra o TWRP abaixo antes de qualquer
  proteção térmica ser discutida. Sem leitura da célula, o valor publicado é -273 (desconhecido) quando o
  termistor foi pedido e falhou.
- **Cabo:** ver "O cabo" abaixo. Com `s2mu106_cable=0`, ou se o chip não responder, só uma corrente entrando acima
  de 10 mA mostra o cabo.
- **Nível:** é o cru do medidor. O Android aplica compensações por temperatura e aprendizado de capacidade; o número
  pode diferir alguns pontos. O driver não carrega a tabela da bateria nem reinicia o medidor.
- Capacidade em mAh e ciclos não são informados. O que falta está em
  [Capacidade, ciclos e o contador CAPCC](#capacidade-ciclos-e-o-contador-capcc).

## O cabo
No mesmo chip, mas em outro barramento (`i2c@13840000`, gpp0-2 SDA e gpp0-3 SCL), **só leitura**:

| O que | Onde | Vale |
|---|---|---|
| entrada USB | carregador 0x3D, registrador 0x0E, bits 2:0 | 3 ou 5: fonte boa. Bits 7:5 em 0xA0 ou 0x60: carregando |
| estado da carga | carregador 0x3D, registrador 0x0F | bit 7 sem carregar; bit 1 fim de carga, bit 0 concluída |
| VBUS | MUIC 0x3E, registrador 0x4E, bit 1 | há tensão no cabo |

Cabo = VBUS ou entrada boa. No cabo: `charging` (corrente entrando ou o carregador diz), `full` (fim de carga) ou
`not charging`. Os fatos vêm de `s2mu106_charger.c` e `s2mu106-muic.c` do mesmo kernel, lidos e não copiados.

**Testado em 28/12 com o cabo num computador** (`cable: in`, I2C_1 respondeu; resultado em
[CARGA.md](CARGA.md#situação-2812)). Puxar e recolocar passou na segunda tentativa daquele dia; falta o ícone no
iOS com o cabo fora, que a captura pela USB não alcança. Se o boot parar depois de
`s2mu106: cable: map I2C_1`, ligar com `s2mu106_cable=0`.

Teste: boot pela RAM com o cabo no PC; esperar `s2mu106: cable: in; charger 0x0E ...`, `charger=1` no log do
SpringBoard e o ícone mostrando o cabo em até 5 s. Depois puxar o cabo: `cable: out` e o ícone sem o raio; e
recolocar. Guardar as linhas `s2mu106:` das três situações. No mesmo boot, uma vez, saem os registradores de controle dos dois
carregadores (`s2mu106: charger 0x.. = ..` e `s2mu106: s2mcs02 0x.. = ..`), para [CARGA.md](CARGA.md). Corrente negativa no cabo significa que o aparelho gasta
mais do que entra (o driver não altera o limite de corrente).

## Capacidade, ciclos e o contador CAPCC

Pesquisa nas fontes em 2026-12-31, nada disto visto no aparelho. Os fatos vêm do kernel da Motorola do Exynos
9610 ([vizPilot](https://github.com/vizPilot/kernel_motorola_exynos9610), `twelve`, arquivos GPL lidos e não
copiados; agradecemos aos autores) e da série mainline que pôs o S2MU106 no `s2mu005-battery.c`, que expõe só
propriedades instantâneas e não usa nada do que segue.

- **CAPCC, registrador `0x3E` do medidor:** 16 bits com sinal, lido pelo driver da Motorola sem escrita prévia,
  sem seletor e sem limpeza, e dividido por dois antes de ser comparado com a capacidade cheia aprendida em mAh,
  ou seja, uma contagem crua vale 0,5 mAh. O que não se sabe é a semântica: o uso no aprendizado de capacidade,
  aceito só entre 90 % e 110 % da capacidade cheia e misturado com peso de 10 %, é compatível com uma estimativa
  de capacidade cheia por contagem de coulombs, e não prova um contador acumulado monotônico. O sinal, o
  transbordamento de 16 bits e o efeito de um reset do medidor também não estão documentados. Por isso a leitura
  existe atrás de `s2mu106_capcc=1`, desligada por padrão, só no log, com o valor cru e o convertido, para ler
  antes e depois do sono e descobrir o que ele faz; nada é publicado a partir dele. Se a variação acompanhar a
  carga consumida numa descarga acordada conhecida e no sono, ele vira a base da medição do sono; se ficar perto
  da capacidade cheia, mudar só perto da carga cheia ou resetar sem explicação, é estimativa de capacidade e não
  serve como contador.
- **Capacidade cheia:** no kernel da Motorola ela vem do registrador RBATCAP (`0x0E`, deslocado dois bits),
  corrigido pela compensação do nível, e a tabela do aparelho decodifica para 3.500 mAh; o aprendizado pode
  reescrever esse registrador, o que aqui não se faz. A capacidade de projeto coerente é 3.500.000 µAh. O
  `charge_counter` que esse kernel expõe é a capacidade restante estimada, não o CAPCC, e é com a variação dele
  que a do CAPCC se compara na validação.
- **Ciclos:** não são expostos nesse kernel. O contador é lido por dentro, pelo seletor MONOUT `0x27` com espera
  de 50 ms, só como condição do aprendizado. Ler por MONOUT exige escrever no seletor `0x0C`, que também carrega
  o bit de habilitação do aprendizado, e a série mainline afirma que nesse chip o caminho de médias MONOUT não
  existe, contra o que o driver da Motorola faz no troika. Sem teste no aparelho e sem resolver o seletor,
  ciclos e médias ficam fora; se entrarem, é atrás de argumento próprio e desligado por padrão.

## Validação contra o TWRP (fila de 2026-12-31; primeira tentativa parou na faixa)

Decisão do mantenedor em 2026-12-31: a medição é validada contra o TWRP, com boot só pela RAM, sem iniciar o
Android, antes de as sessões longas de consumo do sono saírem como número. O que se quer saber é o erro do nível,
da tensão, do sinal da corrente e da temperatura da célula, porque é esse erro que decide se uma economia de sono
medida em 30 minutos é número ou só comparação relativa. A primeira tentativa, registrada abaixo, parou na
primeira leitura do TWRP e o iOS não foi bootado: é a fila da sessão curta, um passo por vez, parando na primeira falha, com a trava do aparelho, hash das imagens e log desde
o boot registrados, e retorno ao fastboot com o slot conferido antes de liberar a trava. Nenhuma partição é
escrita e nenhum registrador de carregador é escrito; a sessão é curta, monitorada e com retorno automático, e o
aparelho não fica carregando além dela.

Na fila orquestrada liberada pelo mantenedor em 2026-12-31 às 16:12, sem testes que dependam dele, a ordem é
Metal, modem, áudio/vibração/lanterna, sono/fluidez, bateria/medidor e estresse: esta frente é a quinta, depois
de sono/fluidez e antes de estresse, e só pega a trava na vez, com evidência de que as anteriores passaram.
Trava livre sozinha não é a vez. A variante orquestrada abaixo não puxa nem recoloca o cabo, não confere ícone a
olho e não usa toque para julgar temperatura; o trecho com cabo fica como pendência separada para uma sessão com
o mantenedor, registrada depois do passo 6, sem bloquear o erro do nível.

A sequência cerca a leitura do iOS entre duas leituras do TWRP, para a deriva do nível e da temperatura no
intervalo aparecer nas próprias leituras, e não virar diferença atribuída ao medidor. O cabo é o mesmo, na mesma
porta de computador, do começo ao fim, porque o `fastboot boot` precisa dele e porque com o cabo dentro a corrente
da bateria não é o consumo do aparelho: nesta variante o sinal da corrente só se compara com cabo, contra o
`current_now` e o `status` do TWRP, e a magnitude da corrente não se compara entre boots, que têm cargas
diferentes. O sinal de descarga sem cabo só se decide no trecho com o mantenedor.

1. **Pré-voo, fora do aparelho.** Objetivo: nada entrar na sessão sem conferência. A imagem do TWRP já usada é
   `twrp-3.7.0_9-0-troika.img`, com 45.541.376 bytes e SHA-256
   `64613dd3a4b54d6eed0645dbc05c749286810fcec3319ff5f3b08eb9a80060ac`, conferidos em 2026-12-31 nas cópias do
   computador e do MacBook e contra o arquivo de somas guardado com ela; a origem do download não consta, então
   hash divergente para a sessão em vez de baixar outra imagem. Evidência esperada: tamanho e SHA-256 da imagem
   do TWRP e da imagem do iOS iguais nos dois lados da cópia; na imagem do iOS,
   `s2mu106=1 s2mu106_adc=1 s2mu106_temp=1 s2mu106_capcc=1 restart_to=fastboot` conferidos na linha de comando dentro dela, com
   retorno automático em 600 s; aparelho em fastboot e slot `b`. A faixa da bateria e a temperatura não se julgam
   no pré-voo: são conferidas na primeira leitura do TWRP, no passo 2. Para se algum argumento faltar, se o hash
   divergir ou se o slot não for `b`.
2. **TWRP pela RAM, primeira leitura.** `fastboot boot` na imagem do TWRP, nunca `flash`, e nunca o Android.
   Objetivo: o que o kernel do TWRP enxerga da mesma bateria. Evidência esperada: uma captura com a hora e todos
   os arquivos legíveis de `/sys/class/power_supply/`, um por linha no formato `battery/capacity=57`, incluindo
   `capacity`, `voltage_now`, `current_now`, `temp`, `status` e o que mais existir, como `charge_counter`,
   `charge_full`, `charge_full_design` e `cycle_count`, mais o `online` das fontes USB/AC; a captura se repete
   60 s depois, para a estabilidade aparecer. É nesta leitura que se conferem a faixa e a temperatura: bateria
   entre 30 % e 80 % e `temp` até 45 °C. Para e libera a vez, devolvendo o aparelho ao fastboot no slot `b`, se o
   Android iniciar, se nenhum arquivo da bateria existir, se a bateria estiver fora da faixa ou se a temperatura
   passar de 45 °C, porque cheia ela não carrega, vazia o nível anda rápido demais para comparar e quente a
   comparação nasce torta; não se força uma comparação ruim só porque a vez chegou.
3. **Retorno ao fastboot.** Reiniciar do TWRP para o bootloader. Evidência esperada: fastboot respondendo e
   `current-slot` em `b`, com a hora anotada. Para se o slot tiver mudado: registrar e devolver a `b` antes de
   qualquer outro boot.
4. **iOS pela RAM, sem puxar o cabo.** `fastboot boot` na imagem do pré-voo, com o log capturado desde o boot.
   Objetivo: as linhas `s2mu106: now:` com nível, tensão e corrente, a do termistor com o código cru e a
   temperatura da célula, a do chip, a do CAPCC, a do cabo e o despejo somente leitura dos registradores dos dois
   carregadores. Evidência esperada: pelo menos duas leituras com o cabo dentro, espaçadas o bastante para a
   estabilidade aparecer, e, se a receita da imagem permitir, captura de tela pela USB com o cabo dentro mostrando
   o nível e o ícone, sem depender de olho no aparelho. O cabo não sai em nenhum momento desta variante. Para se o
   boot parar depois de `s2mu106: cable: map I2C_1`, se o termistor vier no trilho ou não for lido, se o aparelho
   reiniciar sozinho ou se passarem 10 minutos: encerrar pelo retorno ao fastboot, conferir o slot `b` e registrar
   a última linha.
5. **Retorno ao fastboot e TWRP pela RAM, segunda leitura.** Encerrar o iOS pelo retorno ao fastboot, conferir
   `current-slot` em `b` com a hora anotada e só então repetir o passo 2, para fechar o cerco. Evidência esperada:
   a segunda captura com hora, e o retorno final ao fastboot com o slot `b` conferido antes de liberar a trava.
   Para nas mesmas condições do passo 2, sem a exigência de faixa, que aqui só se registra.
6. **Comparação no computador.** `python3 core/tools/s2mu106-twrp-check.py captura-twrp.txt log-ios.txt --dt N`,
   com `N` em segundos entre a leitura do TWRP e a do iOS, e o mesmo contra a segunda captura. O que se registra
   é a tabela nível, tensão, corrente e sinal, temperatura da célula, CAPCC e estado nos dois lados, com a
   diferença de cada um e o que o tempo e o cabo explicam dela: o nível pode andar no intervalo pela corrente
   média e pela capacidade que o TWRP informar, a tensão anda com a carga de cada boot, e a corrente com cabo se
   compara em sinal e estado, não em magnitude. A convenção de sinal de cada lado vai escrita na tabela: no driver,
   positivo é carregando; no TWRP, o sinal do `current_now` se lê junto do `status`, sem assumir a convenção.
   Passa para as sessões de sono, nesta variante, se o nível do iOS ficar dentro do cerco das duas leituras do
   TWRP, a menos da deriva que elas mesmas mostrarem, e se a tensão ficar a 150 mV; a temperatura da célula do
   termistor se compara com o `temp` do TWRP, e a do chip não entra nessa comparação, porque não é a mesma coisa.
   Se o nível ficar fora do cerco, o erro é esse desvio, e é ele que vai acompanhar qualquer economia de sono
   medida pelo nível.

Pendência separada, para uma sessão com o mantenedor e sem bloquear o erro do nível acima: puxar o cabo com o iOS
rodando, esperar `cable: out` e uma leitura sem cabo com corrente negativa, conferir o ícone sem o raio a olho,
porque a porta USB some junto com o cabo, recolocar o cabo, esperar `cable: in`, o despejo dos carregadores de
novo e o ícone de volta, registrando se o aparelho reiniciar sozinho ao recolocar, como aconteceu uma vez em
28/12. É esse trecho, e só ele, que decide o sinal de descarga sem cabo e o ícone com o cabo fora; na variante
orquestrada os dois seguem não sabidos.

Imagem pronta em 2026-12-31, fora do aparelho, com aprovação explícita do mantenedor para compilar e copiar:
`xnu-troika-bateria-a.img`, com 52.140.032 bytes e SHA-256
`77866d56c822f3f0acab8c1be4d5d251701571397e0b42861dd2cc88f6cf9c6c`, idênticos no computador e no MacBook, onde ela
está na pasta própria da frente aguardando a quinta posição da fila. O kernel e o loader foram compilados no
computador a partir desta branch em `4ccb6be` (kernel com SHA-256
`92dc925cf77922e450e367fba6fd52dba289c0e020f761358eae1fc6b96069b6`, loader com
`bf50c0426d1ee15493e0abc97d7007b40130b23e25dfacbbc2d88064ceb5229d`), com os insumos reconferidos por tamanho e hash
antes do uso: `boot_stock.img` com 67.108.864 bytes e SHA-256
`ee60b41e4e601968d05f08599e144d2d517a5e838d63c679b8ffe8925f0e5bda`, ramdisk `glmetal-root17.apfs` com 24.186.880
bytes e SHA-256 `be92f765472679b343d50b6adab8d33f5d1830f6eafc9c5fd9d9f2ad23890c57` e o arquivo de identidade do
loader real, com 8.274 bytes e não o placeholder de 973 bytes. A base de argumentos é a da imagem corrente sem
`metal=2`, a mesma operacionalização da frente de sono e fluidez, mais
`cpus=7 bootcpu=4 troika_cpu=4 troika_pm_write=1 ufs_native_ro=0 autolock=30` e os obrigatórios
`s2mu106=1 s2mu106_adc=1 s2mu106_temp=1 s2mu106_capcc=1 restart_to=fastboot`, este último explícito porque não
está no defconfig da branch, com retorno automático em 600 s; os argumentos obrigatórios, o
`loader_return_after=600` e a ausência de `metal=2` foram conferidos na linha do `mkimage.sh` e dentro das duas
cópias da imagem. A cópia do TWRP no MacBook foi reconferida somente leitura com o tamanho e o SHA-256 do passo 1.
Nada foi bootado nesta preparação: a imagem só compila e está pronta, e a sessão roda só na vez, pela trava.

### Primeira tentativa no aparelho (2026-12-31): parou na faixa, sem boot do iOS

Na vez da frente, depois de sono/fluidez liberar às 17:15:39 -03 em fastboot no slot `b` parando no pré-voo
por temperatura, a trava foi adquirida às 17:18:40 e o pré-voo passou às 17:19:03: tamanho e SHA-256 do TWRP
e da `xnu-troika-bateria-a.img` conferindo com os registrados acima, argumentos obrigatórios e
`restart_to=fastboot` dentro da imagem, aparelho em fastboot no slot `b`. O TWRP foi bootado só pela RAM às
17:19:16, sem `flash`, sem Android e sem partição escrita, e as capturas completas de
`/sys/class/power_supply/` estão em [logs/2026-12-31-bateria-twrp.txt](logs/2026-12-31-bateria-twrp.txt):

| Leitura | `capacity` | `voltage_now` | `current_now` | `status` | `temp` | `charge_counter` |
|---|---|---|---|---|---|---|
| 17:19:44 | 86 % | 4.156.000 µV | -16.000 µA | `Charging` | 255 (25,5 °C) | 3.013.000 µAh |
| 17:20:37 | 87 % | 4.393.000 µV | -1.315.000 µA | `Charging` | 253 (25,3 °C) | 3.027.000 µAh |

A temperatura passou no critério de até 45 °C, mas a capacidade ficou acima dos 80 % do passo 2 e ainda
subindo em carga: em 53 s o `charge_counter` andou 14.000 µAh, a corrente com cabo foi de -16 mA a -1.315 mA
na convenção do TWRP, negativa com `status` `Charging`, e a tensão subiu 237 mV junto. Pelo critério
registrado a sessão parou aí, sem bootar o iOS e sem forçar uma comparação com a bateria cheia e carregando
rápido: retorno ao fastboot com slot `b` conferido às 17:20:51 e trava liberada às 17:20:56, com ausência
conferida, para a frente seguinte da fila. Nenhum registrador de carregador foi escrito. O `charge_full` lido
foi 3.500.000 µAh nas duas capturas, coerente com os 3.500 mAh da tabela; `cycle_count` não existe entre os
arquivos, como a pesquisa já dizia.

Não há tabela TWRP contra iOS nem veredito desta tentativa: o erro do nível, da tensão e da temperatura da
célula, a semântica do CAPCC, o sinal de descarga sem cabo e o ícone sem cabo seguem não sabidos. A próxima
tentativa precisa chegar à primeira leitura do TWRP com a capacidade entre 30 % e 80 %; como as sessões da
fila rodam com o cabo dentro e a bateria sobe em carga, isso pede descarga ou menos tempo de cabo antes da
vez, decisão da coordenação, e não relaxar o critério na hora.

O erro que sobra mesmo com a validação aprovada: o nível é o cru do medidor, sem a compensação de temperatura e
o aprendizado de capacidade que o Android aplica, então um desvio constante contra o TWRP não invalida a
diferença entre duas leituras do próprio iOS, mas a resolução e o ruído do nível limitam o que 30 minutos de sono
mostram. A corrente acordada se integra de 5 em 5 s; dormindo não há leitura, e é por isso que a existência de um
contador acumulado no medidor, ou a leitura do nível antes e depois com o erro acima declarado, decide a forma da
medição do sono.

## Primeiro teste
Antes, anotar no TWRP o nível, a tensão e se há cabo (no TWRP:
`cat /sys/class/power_supply/battery/{capacity,voltage_now,current_now,temp}`, se existirem). Depois, só pela RAM
(como em [BOOT.md](BOOT.md), nunca `fastboot flash`):

    cd core
    make loader-open && make troika_defconfig && LC_ALL=C make kernel
    make hello SHELL=/bin/bash
    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika.img \
        cpus=1 tmu9610=3 tmu_log=5 s2mu106=1 s2mu106_steps=4
    fastboot boot xnu-troika.img

Os argumentos dados ao `mkimage.sh` entram por cima dos do defconfig, pelo nome (desde o commit 9729f3c). `s2mu106_steps=4` pergunta uma
vez e para. Ler as linhas `s2mu106:` na tela ou depois no `console-ramoops-0` pelo TWRP.

| Linha | Esperado |
|---|---|
| `step 1` | `IICSTAT` sem o bit 0x20 (barramento livre) |
| `step 2`, `gpp0 CON now` | os dois nibbles de baixo em `2` |
| `selector 0x0C ..., 0x1E ..., 0x1F ...` | o chip respondeu. `0x1E 0x3` e `0x1F 0`: medidor não reiniciado desde a configuração |
| `now: NN.NN%, NNNN mV, N mA` | nível perto do anotado; 3400 a 4450 mV |

Se os três valores baterem, fazer a conferência abaixo. Por fim, `s2mu106_temp=1`: esperar uma linha
`the chip at ... C` entre a temperatura ambiente e uns 45 °C.

### Conferência do sinal e do nível
O `fastboot boot` precisa do cabo, então a comparação é entre antes e depois de puxá-lo.

1. No TWRP pela RAM, com o aparelho entre 30% e 80% (cheio não carrega, e sem o detector de cabo aparece como sem
   carregador), anotar o nível e a tensão. O Android não é iniciado para isso: a fila completa está em
   [Validação contra o TWRP](#validação-contra-o-twrp-fila-de-2026-12-31-primeira-tentativa-parou-na-faixa).
2. Gerar a imagem sem `s2mu106_steps` e dar o `fastboot boot`.
3. Quando aparecer a primeira linha `s2mu106:`, esperar 15 s e **puxar o cabo**. Não reconectar até o reinício.
4. Ler o `console-ramoops-0` no TWRP, salvar num arquivo e rodar no computador:

       python3 -I core/tools/s2mu106-check.py console-ramoops-0 --nivel 57 --tensao 3900

A última leitura (sem cabo) tem de ser negativa. Se sair positiva, o sinal está invertido em
`hakios.s2mu106_conv.h`. Uma leitura perto de 0 não decide nada. O nível pode diferir até uns 5 pontos.

| O que se vê | O que quer dizer |
|---|---|
| `does not answer (step 2 ...)` | sem ACK: endereço ou pinos; guardar o log |
| `step 5 failed` (tempo esgotado) | I2C_0 sem clock |
| `step 1 failed` | barramento preso: rodar `s2mu106_steps=2` e guardar |
| `no usable reading` | respondeu com números impossíveis; guardar os valores crus |
| `selector 0x0C could not be put back` | anotar; o driver para de escrever. Um reinício completo restaura o estado |
