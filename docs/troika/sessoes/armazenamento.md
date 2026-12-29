# Armazenamento e /var

Regras comuns: [README.md](README.md).

**Branch:** `claude/nifty-nightingale-ae5bda`, worktree `.claude/worktrees/nifty-nightingale-ae5bda`.

**Ler antes:** [UFS.md](../UFS.md), [INSTALACAO.md](../INSTALACAO.md).

## Onde está (2026-12-29)

`/var` persistente em `userdata`. Corte no meio de escrita não testado. Os Ajustes não mostram o espaço real.

## Próximos passos

Testar desligamento durante escrita; espaço real no iOS e, depois, espaço por app.

## Atenção

Testes de escrita pedem autorização e apagam dados.

## Prompt para abrir a sessão

```text
Tópico: Armazenamento e /var, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/armazenamento.md e siga-os:
branch claude/nifty-nightingale-ae5bda, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
