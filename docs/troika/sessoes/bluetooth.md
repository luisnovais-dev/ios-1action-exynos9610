# Bluetooth

Regras comuns: [README.md](README.md).

**Branch:** `claude/wifi-bt`, worktree `.claude/worktrees/wifi-bt`.

**Ler antes:** [WIFI-BT.md](../WIFI-BT.md), [SYSTEMCHECK.md](../SYSTEMCHECK.md).

## Onde está (2026-12-29)

Fora do iOS, `scsc=7` (HCI reset) e `scsc=8` (BLE, 250 anúncios) passaram. No iOS: "unsupported".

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
