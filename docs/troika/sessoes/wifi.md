# Wi-Fi

Regras comuns: [README.md](README.md).

**Branch:** `claude/wifi-bt`, worktree `.claude/worktrees/wifi-bt`.

**Ler antes:** WIFI-BT.md; no branch `investigacao/wifi`: WIFI-MELHORIAS.md.

## Onde está (2026-12-29, depois do teste da v9)

Na **v9**, vista no aparelho: WPA2 reconhecido (`AUTH_TYPE = { AUTH_LOWER = 1; AUTH_UPPER = 8 }`), auto-join sem
toque, DHCP/IPv4 e endereço de fábrica do `fw/mac.info`; a varredura achou 14 redes em 2,4 e 5 GHz (35 canais, 15
passivos, `MLME_SET_COUNTRY_REQ BR` com 5 regras aceita). Os Ajustes mostraram a rede conectada com cadeado, **mas
IP/máscara/roteador em branco e proxy "Manual"**, e a internet não funcionou (`wifi ping`/`dns`/`tcp` sem resposta;
1276 erros de saída). O log bruto está em `troika/wifi/v9-20261229/` (privado); o trecho anonimizado, em
[logs/2026-12-29-wifi-v9-ios.log](../logs/2026-12-29-wifi-v9-ios.log), e a análise em
[WIFI-BT.md](../WIFI-BT.md#oitavo-teste-v9-no-aparelho-2026-12-29).

A **v10** (`xnu-troika-wifi-v10.img`, `root-wifi-v3.apfs`, só compila) corrige o multicast/broadcast com
`peer_index` 0 (fila de TX) e o serviço Wi-Fi (`Type=IEEE80211`, sem `Proxies`); falta testar no aparelho.

## Próximos passos

Na v10: testar internet/DNS/TCP e os Ajustes (IP/proxy), e capturar o msgbuf com `return` para as linhas `printf` de
`apple80211`. Depois, associação em 5 GHz, WPA3/PMF, 802.1X, VHT/40/80 MHz e economia de energia. **Antes, ler** o
`WIFI-MELHORIAS.md` de `investigacao/wifi` (`git show origin/investigacao/wifi:docs/troika/WIFI-MELHORIAS.md`).
Não escrever naquele branch sem o mantenedor pedir.

## Atenção

Divide o branch com Bluetooth: não rodar as duas ao mesmo tempo na mesma worktree. O firmware vem do `vendor` do aparelho e não vai no git.

## Prompt para abrir a sessão

```text
Tópico: Wi-Fi, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/wifi.md e siga-os:
branch claude/wifi-bt, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
