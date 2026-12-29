# Sensor de luz e brilho automático

Regras comuns: [README.md](README.md).

**Branch:** `claude/upbeat-heyrovsky-2db89f`, worktree `.claude/worktrees/upbeat-heyrovsky-2db89f`.

**Ler antes:** [SENSORES.md](../SENSORES.md), [BRILHO-RESULTADOS.md](../BRILHO-RESULTADOS.md), [SYSTEMCHECK.md](../SYSTEMCHECK.md).

## Onde está (2026-12-29)

Sensor de luz não lido ("no light service seen"). O brilho manual do iOS funciona (`lcd_bl=3`).

## Próximos passos

Identificar e ler o sensor de luz, publicá-lo como o iOS espera e ligar o brilho automático. No port do K40 há o caminho por HID (ver SYSTEMCHECK.md e o repositório `xiongnemo/hakios-alioth`).

## Atenção

Divide o branch com a sessão de sensores: rodar depois dela, não em paralelo.

## Prompt para abrir a sessão

```text
Tópico: Sensor de luz e brilho automático, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/luz.md e siga-os:
branch claude/upbeat-heyrovsky-2db89f, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
