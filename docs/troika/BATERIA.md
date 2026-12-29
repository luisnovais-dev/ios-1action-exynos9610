# Bateria: medidor do S2MU106 e termistor da célula

Driver: `core/drivers/power/hakios.s2mu106.c` (contas em `hakios.s2mu106_conv.h`, teste no computador em
`core/tools/s2mu106-conv-test.sh`). Em 2026-12-27 o teste passou e o kernel do troika compilou com o driver.
**No aparelho (2026-12-28) o medidor respondeu:
99,53 %, 4358 mV, -14 mA, sem carregar ([log](logs/2026-12-28-04-bateria-console.log)). Os valores não foram comparados
com o Android no mesmo momento.** Naquele dia o iOS também mostrou 86% com o raio de carregando no teste do cabo
([CARGA.md](CARGA.md)). A leitura do termistor da célula está implementada e compilada; o teste no aparelho aguarda
autorização do mantenedor.

O mesmo driver lê a **temperatura da célula** pelo termistor da bateria no ADC do SoC (canal 1):
[A temperatura da célula](#a-temperatura-da-célula-termistor). A temperatura interna do S2MU106 (`s2mu106_temp=1`)
continua sendo só um diagnóstico, e não é publicada como a da bateria.

## O ícone de bateria do iOS
`s2mu106=1` está no `CONFIG_BOOTARGS` do troika, então toda imagem feita com o `mkimage.sh` liga o driver
(`s2mu106=0` desliga). Sem ele não existe o serviço `HakiosBattery`, o ícone sai vazio e o log diz
`hakios: battery: SOC=-1% battery=0`. A mensagem `battery level from QG` do SpringBoard é só o nome do gancho,
herdado do redwood: ele lê `kern.hakios.battery_*` enquanto não há `HakiosBattery`. Não usar `battery=1`, que é o
caminho do redwood (cache do carregador Qualcomm).

No boot do iOS, esperar `s2mu106: now:` e `HakiosBattery: the battery's power source is up`.

## O que faz e o que não faz
Lê o medidor (0x3B em `i2c@13830000`, pinos gpp0-0 SDA e gpp0-1 SCL, pelo device tree do aparelho) e o termistor da
célula (ADC do SoC, canal 1) a cada 5 s e entrega a `hakios_battery_report()`, que publica `kern.hakios.battery_*` e a
fonte de energia `HakiosBattery`.

- **Somente leitura.** Nada de carga. Não toca no gpa2-1 (IRQ do chip).
- Escreve só o necessário para usar o barramento (função dos pinos gpp0-0/1 e registradores do I2C_0), o seletor do
  ADC para o canal 1 e o início das conversões (o bloco é devolvido como estava).
- Uma exceção no medidor, **desligada por padrão**: `s2mu106_temp=1` escreve o seletor de saída do medidor
  (registrador 0x0C), lê a temperatura do chip e devolve o valor anterior. Isso não muda a temperatura publicada da
  bateria (que vem do termistor).

| Valor | Registrador | Conta |
|---|---|---|
| tensão | 0x04 | `r * 1000 / 8192` mV |
| corrente | 0x06, com sinal | `r * 1000 / 4096` mA; no chip negativo é carregando, no driver é invertido (positivo = carregando) |
| nível | 0x08, com sinal | `r * 100 / 16384` %, limitado a 0..100 |
| temperatura do chip | 0x0A com 0x0C = 0x18, com sinal | `r / 256` °C |

Os fatos vêm de `drivers/power/supply/s2mu106_fuelgauge.c` do kernel da Motorola
([vizPilot](https://github.com/vizPilot/kernel_motorola_exynos9610), `twelve`), lido e não copiado.

### Limites conhecidos
- **A temperatura da célula vem do termistor** (NCP15XH103, canal 1 do ADC do SoC), não do sensor interno do S2MU106.
  O sensor interno (`0x0A` com `0x0C = 0x18`) é só diagnóstico. Se o termistor não puder ser lido, a temperatura da
  bateria fica -273 (desconhecida) e a fonte de energia não publica `Temperature`.
- **Cabo:** ver "O cabo" abaixo. Com `s2mu106_cable=0`, ou se o chip não responder, só uma corrente entrando acima
  de 10 mA mostra o cabo.
- **Nível:** é o cru do medidor. O Android aplica compensações por temperatura e aprendizado de capacidade; o número
  pode diferir alguns pontos. O driver não carrega a tabela da bateria nem reinicia o medidor.
- Capacidade em mAh e ciclos não são informados.

## A temperatura da célula (termistor)

O termistor da bateria é um Murata NCP15XH103 (10 kΩ a 25 °C) entre o canal 1 do ADC do SoC (0x11c30000,
`samsung,exynos-adc-v3`; `sysreg` em 0x11c10000) e o terra, com pull-up de 100 kΩ para 1,8 V. O device tree do aparelho:
`battery_thermistor`, `io-channels = <&exynos_adc 1>`, `pullup-uv = <1800000>`, `pullup-ohm = <100000>`,
`pulldown-ohm = <0>`.

- **Onde:** `thermistor_start()` / `thermistor_read()` em `hakios.s2mu106.c`; a conta está em
  `s2mu106_thermistor_hundredths()` em `hakios.s2mu106_conv.h`, testada no computador.
- **Como,** na ordem do código: se o bit `MANUAL` estiver ligado e `CG_VAL` desligado em CMU_CMGP +0x200c (gate
  `GATE_ADC_CMGP_QCH_S0`), abre o gate para a leitura e o devolve; faz o handshake Peterson com o sensor hub (CHUB)
  no sysreg (`AP_FLAG` 0x3100 = 1, `INIT_TURN` 0x3108 = 1, espera até 100 ms enquanto `CHUB_FLAG` 0x3104 = 1 e
  `INIT_TURN` = 1; ao fim `AP_FLAG` = 0); reinicia o ADC (`CON1` 0x04, 0x02), `CON2` = `C_TIME(6)`, `INT_EN` = 1;
  seleciona o canal 1 em `CON2` e dispara em `CON1` bit 0; espera `INT_ST` bit 0 por polling (sem IRQ), lê
  `DAT` (12 bits, 0x08) e limpa `INT_ST` escrevendo 1; repete 5 vezes e usa a média dos 3 valores centrais (descarta
  o maior e o menor); ao fim limpa `C_TIME`, desliga `INT_EN` e solta o sysreg. O gate/QCH e o sysreg só são
  escritos como no driver Android equivalente; o carregador, o medidor e o MUIC não são escritos para isso.
- **Conta:** `uv = (1800000 * raw) >> 12`; `ohm = 100000 * uv / (1800000 - uv)`; interpolação linear entre os
  pontos da tabela do NCP15XH103 (-40 a 125 °C, passo de 5 °C, 195652 Ω a 531 Ω), como em
  `drivers/hwmon/ntc_thermistor.c` do kernel da Motorola; o valor é publicado em centésimos de °C. Pontos de
  referência: raw 372 = 25,0 °C, 191 = 45,2 °C, 119 = 60,2 °C, 22 = 124,4 °C. O código 0 (0 V) dá 125 °C; um código
  acima do fim da tabela (termistor aberto) dá -40 °C. O driver **não** troca 125 °C por 25 °C como o Android faz
  quando o sensor falta: 125 °C avisa e para, em vez de esconder uma leitura extrema.
- **Limites e segurança:** a leitura é publicada em `kern.hakios.battery_temperature_c`, em `Temperature` do
  `HakiosBattery` e em `hakios_battery_temperature()`. O `hakios.a50_tmu.c` avisa aos 45 °C (rearma abaixo de 43 °C)
  e encerra a execução aos 60 °C (`tmu_batt_stop=60` no `troika.config`; `tmu_batt_stop=0` desliga só a bateria).
  A parada salva o `/var`, recolhe GPU/Wi-Fi/DSP e volta ao loader; **não desliga a carga** (o carregador continua
  como estava) e o vigia **não roda com o aparelho dormindo**.
- **Desligar a leitura:** `s2mu106_adc=0` (o padrão é 1).
- **Log:** uma vez no início, `s2mu106: thermistor: CMU_CMGP ADC gate ..., QCH ...; sysreg AP ... CHUB ... INIT ...`;
  a cada leitura, `s2mu106: now: ...` seguida de `s2mu106: now: battery thermistor raw NNN = XX.XX C` (ou
  `battery thermistor: not read`); o `a50_tmu` mostra `battery NN C` na linha periódica e
  `a50_tmu: WARNING: battery at NN C ...` ao cruzar 45 °C.
- **Falha:** o handshake ocupado, o gate fechado ou o tempo esgotado deixam a temperatura desconhecida (-273) sem
  impedir a leitura do medidor e do cabo; o log diz o passo que falhou. O teste no aparelho e o que foi visto estão
  em [CARGA.md](CARGA.md#temperatura-da-bateria).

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
[CARGA.md](CARGA.md#situação-2812)). Faltam puxar e recolocar o cabo e o ícone no iOS. Se o boot parar depois de
`s2mu106: cable: map I2C_1`, ligar com `s2mu106_cable=0`.

Teste: boot pela RAM com o cabo no PC; esperar `s2mu106: cable: in; charger 0x0E ...`, `charger=1` no log do
SpringBoard e o ícone mostrando o cabo em até 5 s. Depois puxar o cabo: `cable: out` e o ícone sem o raio; e
recolocar. Guardar as linhas `s2mu106:` das três situações. No mesmo boot, uma vez, saem os registradores de controle dos dois
carregadores (`s2mu106: charger 0x.. = ..` e `s2mu106: s2mcs02 0x.. = ..`), para [CARGA.md](CARGA.md). Corrente negativa no cabo significa que o aparelho gasta
mais do que entra (o driver não altera o limite de corrente).

## Primeiro teste
Antes, anotar no Android ou no TWRP o nível, a tensão e se há cabo (no TWRP:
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
| `battery thermistor raw NNN = XX.XX C` | termistor lido; em repouso, perto da temperatura ambiente |

Se os três valores baterem, fazer a conferência abaixo. Por fim, `s2mu106_temp=1`: esperar uma linha
`the chip at ... C` entre a temperatura ambiente e uns 45 °C (e a temperatura da bateria continua vindo do
termistor, não do chip).

### Conferência do sinal e do nível
O `fastboot boot` precisa do cabo, então a comparação é entre antes e depois de puxá-lo.

1. No Android, com o aparelho entre 30% e 80% (cheio não carrega, e sem o detector de cabo aparece como sem
   carregador), anotar o nível e a tensão.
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
