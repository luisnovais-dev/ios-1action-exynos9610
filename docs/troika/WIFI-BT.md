# Wi-Fi e Bluetooth no troika

Mesmo chip e mesmos endereços do A50: SCSC S620 (mx140) no próprio Exynos 9610. Driver:
`core/drivers/wifi/hakios.scsc.c`, ligado pelo boot-arg `scsc=N`. No troika, em 2026-12-28, o chip e o serviço WLAN
iniciaram ([resultado](#resultado-no-aparelho-2026-12-28)) e uma varredura passiva achou redes ([quinto teste](#quinto-teste-scsc5-uma-varredura-passiva)).
O Bluetooth respondeu e ouviu anúncios BLE ([sexto teste](#sexto-teste-scsc7-e-scsc8-bluetooth)).
No iOS, conectou em WPA2 a 2,4 e 5 GHz e navegou (ping, DNS, HTTP; [décimo primeiro teste](#décimo-primeiro-teste-v24-no-aparelho-2026-12-29)). Na **v29** (2026-12-30), o `configd` configurou o serviço semeado, o IP foi publicado nele, DNS/HTTP deram 200 e o `return` não deu panic ([décimo segundo teste](#décimo-segundo-teste-v29-no-aparelho-2026-12-30)); falta a conferência visual dos Ajustes.
O Bluetooth dentro do iOS foi testado nas bt1/bt2 (H4, `BlueTool` e `bluetoothd` como `mobile`); a bt7 (quirks do
`ios-hyper`: `0x2007`/`0x204a`/lista QCA locais, bits LE do `0x1002`, eventos `0xff` descartados) completou o init
HCI, habilitou o scan LE e estabeleceu uma conexão ACL no aparelho em 2026-12-30 (ver
[o teste](#teste-da-bt7-no-aparelho-2026-12-30)); falta pareamento/UI, áudio e coexistência longa.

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
A preparação offline de 2026-12-29 (adiante e em [sessoes/bluetooth.md](sessoes/bluetooth.md)) usa o endereço de
fábrica e monta um ramdisk com `bluetoothd`/`BlueTool`; ainda não foi testada no aparelho.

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

## Oitavo teste: v9 no aparelho (2026-12-29)

Imagem `xnu-troika-wifi-v9.img` (SHA-256 `38985e8e…`), `fastboot boot` pela RAM, slot `b`; nenhuma partição
gravada. O aparelho ficou ligado na v9 quando o acesso foi interrompido; os logs brutos e as capturas de tela estão
na pasta local privada `troika/wifi/v9-20261229/` (removido em 2026-12-30 depois do trecho publicado), fora do git. Trecho anonimizado em
[logs/2026-12-29-wifi-v9-ios.log](logs/2026-12-29-wifi-v9-ios.log).

**Visto no aparelho:**

- Regra brasileira e 5 GHz: `MLME_SET_COUNTRY_REQ BR, DFS region 1, 5 rules: 0`; varredura inicial
  `MLME_ADD_SCAN_REQ active, 35 channel(s), 15 passive`, `scan done, 14 network(s)`, achando redes de 2,4 e de
  5 GHz (5220 e 5520 MHz).
- WPA2 e endereço de fábrica: `scsc: the phone's address, from fw/mac.info: 8c:f1:12:..:..:..`, `joined (WPA2),
  link up`, DHCP recebido; `State:/Network/Interface/en0/AirPort` com `AUTH_TYPE = { AUTH_LOWER = 1; AUTH_UPPER
  = 8; }`. A página de Wi-Fi dos Ajustes mostrou a rede conectada com cadeado e sem "Weak Security".
- Auto-join: a rede salva do ramdisk associou **sem toque meu**; a rede apareceu conectada nos Ajustes. O
  `ios-hyper` documenta um gancho para Wallet/`passd` e `AlreadyAssoc`; aqui não foi necessário.
- DHCP: `net_test: waitaddr en0: an address after 42.3 s`; `net_test` viu `ConfigMethod=DHCP` com endereço,
  roteador e DNS do DHCP no `State`, e IPv6 automático.
- **Nos Ajustes, IP/máscara/roteador apareceram em branco e o proxy como "Manual".** O serviço dinâmico criado pelo
  configd (`Type=IEEE80211`, só em `State`) foi o que recebeu o DHCP; o serviço semeado pelo `net_test` (em
  `Setup`) tinha `Type=Ethernet` e `Proxies = { ExceptionsList, FTPPassive }`, e era o que a tela mostrava.
- **A internet não funcionou nesta execução:** `wifi ping` ao gateway 0/4, `wifi dns` sem resposta (servidor do
  DHCP e 8.8.8.8), `wifi tcp 1.1.1.1:80` sem conexão. `wifi stat`: 789 quadros enviados, 1276 erros de saída; TCP
  com 539 timeouts de retransmissão. No SCSC, `MA_UNITDATA_CFM` (0x1100) trouxe status 1 e 2 (retry limit / tx
  lifetime) nos primeiros quadros, todos IPv6 multicast (`type 86dd`). ARP e DHCP, que vão por `MLME_SEND_FRAME`,
  foram respondidos.
- As linhas `printf` de `apple80211` não apareceram no `log` do loader; elas ficam no msgbuf, despejado no
  `return`/fim da execução, que não foi enviado.

## Nono teste: v10 no aparelho (2026-12-29)

Imagem `xnu-troika-wifi-v10.img` (SHA-256 `81f2ddba…`), `fastboot boot` pela RAM, slot `b`; nada gravado. Logs
brutos e telas em `troika/wifi/v10-20261229/` (removido em 2026-12-30 depois do trecho publicado) (privado); trecho anonimizado em
[logs/2026-12-29-wifi-v10-ios.log](logs/2026-12-29-wifi-v10-ios.log).

- Regra BR, 35 canais/15 passivos, 12 redes; auto-join WPA2; DHCP; `AUTH_TYPE` 1/8; endereço de fábrica do
  `fw/mac.info`.
- **Serviço:** `Setup:` e `State:` passaram a ter o **mesmo UUID** (o do serviço dinâmico do configd), ambos com
  `DeviceName=en0, Hardware=AirPort, Type=IEEE80211, UserDefinedName="Wi-Fi"` e sem `Proxies`; `State` tem IPv4
  DHCP e `Global/Proxies = {}`. **Ainda assim** os Ajustes mostraram IP/máscara/roteador em branco e proxy "Manual":
  o `net_test` viu `Setup: 1 keys` — só `Setup:/Network/Service/<uuid>/Interface`; **faltam**
  `Setup:/Network/Global/IPv4` (ServiceOrder) e `Setup:/Network/Service/<uuid>/IPv4`.
- **TX/internet ainda não funcionam no AP atual:** os primeiros dados são IPv4 unicast (`type 0800`); depois
  `data TX waits for a HIP slot` (fila 7→128), `data TX … not queued` (qfull), `TX confirm` status 1/2
  (`MA_UNITDATA_CFM` retry limit/lifetime). `wifi stat`: 149 enviados, 290 erros de saída, TCP 13 tentativas/0
  conexões/96 enviados/83 timeouts; `SCSC tx: calls 439 queued 149 (unicast 16 multicast 2); qfull 290; qmax 128;
  HIP no slot 138948`. Houve `left the network` e re-associação.
- O teste que funcionou em 28/12 rodava em **outro AP** (canal 6) e com o MAC de diagnóstico `02:50:...`; aqui o AP
  é outro (canal 2) e o MAC é o de fábrica. A UI mostra `Private Wi-Fi Address` ligada (`4A:3D:…`), que não é o
  endereço que o `net_test` viu no `en0` (`fw/mac.info`). Ainda não se sabe se o TX falha por causa do AP atual, do
  MAC privado ou de outra diferença.
- O `wifi stat` novo foi **cortado em 160 colunas** antes de cfm/slots; encurtar `scsc_counts`.
- `apple80211`/msgbuf ainda não capturados (sem `return`).

### v11 (preparada depois do teste da v10; só compila)

- **`wifi_publish` publicava só `Setup:/Network/Service/<uuid>/Interface`**: era por isso que o `net_test` via
  `1 keys` em `Setup` e os Ajustes ficavam sem IP e com proxy "Manual". Agora publica também
  `Setup:/Network/Service/<uuid>` (objeto do serviço), `IPv4` (DHCP), `IPv6` (automático), `DNS`,
  `Setup:/Network/Global/IPv4` (`ServiceOrder` só com o UUID ativo), `Setup:/Network/Interface/en0/AirPort`
  (`JoinMode=Automatic`) e não publica `Proxies` (proxy desligado). O `Interface` continua o que tem
  `en0`/AirPort/IEEE80211.
- **`scsc_counts` compacto**: cabe nas 160 colunas do console (`SCSC c… q… u… m… qf… cp… qx… now… ns… nf… pf…
  cfm ok/retry/life/other sl…`) e mostra antes do corte os cfm e os bits de slot.
- Imagem local `xnu-troika-wifi-v11.img` (SHA-256 `af3c6e28…`, `root-wifi-v4.apfs` `5639a63c…`). Sem teste no
  aparelho; o TX unicast continua a ser a incógnita a testar em outra rede.

### v12 (depois da v11; só compila)

- **16 slots HIP em vez de 4** (`HIP_SLOTS 16`): os logs da v10 mostram que o RX unicast funcionava (`data RX 151/590
  bytes type 0800`), então a chave pairwise está certa; o que travava era a fila de TX, com 4 slots apenas. Os slots
  ficam na região de controle de 64 KB do HIP4 (`hip_ref + 0x10A000`): 4 slot usavam 8 KB; 16 usam 32 KB, ainda
  dentro do espaço. O aviso de `sem slot` passou a sair a cada 4096 tentativas em vez de 1024.
- Imagem local `xnu-troika-wifi-v12.img` (SHA-256 `98293837…`), com o `root-wifi-v4.apfs` da v11. Sem teste no
  aparelho: testar primeiro o TX/internet (idealmente em rede conhecida) e os Ajustes (IP/proxy).

### v13 (depois da v12; só compila)

- **`UnifiHtActivated` só quando o AP anuncia HT**: o `hip_join_cmd` ligava o MIB `0x07fe` incondicionalmente; agora
  ele recebe `ht != NULL` (IE 45 do beacon) e só copia esse IE para o pedido de associação quando existe. O AP atual
  da v10 anunciava as 12 taxas g (`access point rates 12`), então as taxas não explicam o TX; a v12 (16 slots) continua
  a ser o teste principal, com esta correção de correção para APs sem HT.
- Imagem local `xnu-troika-wifi-v13.img` (SHA-256 `44be3463…`), com o mesmo `root-wifi-v4.apfs`.

### v14 (depois da v13; só compila)

- **Boot-arg `scsc_noht=1`**: força a associação sem HT (`UnifiHtActivated=0`, sem copiar o IE 45 do beacon). É um
  diagnóstico para o caso de o caminho de dados do AP atual falhar por HT; por padrão o comportamento é o da v13
  (HT só se o beacon o anuncia). Para testar, gerar uma imagem com `scsc_noht=1` nos argumentos do `mkimage.sh`.
- Imagem local `xnu-troika-wifi-v14.img` (SHA-256 `a238a6fd…`), mesmo `root-wifi-v4.apfs`.

### v15 (depois da v14; só compila)

- **Comando `msgbuf` no console USB**: despeja o buffer de `printf`/`IOLog` do kernel (onde estão as linhas de
  `apple80211`, inclusive `AUTH_TYPE`, `CURRENT_NETWORK`, `RSSI_BOUNDS`, `COUNTRY_CODE`, `NOISE` e as recusas) sem
  precisar mandar `return`. O `loader_return.c` ganhou `loader_log_dump_msgbuf()` e o `hakios.dwc3.c` o comando
  (documentado em [USB.md](USB.md)).
- Imagem local `xnu-troika-wifi-v15.img` (SHA-256 `868e4ce2…`), com o mesmo `root-wifi-v4.apfs`; inclui HT
  condicional, `scsc_noht=1`, 16 slots HIP, contadores compactos e o comando `msgbuf`.

### v16 (depois da v15; só compila)

- **`Setup` com `Type=Ethernet`, `State` com `Type=IEEE80211`**: referências reais do SystemConfiguration (o
  `preferences.plist` do próprio macOS e o script do scion) guardam o AirPort em `Setup` como `Ethernet`; o estado
  dinâmico é que reporta `IEEE80211`. O `wifi_publish` passou a publicar `Setup` com `Ethernet` (o `State` continua
  `IEEE80211`), o template/`wifi_service` voltou a `Ethernet` (sem `Proxies`) e a migração converte um serviço nosso
  antigo de `IEEE80211` para `Ethernet`. O harness de host passou (novo, migração e reexecução).
- Imagem local `xnu-troika-wifi-v16.img` (SHA-256 `e0ad3bb5…`), com `root-wifi-v5.apfs` (novo `net_test` e template).

### v17 (depois da v16; só compila)

- **Nome do driver/hardware (`get` 43/44)**: ainda dizia `hakios: ath11k for the WCN6750` (do port Qualcomm); agora
  responde `hakios: SCSC S620 (troika)`.
- Imagem local `xnu-troika-wifi-v17.img` (SHA-256 `1d341ba4…`), mesmo `root-wifi-v5.apfs`.

### v18 (depois da v17; só compila)

- **`Setup` completo também quando o configd já tem o serviço**: no caminho em que `wifi()` encontra um
  `Setup:/Network/Service/<uuid>/Interface` com `DeviceName=en0` e já há endereço, ele agora extrai o UUID e chama
  `wifi_publish(uuid)` antes de retornar; antes só o fallback (sem serviço do configd) publicava o `Setup` completo, e
  um serviço reconhecido cedo podia ficar sem `Global/IPv4`/`IPv4`/serviço.
- Imagem local `xnu-troika-wifi-v18.img` (SHA-256 `971ba3f7…`), com `root-wifi-v6.apfs` (novo `net_test`).

### v19 (depois da v18; só compila)

- **Roteador e DNS reais no `wifi_publish`**: antes ele assumia gateway `x.y.z.1` e DNS = gateway; agora lê
  `State:/Network/Global/IPv4` (`Router`) e `State:/Network/Service/<sid>/DNS` (`ServerAddresses`) do configd e usa
  esses valores (com os fallbacks antigos só quando não há estado). Assim IP/proxy/DNS ficam certos também em redes
  cujo gateway não termina em `.1` ou cujo DNS é outro.
- Verificado em harness de host com o `SCDynamicStore` mockado: 12 chaves publicadas; `Setup` com `Type=Ethernet`,
  `Global/IPv4` com `ServiceOrder` do UUID ativo, objeto do serviço, `IPv4`, `IPv6` e `Interface`; `State` com
  `Type=IEEE80211`; com um estado falso de router e DNS, os valores do estado foram usados no `State` e `Setup`.
  O harness foi local (não fica no repositório).
- Imagem local `xnu-troika-wifi-v19.img` (SHA-256 `ab6a9392…`), com `root-wifi-v7.apfs` (novo `net_test`).
- Variante pronta para o teste A/B de HT: `xnu-troika-wifi-v19-noht.img` (SHA-256 `cea012d7…`), a mesma v19 com
  `scsc_noht=1` nos boot-args (associa sem HT). Se o TX falhar na v19 normal, testar esta sem remontar imagem.

### v20 (depois da v19; testada no aparelho — ver o décimo teste)

- **Preserva a ordem dos outros serviços** em `Setup:/Network/Global/IPv4`: `wifi_publish` agora lê o
  `ServiceOrder` existente e coloca o UUID do Wi-Fi em primeiro, mantendo os demais (antes sobrescrevia com só ele).
  Verificado no harness de host: com um `OTHER-UUID` existente, a lista saiu `[uuid do Wi-Fi, OTHER-UUID]`.
- Imagem local `xnu-troika-wifi-v20.img` (SHA-256 `5e0448a0…`), com `root-wifi-v8.apfs`.
- Variante sem HT da v20: `xnu-troika-wifi-v20-noht.img` (SHA-256 `7e8f3272…`), mesmo `root-wifi-v8.apfs` com
  `scsc_noht=1` nos boot-args.

### v21 (depois da v20; só compila)

- **DNS do DHCP quando o serviço é o semeado do `Setup`**: o `wifi_publish` lia
  `State:/Network/Service/<sid>/DNS`; como `sid` pode ser o UUID semeado do `Setup` e o DNS do DHCP viver no
  serviço dinâmico do `configd` (outro UUID), o DNS caía no gateway. Agora, se não houver `ServerAddresses` no
  `sid`, tenta o `PrimaryService` de `State:/Network/Global/IPv4` antes de cair no gateway.
- Verificado em harness de host com `SCDynamicStore` mockado: (1) `sid` sem DNS e `PrimaryService=DYN` com DNS
  `<DNS1>/<DNS2>` → o DNS publicado é o do `DYN`; (2) sem DNS nenhum → gateway; 12 chaves,
  `PrimaryService`/`ServiceOrder` corretos, `Setup` Ethernet/`State` IEEE80211, sem `Proxies`. Os endereços do
  harness são fictícios; o harness é local e não fica no repositório.
- Imagem local `xnu-troika-wifi-v21.img` (SHA-256 `3c458458…`), com `root-wifi-v9.apfs` (novo `net_test`); mesmo
  kernel da v20. Só compila; falta testar no aparelho, de preferência numa rede com DNS diferente do gateway. A
  `v20-noht` continua como variante sem HT.

### v22 (depois da v21; só compila)

- **`PHY_MODE` (14) e `NSS` (353) no `apple80211`**: nos logs da v20 o `wifid` pedia 14 (12 bytes) e 353 e
  recebia `-3903` em `maxInterfacePHYRate`/`maxInterfaceNumberOfSpatialStreams`. O driver agora responde 14 com
  `{ version = 1, phy_mode = 11A|11B|11G|11N, active_phy_mode = 11N (ou 11A/11G sem HT) }` e 353 com `nss = 1`
  pelo `req_val` (e pela estrutura de 8 bytes quando `req_len >= 8`; no iOS o pedido veio com 0 bytes). Os
  formatos foram conferidos no header público do OpenIntelWireless/itlwm e no ForbiddenItlwm (créditos em
  [REFERENCIAS.md](REFERENCIAS.md#wi-fi-bluetooth-e-airdrop-2026-12-29)); nada do código deles foi copiado.
- Build: `make-kernel` compilou (`sync-drivers` copiou o driver para a árvore; o aviso de symbol-set é o esperado).
  Imagem local `xnu-troika-wifi-v22.img` (SHA-256 `c2a03b47…`), com o mesmo `root-wifi-v9.apfs` da v21 (fallback
  de DNS) e o restante igual à v20. Só compila; falta testar no aparelho. Se os Ajustes/estatísticas mostrarem algo
  estranho, o `msgbuf` deve mostrar `apple80211: wifid gets 14/353 ... answered`.

### v23 (depois da v22; só compila)

- **Resumo `apple80211` no retorno**: `hakios_apple80211_summary()` só era chamado no stop do driver Qualcomm
  (`hakios.wifi.c`); no troika o `hakios_wifi_stop` é stub e o resumo nunca saía. Agora `loader_return()` chama o
  resumo (idempotente) e `hakios.stubs.c` tem o stub para builds sem `WIFI_STA`. O `return`/`msgbuf` do próximo
  teste inclui `apple80211: in this run: ...` com contagens e a última recusa de cada pedido (inclusive 14/353).
- **Patch 1001 aplicável de novo**: o `e0e5665` adicionou `loader_log_dump_msgbuf` ao `xnu/files` sem atualizar o
  patch `1001-avf-psci-system-off.patch`, que deixava de aplicar numa árvore nova. O hunk do `loader_return.c` foi
  regenerado contra o arquivo atual; teste em árvore temporária: os patches 1001, 1502, 1503, 1504, 1506, 1507,
  1509, 1520 e 1525 aplicam em ordem sobre o `loader_return.c` rastreado com o resumo.
- **`xnu/apply.sh` completo** rodou numa árvore temporária limpa: XNU 8796.121.2 + 82 arquivos alterados + 95 novos
  + 126 drivers, 38 patches numerados; o `loader_return.c` gerado contém `loader_log_printf` e a chamada do resumo.
- Build: `make-kernel` compilou; imagem local `xnu-troika-wifi-v23.img` (SHA-256 `be6993bf…`), com o mesmo
  `root-wifi-v9.apfs` e o restante igual à v22. Só compila; falta testar no aparelho.

### v24 (depois da v23; testada no aparelho — ver o décimo primeiro teste)

- **DNS do `PrimaryService` tem prioridade**: no `wifi_publish`, quando o `PrimaryService` do configd é outro
  serviço, o DNS dele é tentado antes do nosso `sid` (que pode guardar um valor antigo depois de um renew do
  DHCP); depois o nosso `sid`, depois o gateway. Harness de host: três cenários PASS — DNS só no
  `PrimaryService`; sem DNS nenhum → gateway; ambos com DNS → vence o do `PrimaryService`. Continua com 12 chaves,
  `ServiceOrder` preservado, sem `Proxies`.
- Imagem local `xnu-troika-wifi-v24.img` (SHA-256 `f4d48eca…`), com `root-wifi-v10.apfs` (novo `net_test`) e o
  kernel da v23 (resumo no retorno + `PHY_MODE`/`NSS`). Testada no aparelho (décimo primeiro teste).

### v25 (depois da v24; só compila)

- **Resumo `apple80211` fora do `loader_return`:** na v24 o `return` panicou em
  `Console I/O from interrupt-disabled context @serial_console.c:168`, porque o resumo chamado no
  `loader_return()` usa `printf` com as interrupções já desligadas. Agora a chamada saiu do `loader_return` e foi
  para o stub de `hakios_wifi_stop()` — o stop normal (`return`/timer, em thread, antes do loader_return) —, e o
  caminho de panic (`hakios_wifi_quiesce`) fica sem o resumo. O stub para builds sem `WIFI_STA` continua.
- **Fallback DHCP publica no serviço semeado:** na v24, sem serviço do `configd`, o `dhcp("en0")` devolveu um UUID
  do IPConfiguration (`9164…`) e o `wifi_publish` publicou nele; as preferências/Ajustes apontam para o serviço
  semeado (`5C10…`), que ficou sem IPv4/State — daí IP/máscara/roteador em branco e proxy "Manual". Na v25 o
  fallback publica no UUID do `Setup:/Network/Service/*/Interface` de `en0` se existir, senão no UUID semeado
  (`5C10…`), compartilhado com `wifi_service()`. A escolha ficou em `wifi_setup_en0_service()`, testada no host
  (`wifi_setup_test`): serviço de en0 escolhido entre en0/en1, ausência de en0, de chaves, de sessão do configd e
  interface malformada caem no UUID semeado, e o último en0 vence — todos PASS; os três cenários de DNS do
  `wifi_publish` continuam PASS.
- Build: `make-kernel` compilou; imagem local `xnu-troika-wifi-v25.img` (SHA-256 `9161f17f…`), com
  `root-wifi-v11.apfs` (novo `net_test`) e os mesmos boot-args da v24. Só compila; falta testar no aparelho.

### v26 (depois da v25; só compila)

- **Varreduras parciais preservam as redes dos canais não varridos:** no v24, depois da varredura completa de 35
  canais (14 redes, 5 GHz incluídas), o `wifid` pediu uma varredura de 3 canais (10 redes) e depois de 1 canal
  (4 redes); `hip_scan_cmd()` zerava `hip_bss_n` em toda varredura, então a lista de `SCAN_RESULT`/Ajustes encolhia
  e as redes de 5 GHz sumiam até desligar/religar o Wi-Fi (que força os 35 canais). Agora, quando a varredura é
  ampla (`hip_scan_ssid_length == 0`) e cobre só parte dos canais (`hip_scan_n < HIP_CHANNELS`), `hip_scan_cmd()`
  mantém as redes anteriores e marca em `hip_bss_seen[]` as ouvidas nesta varredura; ao terminar com sucesso, remove
  só as redes dos canais efetivamente varridos que não foram ouvidas e mantém as dos canais não visitados. Varredura
  completa (35 canais) e direcionada por nome continuam zerando a lista como antes; falha de varredura mantém a
  lista anterior. Modelo local do algoritmo PASS em 3 cenários (1 canal mantém 5 GHz e os demais canais não
  varridos; 2 canais removem a rede não ouvida do canal varrido; 3 canais adicionam a rede nova e removem a antiga
  do canal varrido).
- Imagem local `xnu-troika-wifi-v26.img` (SHA-256 `eb4e0595…`), com `root-wifi-v11.apfs` e o kernel que também
  inclui as respostas locais de Bluetooth da bt4 e o `bt_scan_60` (não usados com `scsc=6`), boot-args da v24. Só
  compila; falta testar no aparelho.

### v27 (depois da v26; só compila)

- **`__VERSION__` no `preferences.plist`:** o template `var/preferences/SystemConfiguration/preferences.plist` gerado
  pelo `build.sh` não tinha `__VERSION__` (o `wifi_service()` só o punha ao criar o arquivo do zero). No v24 o
  `configd` nunca publicou o serviço semeado `5C10…` no dynamic store (zero ocorrências no log bruto; só o `9164…`
  do IPConfiguration apareceu), o que deixava os Ajustes sem o IPv4/State desse serviço. Agora o `build.sh` inclui
  `'__VERSION__': 20191120` e `wifi_service()` corrige um `preferences.plist` mantido que não tenha a chave (mesmo
  quando o serviço de en0 já existe), regravando o arquivo. A escolha do serviço no fallback DHCP continua em
  `wifi_setup_en0_service()`. Conferido no fonte aberto do `configd`/`SystemConfiguration` da Apple:
  `needsUpdate()` (`SCNetworkConfigurationPrivate.c`) lê `__VERSION__` como número e trata ausência/valor não numérico
  como versão 0, disparando um upgrade; a semente não tinha a chave.
- Host: `wifi_service()` recebeu caminho injetável (`wifi_service_path`) para teste; `wifi_service_test` PASS em 4
  cenários — arquivo antigo sem versão (adiciona `20191120`, mantém serviço/Sets), arquivo atualizado (não regrava),
  serviço `IEEE80211` + `Proxies` vazio (volta a Ethernet, remove `Proxies`, adiciona versão) e volume novo (cria com
  versão e serviço). `wifi_setup_test` (6 cenários) e `wifi_publish_test` (3) seguem PASS.
- Imagem local `xnu-troika-wifi-v27.img` (SHA-256 `74a00aa8…`), root `root-wifi-v12.apfs` (`net_test` novo + semente
  com `__VERSION__`), kernel da v26 (merge de varreduras parciais + bt4/`bt_scan_60`, não usados com `scsc=6`),
  boot-args da v24. Só compila; falta testar no aparelho. A semente ainda saiu com `Model = N104AP`; a v28 corrige.

### v28 (depois da v27; só compila)

- **`Model` divergente fazia o `configd` remover o serviço semeado:** o template gravava `Model = N104AP` (o padrão do
  script do scion, aparelho iPhone XR), mas o troika reporta `hw.model` `D22AP` (`HWModelStr = D22AP` no log). No
  fonte aberto do `configd` (`Plugins/PreferencesMonitor/prefsmon.c` e `SCNetworkConfigurationPrivate.c`), o
  `PreferencesMonitor` compara `Model` com `_SC_hw_model()` (sysctl `hw.model`); se diferente, chama
  `savePastConfiguration()`/`__SCNetworkConfigurationSaveModel()`, que copia `NetworkServices`, `Sets`, `System` etc.
  para `preferences-<model antigo>.plist` e os **remove** das preferências, e depois cria uma configuração padrão. Era
  isso que fazia o `5C10…` nunca aparecer no dynamic store da v24 e deixava os Ajustes sem o IPv4/State do serviço
  semeado. Agora o `build.sh` usa `DEVICE_MODEL` (padrão `D22AP`; validado com `bash -n` e com o trecho Python em diretório temporário: gera `Model D22AP`, `__VERSION__ 20191120` e o serviço `5C10…`) e o `wifi_service()` lê `sysctl hw.model` e corrige
  um `Model` divergente em volumes mantidos, mesmo quando só ele está errado, preservando o serviço. Confirmado no
  loader: a identidade do iPhone X na raiz da árvore do XNU (`core/xnuloader/identity.h`, gerada da DT do IPSW) tem
  `compatible = "D22AP\0iPhone10,3\0"`, e `IODTPlatformExpert::getModelName()` devolve o primeiro `compatible` — o
  `GenericARMPE` do arm64 herda esse método (só sobrescreve `getMachineName`) — logo `hw.model` é `D22AP`.
- Host: `wifi_service_test` PASS em 5 cenários — template antigo (`N104AP`, sem `__VERSION__`) → `Model D22AP`, versão
  `20191120` e serviço mantido; arquivo atual → não regrava; serviço `IEEE80211`/`Proxies` vazio → corrigido; `Model`
  errado com versão certa → só o `Model` muda e o serviço fica; volume novo → criado com `D22AP`, versão e serviço.
  `wifi_setup_test` (6) e `wifi_publish_test` (3) seguem PASS.
- Imagem local `xnu-troika-wifi-v28.img` (SHA-256 `8f3125ce…`), root `root-wifi-v13.apfs` (`net_test` novo + semente
  `Model D22AP` + `__VERSION__`), kernel da v26, boot-args da v24. Só compila; falta testar no aparelho.

### v29 (depois da v28; testada no aparelho em 2026-12-30)

- **Diagnóstico no `net_test`:** no loop do `wifi()`, distinguir “o `configd` tem o serviço Setup de en0, mas ainda
  sem IPv4” (`net_test: wifi: configd has the Setup service for en0, waiting for its IPv4 address`) de “não tem
  serviço nenhum”; no fallback, `wifi_setup_en0_service()` informa se publicou no serviço do Setup (`fallback
  publishes on the Setup service for en0`) ou no UUID semeado (`no Setup service for en0 in configd`). Assim o
  próximo teste confirma no serial se a v28 (Model `D22AP` + `__VERSION__`) fez o `configd` aceitar a semente, sem
  depender só da captura dos Ajustes.
- Host: após os logs extras, `wifi_setup_test` (6), `wifi_publish_test` (3) e `wifi_service_test` (5) seguem PASS.
- Imagem local `xnu-troika-wifi-v29.img` (SHA-256 `d5c41001…`), root `root-wifi-v14.apfs` (`net_test` com os
  diagnósticos), kernel da v26 (bt4/bt5 não usados com `scsc=6`), boot-args da v24. **Testada no aparelho em
  2026-12-30:** ver [o teste](#décimo-segundo-teste-v29-no-aparelho-2026-12-30).

## Décimo segundo teste: v29 no aparelho (2026-12-30)

Imagem `xnu-troika-wifi-v29.img` (SHA-256 `d5c41001…`), root `root-wifi-v14.apfs`, `fastboot boot` pela RAM, janela
de fastboot com leitor único, `scsc=6 wifi=1`. Log bruto privado em `troika/wifi/v29-20261230-010317/` (removido em 2026-12-30 depois do trecho publicado); trecho
anonimizado em [logs/2026-12-30-wifi-v29-ios.log](logs/2026-12-30-wifi-v29-ios.log).

- **Serviço e configd:** `wifi-service: preferences already have a service for en0 (en0): unchanged` (o volume já
  tinha `Model D22AP` e `__VERSION__`); `en0` aos 22,8 s; `configd has a network service for en0 after 17.3 s: it
  configures it itself`; `published AirPort` no UUID semeado com `inet`/`router`; `Setup` com 7 chaves sob o UUID
  semeado (`Global/IPv4` com ServiceOrder, `Interface/en0/AirPort`, serviço, DNS, IPv4 DHCP, IPv6 automático,
  `Interface` Type Ethernet/Hardware AirPort). O `configd` configurou o serviço sozinho; o fallback não foi usado.
- **Rede:** `wifi ip` com link up, endereço, máscara `255.255.255.0` e gateway; `wifi stat` com 225 quadros enviados
  (41216 bytes), 262 recebidos (131024 bytes), 0 drops, 0 erros de interface/IP, `SCSC c225 q225 u201 m19 qf0 cp0
  qx6 now0 ns0 nf0 pf0 cfm0/0/0/0 sl1100`; DNS de `example.com` em 6 ms e `wifi tcp example.com 80 /` com
  `HTTP/1.1 200 OK` (928 bytes em 59 ms, 2 leituras), 0 retransmissões no resumo do TCP.
- **`apple80211`:** `CARD_CAPABILITIES`, `PHY_MODE`, `NSS` (`nSS:1`), `AUTH_TYPE` (RSN yes), `CURRENT_NETWORK` e
  `ASSOCIATE_RESULT` respondidos; `CURRENT_NETWORK` deu erro 6 enquanto a associação não terminava e passou a
  `answered` depois de `joined (WPA2), link up`.
- **Encerramento:** `usb> return` → `usb: ending the run` → fastboot sem panic. O resumo `apple80211: in this run`
  começou a sair (`apple80211: in thi...`) e o reset cortou o restante; não houve panic como na v24.
- **Ainda falta na UI:** confirmar nos Ajustes IP/máscara/roteador/`Configure Proxy` e a lista de 5 GHz sem toggle;
  a captura foi interrompida porque outra sessão retomou o aparelho antes do teste visual.

## Décimo teste: v20 no aparelho (2026-12-29)

Imagem `xnu-troika-wifi-v20.img` (SHA-256 `5e0448a0…`), `fastboot boot` pela RAM, slot `b`; nada gravado.
Logs brutos e telas em `troika/wifi/v20-20261229-222526/` (removido em 2026-12-30 depois do trecho publicado) (privado); trecho anonimizado em
[logs/2026-12-29-wifi-v20-ios.log](logs/2026-12-29-wifi-v20-ios.log).

**Resultado: o Wi-Fi navegou.** O que foi visto no aparelho:

- Regra BR (`MLME_SET_COUNTRY_REQ BR, DFS region 1, 5 rules: 0`), varredura de 35 canais (15 passivos), 14 redes na
  primeira varredura; auto-join WPA2 sem toque, `joined (WPA2), link up`.
- **IP/máscara/roteador:** `wifi ip` respondeu link up, endereço IPv4, máscara `255.255.255.0` e gateway do DHCP em
  `en0`. O `net_test` publicou o AirPort com o UUID do serviço ativo, `inet <IP omitido> router <IP omitido>: ok`;
  `Setup:/Network/.*` tem **7 chaves**: `Global/IPv4` com `ServiceOrder`, objeto do serviço, `DNS`, `IPv4` (DHCP),
  `IPv6` (Automático), `Interface` (en0/AirPort/`Type=Ethernet`) e `Interface/en0/AirPort` (`JoinMode=Automatic`).
  O `configd` já tinha o serviço para `en0` aos 19,4 s ("it configures it itself").
- **TX/internet funcionando:** `wifi stat` sem erros de saída (173 enviados, 151 recebidos, 0 drops, 0 erros na
  interface); **0 retransmissões**; `SCSC c173 q173 u148 m19 qf0 cp0 qx16 now0 ns18 nf0 pf0 cfm0/0/0/0 sl1100`
  (cfm 0/0/0/0, qf 0, cp 0). Na v10 eram 290 erros de saída em 149 quadros e 83 timeouts de retransmissão.
- **Ping:** 4 de 4 respostas do gateway (64 bytes; 5,2–12,6 ms).
- **DNS:** `google.com` respondido pelo DNS do DHCP em 12 ms, código 0, 1 resposta IPv4.
- **TCP/HTTP:** `example.com:80` resolvido por DNS em 8 ms, conectado em 26 ms, `GET /` devolveu
  **`HTTP/1.1 200 OK`**, 928 bytes em 59 ms (2 leituras), servidor fechou; 3 pacotes TCP em ordem, 0
  retransmissões.
- **Ajustes:** a captura da tela inicial (`tela-02.png`, privada) mostra o ícone de Wi-Fi cheio na barra de
  status; a página Ajustes → Wi-Fi da v20 **não foi capturada** porque o aparelho passou para outra sessão logo
  depois do teste. A conferência visual de IP/máscara/roteador/proxy na tela (que na v10 estavam em branco/"Manual")
  fica pendente, embora o `Setup` completo e o `net_test` indiquem que agora há serviço com IPv4 para a tela mostrar.
- Não foi rodado `msgbuf` nesta execução; `wifi tcp`/`wifi dns` já provam o caminho de dados.

## Décimo primeiro teste: v24 no aparelho (2026-12-29)

Imagem `xnu-troika-wifi-v24.img` (SHA-256 `f4d48eca…`), `fastboot boot` pela RAM, slot `b`; nada gravado.
Logs brutos e telas em `troika/wifi/v24-20261229-225940/` (removido em 2026-12-30 depois do trecho publicado) (privado); trecho anonimizado em
[logs/2026-12-29-wifi-v24-ios.log](logs/2026-12-29-wifi-v24-ios.log).

**Visto no aparelho:**

- **2,4 GHz e internet:** `joined (WPA2), link up`, DHCP, `wifi ip` com IP/máscara/gateway; ping 4/4 (4,6–16,8 ms),
  DNS de `google.com` em 9 ms, `wifi tcp example.com 80 /` com `HTTP/1.1 200 OK` (928 bytes em 67 ms), TCP do
  teste sem retransmissões; interface com 0 erros.
- **`-3903` zerado:** o log tem **0 ocorrências** de `-3903`; `State:/Network/Interface/en0/AirPort` passou a ter
  `PHY_MODE = { PHYMODE_ACTIVE = 16; PHYMODE_SUPPORTED = 30; }` e o `wifid` registrou
  `linkMaxRate for nSS:1 bw:20 phy:11n : 72200` (antes `nSS:0`, 0). As respostas `PHY_MODE`/`NSS` da v22
  funcionaram.
- **5 GHz:** depois de desligar/religar o Wi‑Fi nos Ajustes (varredura completa), a lista mostrou as redes de 5 GHz e
  o aparelho conectou numa rede em **5 GHz**; o `msgbuf` mostrou `MLME_CONNECT_REQ ... freq 5220` e
  `joined (WPA2), link up`; o `wifid` registrou a rede de 5 GHz como atual e `linkMaxRate ... phy:11ac : 86700`.
  Ping 4/4, DNS e HTTP 200 funcionaram nessa conexão. **Ressalva:** a lista de Ajustes só mostrou as redes de 5 GHz
  após religar o Wi‑Fi; antes, o último scan do `wifid` foi de 1 canal e substituiu a lista por 4 redes de 2,4 GHz.
- **Ajustes ainda em branco:** na página de detalhes da rede, `IP Address`, `Subnet Mask` e `Router` continuaram
  em branco, `Configure IP` sem valor e `Configure Proxy = Manual`; `Private Wi‑Fi Address` ligado,
  `Configure DNS = Automatic`. O `net_test` publicou `State` (20 chaves) e `Setup` (7 chaves) completos e com o
  mesmo UUID (`9164…`), mas esse UUID veio do `dhcp("en0")`/IPConfiguration; as preferências têm o serviço semeado
  (`5C10…`). A v25 publica no serviço do `Setup`/semeado para alinhar com os Ajustes; a v27 acrescenta o `__VERSION__`
  que o template não tinha e a v28 corrige o `Model` (`D22AP`), evitando que o `configd` remova o serviço semeado.
- **Panic no `return`:** encerrar com `return` disparou
  `panic(cpu 0 caller ...): Console I/O from interrupt-disabled context @serial_console.c:168` — o resumo
  `apple80211` chamado no `loader_return` faz `printf` com as interrupções desligadas. O aparelho voltou sozinho
  ao fastboot; o resumo não chegou a ser capturado. A v25 move o resumo para o stop normal.

## O que ainda falta para cada passo

| Passo | Situação |
|---|---|
| `scsc=1`, `scsc=2` | nada falta: `hello` |
| `scsc=3` sem `scsc_ka.bin` | nada falta: `hello` e UFS (leitura) |
| `scsc=3` a `5` (passaram) | kernel com o patch embutido (quarto teste), `hello` e UFS; ou `scsc_ka.bin` em `fw/` de uma imagem APFS |
| `scsc=6` (en0, redes, WPA2, 5 GHz) | v24 navegou em 2,4 e 5 GHz (ping, DNS, HTTP), com `-3903` zerado; `Setup` completo. **v29 (2026-12-30):** o `configd` aceitou o serviço semeado e o configurou sozinho; `published AirPort` no UUID semeado, `wifi ip`/`wifi stat` sem drops, DNS e HTTP 200; `return` sem panic. A v26 preserva as redes de canais não varridos nas varreduras parciais do `wifid` (falta UI) |
| Ajustes do iOS | v24 ainda mostrou IP/máscara/roteador em branco e proxy "Manual" no fallback DHCP. **v29 (2026-12-30):** o `configd` configurou o serviço semeado e o IP foi publicado nele (serial); falta a captura dos Ajustes (detalhes/proxy/lista 5 GHz) |
| `scsc=7`, `8` (Bluetooth) | `bt1`/`bt2` (2026-12-29): `bluetoothd` mobile, `BlueTool` e H4 conectam; na bt2 o `bluetoothd` saía com `exit(1)` em `0x200b` status `0xc` e `0x2007` falhava. **`bt7` (2026-12-30):** init HCI completo, `0x200b`/`0x200c` status 0, scan LE iniciado/completado e conexão ACL status 0; `return` ao fastboot sem panic. Falta pareamento pela UI, áudio e coexistência longa |

## Pendências

- **Ajustes do Wi‑Fi:** na v24 a página de detalhes ainda mostrou IP/máscara/roteador em branco e `Configure Proxy`
  "Manual" no caminho de fallback DHCP (UUID do IPConfiguration ≠ UUID semeado do `Setup`/preferências). A v29
  (2026-12-30) mostrou no serial que o `configd` configurou o serviço semeado e que o IP foi publicado nele; falta a
  captura dos Ajustes para confirmar IP/máscara/roteador/`Configure Proxy` na tela.
- **Resumo `apple80211`/`return`:** na v24 o resumo no `loader_return` causou panic; a v25 o move para
  `hakios_wifi_stop` (parada normal). Na v29 (2026-12-30) o `return` voltou ao fastboot sem panic; o resumo começou a
  sair (`apple80211: in thi...`) e o reset cortou o restante — falta capturá-lo inteiro num teste com leitura após o
  `return`.
- **Lista de 5 GHz nos Ajustes:** no v24 só apareceu após desligar/religar o Wi‑Fi; as varreduras parciais do
  `wifid` (3 e 1 canal) zeravam a lista. A v26 mantém as redes dos canais não varridos (modelo de host PASS); falta
  testar no aparelho se os Ajustes passam a listar 5 GHz sem o toggle.
- **Bluetooth:** a **bt7** foi testada no aparelho em 2026-12-30 (ver [o teste](#teste-da-bt7-no-aparelho-2026-12-30)):
  o `bluetoothd` completou o init HCI, `0x200b`/`0x200c` responderam status 0, o scan LE iniciou/completou e uma
  conexão ACL foi estabelecida (status 0); `return` ao fastboot sem panic. Antes, o `bt2` mostrou que `bluetoothd`
  como `mobile` encontra o `bluetooth`/`local-mac-address`, o `BlueTool` roda os scripts `D22AP.*` e o H4 conecta; o
  `ios-hyper` (`drivers/board/bt_hci.h`) explicou os quirks que destravaram o init (`0x2007`, vendor OGF `0x3f`,
  `0x204a`, bits LE do `0x1002`, `0x2024`/`0x2031`/`0x2074`/`0x207d` e eventos `0xff`). Falta testar: pareamento e
  discoverabilidade pela UI dos Ajustes, áudio, ciclos de reconexão/reinício e coexistência de longa duração com
  Wi-Fi. Se o `0x200b` regredir, `bt7-noscan`/`bt7-btonly`/`bt7-scan60-btonly` isolam probe/coexistência/parâmetros
  (risco de `0x2a81` com 60/30, como no A50). O `bt1` (root) mostrou que `bluetoothd` como root também dispara o
  `ASSERT` do Skywalk em `nexus.c:1453` (`nxctl_cred` compartilhada com `kernproc`); o plist stock do iOS 16.5 usa
  `UserName = mobile`. Créditos em [REFERENCIAS.md](REFERENCIAS.md#wi-fi-bluetooth-e-airdrop-2026-12-29).
- Pedidos `apple80211` ainda recusados no `bt2` (antes da v22): `386` (4000 bytes, repetido a cada ~5 s), `5`
  POWERSAVE, `6` PROTMODE, `8` RATE, `18` INT_MIT, `57` MCS, `346`, `387`, `423` e `sets 422`; `51` antes de o
  país ser definido é normal. Nenhum impediu ping/DNS/TCP na v20; `386` não está nos headers públicos consultados.
  O resumo da v23 mostra o que sobrou depois de 14/353.
- WPA3/PMF, 802.1X, VHT/40/80 MHz, economia de energia, roaming e teste de longa duração.
- Capturar o resumo `apple80211` no `return` da v25 (e o `msgbuf`); na v24 o resumo não saiu por causa do panic.
- Auto-join: visto funcionar sozinho na v9 com a rede salva do ramdisk; o gancho do `ios-hyper`
  (`components/wifi/inject_wifid.c`) para Wallet/`passd` e `AlreadyAssoc` fica como referência para um volume sem
  rede salva ou se o auto-join parar (ver [REFERENCIAS.md](REFERENCIAS.md)).

## Preparado em 2026-12-29 (antes do teste da v9; o que a v9 mostrou está no oitavo teste)

Estas mudanças foram escritas quando o aparelho não estava livre. A v9 levou quase todas e o oitavo teste confirma
parte delas; o que segue dito como "sem teste" continua sem confirmação direta.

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

### v10 (resultado no nono teste; o que falhou está lá)

- **Multicast/broadcast com `peer_index` 0** no `hip_tx_cmd`, e contadores de TX no `wifi stat`. Na v9 os primeiros
  quadros de dados eram IPv6 multicast (`type 86dd`) enviados com `peer_index` 1 (o do AP); o firmware devolveu
  `MA_UNITDATA_CFM` status 1/2 e a fila de 4 slots ficou presa, com 1276 erros de saída em 789 quadros enviados.
  O `slsi_tx_data()`/`sap_ma_txdone()` do kernel Samsung usam `peer_index` 0 para multicast/broadcast. O
  `wifi stat` agora mostra `SCSC tx: calls … qmax … cfm ok/retry/lifetime … slots …`.
- **Serviço Wi-Fi com `Type=IEEE80211` e sem `Proxies`**: o template de `build.sh`, o `net_test wifi-service` e o
  `root-wifi-v3.apfs` agora usam o tipo do serviço dinâmico do 16.5 e não têm o dicionário que a tela lia como
  "Manual"; o comando também corrige um serviço antigo nosso já no `/var`. A lógica foi exercitada em harness de host
  (vazio, template antigo, serviço existente, outro `en0` e reexecução idempotente).

Na v20 (décimo teste) internet/DNS/TCP funcionaram e o `Setup` ficou completo; ainda não verificado: a tela de
Ajustes da v20, as linhas de `apple80211` no msgbuf, associação em 5 GHz, WPA3/PMF, 802.1X, VHT/40/80 MHz, economia
de energia, varredura em segundo plano/roaming e coexistência com Bluetooth. O endereço de fábrica no Wi-Fi foi visto
na v9 (`fw/mac.info`). Ganchos de AirDrop e Bluetooth: [airdrop.md](sessoes/airdrop.md) e
[bluetooth.md](sessoes/bluetooth.md).

### Bluetooth no iOS: preparado offline e testado no aparelho (2026-12-29)

- `tools/troika-scsc-fw.py --dtb` extrai `androidboot.btmacaddr` para `core/fw-bt/btmac.info` (local, ignorado
  pelo git); `build.sh` copia para `fw/btmac.info`. `scsc_bt_mac_load()` lê `bt_mac` ou `fw/btmac.info`;
  `scsc_bt_probe()` grava LAP/UAP/NAP no BHCS (layout de `include/scsc/api/bhcs.h` do kernel de referência),
  publica esse endereço em `local-mac-address` e mantém o de fábrica se o `Read BD_ADDR` divergir.
- Ramdisk local `root-wifi-v8-bt.apfs` (sobre `root-wifi-v8`): `com.apple.bluetoothd.plist` com
  `BT_HCI_TRANSPORT=H4:POSIX:com.apple.uart.bluetooth,4000000` e stdio em `/dev/console` (plist gerado localmente
  a partir do template do macOS, **sem** `UserName`), `libhakios.bluetool.dylib`, scripts
  `/etc/bluetool/D22AP.boot.script` e `D22AP.init.script`, linha em `/etc/inject.conf` e `/fw/btmac.info`.
- Imagem local `xnu-troika-wifi-bt1.img` (SHA-256 `86cf8227…`), com esse root, o kernel novo e os boot-args da v20
  trocando `scsc=6 wifi=1` por `scsc=8 wifi=1` (`scsc=8` também roda a estação Wi-Fi). Roteiro em
  [sessoes/bluetooth.md](sessoes/bluetooth.md).
- **Teste `bt1` no aparelho:** o `bluetoothd` subiu como root e disparou um panic do Skywalk,
  `assertion failed: nxctl->nxctl_cred != proc_ucred(kernproc)` em `bsd/skywalk/nexus/nexus.c:1453`
  (`unix_syscall -> __nexus_register -> nxprov_create`), tarefa `pid 164: bluetoothd`. Causa: o processo root
  herda a credencial de `kernproc`.
- **Correção e `bt2`:** o `com.apple.bluetoothd.plist` stock do IPSW local (não vai para o repositório) tem
  `UserName = mobile` e `LaunchEvents`; o `root-wifi-v8-bt2.apfs` usa esse plist com
  `BT_HCI_TRANSPORT` e stdio em `/dev/console`. No aparelho: `BlueTool` (pid 171) carrega
  `libhakios.bluetool.dylib` (`ReleaseType Vendor`, `/etc/bluetool/ -> /redwood/etc/bluetool/`), abre o H4 e lê
  `HCI 0x1001`/`0x1009` (imprime `LMP 0x09` e o endereço); depois o `bluetoothd` (pid 169) conecta no H4 (unit 2),
  envia Reset, Read Local Version/Commands/Features, Read BD_ADDR, LE e vendor commands. Em `0x2007` e
  `LE Set Scan Parameters` (`0x200b`) o firmware responde `status 0xc`; logo após o `0x200b` o `bluetoothd` sai com
  `exit(1)` e o launchd o reinicia (pids 207, 210, 211), sem panic; os vendor commands `0xfce9`/`0xfd48`/`0xfd47`/`0xfdd1`
  recebem `status 0x1`. Imagem local `xnu-troika-wifi-bt2.img` (SHA-256 `55f486d1…`), root
  `root-wifi-v8-bt2.apfs`. Trecho anonimizado em
  [logs/2026-12-29-bluetooth-bt1-bt2-ios.log](logs/2026-12-29-bluetooth-bt1-bt2-ios.log).

### Bluetooth: diagnóstico `bt3` (2026-12-29; só compila)

- **Boot-args novos em `drivers/wifi/hakios.scsc.c`** (padrão mantém o comportamento da bt2):
  `bt_probe_scan=0` pula o `bt_ble_probe()` no boot (isola se o scan do probe deixa o controlador em estado que
  recusa o `0x200b` do `bluetoothd`); `scsc_bt_only=1` (com `scsc=8`) não chama `hip_station()` (isola se a
  estação Wi-Fi/coexistência é o que causa o `Command Disallowed`).
- **Log verboso:** o root local `root-wifi-v8-bt3.apfs` é a bt2 com `OS_ACTIVITY_DT_MODE=YES` no
  `EnvironmentVariables` do `com.apple.bluetoothd.plist`, para o `os_log` do daemon sair no console e dizer por que
  ele chama `exit(1)`.
- **Imagens locais:** `xnu-troika-wifi-bt3-noscan.img` (SHA-256 `2d87497a…`, `bt_probe_scan=0`, estação Wi-Fi
  ligada) e `xnu-troika-wifi-bt3-btonly.img` (SHA-256 `b92b1b26…`, `scsc_bt_only=1`, sem estação Wi-Fi). Mesmo
  kernel e boot-args da bt2, trocando `scsc=6 wifi=1` por `scsc=8 wifi=1`.
- **Como interpretar o próximo teste:** se `noscan` deixar o `bluetoothd` vivo e o `0x200b` com status 0, o scan
  do probe deixava estado; se `btonly` passar e `noscan` falhar, a estação Wi-Fi/coexistência é a causa; se
  ambos falharem, ler os logs novos do `bluetoothd` e testar os parâmetros do `0x200b` (60/30 ms, como o probe)
  e a resposta ao `0x2007`. Só compila; nada testado no aparelho.

### Bluetooth: `bt4` (respostas locais de `0x2007` e vendor commands; 2026-12-29, só compila)

- **Pista decisiva no `ios-hyper`:** em `drivers/board/bt_hci.h` (`bt_answer_here`/`bt_command_complete`) e
  `drivers/board/bt_host.c`, o `0x2007` (LE Read Advertising Physical Channel Tx Power) é respondido localmente
  com sucesso (0 dBm) porque **o `bluetoothd` reinicia quando ele falha**; os comandos vendor Broadcom/Apple
  (OGF `0x3f`) também são respondidos localmente, com os dados que os parsers do `bluetoothd` leem depois do
  status. O hyper credita, no próprio `bt_hci.h` e no `NOTICE.md`, o port MediaTek do HakiOS e o port do
  OnePlus Nord 2 (`frxncyyy/ios-denniz`, APSL 2.0), além do observado no port do iOS 16.5 no popsicle e no
  `superboyyy/hakios-arm64e-dada`; agradecimentos e links em
  [REFERENCIAS.md](REFERENCIAS.md#wi-fi-bluetooth-e-airdrop-2026-12-29). O upstream do A50
  (`nespaces/ios-a50-exynos9610`) e o port do XCover5 (`shin5968/ios-xcover5`) foram conferidos: os dois têm o
  mesmo bridge antigo (sem as respostas locais); não há correção mais nova lá.
- **No nosso bridge (`core/drivers/wifi/hakios.scsc.c`, `bt_host_command`):**
  - `0x2007`: Command Complete status 0 com um byte de dado `0x00` (0 dBm), sem ir ao firmware;
  - todos os vendor commands OGF `0x3f` (`0xfc00`–`0xffff`): status 0 e dados como no hyper — `0xfd1b` 64
    bytes com primeiro `0x51`; `0xfce2` 16 bytes para subcomando `0x15`/`0x36` e 9 nos demais, primeiro 0;
    `0xfe3b`/`0xfe47` 240 bytes, primeiro 0; os outros 9 bytes com o primeiro igual ao primeiro parâmetro do
    comando (necessário para o `_BCM_SubOpcodeChecker` em `0xfce9`/`0xfd23`). O `0xfc01` (Write BD_ADDR)
    também é respondido aqui e não altera o endereço de fábrica;
  - `bt_reply` cresceu de 8 para 256 bytes; o forjamento antigo de `0xfce2`/`0xfd1b` saiu (esses comandos não
    vão mais ao firmware). `0x204a`, `0x200b` e `0x200c` continuam indo ao firmware (`0x204a` respondeu status 0
    na bt2).
  - boot-arg diagnóstico `bt_scan_60=1` (padrão 0): reescreve o `0x200b` para 60/30 ms, os mesmos parâmetros do
    `bt_ble_probe`; o histórico do A50 (`45fe7a5`) lembra que 300 ms fazia o controlador recusar o `0x200c` com
    `0x12`, mas que 60/30 tomava metade do tempo de antena e o firmware falhava com `0x2a81`. Por isso o padrão
    segue 300/30 e o 60/30 é só diagnóstico, a usar se a bt4 ainda falhar no `0x200b` (preferir primeiro
    `bt4-scan60-btonly`, sem estação Wi-Fi).
- **Imagens locais** (root `root-wifi-v8-bt3.apfs` com `OS_ACTIVITY_DT_MODE=YES`, kernel novo e boot-args da v24
  trocando `scsc=6 wifi=1` por `scsc=8 wifi=1`):
  - `xnu-troika-wifi-bt4.img` — SHA-256 `b1e7c120…` — normal;
  - `xnu-troika-wifi-bt4-noscan.img` — SHA-256 `26336ead…` — com `bt_probe_scan=0`;
  - `xnu-troika-wifi-bt4-btonly.img` — SHA-256 `d79ec21e…` — com `scsc_bt_only=1`;
  - `xnu-troika-wifi-bt4-scan60.img` — SHA-256 `16fd4f7e…` — com `bt_scan_60=1` (Wi-Fi ligado);
  - `xnu-troika-wifi-bt4-scan60-btonly.img` — SHA-256 `4834b1dc…` — com `bt_scan_60=1 scsc_bt_only=1`.
- **Verificação offline dos quadros sintéticos** (modelo em Python do mesmo cálculo; o kernel só compila):
  `0x2007` → `04 0e 05 01 07 20 00 00` (8 bytes); `0xfd1b` → 71 bytes com `... 1b fd 00 51`; `0xfce2` sub
  `0x15`/`0x36` → 23 bytes, sub `0x0d` → 16 bytes; `0xfe3b`/`0xfe47` → 247 bytes; `0xfce9` sub `0x24` → 16
  bytes com `... e9 fc 00 24`; todos cabem em `bt_reply[256]` e têm `num_cmd = 1` e status 0.
- **Como interpretar o próximo teste:** esperar que o `bluetoothd` passe do ponto em que a bt2 saía por causa do
  `0x2007`; no log, os comandos agora devem aparecer como `scsc-bt: local HCI 0x... status 0 data ...` e não
  mais como `iOS RX ... status 0x1`/`0xc` do firmware. Se o daemon ficar vivo, ver se `0x200b` ainda recebe
  `status 0xc` e ler o log verboso para a próxima recusa. Se ainda falhar no `0x200b`, comparar primeiro com
  `bt4-noscan` e `bt4-btonly` (mesma lógica da bt3) e, se o `0x200b` continuar recusado com 300/30, testar
  `bt4-scan60-btonly` (60/30 sem Wi-Fi) e só depois `bt4-scan60` (60/30 com Wi-Fi), observando se aparece o
  `0x2a81`; se o daemon morrer mesmo com os comandos locais respondidos, o log `OS_ACTIVITY_DT_MODE=YES` deve
  dizer qual falha o leva ao `exit(1)`. Só compila; nada testado no aparelho.

### Bluetooth: `bt5` (resposta local do `0x204a`; 2026-12-29, só compila)

- **`0x204a` (LE Read Periodic Advertiser List Size) também respondido localmente:** o quirk `BT_Q_LEGACY_LE`
  (bit `0x10`) do `ios-hyper` responde esse comando com 16 (`04 0e 05 01 4a 20 00 10`), porque depois do único
  comando de extended advertising da inicialização o controlador pode recusar o scan LE legado (Core 5.x, Vol 4 E
  3.1.1). Na bt2 o firmware respondeu status 0 ao `0x204a`, mas depois o `0x200b` deu status `0xc`; agora o `0x204a`
  nunca chega ao firmware (o bt4 ainda encaminhava).
- `bt_host_command()` passou a tratar `opcode == 0x204a` (data 1, first `0x10`) junto com `0x2007` e OGF `0x3f`;
  `scsc_bt_send` o desvia para a resposta local. O `0x2024`, `0x2031`, `0x2074` e `0x207d` (também no quirk `0x20`
  do hyper) continuam indo ao firmware, porque na bt2 o firmware aceitou `0x2024`/`0x2031` com status 0; se a bt5
  ainda falhar no `0x200b`, o próximo passo é responder esses quatro localmente como o hyper faz.
- Imagens locais (root `root-wifi-v8-bt3.apfs`, kernel novo): `xnu-troika-wifi-bt5.img` (SHA-256 `0e4f44ec…`,
  normal), `bt5-noscan.img` (`38d75da3…`, `bt_probe_scan=0`), `bt5-btonly.img` (`a313390c…`, `scsc_bt_only=1`) e
  `bt5-scan60-btonly.img` (`db1c8f7b…`, `bt_scan_60=1 scsc_bt_only=1`). As bt4/bt4-scan60 ficam como controle sem
  a resposta local do `0x204a`. Só compila; nada testado no aparelho.
- **Como interpretar:** o log deve mostrar `scsc-bt: local HCI 0x204a status 0 data 1 first 0x10` e não mais
  `iOS RX ... HCI 0x204a status 0`; espera-se que o `0x200b` passe a responder status 0 e o `bluetoothd` permaneça
  vivo. Se o `0x200b` ainda der `0xc`, testar `bt5-noscan`/`bt5-btonly`, depois `bt5-scan60-btonly` e, se
  necessário, responder localmente `0x2024`/`0x2031`/`0x2074`/`0x207d`.

### Bluetooth: `bt6` (bits LE do `0x1002` e eventos vendor; 2026-12-29, só compila)

- **Read Local Supported Commands (`0x1002`) com os bits LE do hyper:** o código herdado do A50 só ligava
  `h4[7 + 18] |= 0x0c` (Read/Write Default Erroneous Data Reporting). O hyper (`BT_Q_LE_COMMANDS`, padrão) liga
  também `0x60` no octeto 24 (LE Read Buffer Size, LE Read Local Supported Features) e `f7 ff ff 7f` nos octetos
  25–28 (os comandos LE 4.0–4.2). Sem esses bits o `bluetoothd` pode não contar com o stack LE (inclusive o scan).
  Agora `scsc_bt_events` aplica a máscara completa quando `0x1002` tem status 0 e 64 bytes e registra
  `scsc-bt: Read Local Supported Commands: LE bits set`.
- **Eventos vendor `0xff` descartados:** o hyper (`BT_Q_VENDOR_EVENTS`, padrão) não entrega eventos `0xff` do
  controlador ao `bluetoothd` (ele os tomaria por eventos Broadcom). O bridge agora os descarta e registra uma vez
  `scsc-bt: controller vendor event 0xff not delivered`; na bt2 não apareceu nenhum, mas evita um parser errado
  durante o uso.
- Imagens locais (root `root-wifi-v8-bt3.apfs`, kernel novo): `xnu-troika-wifi-bt6.img` (SHA-256 `031adb48…`,
  normal), `bt6-noscan.img` (`bedc529d…`, `bt_probe_scan=0`), `bt6-btonly.img` (`666aba30…`, `scsc_bt_only=1`) e
  `bt6-scan60-btonly.img` (`b6bf63c9…`, `bt_scan_60=1 scsc_bt_only=1`). bt5/bt4 ficam como controle (a bt5 tem
  `0x204a` local mas não os bits LE completos; a bt4 não tem `0x204a` nem os bits LE). Só compila; nada testado no
  aparelho.
- **Como interpretar:** o log deve mostrar `Read Local Supported Commands: LE bits set`; ver se o `bluetoothd` agora
  passa do `0x200b` (status 0 esperado) e permanece vivo. Se ainda falhar, usar `bt6-noscan`/`bt6-btonly` e depois
  `bt6-scan60-btonly`; se persistir, responder localmente `0x2024`/`0x2031`/`0x2074`/`0x207d`.

### Bluetooth: `bt7` (conjunto completo de quirks do hyper; testada no aparelho em 2026-12-30)

- **Lista LE do quirk `BT_Q_QCA_LE` (`0x20`) respondida localmente:** além de `0x2007`, `0x204a` e dos vendor
  commands OGF `0x3f`, `bt_host_command()` agora responde `0x2024` (LE Write Suggested Default Data Length), `0x2031`
  (LE Set Default PHY), `0x2074` e `0x207d` com status 0 e sem dados (`04 0e 04 01 24 20 00` etc.), sem enviá-los ao
  firmware — o conjunto padrão (`BT_Q_DEFAULT`) do hyper.
- Com isso a bt7 reúne todos os quirks padrão do hyper no bridge: `0x2007`, `0x204a`,
  `0x2024`/`0x2031`/`0x2074`/`0x207d`, vendor OGF `0x3f`, bits LE do `0x1002`, descarte de eventos `0xff` e
  `0x0c5a`/`0x0c5b` locais. A bt6 fica como controle sem a lista QCA; bt5/bt4 como controles parciais.
- Imagens locais (root `root-wifi-v8-bt3.apfs`): `xnu-troika-wifi-bt7.img` (SHA-256 `5c46e0b2…`, normal),
  `bt7-noscan.img` (`fdab066a…`), `bt7-btonly.img` (`6e417d37…`) e `bt7-scan60-btonly.img` (`35c5fa78…`).
  **Testada no aparelho em 2026-12-30** (ver o teste abaixo).
- **Como interpretar:** o log deve mostrar `Read Local Supported Commands: LE bits set` e `local HCI` para `0x2007`,
  `0x204a` e `0x2024`/`0x2031`/`0x2074`/`0x207d`; ver se o `bluetoothd` passa do `0x200b` (status 0) e fica vivo. Se
  ainda falhar, `bt7-noscan`/`bt7-btonly`/`bt7-scan60-btonly` isolam probe/coexistência/parâmetros; se nada, ler o
  log verboso `OS_ACTIVITY_DT_MODE=YES`.
- **Único outro status não zero da bt2:** `0x0c2c` (OCF `0x2c`, **Write Hold Mode Activity**, comando BR/EDR
  obsoleto, 1 parâmetro) retornou `status 0x11` (Unsupported Feature) 7 vezes; o `bluetoothd` continuou depois dele e
  o hyper não o trata, então não foi alterado nem precisa de resposta local — é só um comando obsoleto que o
  firmware não suporta.

### Bluetooth: `bt8` (gancho LE do AirDrop; testada no boot em 2026-12-30)

- **`bt_airdrop=1` (opt-in):** em `hakios.scsc.c`, `bt_host_command()` intercepta o vendor command Apple `0xfe29`
  antes da resposta genérica e o traduz para `0x2042` (LE Set Extended Scan Enable; on/off, sem filtro de duplicados);
  a resposta sintética do `0xfe29` fica retida até `bt_scan_event()` ver o `Command Complete` do controlador, quando é
  entregue ao `bluetoothd`. `bt_airdrop=2` usa o `0x200c` legado como alternativa de diagnóstico. Para os anúncios,
  `bt_adv_command()`/`bt_adv_event()` implementam o `BT_Q_ADV_ADDR`: guardam o `0x2035` antes do set, sintetizam
  `0x2036` legacy (`ADV_NONCONN_IND`, 30–40 ms, 3 canais) + `0x2035` quando chega `0x2037`/`0x2039` de um set não feito,
  e seguram a resposta do `0x2036` até o controlador aceitar o endereço; `0x0c03`/`0x203c`/`0x203d` e reset/desconexão
  limpam os 16 sets. Sem o boot-arg, a bt7 não muda.
- **Testada no boot em 2026-12-30 01:38:31** (imagem `ab21a379…`, root `root-wifi-v8-bt3.apfs`, cmdline completo da
  bt7 + `scsc=8 wifi=1 bt_airdrop=1`, `-s 36000`): console USB em 1,3 s; BlueTool unit 1 a 46,6 s (e de novo a 64,2 s);
  `bluetoothd` unit 2 a 66,7 s; `AirDrop LE hooks enabled (bt_airdrop=1, 0xfe29 -> 0x2042)`; `LE bits set`, `0x204a` e
  `0x2007` locais; `0x200b`/`0x200c` status 0; nenhum `0xfe29`/`0x2035`–`0x2039` (o AirDrop ainda não foi ligado na UI);
  `return` ao fastboot sem panic. Log anonimizado em
  [logs/2026-12-30-bluetooth-bt8-ios.log](logs/2026-12-30-bluetooth-bt8-ios.log). A primeira bt8 (`e1f294de…`) foi
  gerada sem os args de UI (`usb_gadget=5`, `himax=1`, `restart_to=fastboot`, etc.) e não criou console USB; refeita com
  o cmdline completo da bt7.
- **Ainda falta:** cercar `0x2041` com o scan ligado e, com o AirDrop ligado na UI, ver se `0xfe29`/`0x2035`–`0x2039`
  aparecem e se o MX140 responde status 0 a `0x2042`/`0x2036`/`0x2035`.

### Bluetooth: `bt9` (probe de extended advertising/scan; testado no aparelho em 2026-12-30)

- **`bt_adv_probe=1`:** em `bt_ble_probe()`, depois da varredura passiva e antes de publicar o H4, envia ao
  controlador `0x203d` (Clear Advertising Sets), `0x2041` (Set Extended Scan Parameters), `0x2042` on/off (Scan
  Enable), `0x2035` antes e depois de `0x2036` (Set Extended Advertising Parameters do set 0), `0x2037` (data),
  `0x2039` on/off (enable/disable do set 0) e `0x203d`; `bt_hci_command()` registra
  `HCI <opcode> Command Complete status <x>` para cada um. Sem o boot-arg, nada muda.
- Imagem local `xnu-troika-wifi-bt9.img` (SHA-256 `a665d197…`), cmdline da bt7 + `scsc=8 wifi=1 bt_airdrop=1
  bt_adv_probe=1`, `-s 36000`. **Testada em 2026-12-30 01:48:06:** depois do probe normal (`0x2001`/`0x200b`/`0x200c`
  status 0), `0x203d` → `0x0c`, `0x2041` → `0x0c`, `0x2042` on/off → `0x0c`, `0x2035` → `0`, `0x2036` → `0x0c`,
  `0x2035` de novo → `0`, `0x2037` → `0x0c`, `0x2039` on/off → `0x0c`, `0x203d` → `0x0c`; `adv probe: done`,
  `AirDrop LE hooks enabled`, H4 publicado e `return` ao fastboot sem panic (o teste retornou antes do H4, sem unit 1/2).
  Log em [logs/2026-12-30-bluetooth-bt9-ios.log](logs/2026-12-30-bluetooth-bt9-ios.log). Interpretação provisória: o
  MX140 recusa extended advertising/scan com `Command Disallowed` (`0x0c`); `0x2035` isolado devolve status 0, mas sem
  `0x2036`/`0x2037`/`0x2039` não cria nem anuncia o set. O `0x200b`/`0x200c` legado funciona; para o AirDrop LE,
  testar o scan legado (`bt_airdrop=2`) e estudar tradução para advertising legado.

### Bluetooth: `bt10` e `bt11` (probe de advertising legado e scan legado; 2026-12-30)

- **`bt10` — probe de advertising legado (testado em 2026-12-30 01:51:51):** o `bt_adv_probe=1` também envia
  `0x2005` (Set Random Address), `0x2006` (Set Advertising Parameters), `0x2008` (Set Advertising Data) e `0x200a`
  on/off (Advertising Enable). No MX140 **todos deram status 0**; o bloco extended (`0x203d`/`0x2041`/`0x2042`/`0x2036`/
  `0x2037`/`0x2039`) continuou `0x0c`. Imagem `xnu-troika-wifi-bt10.img` (SHA-256 `6aea5d13…`), cmdline da bt7 +
  `scsc=8 wifi=1 bt_airdrop=1 bt_adv_probe=1`. Log em
  [logs/2026-12-30-bluetooth-bt10-ios.log](logs/2026-12-30-bluetooth-bt10-ios.log).
- **Conclusão:** o MX140 aceita **scan LE legado** (`0x200b`/`0x200c`, já visto na bt7/bt8) e **advertising legado**
  (`0x2005`/`0x2006`/`0x2008`/`0x200a`), não extended. Para o LE do AirDrop, o caminho é escutar com `bt_airdrop=2`
  (`0xfe29` → `0x200c`) e traduzir `0x2037`/`0x2039` para advertising legado (`0x2006`/`0x2008`/`0x200a`) em vez de
  sintetizar `0x2036`/`0x2035`.
- **`bt11` (só compila):** imagem `xnu-troika-wifi-bt11.img` (SHA-256 `c6dd5ac4…`), cmdline da bt7 +
  `scsc=8 wifi=1 bt_airdrop=2`. Em `bt_airdrop=2`, além do scan legado (`0xfe29` → `0x200c`), o bridge agora traduz
  `0x2037`/`0x2039` para a cadeia legada `0x2006` (params, `ADV_NONCONN_IND`, 20–40 ms, 3 canais, endereço público) +
  `0x2008` (dados até 31 bytes) + `0x200a` (enable/disable), com `0x2035`/`0x2036`/`0x2038`/`0x203c`/`0x203d`
  respondidos localmente com status 0 e a resposta do `0x2037`/`0x2039` entregue só ao fim da cadeia. Ainda não testada
  na UI; `bt_airdrop=1` continua no caminho extended do hyper.

## Teste da bt7 no aparelho (2026-12-30)

Imagem `xnu-troika-wifi-bt7.img` (SHA-256 `5c46e0b2…`), root `root-wifi-v8-bt3.apfs`, boot-args `scsc=8 wifi=1` com os
demais argumentos da v24; `fastboot boot` pela RAM, em janela de fastboot com leitor único. Log bruto privado em
`troika/bt/bt7-20261230-002933/` (removido em 2026-12-30 depois do trecho publicado); trecho anonimizado em
[logs/2026-12-30-bluetooth-bt7-ios.log](logs/2026-12-30-bluetooth-bt7-ios.log).

**Resultado: o `bluetoothd` completou o init HCI, o scan LE funcionou e uma conexão ACL foi estabelecida.**

- **H4:** `iOS H4 command/event/ACL transport published` a 37,8 s de kernel; `BlueTool` (unit 1, pid 176) conectou a
  52,6 s e de novo a 67,7 s (`HCI 0x1001`/`0x1009`); `bluetoothd` (unit 2, pid 174) conectou a 72,7 s.
- **Init HCI:** `Read Local Supported Commands: LE bits set`; respostas locais `local HCI 0x2031`, `0x2024`, `0x204a`
  (`data 1 first 0x10`), `0x2007` (`data 1 first 0`), `0xc33`, `0xc31` e `0xc5b`, todas status 0. O `0x0c2c`
  continuou `status 0x11` (Write Hold Mode Activity obsoleto) e foi tolerado.
- **Scan LE:** `0x200b` (LE Set Scan Parameters) respondeu **status 0** duas vezes — `07 01 40 00 30 00 00 00` (ativa)
  e `07 00 09 06 30 00 00 00` (passiva) — e `0x200c` (enable/disable) status 0. O `bluetoothd` registrou
  `Discovery scans enabled active ...`, `Scanning started successfully`, `Bluetooth scan completed` e uma segunda
  varredura passiva (`Scanning started successfully`).
- **Conexão:** `Device connected connectCfmCb status 0` e `ACL connected aclConnectCfm ... status 0 incoming 0`
  (nome do outro aparelho omitido). O BR/EDR também funcionou: `0x0401` (Inquiry), `0x0402` (Inquiry Cancel),
  `0x0405` (Create Connection), `0x040f` e `0x041b` (Read Remote Supported Features) com status 0; o scan LE terminou
  com `Scanning stopped successfully. 97 Advertising Events, 0 dropped pkts`.
- **Encerramento:** nenhum `exited due to exit(1)` do pid 174 nessa janela; `usb> return` levou a `usb: ending the run`
  e o aparelho voltou ao fastboot sem panic.
- **Ainda não testado:** pareamento/discoverabilidade pela UI dos Ajustes, áudio, ciclos de reconexão/reinício e
  coexistência de longa duração com Wi-Fi. O `0x200b` funcionou **com** a estação Wi-Fi ativa (`scsc=8 wifi=1`).
