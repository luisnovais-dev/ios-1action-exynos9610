# Bluetooth

Regras comuns: [README.md](README.md).

**Branch:** `claude/wifi-bt`, worktree `.claude/worktrees/wifi-bt`.

**Ler antes:** [WIFI-BT.md](../WIFI-BT.md), [SYSTEMCHECK.md](../SYSTEMCHECK.md).

## Onde está (2026-12-29)

Fora do iOS, `scsc=7` (HCI reset) e `scsc=8` (BLE, 250 anúncios) passaram. No iOS, o `bt2` já entrega o H4 ao
`bluetoothd` e ao `BlueTool`, mas o `bluetoothd` ainda sai com `exit(1)` após `0x200b` status `0xc`. A `bt4` responde localmente o `0x2007` e os
vendor commands OGF `0x3f`; a `bt5` acrescenta o `0x204a` local; a `bt6` liga os bits LE do `0x1002` e descarta
eventos `0xff`; a `bt7` (só compila) reúne todos os quirks padrão do `ios-hyper` (`0x2007` falhando faz o `bluetoothd`
reiniciar; `0x204a` com 16 evita o controlador recusar o scan LE legado; os bits LE fazem o `bluetoothd` contar com o
stack LE; `0x2024`/`0x2031`/`0x2074`/`0x207d` respondidos localmente).

### Preparado offline e testado no aparelho (2026-12-29)

- **Endereço BT de fábrica:** `tools/troika-scsc-fw.py --dtb` agora também extrai `androidboot.btmacaddr` do
  `live-fdt.dtb` para `core/fw-bt/btmac.info` (local, ignorado pelo git; não vai para o repositório nem é impresso).
  `userland/build.sh` copia para `fw/btmac.info` no root. No kernel, `scsc_bt_mac_load()` lê `bt_mac` ou
  `fw/btmac.info`; `scsc_bt_probe()` grava LAP/UAP/NAP no BHCS (layout conferido em `include/scsc/api/bhcs.h` do
  kernel de referência), usa esse endereço no `HakiosBTNodeStart()`/`local-mac-address` e, se o `Read BD_ADDR` do
  controlador divergir, mantém o de fábrica e registra só um aviso. Sem o arquivo, cai no endereço de diagnóstico
  `02:50:...` e no `Read BD_ADDR` como antes.
- **Ramdisk de Bluetooth local:** montado sobre o `root-wifi-v8.apfs` (que só tinha o `com.apple.BlueTool.plist`):
  no primeiro ramdisk o `com.apple.bluetoothd.plist` foi gerado do template do macOS, com `BT_HCI_TRANSPORT` e stdio,
  mas **sem `UserName`** (rodava como root); no segundo foi usado o `com.apple.bluetoothd.plist` stock extraído do
  IPSW local (`UserName = mobile`, `LaunchEvents`, `MachServices` etc.; não vai para o repositório), acrescido de
  `BT_HCI_TRANSPORT=H4:POSIX:com.apple.uart.bluetooth,4000000` e stdio em `/dev/console`. Também entram
  `libhakios.bluetool.dylib` compilada de `src/inject_bluetool.c`, os scripts `D22AP.boot.script` e
  `D22AP.init.script`, a linha do bluetool em `/etc/inject.conf` e `/fw/btmac.info`. Resultados locais:
  `root-wifi-v8-bt.apfs` e `root-wifi-v8-bt2.apfs`.
- **Imagens:** `xnu-troika-wifi-bt1.img` (SHA-256 `86cf8227…`, root `root-wifi-v8-bt.apfs`) e
  `xnu-troika-wifi-bt2.img` (SHA-256 `55f486d1…`, root `root-wifi-v8-bt2.apfs`), com o mesmo kernel do MAC de
  fábrica e os boot-args da v20 trocando `scsc=6 wifi=1` por `scsc=8 wifi=1` (o `scsc=8` também roda a estação
  Wi-Fi). Testadas no aparelho por `fastboot boot` pela RAM, slot `b`; nada gravado.
- **Teste `bt1` (bluetoothd como root):** `scsc-bt: START_CFM` e H4 publicado; o `bluetoothd` (pid 164) disparou
  panic no Skywalk: `assertion failed: nxctl->nxctl_cred != proc_ucred(kernproc)` em
  `bsd/skywalk/nexus/nexus.c:1453`, com backtrace `unix_syscall -> __nexus_register -> nxprov_create`. Causa: o
  processo root herda a credencial de `kernproc`. O plist stock usa `UserName = mobile`.
