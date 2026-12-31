# AirDrop

Regras comuns: [README.md](README.md).

**Branch:** `claude/troika-airdrop` (**novo**: criar a partir da `main`, se ainda não existir).

**Ler antes:** [WIFI-BT.md](../WIFI-BT.md), [REFERENCIAS.md](../REFERENCIAS.md).

## Onde está (2026-12-30)

**Estado em 2026-12-30 04:03:** Wi-Fi (v29) e Bluetooth (bt7) validados no boot; o bridge SCSC ganhou os ganchos LE
do AirDrop (bt8–bt11). A UI do AirDrop foi aberta no aparelho e o modo **"Everyone for 10 Minutes" foi selecionado**
na bt13 (03:59–04:01), mas ainda não há advertising LE observado e o `wifip2pd` (agora presente no ramdisk) sai com
`exit(1)` ~0,1 s após o spawn (o `launchd` o reexecuta a cada 10 s). A bt13 usou um kernel antigo sem o rastreio novo;
o kernel foi recompilado às 04:02 e a bt14 (local, ainda não testada) junta o rastreio `HCI air` a um ramdisk com o
`wifip2pd` verboso (`OS_ACTIVITY_DT_MODE`). O estudo de viabilidade do AWDL está abaixo; nada de AWDL foi
implementado nem testado.

## Ganchos encontrados (2026-12-29, leitura; nada testado)

