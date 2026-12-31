# Wi-Fi

Regras comuns: [README.md](README.md).

**Branch:** `claude/wifi-bt`, worktree `.claude/worktrees/wifi-bt`.

**Ler antes:** WIFI-BT.md; no branch `investigacao/wifi`: WIFI-MELHORIAS.md.

## Onde está (2026-12-30, depois do teste da v29)

Na **v29** (2026-12-30), o `configd` configurou sozinho o serviço semeado de en0 e o `net_test` publicou o AirPort
nesse UUID; `wifi ip` mostrou link up, endereço, máscara `255.255.255.0` e gateway; `Setup` tinha as 7 chaves (IPv4
DHCP, IPv6 automático, DNS, `Interface` Type Ethernet/Hardware AirPort); `wifi stat` não teve drops; DNS e
`wifi tcp example.com 80 /` deram `HTTP/1.1 200 OK` (928 bytes em 59 ms); e `return` voltou ao fastboot sem panic
(o resumo `apple80211: in this run` começou a sair e o reset cortou a linha). Falta a conferência visual dos
Ajustes (IP/máscara/roteador/proxy) e a lista de 5 GHz sem toggle; log anonimizado em
[logs/2026-12-30-wifi-v29-ios.log](../logs/2026-12-30-wifi-v29-ios.log).

Na **v24** (décimo primeiro teste), o Wi-Fi conectou em **2,4 GHz e 5 GHz** e navegou nas duas: em 5 GHz o
`msgbuf` mostrou `MLME_CONNECT_REQ ... freq 5220` e `joined (WPA2), link up`; ping 4/4, DNS e HTTP 200
funcionaram. Os `-3903` de `maxInterfacePHYRate`/`SpatialStreams` foram a **zero**; `PHY_MODE`/`NSS` da v22
responderam (`nSS:1`, linkMaxRate 72200 em 2,4 GHz). A página de detalhes dos Ajustes, porém, **continua** com
`IP Address`/`Subnet Mask`/`Router` em branco e `Configure Proxy = Manual`; no fallback DHCP o UUID publicado
(`9164…`) não era o serviço semeado das preferências (`5C10…`). A v25 publica no UUID do `Setup`/semeado —
falta testar. O `return` da v24 panicou (`Console I/O from interrupt-disabled context`) porque o resumo
`apple80211` estava no `loader_return`; a v25 o move para o stop normal. Log bruto em
`troika/wifi/v24-20261229-225940/` (removido em 2026-12-30 depois do trecho publicado) (privado); trecho anonimizado em
[logs/2026-12-29-wifi-v24-ios.log](../logs/2026-12-29-wifi-v24-ios.log).

Na **v20** (décimo teste), o Wi-Fi **navegou**: regra BR, varredura de 35 canais (15 passivos), 14 redes, auto-join
WPA2, DHCP, `wifi ip` com IP/máscara `255.255.255.0`/gateway, ping 4/4 ao gateway, DNS de `google.com` (12 ms) e
`wifi tcp example.com 80 /` devolvendo **`HTTP/1.1 200 OK`** (928 bytes em 59 ms, 2 leituras), com 0 erros de saída
e 0 retransmissões; `SCSC c173 q173 u148 m19 qf0 cp0 qx16 now0 ns18 nf0 pf0 cfm0/0/0/0 sl1100`. O `net_test`
publicou o AirPort com o UUID ativo, `inet <IP omitido> router <IP omitido>: ok`, e o `Setup` tem **7 chaves**
(`Global/IPv4` com `ServiceOrder`, objeto do serviço, `DNS`, `IPv4` DHCP, `IPv6` automático, `Interface` com
`Type=Ethernet` e `Interface/en0/AirPort` com `JoinMode=Automatic`); o `configd` configura o serviço sozinho aos
19,4 s. A tela inicial mostrou o ícone de Wi-Fi cheio; **a página Ajustes → Wi-Fi não foi capturada** porque o
aparelho passou para outra sessão logo depois do teste. Log bruto em `troika/wifi/v20-20261229-222526/` (removido em 2026-12-30 depois do trecho publicado) (privado);
trecho anonimizado em [logs/2026-12-29-wifi-v20-ios.log](../logs/2026-12-29-wifi-v20-ios.log).