- **Teste `bt2` (bluetoothd como mobile):** sem panic. O `BlueTool` (pid 171) carrega a
  `libhakios.bluetool.dylib` (`ReleaseType Vendor`, `/etc/bluetool/ -> /redwood/etc/bluetool/`), abre o H4 (unit 1)
  e lê `HCI 0x1001`/`0x1009` (imprime `LMP 0x09` e o endereço). Depois o `bluetoothd` (pid 169) conecta no H4
  (unit 2) e envia Reset, Read Local Version/Commands/Features, Read BD_ADDR, LE e vendor commands; a maioria
  responde status 0. `0x2007` e `LE Set Scan Parameters` (`0x200b`, parâmetros `07 00 e0 01 30 00 00 00`, endereço
  público, intervalo 300 ms/janela 30 ms) retornam `status 0xc` (Command Disallowed); logo após o `0x200b` o
  `bluetoothd` sai com `exit(1)` e o launchd o reinicia (pids 207, 210, 211), em ciclo, sem panic. Os vendor
  commands `0xfce9`, `0xfd48`, `0xfd47` e `0xfdd1` recebem status `0x1`; `0xc2c` recebeu Command Status `0x11`.
  Trecho anonimizado em
  [../logs/2026-12-29-bluetooth-bt1-bt2-ios.log](../logs/2026-12-29-bluetooth-bt1-bt2-ios.log).

### bt3/bt4: diagnóstico e respostas locais (2026-12-29; só compila)

- **bt3:** boot-args `bt_probe_scan=0` (pula o `bt_ble_probe()` no boot) e `scsc_bt_only=1` (com `scsc=8`, não
  sobe a estação Wi-Fi), e root `root-wifi-v8-bt3.apfs` com `OS_ACTIVITY_DT_MODE=YES` no `bluetoothd` para o
  `os_log` sair no console. Imagens `xnu-troika-wifi-bt3-noscan.img` (SHA-256 `2d87497a…`) e
  `xnu-troika-wifi-bt3-btonly.img` (`b92b1b26…`), sem as respostas locais da bt4 (ficam como controle).
