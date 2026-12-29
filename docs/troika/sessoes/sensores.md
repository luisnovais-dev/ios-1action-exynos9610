# Sensores de movimento e proximidade

Regras comuns: [README.md](README.md).

**Branch:** `claude/upbeat-heyrovsky-2db89f`, worktree `.claude/worktrees/upbeat-heyrovsky-2db89f`.

**Ler antes:** [SENSORES.md](../SENSORES.md), [SYSTEMCHECK.md](../SYSTEMCHECK.md).

## Onde está (2026-12-29)

Driver escrito (`tsens=`), nada testado. No iOS, acelerômetro, giroscópio, magnetômetro, barômetro e pedômetro ficam esperando dados.

## Próximos passos

Testar pela RAM os estágios do driver (imagem `sensores-a2` pronta e não iniciada), medir o que falta e entregar os dados ao iOS. Rotação da tela depende disto.

## Atenção

Mesmo driver e branch da sessão de luz: não rodar as duas ao mesmo tempo na mesma worktree.

## Prompt para abrir a sessão

```text
Tópico: Sensores de movimento e proximidade, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/sensores.md e siga-os:
branch claude/upbeat-heyrovsky-2db89f, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
