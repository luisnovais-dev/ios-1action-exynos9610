# Wi-Fi e Bluetooth no troika

Mesmo chip e mesmos endereços do A50: SCSC S620 (mx140) no próprio Exynos 9610. Driver:
`core/drivers/wifi/hakios.scsc.c`, ligado pelo boot-arg `scsc=N`. No troika, em 2026-12-28, o chip e o serviço WLAN
iniciaram ([resultado](#resultado-no-aparelho-2026-12-28)) e uma varredura passiva achou redes ([quinto teste](#quinto-teste-scsc5-uma-varredura-passiva)).
O Bluetooth respondeu e ouviu anúncios BLE ([sexto teste](#sexto-teste-scsc7-e-scsc8-bluetooth)).
No iOS, conectou a uma rede WPA2 e o Safari abriu uma página ([sétimo teste](#sétimo-teste-scsc6-no-ios)).
Bluetooth dentro do iOS não foi testado.

## O que difere do A50

| Item | troika | O que foi feito |
|---|---|---|
| `abox_rmem` | só 4 MB em 0xE9400000 (no A50, 40 MB) | o loader reserva 0xEA400000 + 24 MB (memória com o chip e palavra de guarda) |
| `.hcf` | `/vendor/etc/wifi/mx140/conf/leman_s620_troika_dualfem/` | script de extração; `scsc_conf=` para ler do `vendor` |
| Base regulatória | não há `slsi_reg_database.bin` no `vendor` | regra fixa: canais 1 a 11, 20 dBm (`a50-scsc-country.py --2g4`) |
| Endereço Wi-Fi | `androidboot.wifimacaddr` nos bootargs de fábrica | o script grava `core/fw-wifi/mac.info` a partir do seu `live-fdt.dtb` |
| Configuração | | `CONFIG_HAKIOS_SCSC`, `WIFI_STA`, `BCM4361_BT` (nó de Bluetooth do iOS), como no A50 |

Nenhuma partição é escrita. Do `vendor`, só leitura.

## Extrair os arquivos

    cd core
    tools/troika-scsc-fw.py /caminho/troika/firmware/XT2013-1_TROIKA_*.xml.zip \
        --dtb /caminho/troika/partitions/live-fdt.dtb --country BR \
        --kernel /caminho/kernel_motorola_exynos9610

`core/fw-scsc/` e `core/fw-wifi/` ficam fora do git. Não publicar, nem imagens feitas com eles.

`--kernel` é o fonte GPL do aparelho ([vizPilot](https://github.com/vizPilot/kernel_motorola_exynos9610), branch
`twelve`), de onde sai o `scsc_ka.bin` (`platform_mif_9610.c`, o único arquivo dele que o script lê). Em 2026-12-27
o script rodou inteiro com o firmware de fábrica e esse arquivo: `scsc_ka.bin` com 58 palavras (232 bytes).

## Primeiro teste: `scsc=1` (só leitura)

Serve a imagem `hello`, sem armazenamento e sem firmware. Os argumentos dados ao `mkimage.sh` entram por cima dos do defconfig, pelo nome (desde o commit 9729f3c):

    cd core
    make loader-open                 # o loader também mudou (reserva a memória do chip)
    make troika_defconfig && LC_ALL=C make kernel
    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika-scsc.img \
        tmu9610=3 tmu_log=5 exynos_keys=2 scsc=1
    fastboot boot xnu-troika-scsc.img

Só `fastboot boot`, nunca `flash`. Ler o log no TWRP como em [BOOT.md](BOOT.md). Esperado:

| Linha | Significado |
|---|---|
| `scsc: the SCSC S620 (Wi-Fi, Bluetooth), 1 step(s)` | o driver entrou |
| `scsc: 1: PMU WLBT_CTRL_NS (0x11860050) = ...` e as outras dez | o PMU responde |
| `scsc: 1: WLBT is powered` / `not powered` | estado deixado pelo bootloader |

Anote os valores. O `scsc=1` não toca no mailbox (no A50 essa leitura, com o chip desligado, travou o aparelho).

## Segundo teste: `scsc=2` (liga a energia do chip)

Mesma imagem com `scsc=2`. Depois de 20 s, liga o WLBT sem iniciar o processador dele e lê o mailbox. Esperado:
`scsc: 2: the mailbox answers with WLBT powered`. Se travar, segure power: a imagem estava só na RAM. A palavra de
guarda em 0xEBBFF000 evita repetir o passo se a RAM sobreviver ao reinício (não confirmado na Motorola).

## Terceiro teste: `scsc=3` sem `scsc_ka.bin` (lê o firmware do `vendor`)

O armazenamento já lê no aparelho ([UFS.md](UFS.md), testes A e B), então este teste pode ser feito agora, também
com a imagem `hello`. Precisa do seu `ufs_native_ref_fnv` (não commitar nem publicar a imagem nem o valor):

    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika-scsc3.img \
        cpus=1 tmu9610=3 tmu_log=5 ufs_native=4 ufs_native_soc=exynos9610 ufs_native_ref_fnv=SEU_VALOR \
        scsc_conf=leman_s620_troika_dualfem scsc=3
    fastboot boot xnu-troika-scsc3.img

O `mkimage.sh` acrescenta `ufs_native_ro=1`. Esperado, uns 20 s depois do início:

| Linha | Significado |
|---|---|
| `ext4: vendor: ...` e `ext4: vendor:/etc/wifi/mx140.bin: 1835952 bytes ...` | o driver leu o firmware do aparelho |
| `scsc: 3: not started, nothing of the chip written: mx140.bin read (...), fw/scsc_ka.bin missing` | **objetivo**: parou antes de tocar no chip |

O tamanho é o do firmware de fábrica; se o aparelho recebeu uma atualização, pode diferir. O driver procura
`vendor`, `vendor_a`, `vendor_b`, nessa ordem, e portanto lê `vendor_a` mesmo com o slot b ativo.

## Resultado no aparelho (2026-12-28)

Imagem `hello`, um núcleo, `ufs_native_ro=1`. Os três logs terminam no pânico `initproc failed to start`, que também
aparece em logs de outros testes com a `hello`; nenhum parou no driver.

| Teste | O que o log mostra |
|---|---|
| `scsc=1` | `WLBT_CTRL_NS` 0x3804a0 (PWRON 0, RESET_SET 0, MASK_PWR_REQ 0), `WLBT_CTRL_S` 0, `CENTRAL_SEQ_WLBT_STATUS` 0: o bootloader deixa o WLBT sem energia e com o reset solto |
| `scsc=2` | `WLBT_CTRL_NS` passa a 0x3c04a0; o mailbox é lido sem travar, com `INTMR`, `INTSR` e `ISSR0-3` em 0 |
| `scsc=3` | `vendor:/etc/wifi/mx140.bin`, 1835952 bytes em 66 ms; UFS sem erros e sem escritas; parou em `fw/scsc_ka.bin missing` |

Ressalvas sobre o `scsc=2`:

- O bit 1 (PWRON) de `WLBT_CTRL_NS` continua 0 depois do passo. A frase `the mailbox answers with WLBT powered` é do
  driver, que não confere esse bit: o que o teste prova é que a leitura do mailbox retornou.
- Mudaram os bits 18 (o `MASK_PWR_REQ`, escrito pelo driver) e 22 (não escrito pelo driver; sentido desconhecido).
- Só zeros não distingue um bloco ligado e zerado de um que não responde de verdade. A primeira prova forte será o
  `CFG_REQ` do passo 3, com o chip iniciado.

O `scsc=3` confere o tamanho do `mx140.bin`, não o conteúdo.

## Quarto teste: `scsc=3` com o patch embutido (inicia o chip)

A imagem `hello` não tem `fw/`, então o `scsc_ka.bin` pode ir dentro do kernel, por um cabeçalho fora do git:

    cd core
    tools/troika-scsc-fw.py /caminho/troika/firmware/XT2013-1_TROIKA_*.xml.zip \
        --kernel /caminho/kernel_motorola_exynos9610 --embed
    make troika_defconfig && LC_ALL=C make kernel

O `--embed` grava `core/drivers/wifi/hakios.scsc_ka.h`. **O kernel e as imagens feitos com ele não podem ser
distribuídos** (trazem código GPL da Samsung junto do XNU). Para voltar ao normal, apague o cabeçalho e recompile.

Depois, o mesmo comando do terceiro teste. Este **é o primeiro que escreve no chip**: liga o WLBT, carrega o
`mx140.bin` e inicia o processador dele. Só `fastboot boot`; se travar, segure power. Esperado no log:

| Linha | Significado |
|---|---|
| `scsc: 3: no fw/scsc_ka.bin: the keep-alive patch built into this kernel (58 words)` | o cabeçalho entrou |
| `scsc: 3: the shared DRAM at 0xea400000 ...` e `mailbox ISSR0-3 ...; WLBT_START next` | memória e mailbox prontos |
| `scsc: 3: CFG_REQ after N ms` | **objetivo**: o chip ligou e pediu a configuração |
| `scsc: 3: no CFG_REQ in 1 s (...)` | não ligou; guarde os valores dessa linha |
| `scsc: 3: configured (...)` e o que vier depois | o driver espera a resposta do firmware |

**Passou no aparelho** (2026-12-28, [log](logs/2026-12-28-wifi4-console.log)):

- `CFG_REQ after 2 ms`, `CFG_ACK` dado; o `mx140.bin` de fábrica (S620_E9610, de 2021-04-19) veio do `vendor`.
- `MM_START_IND` (o firmware do chip roda) e `SM_MSG_START_CFM` (o serviço WLAN iniciou).
- Registro de panic do chip zerado nas 16 leituras, até +8 s. Depois disso o log não diz nada sobre o chip.
- As linhas `scsc: 4:` e `scsc: 6:` aparecem já no `scsc=3`: são rótulos do driver. Os MIB (`.hcf`) do `vendor` foram
  aceitos, porque vão junto do início do serviço.

O `scsc=3` faz a própria sequência de energia, então o chip funciona no troika. O bit PWRON visto no `scsc=2`
continua sem explicação, mas não impede nada.

## Quinto teste: `scsc=5` (uma varredura passiva)

Mesmo kernel e mesmo comando do quarto, trocando `scsc=3` por `scsc=5`: inclui o `scsc=4` (uma interface) e varre os
canais só escutando. Os `.hcf` vêm do `vendor`. Na `hello` não há `scsc_country.bin` nem `mac.info`: o firmware fica
sem país e o endereço é o de diagnóstico, o que não impede escutar. **O log traz nomes e endereços das redes
vizinhas: não publicar sem apagá-los.**

**Passou no aparelho** (2026-12-28, [trecho do log, sem nomes nem endereços](logs/2026-12-28-wifi5-varredura.log)):
`MLME_ADD_VIF_CFM result 0`, `MLME_ADD_SCAN_CFM result 0`, três redes (canais 6 e 11, -56 a -66 dBm) e
`MLME_SCAN_DONE_IND`. O log saiu ao vivo pela USB no Mac (`usb_gadget=5`, [USB.md](USB.md#ler-no-mac)) e o aparelho
voltou sozinho ao fastboot (`restart_to=fastboot`). A imagem `hello` termina no pânico `initproc failed to start`, como
nos testes anteriores.

    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika-scsc5.img \
        cpus=1 tmu9610=3 tmu_log=5 usb_gadget=5 ufs_native=4 ufs_native_soc=exynos9610 ufs_native_ref_fnv=SEU_VALOR \
        scsc_conf=leman_s620_troika_dualfem scsc=5 restart_to=fastboot

No macOS, o `debugfs` que o script de extração usa vem de `brew install e2fsprogs` (em
`/opt/homebrew/opt/e2fsprogs/sbin`, fora do `PATH`).

## Sexto teste: `scsc=7` e `scsc=8` (Bluetooth)

Mesma imagem `hello` do quinto teste, trocando o passo. Os dois **passaram no aparelho** (2026-12-28,
[trecho do log, sem endereços](logs/2026-12-28-wifi6-bluetooth.log)). Os dois passam antes pelo `scsc=6`, então
registram o `en0` e fazem uma varredura (2 e 4 redes).

| Passo | O que o log mostra |
|---|---|
| `scsc=7` | `en0` registrado; `HCI Reset` com status 0 |
| `scsc=8` | firmware BT iniciado (`START_CFM`), busca BLE passiva com 250 anúncios, transporte H4 para o iOS publicado |

O transporte do iOS só foi publicado: nenhum `bluetoothd` o usou. O endereço Bluetooth ainda é o de diagnóstico.

## Sétimo teste: `scsc=6` no iOS

**Passou no aparelho** (2026-12-28, [trecho do log, sem nomes nem endereços](logs/2026-12-28-wifi7-ios.log)): pelos
Ajustes, com o toque físico, o usuário entrou numa rede WPA2 de 2,4 GHz e o Safari abriu `google.com`.

A imagem é a do `/var` persistente ([INSTALACAO.md](INSTALACAO.md#privatevar-persistente)), com o mesmo loader e o mesmo
ramdisk (`tools/bootimg-parts.py`, [IMAGENS.md](IMAGENS.md#no-macos)), o kernel com o patch embutido e, além dos
argumentos dela:

    himax=1 himax_div16=1 himax_scale=15 himax_lift=1 scsc=6 wifi=1

O `.mx140.bin` e os `.hcf` vêm do `vendor`: o volume do sistema não muda. O XNU corta a linha de comando em 510
caracteres; para caber, saíram `tmu_log=` e `s2mu106=` (o nível da bateria não foi ligado) e `var_save_ms=0`.

O que ficou errado ou sem explicação:

| O quê | Observação |
|---|---|
| Os Ajustes chamam a rede WPA2 de WEP ("Weak Security") | a corrigir; provável causa na resposta do `hakios.apple80211.c`, não conferida |
| IP, máscara e roteador em branco nos Ajustes | há tráfego e a página abre; o `net_test` pediu o DHCP porque o `configd` não tinha serviço para o `en0` |
| Proxy HTTP aparece como "Manual" | o usuário não configurou; origem não conferida |
| `join failed (80)` duas vezes numa das redes | outra tentativa, em outro ponto de acesso, entrou |
| Bluetooth aparece como indisponível | esperado nesta imagem: sem `scsc=8` e sem os serviços `bluetoothd` e `BlueTool` no ramdisk (`BT=1`) |
| Endereço Wi-Fi | o de diagnóstico: o driver não recebeu o de fábrica (`mac.info` só existe em `fw/`) |

## O que ainda falta para cada passo

| Passo | Situação |
|---|---|
| `scsc=1`, `scsc=2` | nada falta: `hello` |
| `scsc=3` sem `scsc_ka.bin` | nada falta: `hello` e UFS (leitura) |
| `scsc=3` a `5` (passaram) | kernel com o patch embutido (quarto teste), `hello` e UFS; ou `scsc_ka.bin` em `fw/` de uma imagem APFS |
| `scsc=6` (en0, redes, WPA2) e Ajustes do iOS | passou |
| `scsc=7`, `8` (Bluetooth) | passaram na `hello`; com `bluetoothd` precisa do iOS |

## Pendências

- Corrigir o que o sétimo teste deixou errado nos Ajustes.
- **Usar o Bluetooth pelo `bluetoothd`** precisa do iOS com os serviços de Bluetooth (`BT=1` no `build.sh`): não testado.
- Bluetooth usa um endereço de diagnóstico (`02:50:...`) no BHCS; o de fábrica está em `androidboot.btmacaddr` e
  ainda não é usado.
- 2,4 GHz visto no aparelho; 5 GHz preparado (tabela brasileira, DFS passivo, taxas OFDM), falta testar.
- Auto-join de redes conhecidas: ainda não testado. Nos logs de 2026-12-28/29 não se viu reconexão antes de abrir os
  Ajustes; o `ios-hyper` tem um gancho (`components/wifi/inject_wifid.c`) para o Wallet/`passd` e para o `AlreadyAssoc`
  que pode ser referência (ver [REFERENCIAS.md](REFERENCIAS.md)).

## Preparado em 2026-12-29 (só compila; falta testar no aparelho)

O aparelho não estava livre nesta sessão. Nada nesta seção foi visto no aparelho; o que está abaixo só compila e
teve a lógica de preferências de um dos pontos exercitada fora do aparelho.

- **Elementos do beacon no estado da estação** (`1a5b058`): `scsc_state()` copia `elements` e `elements_length` do
  `hip_target`. Antes, a rede atual chegava ao `apple80211` com o bit de privacidade e sem o RSN, o que explica a
  leitura de WEP; o log de diagnóstico das respostas (`bfb3b0d`) registra `AUTH_TYPE` e `CURRENT_NETWORK` sem nomes
  nem endereços. Em `95654e1`, `give_network` também trata `elements_length` zero do chamador como sala total (em vez
  de devolver zero elementos) e limita a leitura ao tamanho de `elements` (como no `ios-hyper`).
- **Serviço de Wi-Fi no `preferences.plist`** (`dc06811`): o template de `build.sh` e o comando `net_test wifi-service`
  (chamado em `/etc/rc` antes do `launchd` e no início do job `com.hakios.wifi`) criam o serviço `en0` "Wi-Fi"
  (IPv4 DHCP, IPv6 automático, proxy padrão) quando não existe um para o `en0`. Sem ele, o configd só criava o serviço
  minutos depois; era a causa provável do IP em branco e do proxy "Manual". Adaptado de
  `Scion-Project/scion-kernel`, `tools/ios27/wifi/63-wifi-netservice.sh` (MIT-0); créditos em
  [REFERENCIAS.md](REFERENCIAS.md#wi-fi-bluetooth-e-airdrop-2026-12-29).
- **5 GHz e regra brasileira** (`2845d37`): o SCSC anuncia e varre 35 canais (2,4 GHz 1–11 e 5 GHz 36–48, 52–64,
  100–140, 149–165), com DFS passivo; a associação em 5 GHz usa só as taxas OFDM. `tools/a50-scsc-country.py --br`
  gera `fw/scsc_country.bin` com a tabela de `WIFI-MELHORIAS.md` (Anatel 14.448/2017 e wireless-regdb); o arquivo
  fica fora do git e entra no `fw/` da imagem. A varredura passiva `scsc=5` (`hello`) também foi estendida aos 35
  canais. Ainda sem teste no aparelho.
- **Varredura dirigida por SSID** (`6b0be2c`): `hip_send_scan` põe o IE de SSID pedido (0, tamanho, nome)
  antes do timing e da lista de canais, na ordem de `slsi_mlme_add_scan()`/`slsi_set_scan_params()` do kernel público
  da Samsung (só para conferir o formato). Antes o `scsc_scan` só anotava o tamanho do nome; redes ocultas ficam
  alcançáveis pelo pedido dirigido. Sem teste no aparelho.
- **PEDIDO DE VARREDURA mais novo/validado** (`26107d8`): `set_scan` aceita `req_len` maior que a estrutura de
  16.5 (lê só o começo, como no `ios-hyper`) e devolve `EINVAL` para `ssid_length`, `channel_count` ou `name_count`
  fora dos limites em vez de ignorar silenciosamente. Sem teste no aparelho.
- **Respostas que faltavam** (`2845d37`): `COUNTRY_CODE` (51) é guardado e devolvido (inspirado no overlay do
  `xiongnemo/hakios-alioth`; o país do rádio continua o de `scsc_country.bin`); `RSSI_BOUNDS` (106) responde
  `1, -95, -20, -85` (adaptado de `ios-sapphire` 0297 e da nota do `scion-kernel`); antes ambos eram recusados e o
  `wifid` repetia o 51.
- **Piso de ruído e SNR** (`9e5bb4b`): os resultados de rede levam `noise_known=1`, piso de -95 dBm e SNR =
  RSSI − piso, como fazem o `ios-hyper` e o overlay do alioth; sem isso o iOS 16.5 podia ficar com uma barra só de
  sinal. O pedido 17 (`NOISE`) passou a ser respondido no mesmo formato do 16 (`RSSI`), com o mesmo piso de
  `-95 dBm`, para o `wifid` que perguntar o ruído. Sem teste no aparelho.
- **Evento 39 (`RSSI_CHANGED`)** (`3575c01`): no link-up é postado o evento 39 com RSSI, RSSI por
  núcleo, SNR e ruído (layout de 0xb4 bytes do overlay do alioth), que é de onde o `wifid` tira as barras do Wi-Fi na
  barra de status. Fica ligado por padrão (`wifi_rssi_event=0` desliga), é enviado no link-up e repetido a cada 5 s
  enquanto a estação está conectada. Sem teste no aparelho.

Ainda não feito ou não verificado: teste no aparelho das correções acima, WPA3/PMF, 802.1X, VHT/40/80 MHz, endereço
de fábrica no Wi-Fi, economia de energia, varredura em segundo plano/roaming e coexistência com Bluetooth. Ganchos de
AirDrop e Bluetooth: [airdrop.md](sessoes/airdrop.md) e [bluetooth.md](sessoes/bluetooth.md).