- **bt4:** seguindo `drivers/board/bt_hci.h`/`bt_host.c` do `ios-hyper`, `bt_host_command()` responde localmente
  `0x2007` (Command Complete, status 0, 0 dBm: o `bluetoothd` reinicia quando falha) e todos os vendor commands
  OGF `0x3f` com os dados que os parsers leem (`0xfd1b` 64 bytes/first `0x51`; `0xfce2` 16 para sub `0x15`/`0x36`,
  senão 9; `0xfe3b`/`0xfe47` 240 bytes; demais 9 bytes com first = 1º parâmetro). `bt_reply` foi de 8 para 256
  bytes e o forjamento antigo de `0xfce2`/`0xfd1b` saiu. O boot-arg diagnóstico `bt_scan_60=1` (padrão 0)
  reescreve o `0x200b` para 60/30 ms, como o probe e como a primeira versão do A50 (`45fe7a5`), que depois
  voltou a 300/30 porque 60/30 tomava metade da antena e o firmware falhava com `0x2a81`. Imagens
  `xnu-troika-wifi-bt4.img` (SHA-256 `b1e7c120…`, normal), `xnu-troika-wifi-bt4-noscan.img` (`26336ead…`),
  `xnu-troika-wifi-bt4-btonly.img` (`d79ec21e…`), `xnu-troika-wifi-bt4-scan60.img` (`16fd4f7e…`) e
  `xnu-troika-wifi-bt4-scan60-btonly.img` (`4834b1dc…`), com `root-wifi-v8-bt3.apfs`. Créditos e
  agradecimentos em [REFERENCIAS.md](../REFERENCIAS.md#wi-fi-bluetooth-e-airdrop-2026-12-29).
- **bt5:** acrescenta a resposta local do `0x204a` (LE Read Periodic Advertiser List Size) com data 1/first
  `0x10` (16), o quirk `BT_Q_LEGACY_LE` do hyper: depois do comando de extended advertising da inicialização o
  controlador pode recusar o scan LE legado (`0x200b`, Core 5.x Vol 4 E 3.1.1). Quadro sintético:
  `04 0e 05 01 4a 20 00 10`. Imagens `xnu-troika-wifi-bt5.img` (SHA-256 `0e4f44ec…`, normal),
  `xnu-troika-wifi-bt5-noscan.img` (`38d75da3…`, `bt_probe_scan=0`), `xnu-troika-wifi-bt5-btonly.img`
  (`a313390c…`, `scsc_bt_only=1`) e `xnu-troika-wifi-bt5-scan60-btonly.img` (`db1c8f7b…`,
  `bt_scan_60=1 scsc_bt_only=1`), com `root-wifi-v8-bt3.apfs`. As bt4/bt4-scan60 ficam como controle sem o
  `0x204a` local. `0x2024`/`0x2031`/`0x2074`/`0x207d` continuam indo ao firmware porque na bt2 o firmware aceitou
  `0x2024`/`0x2031` com status 0; se a bt5 ainda falhar no `0x200b`, o próximo passo é respondê-los localmente como
  o hyper.
- **bt6:** na resposta `0x1002` (Read Local Supported Commands, status 0, 64 bytes), aplica a máscara do hyper:
  `0x60` no octeto 24 (LE Read Buffer Size, LE Read Local Supported Features), `f7 ff ff 7f` nos octetos 25–28
  (comandos LE 4.0–4.2) e `0x0c` no octeto 18 (erroneous data reporting); registra `Read Local Supported Commands: LE
  bits set`. Também descarta eventos do controlador `0xff` (o hyper `BT_Q_VENDOR_EVENTS`; o `bluetoothd` os tomaria
  por eventos Broadcom) e registra uma vez `controller vendor event 0xff not delivered`. Imagens
  `xnu-troika-wifi-bt6.img` (SHA-256 `031adb48…`, normal), `bt6-noscan.img` (`bedc529d…`), `bt6-btonly.img`
  (`666aba30…`) e `bt6-scan60-btonly.img` (`b6bf63c9…`), com `root-wifi-v8-bt3.apfs`. bt5/bt4 ficam como controle.
- **bt7:** responde localmente também `0x2024` (LE Write Suggested Default Data Length), `0x2031` (LE Set Default
  PHY), `0x2074` e `0x207d` com status 0 e sem dados (`04 0e 04 01 24 20 00` etc.), sem enviá-los ao firmware — o
  quirk `BT_Q_QCA_LE` completo. Reúne todos os padrões (`BT_Q_DEFAULT`) do hyper. Imagens `xnu-troika-wifi-bt7.img`
  (SHA-256 `5c46e0b2…`, normal), `bt7-noscan.img` (`fdab066a…`), `bt7-btonly.img` (`6e417d37…`) e
  `bt7-scan60-btonly.img` (`35c5fa78…`), com `root-wifi-v8-bt3.apfs`. bt6 fica como controle sem a lista QCA.

### Testes parciais da bt7 (2026-12-30; sem conclusão do init HCI)

- **00:10:09:** o kernel da bt7 subiu (`hakios_kver ... g678c51a0-dirty`), o `bt_ble_probe` passou (`HCI 0x200b`/`0x200c`
  status 0), o `scsc-bt: START_CFM` e o `iOS H4 command/event/ACL transport published` apareceram; `bluetoothd`
  (pid 172) e `BlueTool` (pid 174, com `libhakios.bluetool`) iniciaram e o `bluetoothd` leu `local-mac-address`. A
  serial foi disputada com outra sessão (dois leitores ao mesmo tempo), então o H4 não foi capturado de forma
  confiável.
- **00:26:38 (leitor único, janela estável):** a bt7 subiu, o transporte H4 foi publicado (~37,8 s de kernel), o
  `BlueTool` (unit 1, pid 171) conectou no H4 a ~51,9 s e leu `HCI 0x1001`/`0x1009`; `bluetoothd[168]` rodava em log
  verboso e o boot script do BlueTool terminou às 00:27:31. O script de teste enviou `return` 8 s depois da primeira
  unit 1 — **antes** da segunda conexão do BlueTool e da unit 2 do `bluetoothd` (no bt2, unit 1 conecta duas vezes com
  ~15 s entre elas, a unit 2 conecta ~20 s após a primeira, e o init HCI inteiro leva ~1 s). O `return` funcionou e
  o aparelho voltou ao fastboot sem panic. Por isso não houve `local HCI`/`0x204a`/`0x200b` do `bluetoothd` neste
  teste.
- O script rápido foi corrigido para esperar a **unit 2** (`iOS H4 client connected, unit 2`/`iOS TX unit 2`) antes de
  capturar 6 s de init, `msgbuf` e `return`; o próximo teste deve capturar a sequência do `bluetoothd`.

### Roteiro quando o aparelho estiver livre

1. Conferir `fastboot devices`/slot e que nenhum processo lê `/dev/cu.usbmodem*`; um único leitor de serial.
2. `fastboot boot imagens-troika/xnu-troika-wifi-bt7.img` (RAM; nunca `flash`) — kernel com todos os quirks padrão do
   hyper; para isolar o `0x200b`, usar `xnu-troika-wifi-bt7-noscan.img` (`bt_probe_scan=0`),
   `xnu-troika-wifi-bt7-btonly.img` (`scsc_bt_only=1`) ou `xnu-troika-wifi-bt7-scan60-btonly.img`
   (`bt_scan_60=1 scsc_bt_only=1`). Guardar o log bruto em pasta privada (`troika/wifi/` ou equivalente).
3. Conferir no serial: `scsc-bt: START_CFM`, `scsc-bt: the phone's Bluetooth address, from fw/btmac.info`,
   `HakiosBluetooth: ... local-mac-address` (sem publicar o MAC), `scsc-bt: iOS H4 ... published`,
   `scsc-bt: iOS H4 client connected`, execução dos scripts `D22AP.boot`/`D22AP.init` e `hci info`; ver se o
   `bluetoothd` sobe e se o HCI responde (Reset/Read BD_ADDR).
4. Abrir Ajustes → Bluetooth e testar busca; só depois avaliar pareamento. Verificar também se o Wi-Fi continua
   associando com `scsc=8` (o A50 avisa que o firmware pode falhar com BT ligado).
5. Guardar o log bruto e o `msgbuf`; anonimizar MAC/nomes/UUIDs antes de commitar trecho em `docs/troika/logs/`.

## Ganchos encontrados e o que falta

- **Driver de fábrica do BT:** `drivers/misc/samsung/scsc_bt/scsc_bluez.c`/`scsc_bt_module.c` (kernel GPL da Motorola, só
  consulta) é um passthrough H4/virtual tty para o BlueZ (`scsc_recv_pkts`, `bt_fs->read/write`), sem init LE ou
  quirks HCI próprios; não há sequência adicional a portar de lá.
- **O que já existe no kernel do troika**: `scsc=8` inicia o BLE e publica o transporte H4: `scsc_bt_publish()` em
  `drivers/wifi/hakios.scsc.c` registra o kernel control `com.apple.uart.bluetooth` e chama
  `HakiosBTNodeStart(address, 4000000)`; `drivers/bluetooth/hakios.bt_node.cpp` publica o serviço `bluetooth` com
  `local-mac-address` e `transport-speed`; `CONFIG_HAKIOS_BCM4361_BT=y` no troika compila esse caminho.
  `scsc_bt_*` já trata comandos do host (`0x0c31`, `0x0c33`, `0x0c35`, `0x0c5a`/`0x0c5b`), ajusta `LE Set Scan
  Enable` para o endereço público, faz ACL TX/RX com flow control e, na bt4, responde localmente o `0x2007` e
  todos os vendor commands OGF `0x3f` (`bt_host_command`; ver
  [REFERENCIAS.md](../REFERENCIAS.md#wi-fi-bluetooth-e-airdrop-2026-12-29)).
- **O que falta**: testar a bt4 no aparelho. O `0x2007` (que faz o `bluetoothd` reiniciar quando falha) e os
  vendor commands (`0xfce9`/`0xfd48`/`0xfd47`/`0xfdd1` com `status 0x1`) já não vão ao firmware; falta ver se o
  `bluetoothd` fica vivo, se o `0x200b` ainda recebe `status 0xc` e então Ajustes → Bluetooth (busca/pareamento).
- **Ganchos de AirDrop/LE no `ios-hyper`**: `Documentation/bluetooth.md` (Qualcomm WCN) descreve `bt_quirks=0x40`
  (anúncios do AirDrop) e `0x80` (escuta), o mapeamento de `0xfe29` para LE Set Extended Scan Enable (`0x2042`) e a
  criação do advertising set antes do comando do `bluetoothd`. Não há prova de que o firmware/controlador SCSC S620
  aceite esses vendor commands ou extended advertising; no branch de Bluetooth, conferir `mx140_bt.hcf`/código
  público e testar por HCI antes de prometer. AirDrop também depende de AWDL; ver [airdrop.md](airdrop.md).
  Créditos em [REFERENCIAS.md](../REFERENCIAS.md#wi-fi-bluetooth-e-airdrop-2026-12-29).

## Próximos passos

**bt7 (2026-12-30, só compila):** o `ios-hyper` (`drivers/board/bt_hci.h`/`bt_host.c`, quirks padrão) mostrou que o
`0x2007` faz o `bluetoothd` reiniciar quando falha, que os vendor commands OGF `0x3f` precisam de respostas locais,
que o `0x204a` deve ser respondido com 16 (scan LE legado), que `0x2024`/`0x2031`/`0x2074`/`0x207d` devem ser
respondidos localmente, que a resposta `0x1002` deve anunciar os comandos LE 4.0–4.2 (octetos 24–28) e que eventos
vendor `0xff` do controlador não devem ser entregues ao `bluetoothd`. A bt7 reúne todos esses quirks em
`bt_host_command()`/`scsc_bt_events()` e mantém as sondas `bt_probe_scan=0`/`scsc_bt_only=1`/`bt_scan_60=1`. Imagens:
`xnu-troika-wifi-bt7.img` (SHA-256 `5c46e0b2…`, normal), `xnu-troika-wifi-bt7-noscan.img` (`fdab066a…`),
`xnu-troika-wifi-bt7-btonly.img` (`6e417d37…`) e `xnu-troika-wifi-bt7-scan60-btonly.img` (`35c5fa78…`, com
`bt_scan_60=1 scsc_bt_only=1`), com `root-wifi-v8-bt3.apfs` (`OS_ACTIVITY_DT_MODE=YES` no `bluetoothd`). A bt6 fica
como controle sem a lista QCA; bt5/bt4 como controles parciais. Créditos e agradecimentos em
[REFERENCIAS.md](../REFERENCIAS.md#wi-fi-bluetooth-e-airdrop-2026-12-29): `ios-hyper`, port MediaTek do HakiOS e
OnePlus Nord 2 (`frxncyyy/ios-denniz`), iOS 16.5 no popsicle e `superboyyy/hakios-arm64e-dada`.

1. Testar a `bt7` no aparelho: conferir `scsc-bt: Read Local Supported Commands: LE bits set`, `local HCI 0x204a ...
   first 0x10` (e não mais `iOS RX ... 0x204a`), `local HCI` para `0x2007`/`0x2024`/`0x2031`/`0x2074`/`0x207d`/vendor,
   ausência de `iOS RX ... 0x2007 status 0xc`/vendors `status 0x1`; ver se o `bluetoothd` permanece vivo e se o
   `0x200b` agora responde status 0 (ler o log verboso `OS_ACTIVITY_DT_MODE=YES` para a próxima recusa).
2. Se o `0x200b` continuar falhando, usar `bt7-noscan`/`bt7-btonly` para separar scan do probe × coexistência/Wi-Fi e
   depois `bt7-scan60-btonly` (60/30 sem Wi-Fi, atento ao `0x2a81`); não responder `0x200b` localmente antes de saber
   se o scan real é necessário para busca/pareamento. Se o `bluetoothd` morrer mesmo com tudo respondido, o log
   `OS_ACTIVITY_DT_MODE=YES` deve mostrar qual falha o leva ao `exit(1)`.
3. Com o `bluetoothd` estável, abrir Ajustes → Bluetooth, testar busca e pareamento; depois avaliar áudio e
   coexistência com Wi-Fi.

## Atenção

Divide o branch com o Wi-Fi: rodar depois dele, não em paralelo.
Um só leitor da serial: em 2026-12-30, dois leitores (duas sessões) dividiram os bytes de `serial-raw.log` e nenhum
recebeu o log completo — inclusive a tentativa da bt7 das 00:10:09 ficou sem o H4. Antes de iniciar, conferir
`lsof /dev/cu.usbmodem*` vazio e nenhum outro script de teste ativo; subir a imagem só com o aparelho em fastboot sem
leitor, iniciar o leitor só depois do `fastboot boot` retornar OKAY e encerrá-lo quando o `return` terminar.
Após o teste de 2026-12-29 o aparelho passou para outra sessão; não rodar nada no dispositivo sem liberação.

## Prompt para abrir a sessão

```text
Tópico: Bluetooth, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/bluetooth.md e siga-os:
branch claude/wifi-bt, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
