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
- **A temperatura não é a da célula.** O Android usa o termistor da bateria (`battery_thermistor`, canal 1 do ADC
  do SoC, NCP15XH103), que este driver não lê. O que sai aqui é o sensor interno do S2MU106. Sem ele, o valor é
  -273 (desconhecido) e a fonte de energia não publica `Temperature`. Não usar como proteção térmica.
- **Cabo:** ver "O cabo" abaixo. Com `s2mu106_cable=0`, ou se o chip não responder, só uma corrente entrando acima
  de 10 mA mostra o cabo.
- **Nível:** é o cru do medidor. O Android aplica compensações por temperatura e aprendizado de capacidade; o número
  pode diferir alguns pontos. O driver não carrega a tabela da bateria nem reinicia o medidor.
- Capacidade em mAh só com `s2mu106_health=1` (ver "Saúde da bateria" abaixo); ciclos não são informados.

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

Se os três valores baterem, fazer a conferência abaixo. Por fim, `s2mu106_temp=1`: esperar uma linha
`the chip at ... C` entre a temperatura ambiente e uns 45 °C.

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

## Tipo do cabo pelo MUIC (2026-12-31, só bancada)

A linha `s2mu106: cable:` passou a classificar o outro extremo do cabo, **só leitura**, a partir dos
registradores do MUIC (0x3E) que a detecção BC1.2 preenche: `DEVICE_TYP1` (0x47), `DEVICE_TYP2` (0x48),
`CHG_TYP` (0x4D) e `DEVICE_APPLE` (0x4E, já lido para o VBUS). Os casos e a ordem são os de
`drivers/muic/s2mu106-muic.c` e `include/linux/muic/s2mu106-muic.h` do kernel da Motorola
([vizPilot](https://github.com/vizPilot/kernel_motorola_exynos9610), `twelve`, GPL-2.0 ou posterior), lidos e
não copiados; agradecemos aos autores. O tipo sai no log e vai para a fonte de energia como família do
adaptador (`usb_type`): porta de computador (SDP, `typ1=0x04` ou `typ2=0x80`) vale 1, CDP (`typ1=0x20`) vale 3,
carregador de parede (DCP, `typ1` 0x40/0x44/0x60), carregador Apple (bits 0xF0 de 0x4E) e o fall-back de
`CHG_TYP` (bits 0xB8) valem 2. Combinação que a rotina da Motorola não nomeia fica desconhecida (0), sem chute.
Só o carregador Apple publica voltagem e corrente do adaptador (5 V e a classe nomeada pelo chip: 0,5/1/2/2,4 A);
num DCP comum o chip não nomeia a capacidade e pode ser carga rápida acima de 5 V, então nada é publicado.

Na mesma leitura sai no log o limite de entrada ajustado no carregador (registrador 0x19, `n * 25 + 50` mA).
Ele é **só log**: é ajuste deixado por bootloader, Android ou padrão do chip, não medição do adaptador, e
nenhum registrador de carregador é escrito (ver [CARGA.md](CARGA.md)). Se a leitura do tipo ou do limite
falhar, perde-se só o tipo e o limite; a detecção do cabo continua pelos registradores antigos.

**Só bancada:** `sh core/tools/s2mu106-conv-test.sh` passa, com casos de SDP, CDP, DCP sozinho e combinado,
combinação desconhecida, Apple 2,4 A e 0,5 A, fall-back, tipo não lido, sem cabo e limite `0x2E = 1200 mA`.
**Não sabido:** se `DEVICE_TYP1/2` e `CHG_TYP` vêm preenchidos num boot pelo fastboot, isto é, se a detecção do
MUIC já rodou sem o Android, e como um carregador de parede aparece. Tipo desconhecido com os bytes zerados na
sessão quer dizer detecção não rodada ou não preservada, não registrador errado.

## Saúde da bateria (2026-12-31, só bancada)

Com **`s2mu106_health=1`** (desligado por padrão) o driver lê, só leitura, `RBATCAP` (0x0E) e `BATCAP` (0x10)
do medidor. Pela leitura de `drivers/power/supply/s2mu106_fuelgauge.c` e
`include/linux/power/s2mu106_fuelgauge.h` do mesmo kernel da Motorola (GPL-2.0 ou posterior, lidos e não
copiados): a capacidade cheia aprendida em mAh é `RBATCAP >> 2`, a de projeto é `BATCAP` como está, e a saúde é
a razão entre as duas, com teto de 100 %. O par só é publicado ao iOS (`AppleRawMaxCapacity`,
`NominalChargeCapacity`, `DesignCapacity` e a carga restante estimada pelo nível) se for plausível: projeto
entre 1000 e 6000 mAh e cheia aprendida entre 50 % e 110 % do projeto. Par implausível não publica nada, para
não fingir saúde de 100 % nem mostrar número inventado. O log imprime sempre os crus, os decodificados e o que
foi publicado, para separar escala errada de bateria gasta e de recusa por plausibilidade. Não roda aprendizado
de capacidade, não reescreve `RBATCAP` e não aplica a compensação de temperatura do nível que a Motorola usa
antes de publicar a cheia: o número é o do registrador, sem correção.

Ciclos continuam desconhecidos e não são publicados: lê-los escreve o seletor MONOUT (0x0C), que também carrega
o bit de habilitação do aprendizado.

**Só bancada:** o teste de conversão passa, com bateria nova (3500/3500 mAh), bateria gasta (2800 mAh),
barramento em uns e cheia muito abaixo do projeto recusados. **Não sabido:** os valores crus reais no aparelho,
se decodificam perto de 3500/3500 mAh e batem com o `charge_full` de 3.500.000 µAh que o TWRP mostrou em
2026-12-31, e o que Ajustes > Bateria > Saúde mostra com eles.

## Uso por aplicativo e armazenamento (2026-12-31, só compila)

O uso de bateria por aplicativo do iOS 16.5 vem do registro de energia do userland (`aggregated`, banco
`CurrentPowerlog.PLSQL` em `/private/var/containers/Shared/SystemGroup/*/Library/BatteryLife/`). O `aggregated`
já roda neste port e `battery_test powerlog` já lista as tabelas do banco e a última linha das de contabilidade;
no redwood a página de uso chegou a listar aplicativos depois de cerca de uma hora, mas **no troika isso ainda
não foi conferido**: não se sabe se o banco é criado e alimentado, se as tabelas de contabilidade têm linhas,
nem se tempo de tela e percentuais fazem sentido. Não inventar contadores IOReport antes de medir o que o
powerlog coleta aqui.

Para o armazenamento, `battery_test storage` (novo, só leitura) imprime o `statfs` de `/`, `/private/var`,
`/Applications` e `/private/var/mobile` e os 20 maiores aplicativos, contêineres de dados e contêineres
compartilhados, com o identificador do contêiner quando dá para ler. A linha do kernel do `battery_test` também
passou a mostrar `battery_full_uah`, `battery_design_uah` e `battery_cycles` (0 é desconhecido). O programa
compilou como objeto arm64 contra o SDK 16.5; o link final entra na montagem da imagem. **Não sabido:** o que
Ajustes > Geral > Armazenamento do iPhone mostra no troika e se total e livre batem com `system_b` mais o
`/private/var` persistente em `userdata`.

## Fila da sessão (sem interação)

`core/userland/rc.jobs.cabo` roda a fila sem toque e sem puxar o cabo: `battery_test 1`, `battery_test storage`,
`battery_test powerlog`, abre Ajustes > Bateria, depois Saúde da Bateria, depois Armazenamento, com captura de
tela pela USB em cada página, e `battery_test 1` de novo. A imagem leva `s2mu106=1 s2mu106_health=1
restart_to=fastboot`. No log, conferir a linha `s2mu106: cable:` com o tipo classificado e os bytes crus do
MUIC, a linha de saúde com `RBATCAP`/`BATCAP` crus e o publicado, e a ausência de panic ou reinício sozinho.
Puxar o cabo, o ícone sem cabo e o carregador de parede ficam para sessão com o usuário. Se a URL de
Armazenamento não abrir a página certa, registrar o que abriu em vez de insistir na trava.

Imagem gerada em 2026-12-31 no desktop a partir de `2c40f29`, pela receita das outras frentes, com o ramdisk
remontado da árvore do `glmetal-root17` mais `battery_test` novo, `usbdropd`, `libhakios.sb.dylib` com o Remove
App, o job do `usbdropd` e `rc.jobs.cabo` como `etc/rc.jobs`: `xnu-troika-cabo-a.img`, 52.187.136 bytes,
SHA-256 `14a93cbbfabc0633e52974800e64ba14d48385566558029b74366317a5e4d66f`, idêntico no desktop e no MacBook
(`~/troika-cabo/`). Argumentos conferidos dentro da imagem: `s2mu106=1`, `s2mu106_health=1`, `usb_msc=1`,
`restart_to=fastboot`, `loader_return_after=600`, `cpus=7`, `bootcpu=4`, sem `metal=2`. A sessão confere
primeiro o console, o tipo do cabo e a saúde, e só depois o disco do `usb_msc` no computador, para uma falha do
MSC não esconder o resto. Nada foi bootado ainda.
