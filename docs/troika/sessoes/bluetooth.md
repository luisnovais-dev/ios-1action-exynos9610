# Bluetooth

Regras comuns: [README.md](README.md).

**Branch:** `claude/wifi-bt`, worktree `.claude/worktrees/wifi-bt`.

**Ler antes:** [WIFI-BT.md](../WIFI-BT.md), [SYSTEMCHECK.md](../SYSTEMCHECK.md).

## Onde está (2026-12-29)

Fora do iOS, `scsc=7` (HCI reset) e `scsc=8` (BLE, 250 anúncios) passaram. No iOS, o `bt2` já entrega o H4 ao
`bluetoothd` e ao `BlueTool`, mas o `bluetoothd` ainda sai com `exit(1)` após `0x200b` status `0xc`.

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

### Roteiro quando o aparelho estiver livre

1. Conferir `fastboot devices`/slot e que nenhum processo lê `/dev/cu.usbmodem*`; um único leitor de serial.
2. `fastboot boot imagens-troika/xnu-troika-wifi-bt2.img` (RAM; nunca `flash`) e guardar o log bruto em pasta
   privada (`troika/wifi/` ou equivalente).
3. Conferir no serial: `scsc-bt: START_CFM`, `scsc-bt: the phone's Bluetooth address, from fw/btmac.info`,
   `HakiosBluetooth: ... local-mac-address` (sem publicar o MAC), `scsc-bt: iOS H4 ... published`,
   `scsc-bt: iOS H4 client connected`, execução dos scripts `D22AP.boot`/`D22AP.init` e `hci info`; ver se o
   `bluetoothd` sobe e se o HCI responde (Reset/Read BD_ADDR).
4. Abrir Ajustes → Bluetooth e testar busca; só depois avaliar pareamento. Verificar também se o Wi-Fi continua
   associando com `scsc=8` (o A50 avisa que o firmware pode falhar com BT ligado).
5. Guardar o log bruto e o `msgbuf`; anonimizar MAC/nomes/UUIDs antes de commitar trecho em `docs/troika/logs/`.

## Ganchos encontrados e o que falta

- **O que já existe no kernel do troika**: `scsc=8` inicia o BLE e publica o transporte H4: `scsc_bt_publish()` em
  `drivers/wifi/hakios.scsc.c` registra o kernel control `com.apple.uart.bluetooth` e chama
  `HakiosBTNodeStart(address, 4000000)`; `drivers/bluetooth/hakios.bt_node.cpp` publica o serviço `bluetooth` com
  `local-mac-address` e `transport-speed`; `CONFIG_HAKIOS_BCM4361_BT=y` no troika compila esse caminho.
  `scsc_bt_*` já trata comandos do host (`0x0c31`, `0x0c33`, `0x0c35`, `0x0c5a`/`0x0c5b`), forja completions de
  vendor commands (`0xfce2`/`0xfd1b`), ajusta `LE Set Scan Enable` para o endereço público e faz ACL TX/RX com flow
  control.
- **O que falta**: o caminho já funciona até `bluetoothd`/H4 (veja o teste `bt2` acima); o bloqueio atual é o `status 0xc` em
  `0x2007`/`LE Set Scan Parameters` (`0x200b`) e a saída `exit(1)` do `bluetoothd`. Ver
  [WIFI-BT.md](../WIFI-BT.md).
- **Ganchos de AirDrop/LE no `ios-hyper`**: `Documentation/bluetooth.md` (Qualcomm WCN) descreve `bt_quirks=0x40`
  (anúncios do AirDrop) e `0x80` (escuta), o mapeamento de `0xfe29` para LE Set Extended Scan Enable (`0x2042`) e a
  criação do advertising set antes do comando do `bluetoothd`. Não há prova de que o firmware/controlador SCSC S620
  aceite esses vendor commands ou extended advertising; no branch de Bluetooth, conferir `mx140_bt.hcf`/código
  público e testar por HCI antes de prometer. AirDrop também depende de AWDL; ver [airdrop.md](airdrop.md).
  Créditos em [REFERENCIAS.md](../REFERENCIAS.md#wi-fi-bluetooth-e-airdrop-2026-12-29).

## Próximos passos

**Diagnóstico `bt3` (2026-12-29, só compila; ver `core/drivers/wifi/hakios.scsc.c`):** duas imagens locais para
isolar o `0x200b` status `0xc` — `xnu-troika-wifi-bt3-noscan.img` (SHA-256 `2d87497a…`, boot-arg
`bt_probe_scan=0`, pula o scan BLE do probe) e `xnu-troika-wifi-bt3-btonly.img` (SHA-256 `b92b1b26…`, boot-arg
`scsc_bt_only=1`, não sobe a estação Wi-Fi). Ambas usam `root-wifi-v8-bt3.apfs` (bt2 + `OS_ACTIVITY_DT_MODE=YES`
no `bluetoothd` para log verboso). Interpretação: `noscan` OK → estado deixado pelo probe; `btonly` OK e
`noscan` falhando → coexistência/Wi-Fi; ambos falhando → ler o log do `bluetoothd` e testar os parâmetros do
`0x200b` (60/30 ms) e o `0x2007`.

1. Investigar por que `LE Set Scan Parameters` (`0x200b`) retorna `0xc` no `bluetoothd` apesar de o probe do kernel
   (`bt_ble_probe`) ter usado `0x200b`/`0x200c` com status 0. Hipóteses: scan LE deixado ativo; conflito com a
   varredura Wi-Fi do `scsc=8`; estado do controlador depois do Reset/vendor commands. Testar pular o
   `bt_ble_probe` no boot, desabilitar o scan explicitamente antes do `bluetoothd` e comparar com o caminho do A50
   (`a4aa077`/`45fe7a5`).
2. Verificar os vendor commands `0xfce9`, `0xfd48`, `0xfd47`, `0xfdd1` que recebem `status 0x1` e se o
   `bluetoothd` precisa de completions forjadas ou de tratamento específico.
3. Com o `bluetoothd` estável, abrir Ajustes → Bluetooth, testar busca e pareamento; depois avaliar áudio e
   coexistência com Wi-Fi.

## Atenção

Divide o branch com o Wi-Fi: rodar depois dele, não em paralelo.
Após o teste de 2026-12-29 o aparelho passou para outra sessão; não rodar nada no dispositivo sem liberação.

## Prompt para abrir a sessão

```text
Tópico: Bluetooth, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/bluetooth.md e siga-os:
branch claude/wifi-bt, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
