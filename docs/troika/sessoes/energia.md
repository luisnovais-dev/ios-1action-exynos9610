# Energia, sono e consumo

Regras comuns: [README.md](README.md).

**Branch:** `claude/epic-franklin-5b5602`, worktree `.claude/worktrees/epic-franklin-5b5602`.

**Ler antes:** [SONO.md](../SONO.md), [SONO-NUCLEOS.md](../SONO-NUCLEOS.md), [ENERGIA.md](../ENERGIA.md), [ENERGIA-RESULTADOS.md](../ENERGIA-RESULTADOS.md).

## Onde está (2026-12-29)

Power apaga o painel e o bloqueio automático funciona. **Sem teste:** sono com núcleos desligados (`syssleep=1`, acordar por power e por alarme). Consumo nunca medido.

## Próximos passos

Testar `syssleep=1` com 2 núcleos e acordar sozinho após 15 s; depois 7 núcleos; medir consumo.

## Prompt para abrir a sessão

```text
Tópico: Energia, sono e consumo, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/energia.md e siga-os:
branch claude/epic-franklin-5b5602, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