Na **v9** e na **v10**, vistos no aparelho: WPA2 reconhecido (`AUTH_TYPE = { AUTH_LOWER = 1; AUTH_UPPER = 8 }`),
auto-join sem toque, DHCP/IPv4 e endereço de fábrica do `fw/mac.info`; a varredura achou 14/12 redes em 2,4 e 5 GHz
(35 canais, 15 passivos, `MLME_SET_COUNTRY_REQ BR` com 5 regras aceita). Logs brutos em `troika/wifi/v9-20261229/` e
`troika/wifi/v10-20261229/` (removidos em 2026-12-30 depois dos trechos publicados); trechos anonimizados em
[logs/2026-12-29-wifi-v9-ios.log](../logs/2026-12-29-wifi-v9-ios.log) e
[logs/2026-12-29-wifi-v10-ios.log](../logs/2026-12-29-wifi-v10-ios.log).

Na **v10**, `Setup`/`State` têm o mesmo UUID e `Type=IEEE80211`, sem `Proxies`, mas o `Setup` só tem `Interface`
(faltam `Global/IPv4` e `IPv4`); os Ajustes continuam com IP/máscara/roteador em branco e proxy "Manual". O TX
unicast ainda não recebe ACK no AP atual: fila cheia (128), `data TX waits for a HIP slot`, `TX confirm` status 1/2 e
290 erros de saída em 149 quadros; houve `left the network` e re-associação. O teste que funcionou em 28/12 era em
**outro AP** (canal 6) e com o MAC de diagnóstico `02:50:…`; aqui o AP é outro (canal 2) e a UI mostra `Private Wi-Fi
Address` ligada (`4A:3D:…`), que não é o endereço visto no `en0` (`fw/mac.info`).

## Próximos passos

O que falta: capturar os Ajustes da v29 (IP/máscara/roteador/`Configure Proxy`) e a lista de 5 GHz sem
desligar/religar o Wi-Fi; a v29 já publicou o IP no serviço semeado e o `return` não deu panic (o resumo
`apple80211` foi cortado pelo reset — capturá-lo inteiro se possível); depois WPA3/PMF, 802.1X, VHT/40/80 MHz,
economia de energia e teste de longa duração. **Antes, ler** o
`WIFI-MELHORIAS.md` de `investigacao/wifi` (`git show origin/investigacao/wifi:docs/troika/WIFI-MELHORIAS.md`).
Não escrever naquele branch sem o mantenedor pedir.

