# Carga, bateria e temperatura

Regras comuns: [README.md](README.md).

**Branch:** `claude/carga-s2mu106`, worktree `.claude/worktrees/carga-s2mu106`.

**Ler antes:** [CARGA.md](../CARGA.md), [BATERIA.md](../BATERIA.md), [TEMPERATURA.md](../TEMPERATURA.md).

## Onde está (2026-12-29)

Nível e cabo lidos; o kernel não controla a carga. **A temperatura da bateria não é lida nem vigiada.** Um reinício ao recolocar o cabo aconteceu uma vez, sem causa.

## Próximos passos

Ler a temperatura da bateria e vigiá-la (prioridade de segurança); depois controle de carga e USB-PD.

## Atenção

Qualquer escrita no carregador pede autorização do mantenedor.

## Prompt para abrir a sessão

```text
Tópico: Carga, bateria e temperatura, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/carga.md e siga-os:
branch claude/carga-s2mu106, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
