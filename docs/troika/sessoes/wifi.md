# Wi-Fi

Regras comuns: [README.md](README.md).

**Branch:** `claude/wifi-bt`, worktree `.claude/worktrees/wifi-bt`.

**Ler antes:** WIFI-BT.md; no branch `investigacao/wifi`: WIFI-MELHORIAS.md.

## Onde está (2026-12-29, depois do teste da v10)

Na **v9** e na **v10**, vistos no aparelho: WPA2 reconhecido (`AUTH_TYPE = { AUTH_LOWER = 1; AUTH_UPPER = 8 }`),
auto-join sem toque, DHCP/IPv4 e endereço de fábrica do `fw/mac.info`; a varredura achou 14/12 redes em 2,4 e 5 GHz
(35 canais, 15 passivos, `MLME_SET_COUNTRY_REQ BR` com 5 regras aceita). Logs brutos em `troika/wifi/v9-20261229/` e
`troika/wifi/v10-20261229/` (privados); trechos anonimizados em
[logs/2026-12-29-wifi-v9-ios.log](../logs/2026-12-29-wifi-v9-ios.log) e
[logs/2026-12-29-wifi-v10-ios.log](../logs/2026-12-29-wifi-v10-ios.log).

Na **v10**, `Setup`/`State` têm o mesmo UUID e `Type=IEEE80211`, sem `Proxies`, mas o `Setup` só tem `Interface`
(faltam `Global/IPv4` e `IPv4`); os Ajustes continuam com IP/máscara/roteador em branco e proxy "Manual". O TX
unicast ainda não recebe ACK no AP atual: fila cheia (128), `data TX waits for a HIP slot`, `TX confirm` status 1/2 e
290 erros de saída em 149 quadros; houve `left the network` e re-associação. O teste que funcionou em 28/12 era em
**outro AP** (canal 6) e com o MAC de diagnóstico `02:50:…`; aqui o AP é outro (canal 2) e a UI mostra `Private Wi-Fi
Address` ligada (`4A:3D:…`), que não é o endereço visto no `en0` (`fw/mac.info`).

## Próximos passos

As **v11–v16** (locais, só compilam): a v11 publica o `Setup` completo no `wifi_publish` e tem o `scsc_counts`
compacto; a v12 aumenta `HIP_SLOTS` de 4 para 16; a v13/v14 ligam HT só se o AP o anuncia e têm `scsc_noht=1`; a v15
tem o comando `msgbuf`; a v16 usa `Type=Ethernet` no `Setup` (como o macOS) e `IEEE80211` no `State`. Na
próxima janela: testar a v16 nos
Ajustes (IP/proxy), testar o TX/internet (idealmente em rede conhecida; o AP de 28/12 funcionava) e verificar a
relação do `Private Wi-Fi Address` da UI com o MAC do `en0`. Capturar o msgbuf com `return` para as linhas `printf` de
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