Preparada offline a **v21** (`xnu-troika-wifi-v21.img`, SHA-256 `3c458458…`, `root-wifi-v9.apfs`, mesmo kernel da
v20): o `wifi_publish` agora, se o `sid` semeado do `Setup` não tiver DNS, usa o DNS do `PrimaryService` do
`State` antes de cair no gateway (validado em harness de host com `SCDynamicStore` mockado; 12 chaves, sem
`Proxies`). Falta testar no aparelho, idealmente numa rede com DNS diferente do gateway. Detalhes em
[WIFI-BT.md](../WIFI-BT.md#v21-depois-da-v20-só-compila).

Preparada também a **v22** (`xnu-troika-wifi-v22.img`, SHA-256 `c2a03b47…`, mesmo `root-wifi-v9.apfs`, kernel
novo): responde `PHY_MODE` (14) e `NSS` (353) ao `wifid`, que faltavam e causavam os erros `-3903` de
`maxInterfacePHYRate`/`maxInterfaceNumberOfSpatialStreams`; só compila, falta testar no aparelho. Se a v22
apresentar algo estranho nos Ajustes/estatísticas, a v21 continua como imagem de controle (só o fallback de DNS).
Detalhes em [WIFI-BT.md](../WIFI-BT.md#v22-depois-da-v21-só-compila).

Preparada a **v23** (`xnu-troika-wifi-v23.img`, SHA-256 `be6993bf…`): v22 + resumo `apple80211: in this run...`
no `loader_return()` (antes só o driver Qualcomm o chamava; no SCSC nunca saía) + correção do patch 1001 para o
`loader_return` voltar a aplicar numa árvore nova. Só compila; com ela o `return`/`msgbuf` do próximo teste lista os
pedidos e a última recusa, inclusive se 14/353 foram respondidos. Detalhes em
[WIFI-BT.md](../WIFI-BT.md#v23-depois-da-v22-só-compila).

Preparada a **v24** (`xnu-troika-wifi-v24.img`, SHA-256 `f4d48eca…`, `root-wifi-v10.apfs`): o `wifi_publish`
passa a preferir o DNS do `PrimaryService` do configd ao nosso `sid` quando são serviços diferentes (evita usar um
DNS antigo nosso depois de renew); harness de host com três cenários PASS. Kernel da v23. Só compila; falta testar
no aparelho. Detalhes em [WIFI-BT.md](../WIFI-BT.md#décimo-primeiro-teste-v24-no-aparelho-2026-12-29).

Preparada a **v25** (`xnu-troika-wifi-v25.img`, SHA-256 `9161f17f…`, `root-wifi-v11.apfs`): tira o resumo
`apple80211` do `loader_return` (causava panic no `return`) e o põe no stop normal (`hakios_wifi_stop`); no
fallback DHCP publica no UUID do `Setup:`/`5C10…` em vez do UUID do IPConfiguration, para os Ajustes lerem o
serviço certo; a escolha do serviço (`wifi_setup_en0_service`) passou em 6 cenários de host e o `wifi_publish`
segue PASS nos 3 de DNS. Só compila; falta testar no aparelho. Detalhes em
[WIFI-BT.md](../WIFI-BT.md#v25-depois-da-v24-só-compila).

Preparada a **v26** (`xnu-troika-wifi-v26.img`, SHA-256 `eb4e0595…`, `root-wifi-v11.apfs`): o `hip_scan_cmd()`
preserva as redes de canais não varridos quando o `wifid` pede varredura parcial (3/1 canal) — antes cada uma zerava
a lista e as redes de 5 GHz sumiam; varredura completa (35 canais) ou direcionada por nome continuam zerando, e
falha mantém a lista anterior. Modelo local PASS em 3 cenários; o kernel inclui também bt4/`bt_scan_60` (não usados
com `scsc=6`). Só compila; falta testar no aparelho.

Preparada a **v27** (`xnu-troika-wifi-v27.img`, SHA-256 `74a00aa8…`, `root-wifi-v12.apfs`): o `preferences.plist` do
template não tinha `__VERSION__` e o `configd` não publicava o serviço semeado `5C10…` no dynamic store (zero
ocorrências no log bruto da v24; só o `9164…` do IPConfiguration aparecia). Agora o `build.sh` inclui
`'__VERSION__': 20191120`, o `wifi_service()` corrige volumes mantidos sem a chave (mesmo com o serviço de en0 já
presente) e o root local `root-wifi-v12.apfs` já tem a semente com versão; o `net_test` novo passou no host em 4
cenários (`wifi_service_test`) e os testes de `wifi_setup_en0_service`/DNS seguem PASS. Só compila; falta testar no
aparelho.

Preparada a **v28** (`xnu-troika-wifi-v28.img`, SHA-256 `8f3125ce…`, `root-wifi-v13.apfs`): o template tinha
`Model = N104AP` (iPhone XR do scion), mas o aparelho é `D22AP`; no `configd`, `Model` diferente de `hw.model` faz o
`PreferencesMonitor` copiar `NetworkServices`/`Sets` para `preferences-<model>.plist` e removê-los, criando uma
configuração padrão — daí o serviço semeado `5C10…` não aparecer no dynamic store. Agora o `build.sh` usa
`DEVICE_MODEL` (padrão `D22AP`), o `wifi_service()` corrige `Model` divergente pelo `sysctl hw.model` (preservando o
serviço) e o root local já tem `Model D22AP` + `__VERSION__`; `wifi_service_test` PASS em 5 cenários. Só compila; falta
testar no aparelho.

A **v29** (`xnu-troika-wifi-v29.img`, SHA-256 `d5c41001…`, `root-wifi-v14.apfs`) juntou as correções da v28 e
diagnóstico no serial; host: 6 + 3 + 5 cenários PASS. **Testada no aparelho em 2026-12-30:** o `configd` configurou o
serviço semeado e o IP foi publicado nele, com DNS/HTTP 200 e `return` sem panic (ver
[o teste](../WIFI-BT.md#décimo-segundo-teste-v29-no-aparelho-2026-12-30)); falta a captura dos Ajustes.

## Bloqueio: abrir a página de Wi-Fi congela a navegação (2026-12-30)

Nas duas execuções que tocaram na linha **Wi-Fi** dos Ajustes (bt17full, imagens bt17, 14:48 e 15:05), a página abriu
e a UI parou de navegar: `button home` e os toques seguintes eram aceitos pelo console (`usb: touch: the tap done`)
mas nada mudava na tela (capturas idênticas, só o relógio do status bar avançava); na segunda execução os toques
caíram na lista congelada e um deles (250,794) abriu o **diálogo de senha de uma rede**. Efeito colateral: sem
navegação não houve captura dos **detalhes de Wi-Fi** (IP/máscara/roteador/`Configure Proxy`) nem da **página de
Bluetooth** — ambos seguem **pendentes**. O rádio não está travado (probe do boot com 53–93 relatórios BLE;
`apple80211: get 11 (SCAN_RESULT) 131 vezes` respondidas), então a causa provável é o `Preferences`/`wifid` esperando
algo ao abrir a página (caminho de scan). Pendente de investigação na próxima rodada.
## Roteiro para o teste da v29 (imagem atual)

1. Conferir `fastboot devices`, `fastboot getvar current-slot` (b) e que nenhum processo lê `/dev/cu.usbmodem*`; um
   único leitor da serial. Se outra sessão estiver usando a serial, não iniciar o teste.
2. Abrir o leitor para `troika/wifi/v29-<data>/serial-raw.log` e dar
   `fastboot boot imagens-troika/xnu-troika-wifi-v29.img` (RAM; nunca `flash`).
3. Antes de tocar na tela, conferir no serial:
   - `net_test: wifi-service: ...` — se o volume mantido tinha `Model N104AP`, deve mostrar `Model N104AP -> D22AP`;
     se já estava atual, `unchanged`;
   - `net_test: wifi: configd has the Setup service for en0, waiting for its IPv4 address` (o `configd` aceitou a
     semente) ou, se não, `configd has no network service for en0`; no fallback,
     `fallback publishes on the Setup service for en0` (esperado) ou `... seeded UUID ...`;
   - `net_test: wifi: published AirPort <UUID> inet ... router ...: ok`, de preferência no UUID `5C10…`.
4. Depois do iOS subir: acordar/desbloquear; abrir Ajustes pela pasta **Utilities** da página 2 (no teste da v24, toque
   `148 464`; o segundo ícone do dock era o System Check) e entrar em Wi-Fi → info (i) da rede; conferir
   IP/máscara/roteador preenchidos, `Configure Proxy` (não deve ficar “Manual”) e DNS. Conferir na lista as redes de
   5 GHz sem desligar/religar o Wi‑Fi (a v26 preserva as redes de canais não varridos); se só aparecerem 2,4 GHz,
   anotar e guardar o log `sta scan`.
5. Pela serial: `wifi ip`, `wifi stat`, `wifi ping`, `wifi dns google.com`, `wifi tcp example.com 80 /`; guardar as
   saídas (em 2,4 GHz e, se possível, em 5 GHz).
6. Antes do `return`, mandar `msgbuf`; encerrar com `return` e confirmar que o aparelho volta ao fastboot sem panic e
   que o resumo `apple80211: in this run: ...` aparece no serial.
7. Guardar o log bruto em `troika/wifi/<data>/` (privado); só o trecho anonimizado vai para `docs/troika/logs/`.
   Conferir que nomes/MACs/IPs/UUIDs saíram antes de commitar.

## Atenção
Divide o branch com Bluetooth: não rodar as duas ao mesmo tempo na mesma worktree. O firmware vem do `vendor` do aparelho e não vai no git.
Um só leitor da serial: em 2026-12-30, dois leitores (duas sessões) dividiram os bytes de `serial-raw.log` e nenhum
recebeu o log completo. Antes de iniciar, conferir `lsof /dev/cu.usbmodem*` vazio e nenhum outro script de teste ativo
(`ps aux | grep -E "fastboot|usbmodem|serial|usb-shot|reader"`). O `fastboot boot` também pode ser disputado: subir a
imagem apenas quando o aparelho estiver em fastboot sem leitor, iniciar o leitor só depois do `fastboot boot` retornar
OKAY e encerrá-lo assim que o `return` terminar.

## Prompt para abrir a sessão

```text
Tópico: Wi-Fi (fechar a v29), no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md, docs/troika/sessoes/wifi.md e docs/troika/WIFI-BT.md e siga-os:
branch claude/wifi-bt, commit e push conforme avança, logs anonimizados, documentação em dia (rode
python3 core/tools/docs-check.py antes de commitar). Não teste no aparelho sem que eu diga que ele está livre.
Onde parou: o Wi-Fi funciona no log (v29: auto-join WPA2, DHCP, DNS 6 ms, HTTP 200, apple80211 respondendo; a bt18
repetiu com scsc=8 wifi=1). Falta a captura visual: Ajustes → Wi-Fi → detalhes (IP/máscara/roteador/Configure Proxy)
e a lista de 5 GHz. Bloqueio conhecido: tocar na linha Wi-Fi dos Ajustes congela a navegação (seção "Bloqueio" em
sessoes/wifi.md) — as duas execuções que tocaram ali travaram o Preferences e a causa ainda não foi achada. Imagem:
xnu-troika-wifi-bt18.img (SHA-256 1793aa73…, traços de HCI ligados); fastboot boot, nunca flash.
Primeiro passo: com a bt18, tocar na linha Wi-Fi, capturar e ler o log em torno do toque (apple80211/set_scan/wifid)
para achar onde o Preferences trava; depois retomar a captura dos detalhes. Pontos ainda não testados, para documentar
ao fim: WPA3/PMF, 802.1X, VHT/40/80 MHz, economia de energia, roaming e varredura em segundo plano.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```