- **AWDL no `melvincarroz/ios-hyper`**: a pilha `drivers/board/awdl*.c`, `awdl_apple80211.c` e
  `drivers/iokit/BoardAWDL.cpp` (BSD-2-Clause-Patent, vinda do OneiOS/`brunostjohn`) publica uma interface `awdl0` com
  `IO80211InterfaceRole = "AirLink"`; o `wifip2pd` a encontra e abre um user client (seletores 0–7; anel de eventos de
  64 KiB). O `CARD_CAPABILITIES` (12) liga o bit 32 no byte 4 para anunciar AWDL. O README relata AirDrop com Mac e
  iPhone (~450 KB/s) usando o segundo rádio do chip de Wi-Fi e mantendo o Wi-Fi em 2,4 GHz (`nw_pk_5ghz=0`); não
  funciona com o Wi-Fi em 5 GHz nesse port. O protocolo AWDL (TLVs, janelas de disponibilidade, eleição de mestre) está
  documentado no cabeçalho de `awdl.h`; créditos em [REFERENCIAS.md](../REFERENCIAS.md#wi-fi-bluetooth-e-airdrop-2026-12-29).
- **Bluetooth LE do AirDrop**: no mesmo port, `Documentation/bluetooth.md` descreve `bt_quirks=0x40` (anunciar) e
  `0x80` (ouvir outros aparelhos), com os vendor commands da Apple traduzidos para HCI; `0xfe29` vira LE Set Extended
  Scan Enable (0x2042) e o endereço do advertising set é guardado para criá-lo antes do primeiro comando do
  `bluetoothd`. O controller/SoC de lá é Qualcomm, não o SCSC S620. **No troika:** a bt7 já responde localmente
  os vendor commands OGF `0x3f` (com os dados que os parsers leem), `0x2007`, `0x204a`, `0x2024`/`0x2031`/`0x2074`/`0x207d`,
  liga os bits LE do `0x1002` e descarta eventos `0xff` — pré-requisito para os comandos Apple chegarem ao `bluetoothd` —,
  mas `0xfe29` → `0x2042` e a criação do advertising set
  (`bt_quirks=0x40`/`0x80`) **não** foram implementados no bridge SCSC; ficam como gancho para a sessão de
  AirDrop, que precisa confirmar antes se o firmware MX140/controlador oferece extended advertising. No teste de
  2026-12-30 a bt7 completou o init HCI, habilitou o scan LE legado e estabeleceu uma conexão ACL; a base Bluetooth
  para a sessão de AirDrop está funcionando, mas os ganchos Apple acima continuam por implementar.
- **Atenção para a sessão de AirDrop — interceptação dos vendor commands Apple:** o bridge atual (bt7) responde
  genericamente **qualquer** vendor command OGF `0x3f` localmente com sucesso (`bt_host_command()`), sem enviá-lo ao
  controlador. Para o AirDrop, os comandos Apple de anúncio/escuta (ex.: `0xfe29`) precisam ser reconhecidos e
  tratados **antes** dessa resposta genérica e traduzidos para o controlador (ex.: `0xfe29` → `0x2042`); caso contrário
  o `bluetoothd` acredita que anunciou/escutou enquanto nada foi configurado no firmware. Também será preciso tratar o
  `BT_Q_ADV_ADDR` do hyper (guardar o endereço do advertising set antes do `0x2036`) e confirmar se o MX140 oferece
  extended advertising; o descarte de eventos vendor `0xff` também pode precisar de exceção para eventos Apple.
- **Pré-requisito do `wifid`**: `components/wifi/inject_wifid.c` do `ios-hyper` mostra o auto-join parado no Wallet
  (`PKPassLibrary passesOfType:` espera o `passd`), e depois em `AlreadyAssoc` por uma rede associada vazia. É um
  gancho separado para o Wi-Fi; pode ser necessário para `sharingd`/`wifip2pd` verem redes conhecidas.
- **No troika**: nada de AWDL implementado; o estudo de viabilidade está na seção abaixo. Só interessa o modo "Todos";
  nada de conta, certificado ou identidade Apple.

### LE do AirDrop: o que o `ios-hyper` faz (2026-12-30, leitura)

O hyper só liga os quirks de AirDrop com `awdl=1` (`BT_Q_ADV_ADDR | BT_Q_LE_SCAN`, além dos padrão). No bridge atual
(bt7) os vendor commands são respondidos genericamente e os comandos LE padrão vão ao firmware; por isso os passos
abaixo entram **antes** da resposta genérica e antes do envio ao firmware.

- **Anúncios (`BT_Q_ADV_ADDR`, `0x40`):** o `bluetoothd` do Darwin 27 cria o advertising set com comandos vendor da
  Apple (respondidos localmente, nunca enviados) e depois manda `0x2037` (dados do set) e `0x2039` (enable de um set),
  sem ter mandado `0x2036`/`0x2035`. O hyper mantém 16 sets (`made`/`pending`), guarda o endereço aleatório de um
  `0x2035` que chegue antes de o set existir e responde `Command Complete` local; antes do primeiro `0x2037`/`0x2039`
  de um set não criado, segura o comando e envia ao controlador a cadeia: `0x2036` (legacy, `ADV_NONCONN_IND`,
  intervalos 30–40 ms, três canais primários, PHY 1M, endereço aleatório se guardado senão público) e, se houver
  endereço aleatório, `0x2035`; espera as respostas dos dois e só então libera o comando original. `0x0c03` e `0x203d`
  (Clear Advertising Sets) zeram `made`/`pending`; `0x203c` remove um set.
- **Escuta (`BT_Q_LE_SCAN`, `0x80`):** o `bluetoothd` liga/desliga o scan com o vendor command Apple `0xfe29`
  (`_BCM_OlympicLESetScanEnable`, 9 bytes; `c[4]` 1 = on, 0 = off), nunca com `0x2042`. O hyper intercepta `0xfe29`
  antes da resposta genérica e o traduz para `0x2042` (LE Set Extended Scan Enable: on/off, filtro de duplicados
  conforme `bt_scan_filter`, sem duração/período), segurando a resposta do `0xfe29` até o controlador responder o
  `0x2042`. Se chegar `0x2041` (LE Set Extended Scan Parameters) com o scan ligado, ele o cerca com `0x2042` off, envia
  o `0x2041` e depois `0x2042` on, liberando a resposta do `0x2041` só no fim. A resposta do `0x2042` do controlador é
  consumida e os relatórios LE (`LE Meta 0x0d`, que o event mask `0x2001` do `bluetoothd` pede) seguem para ele;
  eventos vendor `0xff` continuam descartados.
- **Ordem no troika:** especializar `bt_host_command()`/`scsc_bt_send()` em `hakios.scsc.c` para reconhecer `0xfe29`,
  `0x2035`, `0x2036`, `0x2037`, `0x2039`, `0x203c`, `0x203d`, `0x2041` e `0x2042` antes de `(opcode >> 10) == 0x3f` e
  do envio ao firmware; hoje `0x2035`–`0x2039` seguem para o firmware e não sabemos se o MX140 os aceita. Primeiro
  passo prático: ver no log o que o firmware responde a `LE Read Maximum Advertising Data Length`/`0x2036`/`0x2042`
  (ou testar os comandos crus na serial), antes de portar a máquina de estados.
- **Observado na bt7 (sem AirDrop ligado):** o `sharingd` já tinha sessões de scan LE (`com.apple.sharingd-central-...`),
  mas o `bluetoothd` usou os comandos padrão `0x200b`/`0x200c`; não houve `0xfe29`, `0x2035`–`0x2039`, `0x2041`/`0x2042`,
  `0x200a`/`0x2009` nem `0xfe2c` no log bruto. Os comandos Apple de anúncio/escuta do AirDrop só devem aparecer depois
  de ligar o AirDrop (Ajustes/Control Center), então o teste de LE precisa desse passo na UI.
- **Implementado e testado no boot (2026-12-30):** `hakios.scsc.c` ganhou o opt-in `bt_airdrop=1` (ou `=2` para usar
  o scan legado `0x200c`): em `bt_host_command()`, `0xfe29` é interceptado antes da resposta genérica; o scan é ligado/
  desligado pelo comando equivalente e a resposta sintética do `0xfe29` fica retida em `bt_scan_held` até
  `bt_scan_event()` ver o `Command Complete` do controlador (`0x2042` ou `0x200c`), quando entrega o evento ao
  `bluetoothd`. Para os anúncios, `bt_adv_command()`/`bt_adv_event()` implementam o `BT_Q_ADV_ADDR`: guardam o
  endereço de `0x2035` antes de o set existir, sintetizam `0x2036` legacy (`ADV_NONCONN_IND`, 30–40 ms, 3 canais) +
  `0x2035` antes do primeiro `0x2037`/`0x2039` de um set não feito, e seguram a resposta do `0x2036` até o controlador
  aceitar o endereço. Reset, `0x0c03`, `0x203c` e `0x203d` limpam os 16 sets; sem `bt_airdrop`, a bt7 fica igual.
  Imagem local `xnu-troika-wifi-bt8.img` (SHA-256 `ab21a379…`), root `root-wifi-v8-bt3.apfs`, boot-args completos da
  bt7 (incluindo `usb_gadget=5`, `himax=1`, `restart_to=fastboot`, etc.) + `scsc=8 wifi=1 bt_airdrop=1`, `-s 36000`,
  compilada com `make-kernel`. **Testada no boot em 2026-12-30 01:38:31:** hooks ativos, init HCI e scan LE com status
  0, `return` ao fastboot sem panic; nenhum `0xfe29`/`0x2035`–`0x2039` ainda (AirDrop não ligado na UI). Log em
  [../logs/2026-12-30-bluetooth-bt8-ios.log](../logs/2026-12-30-bluetooth-bt8-ios.log). A primeira bt8 foi gerada sem os
  args de UI e não expôs console USB; refeita com o cmdline completo da bt7. Ainda falta o cercamento de `0x2041` com o
  scan ligado e confirmar no MX140 se `0x2042`/`0x2036`/`0x2035` respondem status 0 depois de ligar o AirDrop na UI.
  Probe de boot `bt_adv_probe=1` (imagem `xnu-troika-wifi-bt9.img`, SHA-256 `a665d197…`) enviou
  `0x2041`/`0x2042`/`0x2035`/`0x2036`/`0x2037`/`0x2039` direto no firmware em 2026-12-30 01:48:06: `0x2035` deu
  status 0, mas `0x203d`, `0x2041`, `0x2042`, `0x2036`, `0x2037` e `0x2039` deram **0x0c (Command Disallowed)** — o MX140
  não aceitou extended advertising/scan por esses comandos. O `0x200b`/`0x200c` legado funciona; próximos passos para o
  LE são testar o scan legado (`bt_airdrop=2`) e estudar a tradução de `0x2037`/`0x2039` para advertising legado. Log em
  [../logs/2026-12-30-bluetooth-bt9-ios.log](../logs/2026-12-30-bluetooth-bt9-ios.log).
- **Probe bt10 (advertising legado, 2026-12-30 01:51:51):** `0x2005` (Set Random Address), `0x2006` (Set Advertising
  Parameters), `0x2008` (Set Advertising Data) e `0x200a` on/off deram **status 0** no MX140; extended continuou `0x0c`.
  Log em [../logs/2026-12-30-bluetooth-bt10-ios.log](../logs/2026-12-30-bluetooth-bt10-ios.log). **Caminho legado:**
  `bt_airdrop=2` para escuta (`0xfe29` → `0x200c`) e traduzir `0x2037`/`0x2039` para `0x2006`/`0x2008`/`0x200a` em vez
  de sintetizar `0x2036`/`0x2035`. A imagem `xnu-troika-wifi-bt11.img` (SHA-256 `c6dd5ac4…`) foi compilada com
  `bt_airdrop=2` e essa tradução (cadeia `0x2006`/`0x2008`/`0x200a` para `0x2037`/`0x2039`, até 31 bytes de dados) e
  testada no boot em 2026-12-30 02:34–02:37 (hooks ativos, `return` sem panic), mas sem o AirDrop realmente ativado;
  falta ligar o "Everyone" e conferir os comandos/dados reais do `bluetoothd`.
- **UI e bt11 (2026-12-30 02:34–02:37):** o caminho de UI foi aberto por toques no console (Ajustes → General → AirDrop).
  No iOS 16.5 as opções são `Receiving Off`, `Contacts Only` e `Everyone for 10 Minutes` (não há "Todos" permanente).
  A tela foi capturada em Receiving Off; o toque seguinte em Everyone caiu na tela de bloqueio porque o aparelho bloqueia
  após 30 s sem toque, então **"Todos" não foi ativado**. O log da bt11 (`bt_airdrop=2`) mostrou apenas o `sharingd`
  abrindo sessões de scan LE (`com.apple.sharingd-central-92-39/40`, UUID `9AA4730F-B25C-4CC3-B821-C931559FC196`) com os
  comandos legados `0x200b`/`0x200c`, um `0x2005` e tráfego vendor; **não houve `0x2035`–`0x2039`, `0x2041`/`0x2042` nem
  `0xfe29`**. Logo, a tradução de advertising estendida ainda não foi exercitada por um AirDrop ativo. O código
  acrescentado na bt12 registra `scsc-bt: HCI air <op> len …` para os primeiros 400 comandos do host nas faixas
  `0x2005`–`0x200a`, `0x2035`–`0x2042` e `0xfe29`, com dump dos dados em `0x2008`/`0x2037` (o trace genérico `iOS TX`
  para em 700 comandos). **Atenção:** a imagem bt12 (`2c92d9a0…`) e a bt13 foram montadas com o `hakios-kernel` antigo
  (01:56, sem recompilar depois do patch), então esse rastreio não estava nelas; o kernel foi recompilado às 04:02
  (confirmado por `strings hakios-kernel | grep 'HCI air'`) e só entrou na bt14. O roteiro automático agora toca
  "Everyone" logo após abrir a tela, antes do auto-lock.
- **`com.apple.wifip2pd` faltando no ramdisk (2026-12-30):** no log da bt11 o `wifid` pede `com.apple.wifip2pd` ao
  `launchd` e recebe `failed lookup ... No such process` dez vezes. O system image tem `/usr/libexec/wifip2pd` e o
  plist stock, mas o `/LaunchDaemons` do ramdisk não tem `com.apple.wifip2pd.plist`: o `mkjobs.py` filtra os jobs
  pelo `DENY` (que contém `wifi`) e só aceita os nomeados em `DARWIN_JOBS`, como `com.apple.wifid`. O `build.sh`
  ganhou `WIFIP2PD=1` para incluir o job. O ramdisk local `root-wifi-bt4.apfs` foi feito extraindo o
  `root-wifi-v14.apfs` e mesclando os arquivos do Bluetooth da `root-wifi-v8-bt3.apfs` (plist verboso do
  `bluetoothd`, `libhakios.bluetool.dylib`, `etc/bluetool/*`, `fw/btmac.info` e a linha do `BlueTool` no
  `etc/inject.conf`), mais o plist de `com.apple.wifip2pd` gerado pelo `mkjobs.py`. Validei por extração que o ramdisk
  final confere com a árvore mesclada (sem arquivos a mais ou a menos). A imagem local `xnu-troika-wifi-bt13.img`
  (SHA-256 `0f0d7d70…`, `bt_airdrop=2` + esse ramdisk) foi testada em 2026-12-30 03:59–04:01 (abaixo). O kernel dessa
  imagem ainda era o antigo; depois de recompilá-lo, a bt14 (`xnu-troika-wifi-bt14.img`, SHA-256 `d8554ccd…`, ramdisk
  `root-wifi-bt5.apfs` idêntico ao bt4 com `OS_ACTIVITY_DT_MODE=YES`/`OS_ACTIVITY_ENABLE_DYNAMIC=1` no `wifip2pd`) foi
  compilada mas ainda não testada: o aparelho foi retomado por modem/fairplay logo após a bt13.
- **Teste bt13 — "Everyone for 10 Minutes" ativado (2026-12-30 03:59–04:01):** a bt13 subiu, a UI abriu Ajustes →
  General → AirDrop e o toque em Everyone marcou **"Everyone for 10 Minutes"** (capturas privadas; a seleção persistiu
  após 15 s). O `wifip2pd` deixou de ser `failed lookup`: o `launchd` o spawnou (`Successfully spawned wifip2pd[...]
  because ipc (mach)`), **mas ele saiu com `exit(1)` ~0,1 s depois** e o `launchd` o reexecuta a cada 10 s (5 spawns,
  4 exits(1) na janela). Sem `OS_ACTIVITY_DT_MODE` o `wifip2pd` não deixou o motivo no console. O `sharingd` abriu/
  manteve o scan LE (`com.apple.sharingd-central-82-38`, UUID `9AA4730F-…`; comandos `0x200b`/`0x200c`) mas **não houve
  `CBMsgIdStartAdvertising`, `0x2037`/`0x2039`, `legacy adv` nem outro advertising no log**; os únicos
  `StopAdvertising` foram de `bluetoothd-peripheral-177-13/14` antes do toque. Como o kernel da bt13 era o antigo, o
  rastreio `HCI air` não estava ativo; a bt14 (kernel recompilado + `wifip2pd` verboso) é o próximo teste. O
  `wifianalyticsd` apareceu como `failed lookup` 3 vezes (não deve impedir o LE, mas fica anotado). Como reserva, a bt15 (`xnu-troika-wifi-bt15.img`, SHA-256
  `5f07e5b9…`) é a bt14 com `OS_ACTIVITY_DT_MODE`/`OS_ACTIVITY_ENABLE_DYNAMIC` também no `sharingd`; local, ainda
  não testada. Trecho anonimizado em
  [../logs/2026-12-30-bluetooth-bt13-ios.log](../logs/2026-12-30-bluetooth-bt13-ios.log).

- **Advertising legado no controller (bt13):** no boot o `bluetoothd` registra `BT chip support for BT Spec
  advertisingsets : disabled`, `support for BT 5.0 advertising sets is disabled` e `Extended Advertising is disabled`;
  a pilha diz `Stack supports 4 advertising instances` e sobe duas instâncias legadas (`ADV Instance:0`
  connectable, `ADV Instance:1` non-connectable) com `background advertising sessions:AppleMFG:0 Extended:0`.
  Depois de ativar "Everyone" (04:00:57), não houve novas linhas `Server.LE.Advertise` nem `AppleMFG` > 0; os únicos
  `StopAdvertising` foram de `bluetoothd-peripheral-177-13/14` antes do toque. Ou seja, o AirDrop LE, quando vier, deve
  sair pelo caminho legado (`0x2006`/`0x2008`/`0x200a`) e não pelo estendido (`0x2037`/`0x2039`); o `bt_airdrop=2`
  continua como seguro.
- **Prontidão do AirDrop em `sharingd`:** strings do binário mostram `AirDrop not ready: wifi=%d, bluetooth=%d,
  hotspot=%d, carplay=%d, receivingEnabled=%d`, e os estados `AirDrop Advertising`, `AirDrop Available`,
  `AirDrop Receiving`, `AirDrop discoverable mode changed` (além de recusas por entitlement, como `%@ is not entitled
  to do AirDrop discovery`). Isso é consistente com a bt13: mesmo com "Everyone for 10 Minutes" marcado na UI, o
  advertising pode não começar enquanto a parte `wifi` (AWDL/`wifip2pd`) não estiver pronta; a bt15 (sharingd verboso)
  deve dizer qual componente está em 0.

- **Experiência única com ativação pelo mantenedor (2026-12-30 15:16, imagem bt17, `bt17full`):** o mantenedor tocou
  **Everyone for 10 Minutes** na tela; a análise de pixels prova a seleção (checkmark azul em y=278‰ nas capturas
  07/08/09, estável por 2+ min) e a janela de espera foi **sem nenhum toque meu** — só leitura de log. Depois do
  toque: `bluetoothd` reiniciou o stack LE (`Stack Will/Did Start`), o traço `HCI air` capturou o `0x2005` (Set
  Random Address, novo endereço aleatório `87 3a e2 d6 1e 57`), o subsistema de advertising leu a TX power e
  declarou **2 instâncias legadas** (connectable + non-connectable) — mas **`updateAdvertisement not doing anything`,
  `AppleMFG:0` e nenhum comando de advertising em todo o log** (`0x2006/0x2008/0x200a/0x2035–0x2039/0xfe29` nunca
  apareceram); o `sharingd` só escaneou (central, nível 2) e o `wifip2pd` morreu **20×** no `Sandbox check failed
  ... Sandbox.swift:109`. O **Mac do mantenedor não viu o aparelho** no AirDrop (teste manual dele) — coerente: não
  há anúncio no ar. Conclusão: com Everyone ativo, o que falta para o advertising é a prontidão do AWDL/`wifip2pd` (e
  talvez o nome nulo do BT); a **bt18** (limpa o filtro de duplicados do scan, traça `0x0c13`/`0x0c14` e o subevent
  LE, roots verbosos para `sharingd`/`bluetoothd`/`wifip2pd`) ataca esses dois pontos. Log bruto local
  `troika/bt/bt17full-20261230-151521/` (privado).
## Estudo de viabilidade do AWDL no MX140 (2026-12-30, leitura; nada testado)

- **Firmware:** o `mx140.bin` de fábrica (1.835.952 bytes, lido do `vendor`) contém strings de `mlme_nan_internal.c`,
  `mlme_nan_availability.c`, `mlme_nan_common.c` e `MlmeNan`: há NAN (Wi-Fi Aware) com disponibilidade agendada. Não há
  strings de AWDL, AirDrop, P2P, action frame ou monitor — o que não prova ausência de suporte, mas é o que se vê no
  binário.
- **Driver SCSC do Exynos 9610** (`LineageOS/android_kernel_motorola_exynos9610`, `drivers/net/wireless/scsc/`):
  - `fapi.h`/`mlme.h`/`mlme.c` têm `MLME_REGISTER_ACTION_FRAME_REQ` (0x200f), `MLME_SEND_FRAME_REQ` (0x2010),
    `MLME_RECEIVED_FRAME_IND` (0x230d) e `MLME_FRAME_TRANSMISSION_IND` (0x230c). `mlme.c` monta `MLME_SEND_FRAME_REQ`
    com `FAPI_DATAUNITDESCRIPTOR_IEEE802_11_FRAME` e `FAPI_MESSAGETYPE_IEEE80211_ACTION`/`_MGMT`; `mlme.h` define
    `SLSI_ACTION_FRAME_PUBLIC` e `SLSI_ACTION_FRAME_VENDOR_SPEC`; `ioctl.c` e `cfg80211_ops.c` usam isso para action
    frames (P2P/unsync). O `MLME_RECEIVED_FRAME_IND` entrega `vif`, `data_unit_descriptor` e `channel_frequency` (sem
    RSSI/TSF).
  - `MLME_SET_CHANNEL_REQ`/`UNSET_CHANNEL`, `MLME_SET_NOA_REQ` e `MLME_SET_CTWINDOW_REQ` existem para permanência em
    canal/janelas; `FAPI_VIFTYPE_MONITOR` + `TEST_CONFIGURE_MONITOR_MODE_REQ` e `slsi_start_monitor_mode()` (só com
    `CONFIG_SCSC_WLAN_DEBUG`) criam VIF de monitor e entregam frames 802.11 crus (`sap_ma.c`).
  - `MLME_NAN_START/PUBLISH/SUBSCRIBE/FOLLOWUP` e `MLME_NDP_*` implementam Wi-Fi Aware; é outro protocolo, não AWDL.
- **AWDL do hyper:** `drivers/board/awdl0.c` diz que o rádio é um AP silencioso no **segundo MAC** do chip Wi-Fi, em
  5220 MHz (canal 44), enviando action e data frames por management TX (WMI) e ouvindo num vdev monitor; o rádio não
  troca de canal e o engine só conhece o canal 44. O `README.md` fala em AirDrop com o Wi-Fi conectado em 2,4 GHz
  (`nw_pk_5ghz=0`), ~450 KB/s, usando esse segundo rádio. Os frames são action `0xd0` com corpo vendor-specific `0x7f`
  /OUI `00:17:f2`/subtipo `0x08`/versão `0x10` e data frames 802.11 com LLC/SNAP no BSSID AWDL.
- **O que isso significa no troika:** o S620 é um único chip combo Wi-Fi+Bluetooth; não há segundo MAC/rádio no FAPI
  SCSC. O NAN do firmware tem janelas de disponibilidade, mas não fala AWDL. As peças possíveis de usar seriam as de
  baixo nível (action TX/RX e talvez monitor VIF), mas faltam: (1) envio e recepção de **data frames** AWDL (o FAPI só
  foi visto para management/action; `slsi_mlme_send_frame_data()` usa descritor 802.3); (2) **TSF/RSSI** para alinhar
  janelas (o ind só traz frequência; o caminho monitor teria de ser medido); (3) **troca de canal/janelas** precisas
  sem derrubar a estação — o hyper usa um segundo rádio justamente para manter o Wi-Fi em 2,4 GHz.
- **Já no driver troika:** `hip_register_action()` em `hakios.scsc.c` (chamado no join) envia
  `MLME_REGISTER_ACTION_FRAME_REQ` (0x200f) com bitmaps `0x00020632`/`0x00020612`, que incluem Public Action
  (categoria 4, bit 4) mas **não** Vendor-Specific (bit 31/categoria 127); `MLME_SEND_FRAME_REQ` (0x2010) já é usado por
  `hip_send_eapol()` para frames 802.3/EAPOL, e `hip_fill()` aceita payload 802.11. Para o AWDL seria preciso acrescentar o
  bit 31 ao registro e enviar action/data frames por 0x2010 com descritor 0 / message_type 0x10 e canal 44; RX de data
  frames/monitor e TSF continuam em aberto.
- **`wifip2pd` no system image:** o binário stock (`/usr/libexec/wifip2pd`) referencia `apple80211_awdl_*` (estado,
  estatísticas, `AWDLActionFrame`, `AWDLAttribute`), `IO80211Driver`/`IO80211CommandSender` e `CoreP2P`. O job no
  ramdisk (bt13) só faz o `wifid` encontrá-lo; para AWDL/AirDrop de ponta a ponta o `apple80211` do kernel ainda precisa
  responder a esses pedidos e sustentar a interface `awdl0` (AirLink). O plist stock fica em
  `/System/Library/LaunchDaemons/com.apple.wifip2pd.plist` no system image; o `mkjobs.py` o deixava de fora porque
  `wifi` está no `DENY` (opt-in `WIFIP2PD=1` no `build.sh`).
- **O que falta no kernel para o `wifip2pd`:** o binário importa `Apple80211Open`, `Apple80211BindToInterfaceWithService`,
  `Apple80211RawGet/Set`, `Apple80211RawP2PEventMonitoringInit` e `IOServiceOpen`. No troika, `hakios.wlan.cpp` publica
  o controlador `IO80211Controller` e o `en0` com `IO80211InterfaceRole = "Infrastructure"`, mas o
  `HakiosWLAN::newUserClient` devolve `kIOReturnUnsupported`; não há serviço `AirLink` nem user client do anel de
  eventos. Em `hakios.apple80211.c`, `VIRTUAL_IF_CREATE`/`VIRTUAL_IF_DELETE` (94/95) só aparecem na tabela de nomes e
  caem em `EOPNOTSUPP`. O hyper resolve isso com `drivers/iokit/BoardAWDL.cpp` (serviço `AirLink`, selectors 0–7 e
  No `apple80211.c` do hyper, `set_vif()` atende 94/95/503: `VIRTUAL_IF_CREATE` lê 32 bytes
  (`struct a80211_virt_if_create`: `unit` u32 em 0, `mac[6]` em 4, reservado u16 em 10, `role` u32 em 12 — 6 = AWDL —,
  `bsd_name[16]` em 16), chama `board_awdl_vif_create()` e devolve o payload com o nome; `CARD_CAPABILITIES` liga o
  bit 32 quando `board_awdl_capable()`. O nosso `awdl_cap=1` reproduz só a parte do bit; `set_vif` e o serviço
  `AirLink`/user client ainda não existem no troika. Fonte: `drivers/board/apple80211.c`, `drivers/board/awdl_apple80211.h`
  e `drivers/board/awdl0.c` do `melvincarroz/ios-hyper` (BSD-2-Clause-Patent, via OneiOS/brunostjohn; créditos em
  [REFERENCIAS.md](../REFERENCIAS.md#wi-fi-bluetooth-e-airdrop-2026-12-29)).
  anel de 64 KiB) e `drivers/board/awdl_apple80211.c`; é o próximo grande bloco para o AWDL. Para diagnosticar, o boot arg `awdl_cap=1` (opt-in, padrão desligado)
  liga o bit 32 no `CARD_CAPABILITIES`; a bt16 (`xnu-troika-wifi-bt16.img`, SHA-256 `a192ab93…`, root
  `root-wifi-bt5.apfs`, mesmos args da bt14 + `awdl_cap=1`) é local e ainda não testada.
- **Stub `AirLink` (2026-12-30):** `hakios.wlan.cpp` ganhou o serviço `HakiosAWDLInterface` com
  `IO80211InterfaceRole`/`IO80211VirtualInterfaceRole = "AirLink"` e o user client `HakiosAWDLUserClient` (anel de 64 KiB,
  estado de 4 KiB, selectors 1/2/3/4/5/7 básicos; selector 0 ainda retorna `kIOReturnUnsupported`), e
  `hakios.apple80211.c` ganhou `set_vif` para 94/95/503 (payload de 32/20 bytes, `role` 6 = AWDL, devolve
  `bsd_name = "awdl0"`). Tudo atrás do boot arg `awdl_stub=1` (padrão desligado; `awdl_cap=1` segue só ligando o bit 32).
  Também ganhou `get_awdl`/`set_awdl` em `hakios.apple80211.c` para pedidos com `req_if_name = awdl0`
  (GET 4/9/12/13/19/43/44/96/97/117/129/148/163/217/244; SET 117/148/217/163/244/389/164/415; o resto
  `EOPNOTSUPP`), com estado estático de sync/estratégia/canais. A imagem local `xnu-troika-wifi-bt17.img`
  (SHA-256 `702b0b02…`, root `root-wifi-bt5.apfs`, args `bt_airdrop=2 awdl_cap=1 awdl_stub=1`) foi recompilada e
  ainda não testada; o log deve mostrar `apple80211:` para os pedidos do `awdl0` e `HakiosAWDL:` ao publicar/abrir o
  serviço.
- **Experimentos mínimos (quando Wi-Fi/Bluetooth estiverem validados):** (a) emitir `MLME_REGISTER_ACTION_FRAME_REQ`
  (vendor-specific) e `MLME_SEND_FRAME_REQ` de um action AWDL no canal 44 e ver `CFM`, `FRAME_TRANSMISSION_IND` e se um
  monitor/segundo aparelho recebe; (b) testar VIF monitor em 5220 MHz e se entrega action/data frames, RSSI e algum
  timestamp; (c) testar `MLME_SEND_FRAME_REQ` com frame de dados 802.11 ou se só management/action funciona; (d) medir
  coexistência com a estação no ar (mesmo canal, canais diferentes) e se o firmware aceita `SET_CHANNEL`/NOA sem
  desconectar. Sem (a)+(b) não há AWDL; se não der, registrar o "não dá" com o motivo.

## Próximos passos

1. **Fechar Wi-Fi e Bluetooth de ponta a ponta:** validar a v29 do Wi-Fi (IP/máscara/roteador/proxy, 5 GHz nos
   Ajustes, resumo `apple80211` sem panic) e a UI/áudio/reconexão/coexistência do Bluetooth; só então abrir a sessão de
   AirDrop.
2. **Provas mínimas no MX140:** testar action TX/RX, monitor VIF, data frames AWDL e coexistência (seção acima); se o
   firmware recusar ou não houver TSF, registrar o "não dá" com evidência.
3. **`wifid`/`wifip2pd`:** a bt13 resolveu o `failed lookup` e o `wifip2pd` passou a ser spawnado, mas sai com
   `exit(1)`; a bt14 traz o `wifip2pd` com `OS_ACTIVITY_DT_MODE=YES` para ler o motivo no console. Entender o que falta
   para o `wifip2pd` abrir o user client da `awdl0` (interface com `IO80211InterfaceRole = "AirLink"`,
   `CARD_CAPABILITIES` bit 32) e se ele precisa de outros jobs (`wifianalyticsd`/`wifivelocityd`); testar `sharingd` e o
   bloqueio do Wallet (`inject_wifid.c`) num volume sem rede salva.
4. **Bluetooth LE / AirDrop:** com **Everyone for 10 Minutes** já ativado (bt13) e sem advertising observado, rodar a
   bt17 (`awdl_cap=1 awdl_stub=1`, com os handlers `awdl0`) e, se preciso, a bt16 (só o bit 32) e a bt14 de
   referência; ler o `HCI air`, o log do `wifip2pd` e os `HakiosAWDL:`: confirmar se o `sharingd` só pede advertising
   depois de o `wifip2pd`/AWDL subir. Se aparecer advertising legado (`0x2005`–`0x200a`) ou estendido
   (`0x2035`–`0x2039`), analisar endereço (público/aleatório) e dados (31 bytes); validar a tradução legada e o
   encadeamento `0x2006`/`0x2008`/`0x200a` no MX140, ou confirmar que o caminho legado já anuncia sem tradução, e
   testar a descoberta com outro aparelho Apple. O scan do `sharingd` já usa `0x200b`/`0x200c` (legado); revisar o
   descarte de eventos `0xff` e o `0xfe29` só se aparecerem no log. Anotar o resultado (funciona/não funciona) na
   sessão.
5. Só depois integrar os ganchos de AWDL/LE ao kernel e testar com dois iPhones/Mac; o objetivo é o modo "Todos",
   sem conta, certificado ou identidade Apple.

## Atenção

Só o modo "Todos" interessa. Nada de conta, certificado ou identidade Apple copiados de outro aparelho.

## Prompt para abrir a sessão

```text
Tópico: AirDrop modo "Todos" ponta a ponta, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md, docs/troika/sessoes/airdrop.md (inteiro) e
docs/troika/REFERENCIAS.md e siga-os: branch claude/troika-airdrop (criar a partir da main), commit e push conforme
avança, logs anonimizados, documentação em dia (docs-check antes de commitar). Não teste no aparelho sem que eu diga
que ele está livre. Só o modo "Todos" — nada de conta, certificado ou identidade Apple; todo código reaproveitado
(ios-hyper/OneiOS/brunostjohn, driver SCSC) creditado em REFERENCIAS.md.
Onde parou: eu ativei "Everyone for 10 Minutes" na tela (2026-12-30, confirmado por pixel nas capturas) e o
bluetoothd reiniciou o stack LE, mas ZERO comandos de advertising saíram (0x2006/0x2008/0x200a/0x203x/0xfe29;
AppleMFG:0) e o Mac não viu o aparelho. Causa raiz conhecida: o wifip2pd morre 20× por boot com "Sandbox check failed
... [CoreP2P/Sandbox.swift:109]" (o perfil /System/Library/Sandbox/Profiles não está no system image) e é o bloqueio
único para o AWDL. O stub AirLink/awdl0 (awdl_stub=1, set_vif 94/95/503, GET/SET do awdl0) já está no kernel, não
validado. Imagem: xnu-troika-wifi-bt18.img (1793aa73…) com traços HCI air, subevent LE, 0x0c13/0x0c14 e roots
verbosos (bt6).
Primeiro passo: resolver o perfil de sandbox do wifip2pd (conferir os .dmg do IPSW e/ou interpretar Sandbox.swift:109),
montar o ramdisk novo (apfs-extract.py + mkapfs.py já usados) e rodar comigo ativando o Everyone de novo; depois
validar o stub AirLink e o pedido VIRTUAL_IF_CREATE (94/95/503) e o que o sharingd faz em seguida.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
## Fechamento off-line da bt19 (2026-12-31)

Na branch `claude/wifi-bt`, sobre a main `4e80c14`, sem PR: `2b1a38a` implementa o selector 0 do user client
AirLink no formato do `BoardAWDL.cpp` do ios-hyper (BSD-2-Clause-Patent conferida arquivo a arquivo, crédito no
código), com `HakiosAWDLGet()` em `core/drivers/wifi/hakios.apple80211.c` reaproveitando as respostas `get_awdl()`
do `awdl0`; o nome `HakiosAWDLUserClient` ficou, porque a referência funcionando usa classe própria fora da lista
do entitlement e publica `NativeSandboxGrantProcess` com `wifip2pd,wifid`, que o stub já publicava. `3c6d31c`
responde os pedidos `apple80211` 5 `POWERSAVE`, 6 `PROTMODE` e 18 `INT_MIT` como desligados, que é o estado real
desta estação; seguem recusados 8, 57, 346, 386, 387, 423 e o set 422, sem formato público conferido.

O bloqueio do `wifip2pd` ficou com a causa provada no IPSW local e na desmontagem do binário, e não é perfil
faltando na seleção da imagem: não há `System/Library/Sandbox/Profiles` no rootfs, o plist stock não tem
`SandboxProfile`, o entitlement declara `com.apple.private.sandbox.profile:embedded` com o valor `wifip2pd` e os
perfis vivem compilados no Sandbox.kext do kernelcache da Apple, que este kernel aberto não tem. No lugar dele, o
stand-in responde permitido a toda consulta, então o `sandbox_check` do daemon retorna zero, ele conclui que não
está confinado e sai, que é o `Sandbox check failed` repetido por boot. A edição desenhada nesse stand-in foi
recusada pela política de segurança da ferramenta e não foi feita por outro caminho; sem ela, o `wifip2pd`
continua morrendo e o advertising do AirDrop segue bloqueado nesse ponto, mesmo com o selector 0 pronto. Se esse
trecho um dia entrar por mãos de Luis, a frente retoma compilando e testando.

Compilação no desktop, clone próprio da branch: `hakios-kernel` de 15.652.776 bytes, SHA-256
`ab1eb21d4c612a6633158ba6cee92cc882d0ce24880c2a8bb568092a99271f15`, e `loader.efi` de 99.840 bytes, SHA-256
`61d729b6cec8ffd77db1288eae0f74b42dfe4009487117b9c0fda84819fe2341`, com a string do selector 0 presente no kernel.
Bancada de host: `scsc-wpa-reset-test` passou; `scsc-hip4-test` falhou numa asserção do próprio teste e
`boot-args-test` acusou o catálogo de boot-args desatualizado, ambos fora dos dois arquivos da bt19 e portanto
pré-existentes a esta rodada. `docs-check` passou com 59 páginas e 149 links.

Ramdisk novo `root-wifi-bt19.apfs` (24.195.072 bytes, SHA-256
`e00a805f55f282c19a01b4975cf96ee4abf633b29c9d02f1b837802852a40847`), montado a partir do `glmetal-root19.apfs`
extraído com o `apfs-tool` do próprio kernel e reconstruído com o `mkapfs.py`, com reextração idêntica arquivo a
arquivo. O `apfs-tool` compilou no desktop com o cabeçalho temporário de SHA-256 do Node
(`CPATH=/usr/include/node`, ligado à `libcrypto` do sistema, a saída registrada em
[IMAGENS.md](../IMAGENS.md)), sem instalar pacote; a extração usou cópia local do `apfs-extract.py` com o
`os.lchmod` protegido, que não existe no Linux. Entraram os jobs `com.apple.wifip2pd` e `com.apple.bluetoothd`,
que o ramdisk da glmetal19 não trazia, a partir dos plists stock do rootfs local no padrão do `mkjobs.py`
(saída e erro no console; `OS_ACTIVITY_DT_MODE=YES` no `wifip2pd`), só dentro da imagem local, nada da Apple no
repositório.

Imagem `xnu-troika-wifi-bt19.img` (52.148.224 bytes, SHA-256
`16e6da4cf87b38390e32d9b07098c82fd72ac191250f3deb2e5c328a32406ce5`), com os argumentos da glmetal19 trocando
`scsc=6` por `scsc=8` (o nível que sobe o Bluetooth e também roda a estação Wi-Fi) e acrescentando
`bt_airdrop=2 awdl_cap=1 awdl_stub=1`, `restart_to=fastboot` conferido dentro da imagem e retorno do loader em
1800 s. Ficou na máquina de montagem, na pasta da frente, e copiada ao MacBook, com tamanho e SHA-256
idênticos dos dois lados por leitura de volta; o disco do MacBook tinha 4,0 GiB livres antes da cópia e 3,9 GiB
depois. Uma primeira montagem com `scsc=6` foi descartada e renomeada, sem ir ao MacBook.

Fila de aparelho registrada, atrás de Metal, modem, áudio, sono, bateria e estresse, sem furar a trava atômica no
MacBook e sem nada que dependa de Luis. Primeiro, fumaça com timeout de 180 s: init HCI, scan LE, auto-join do
Wi-Fi, `wifi ip`, DNS e HTTP 200, com retorno ao fastboot e slot `b` conferido; se falhar, o resto fica para
depois e o aparelho é liberado com o log em pasta privada. Segundo, Ajustes de Wi-Fi e Bluetooth por toques
automáticos com timeout de 240 s, capturas antes e depois e `msgbuf` antes do `return`, para provar ou refutar o
congelamento da página de Wi-Fi e a lista vazia do Bluetooth. Terceiro, AirDrop por toque automático com timeout
de 240 s, lendo sobrevivência do `wifip2pd`, abertura do user client, chamada do selector 0 e comandos de
advertising; com o bloqueio de sandbox como está, o esperado é o `wifip2pd` continuar morrendo, e o valor do
passo é confirmar isso na bt19 e provar o resto do caminho. Nenhum nome de rede nem identificador vai para o
repositório público.

Visto no aparelho continua sendo o de antes: Wi-Fi WPA2 em 2,4 e 5 GHz conectando e navegando, Bluetooth com
init HCI, scan LE e conexão ACL, relatórios LE entregues sem a página listar aparelhos e AirDrop sem advertising.
Só compila: o selector 0 do AirLink, as respostas `apple80211` 5, 6 e 18 e o ramdisk com os dois jobs. Não
sabido: qualquer comportamento novo da bt19 no aparelho, a página de Wi-Fi congelando, a lista de Bluetooth vazia
com nome `(null)` e todo o resto da lista de pendências.

## Fechamento off-line da bt20 (2026-12-31)

Na branch `claude/wifi-bt`, sobre a bt19 (`147467b`), sem PR e sem aparelho: `0819512` instrumenta a descoberta
Bluetooth no bridge HCI e `8aec4d2` instrumenta a abertura da página de Wi-Fi no `apple80211`. O diagnóstico que
sustenta os dois é de evidência, não de formato inventado. No Bluetooth, a página dos Ajustes lista sobretudo
descoberta clássica BR/EDR e um subconjunto filtrado e connectable de LE, então os 331 relatórios LE entregues na
bt18 não provam que a lista devia encher; faltava contar comandos e eventos de inquiry (`0x01`, `0x02`, `0x07`,
`0x22`, `0x2f`), relatórios LE por tipo, comandos vendor respondidos localmente no bridge (os filtros PCF/BD_VSC
que o `bluetoothd` acredita ter aplicado) e `0x0c13`/`0x0c14` com teto próprio, sem endereço nem nome no log. O
bridge passa a dizer esses totais no fim de cada inquiry e a cada 256 relatórios LE, na linha
`scsc-bt: discovery ...`. O nome `(null)` segue sem causa provada: o `ComputerName` semeado e o MobileGestalt
respondem `iPhone`, mas o `bluetoothd` nunca mandou `0x0c13` nem `0x0c14`; a próxima sessão decide entre nome vindo
de outro serviço, leitura antes das preferências ou estado guardado, pelo contador novo e pelo log verboso do
daemon. No Wi-Fi, a varredura é assíncrona e o ioctl não espera, mas o trace geral do `apple80211` parava em 800
linhas e o resumo só saía na parada, então a sessão da bt17 não nomeava onde o `Preferences` parou; pedidos do
`Preferences`, o set `SCAN_REQ`, as primeiras recusas de cada tipo e o evento `SCAN_DONE` passam a ser ditos com
teto próprio, e varredura ou join pendente descartado ao desligar o rádio é registrado. Os pedidos 8 `RATE`, 57
`MCS`, 346, 386, 387, 423 e o set 422 continuam recusados, sem formato público conferido e sem valor real na
fronteira da estação para responder.

Achado do ramdisk, conferido por leitura: o `root-wifi-bt19.apfs` trazia o job `com.apple.bluetoothd` sem
`BT_HCI_TRANSPORT` — pelo `mkjobs.py`, sem a variável o daemon procura `com.apple.uart.sk.bluetooth`, que não
existe aqui —, sem o inject e os scripts do BlueTool e sem `fw/btmac.info`, diferente dos roots da bt18, e o
`preferences.plist` só tinha o `System`, sem `Model`, `__VERSION__` nem o serviço de Wi-Fi semeado. O ramdisk novo
`root-wifi-bt20.apfs` (24.203.264 bytes, SHA-256
`af458ca0df0a0eb18d425b99629036f00d51fad3288883f8b30c67b1871fbc2c`) sai da árvore da bt19 com exatamente sete
arquivos diferentes no manifesto: transporte e log verboso no `bluetoothd`, log verboso no `sharingd`, linha do
BlueTool no `etc/inject.conf`, `lib/libhakios.bluetool.dylib` e os scripts `D22AP.boot`/`D22AP.init` do
repositório, e o `preferences.plist` completo do template do `build.sh`. A reextração conferiu idêntica arquivo a
arquivo. O `fw/btmac.info` continua ausente nesta máquina, então o endereço de fábrica do Bluetooth segue no
fallback de diagnóstico até a peça aparecer; nada foi inventado no lugar dele.

Compilação no clone do desktop: `hakios-kernel` de 15.653.256 bytes, SHA-256
`cf4b1d04b6ac320a58dc35def238370d0e335b4ac7a336d67c6daeef158af849`, e `loader.efi` de 99.840 bytes, SHA-256
`eeb2174ecefc3272f6bda9d07219a503f90bf67101a8ee32d8638b87acc07221`, com as strings novas de descoberta e de
`SCAN_DONE` presentes no kernel. Bancada de host igual à da bt19: `scsc-wpa-reset-test` passou;
`scsc-hip4-test` falhou numa asserção do próprio teste e `boot-args-test` acusou o catálogo de boot-args
desatualizado, ambos fora dos arquivos desta rodada e pré-existentes. `docs-check` passou com 59 páginas e 149
links antes de cada commit.

Imagem `xnu-troika-wifi-bt20.img` (52.156.416 bytes, SHA-256
`abf38196d3dab1bbe551f439fc1c720b4673bf5e85aebb66f06f72f145c07ba9`), com `scsc=8`, `bt_airdrop=2 awdl_cap=1
awdl_stub=1` e `restart_to=fastboot` conferido dentro dela, na pasta da frente no desktop e copiada ao MacBook em
`~/troika-wifi-bt/`, com tamanho e SHA-256 idênticos dos dois lados por leitura de volta; o disco do MacBook tinha
3,7 GiB livres antes da cópia e 3,6 GiB depois. A bt19 ficou onde estava, como anterior imediata desta frente.

A fila de aparelho passa a apontar para a bt20, na mesma posição atrás de Metal, modem, áudio, sono, bateria e
estresse, sem furar a trava e sem nada que dependa de Luis: primeiro a fumaça de 180 s (init HCI com o transporte
corrigido, scan LE, auto-join, DNS e HTTP, retorno ao fastboot), depois Ajustes de Bluetooth e de Wi-Fi por toques
automáticos com capturas e `msgbuf`, lendo a linha `scsc-bt: discovery` no fim do inquiry, os contadores de nome,
os pedidos do `Preferences` e o `SCAN_DONE`, e por fim o AirDrop, com o bloqueio de sandbox do `wifip2pd` como
está e o esperado de ele continuar morrendo. Visto no aparelho continua sendo só o herdado até a bt18. Só
compila: os contadores, o trace da página e o ramdisk corrigido. Não sabido: a causa da lista vazia, do nome
`(null)` e do congelamento da página de Wi-Fi, e todo o comportamento novo da bt20 no aparelho. WPA3/PMF,
802.1X, VHT em larguras maiores, roaming, economia de energia e pareamento/áudio com acessório seguem pendentes,
sem passo seguro nesta rodada.

## Sessão da bt20 no aparelho (2026-12-31, 20:10–20:23 -03)

A fila rodou na vez desta frente, depois do reteste do áudio e antes dos sensores, com a trava
`/tmp/troika-device-lock` adquirida às 20:10:23 -03 e os três boots pela RAM, sem partição escrita e sem
depender de Luis. Logs brutos e capturas ficaram em pasta privada no MacBook
(`~/troika-wifi-bt/sessao-bt20-20261231/`), fora do repositório. Às 20:23 Luis pausou os testes; nenhum boot
novo foi iniciado depois disso, a trava foi liberada com ausência conferida e o aparelho ficou em fastboot no
slot `b`.

**Fumaça (180 s, retorno às 20:13:31).** Init HCI com `START_CFM`, transporte H4 publicado e cliente conectado
nas duas units, com o `bluetoothd` vivo o boot inteiro — o transporte corrigido no ramdisk funcionou no
aparelho. O Wi-Fi associou sozinho, o `configd` configurou o serviço semeado, `wifi ip` mostrou endereço e
gateway publicados, o DNS respondeu e o `wifi tcp` voltou `HTTP/1.1 200 OK`. O `return` encerrou sem panic.

**Ajustes de Bluetooth e Wi-Fi (240 s, retorno às 20:18:29).** A página de Wi-Fi abriu sem congelar desta vez,
com a rede conectada e outras redes listadas, e o trace nomeou os pedidos durante a abertura, com oito eventos
`SCAN_DONE` postados; o congelamento da bt17 não se repetiu e a causa dele segue não sabida. A página de
Bluetooth reproduziu o quadro conhecido: ligado, detectável como `(null)` e lista vazia com spinner. Os
contadores novos separaram a descoberta: oito inquiry clássicos completaram (`inquiry cmds 8 done 8`) com
**zero resultados** (`results 0 rssi 0 extended 0 remote-name 0`), enquanto **809 relatórios LE** foram
entregues ao `bluetoothd`, 362 conectáveis, 155 scan-rsp e nenhum descartado no cartão (`card-dropped 0`), com
40 vendor respondidos localmente. O nome foi escrito uma vez pelo daemon (`name write 1`) e nunca lido
(`read 0`), e mesmo assim a página mostra `(null)`. Ou seja: relatório LE entregue não enche a lista, e o
inquiry clássico não traz resultado nenhum neste ambiente; qual dos dois a página espera, e por que o nome
escrito não aparece, segue não sabido.

**AirDrop (240 s, retorno às 20:23:27).** O `wifip2pd` morreu no `Sandbox check failed` 21 vezes no boot, como
esperado com o bloqueio como está, e nenhum advertising saiu; a abertura do user client e a chamada do
selector 0 não foram exercitadas porque o daemon não sobrevive ao check. Na página do AirDrop o toque caiu em
"Contacts Only" e o diálogo de iCloud não respondeu aos toques seguintes, então "Everyone for 10 Minutes" não
foi ativado nesta sessão; repetir isso depende de novo aviso de Luis, por causa da pausa.

Visto no aparelho nesta sessão: transporte H4 com o ramdisk corrigido, Wi-Fi associando com IP, DNS e HTTP,
página de Wi-Fi abrindo sem congelar, página de Bluetooth vazia com nome `(null)` e os contadores de
descoberta acima, e o `wifip2pd` morrendo no check de sandbox na bt20. Só compila: o selector 0 do AirLink e as
respostas `apple80211` 5, 6 e 18, ainda sem exercício no aparelho. Não sabido: a causa da lista vazia e do nome
`(null)`, a causa do congelamento da bt17, e todo o caminho do AirDrop além do check de sandbox. WPA3/PMF,
802.1X, VHT em larguras maiores, roaming, economia de energia e pareamento/áudio com acessório seguem
pendentes.
