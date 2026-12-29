# Bluetooth

Regras comuns: [README.md](README.md).

**Branch:** `claude/wifi-bt`, worktree `.claude/worktrees/wifi-bt`.

**Ler antes:** [WIFI-BT.md](../WIFI-BT.md), [SYSTEMCHECK.md](../SYSTEMCHECK.md).

## Onde está (2026-12-29)

Fora do iOS, `scsc=7` (HCI reset) e `scsc=8` (BLE, 250 anúncios) passaram. No iOS: "unsupported".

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
