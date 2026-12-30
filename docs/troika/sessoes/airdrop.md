# AirDrop

Regras comuns: [README.md](README.md).

**Branch:** `claude/troika-airdrop` (**novo**: criar a partir da `main`, se ainda não existir).

**Ler antes:** [WIFI-BT.md](../WIFI-BT.md), [REFERENCIAS.md](../REFERENCIAS.md).

## Onde está (2026-12-29)

Nada feito. Depende de Wi-Fi e Bluetooth no iOS e de AWDL no chip SCSC S620, que não se sabe se o firmware oferece.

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
- **No troika**: nada de AWDL implementado. O SCSC S620 é um único chip combo Wi-Fi+Bluetooth; o kernel público da
  Samsung traz `mlme_nan.c` (NAN/Wi-Fi Aware), mas não há evidência de AWDL no firmware MX140. Nosso
  `hakios.scsc.c` fala o MLME do firmware, não injeta frames 802.11 arbitrários. O estudo de viabilidade deve
  começar por: (1) ler o driver/firmware sobre action frames, NAN e agendamento de janelas; (2) comparar com o core
  AWDL do OneiOS; (3) medir se um único rádio comporta Wi-Fi e AWDL por divisão de tempo. Se não der, registrar o
  "não dá" com o motivo. Só interessa o modo "Todos"; nada de conta, certificado ou identidade Apple.

## Próximos passos

1. **Estudo de viabilidade AWDL no MX140:** ler `mlme_nan.c`/firmware sobre NAN, action frames e agendamento de
   janelas; comparar com `drivers/board/awdl*.c`/`awdl_core.c` do hyper; medir se um rádio só comporta Wi-Fi + AWDL
   por divisão de tempo (no hyper, o AWDL funciona com o Wi-Fi em 2,4 GHz, `nw_pk_5ghz=0`). Se não der, registrar o
   "não dá" com o motivo.
2. **`wifid`/`wifip2pd`:** entender o que falta para o `wifip2pd` abrir o user client da `awdl0` (interface com
   `IO80211InterfaceRole = "AirLink"`, `CARD_CAPABILITIES` bit 32); testar `sharingd` e o bloqueio do Wallet
   (`inject_wifid.c`) num volume sem rede salva.
3. **Bluetooth LE / AirDrop:** em `hakios.scsc.c`, interceptar os vendor commands Apple **antes** da resposta local
   genérica da bt7: `0xfe29` → LE Set Extended Scan Enable (`0x2042`) e o tratamento do advertising set/endereço
   (`BT_Q_ADV_ADDR` do hyper, `0x2035`/`0x2036`); testar via HCI se o MX140/firmware aceita extended advertising e
   scan estendido; revisar o descarte atual de eventos `0xff` se eventos Apple forem necessários. Anotar o resultado
   (funciona/não funciona) na sessão.
4. Só depois integrar os ganchos de AWDL/LE ao kernel e testar com dois iPhones/Mac; o objetivo é o modo "Todos",
   sem conta, certificado ou identidade Apple.

## Atenção

Só o modo "Todos" interessa. Nada de conta, certificado ou identidade Apple copiados de outro aparelho.

## Prompt para abrir a sessão

```text
Tópico: AirDrop, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/airdrop.md e siga-os:
branch claude/troika-airdrop, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
