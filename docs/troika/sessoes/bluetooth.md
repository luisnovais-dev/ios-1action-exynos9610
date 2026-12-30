# Bluetooth

Regras comuns: [README.md](README.md).

**Branch:** `claude/wifi-bt`, worktree `.claude/worktrees/wifi-bt`.

**Ler antes:** [WIFI-BT.md](../WIFI-BT.md), [SYSTEMCHECK.md](../SYSTEMCHECK.md).

## Onde está (2026-12-29)

Fora do iOS, `scsc=7` (HCI reset) e `scsc=8` (BLE, 250 anúncios) passaram. No iOS: "unsupported".

### Preparado offline (2026-12-29, ainda não testado no aparelho)

- **Endereço BT de fábrica:** `tools/troika-scsc-fw.py --dtb` agora também extrai `androidboot.btmacaddr` do
  `live-fdt.dtb` para `core/fw-bt/btmac.info` (local, ignorado pelo git; não vai para o repositório nem é impresso).
  `userland/build.sh` copia para `fw/btmac.info` no root. No kernel, `scsc_bt_mac_load()` lê `bt_mac` ou
  `fw/btmac.info`; `scsc_bt_probe()` grava LAP/UAP/NAP no BHCS (layout conferido em `include/scsc/api/bhcs.h` do
  kernel de referência), usa esse endereço no `HakiosBTNodeStart()`/`local-mac-address` e, se o `Read BD_ADDR` do
  controlador divergir, mantém o de fábrica e registra só um aviso. Sem o arquivo, cai no endereço de diagnóstico
  `02:50:...` e no `Read BD_ADDR` como antes.
- **Ramdisk de Bluetooth local:** montado sobre o `root-wifi-v8.apfs` (que só tinha o `com.apple.BlueTool.plist`):
  `com.apple.bluetoothd.plist` com `BT_HCI_TRANSPORT=H4:POSIX:com.apple.uart.bluetooth,4000000` e stdio em
  `/dev/console` (plist gerado localmente a partir do template do macOS, com os `MachServices`; não há plist stock
  do iOS 16.5 extraído nesta máquina), `libhakios.bluetool.dylib` compilada de `src/inject_bluetool.c`, os scripts
  `D22AP.boot.script` e `D22AP.init.script`, a linha do bluetool em `/etc/inject.conf` e `/fw/btmac.info`.
  Resultado local: `imagens-troika/root-wifi-v8-bt.apfs`.
- **Imagem:** `imagens-troika/xnu-troika-wifi-bt1.img` (SHA-256 `86cf8227…`), kernel com o MAC de fábrica, mesmo
  root acima e os boot-args da v20 trocando `scsc=6 wifi=1` por `scsc=8 wifi=1` (o `scsc=8` também roda a estação
  Wi-Fi, então a imagem serve para os dois). Ainda **nem foi ligada no aparelho**; o dispositivo seguiu reservado
  para a outra sessão.

### Roteiro quando o aparelho estiver livre

1. Conferir `fastboot devices`/slot e que nenhum processo lê `/dev/cu.usbmodem*`; um único leitor de serial.
2. `fastboot boot imagens-troika/xnu-troika-wifi-bt1.img` (RAM; nunca `flash`) e guardar o log bruto em pasta
   privada (`troika/wifi/` ou equivalente).
3. Conferir no serial: `scsc-bt: START_CFM`, `scsc-bt: the phone's Bluetooth address, from fw/btmac.info`,
   `HakiosBluetooth: ... local-mac-address` (sem publicar o MAC), `scsc-bt: iOS H4 ... published`,
   `scsc-bt: iOS H4 client connected`, execução dos scripts `D22AP.boot`/`D22AP.init` e `hci info`; ver se o
   `bluetoothd` sobe e se o HCI responde (Reset/Read BD_ADDR).
4. Abrir Ajustes → Bluetooth e testar busca; só depois avaliar pareamento. Verificar também se o Wi-Fi continua
   associando com `scsc=8` (o A50 avisa que o firmware pode falhar com BT ligado).
5. Guardar o log bruto e o `msgbuf`; anonimizar MAC/nomes/UUIDs antes de commitar trecho em `docs/troika/logs/`.

## Ganchos encontrados (2026-12-29, leitura; nada testado no iOS)

- **O que já existe no kernel do troika**: `scsc=8` inicia o BLE e publica o transporte H4: `scsc_bt_publish()` em
  `drivers/wifi/hakios.scsc.c` registra o kernel control `com.apple.uart.bluetooth` e chama
  `HakiosBTNodeStart(address, 4000000)`; `drivers/bluetooth/hakios.bt_node.cpp` publica o serviço `bluetooth` com
  `local-mac-address` e `transport-speed`; `CONFIG_HAKIOS_BCM4361_BT=y` no troika compila esse caminho.
  `scsc_bt_*` já trata comandos do host (`0x0c31`, `0x0c33`, `0x0c35`, `0x0c5a`/`0x0c5b`), forja completions de
  vendor commands (`0xfce2`/`0xfd1b`), ajusta `LE Set Scan Enable` para o endereço público e faz ACL TX/RX com flow
  control.
- **O que falta**: `scsc=8` passou na `hello`, mas nenhum `bluetoothd` usou o transporte no iOS. A imagem precisa de
  `BT=1` no `build.sh` (`com.apple.bluetoothd` e `com.apple.BlueTool` no ramdisk; `BT_HCI_TRANSPORT` padrão
  `H4:POSIX:com.apple.uart.bluetooth,4000000`) e de um teste de busca/pareamento; ver
  [WIFI-BT.md](../WIFI-BT.md). O endereço BT ainda é o de diagnóstico `02:50:...`; o de fábrica está em
  `androidboot.btmacaddr` e ainda não é usado.
- **Ganchos de AirDrop/LE no `ios-hyper`**: `Documentation/bluetooth.md` (Qualcomm WCN) descreve `bt_quirks=0x40`
  (anúncios do AirDrop) e `0x80` (escuta), o mapeamento de `0xfe29` para LE Set Extended Scan Enable (`0x2042`) e a
  criação do advertising set antes do comando do `bluetoothd`. Não há prova de que o firmware/controlador SCSC S620
  aceite esses vendor commands ou extended advertising; no branch de Bluetooth, conferir `mx140_bt.hcf`/código
  público e testar por HCI antes de prometer. AirDrop também depende de AWDL; ver [airdrop.md](airdrop.md).
  Créditos em [REFERENCIAS.md](../REFERENCIAS.md#wi-fi-bluetooth-e-airdrop-2026-12-29).

## Próximos passos

Ligar `bluetoothd` e `BlueTool` no ramdisk (`BT=1`), entregar o HCI ao iOS, testar busca, pareamento e áudio.

## Atenção

Divide o branch com o Wi-Fi: rodar depois dele, não em paralelo.

## Prompt para abrir a sessão

```text
Tópico: Bluetooth, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/bluetooth.md e siga-os:
branch claude/wifi-bt, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
