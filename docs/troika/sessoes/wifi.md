# Wi-Fi

Regras comuns: [README.md](README.md).

**Branch:** `claude/wifi-bt`, worktree `.claude/worktrees/wifi-bt`.

**Ler antes:** WIFI-BT.md; no branch `investigacao/wifi`: WIFI-MELHORIAS.md.

## Onde está (2026-12-29)

2,4 GHz conecta pelos Ajustes e o Safari abre páginas. Os Ajustes mostram WPA2 como WEP, sem IP e com proxy "Manual".

Há correções na branch, **só compiladas e ainda não testadas no aparelho** (detalhes em [WIFI-BT.md](../WIFI-BT.md)): elementos do beacon no estado da estação, serviço de Wi-Fi no `preferences.plist`, 5 GHz com a regra brasileira, `COUNTRY_CODE` e `RSSI_BOUNDS`. O primeiro teste deve capturar o log de `apple80211` (incluindo o despejo do buffer do kernel ao final ou com `echo log`) e conferir os Ajustes.

## Próximos passos

Corrigir a segurança informada ao iOS, o DHCP pelo `configd` e o proxy; depois 5 GHz. **Antes, ler** o `WIFI-MELHORIAS.md` de `investigacao/wifi`: já há causa do WEP e caminho do 5 GHz (`git show origin/investigacao/wifi:docs/troika/WIFI-MELHORIAS.md`). Não escrever naquele branch sem o mantenedor pedir.

## Atenção

Divide o branch com Bluetooth: não rodar as duas ao mesmo tempo na mesma worktree. O firmware vem do `vendor` do aparelho e não vai no git.

## Prompt para abrir a sessão

```text
Tópico: Wi-Fi, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/wifi.md e siga-os:
branch claude/wifi-bt, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
