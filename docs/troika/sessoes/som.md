# Som (alto-falante e fone)

Regras comuns: [README.md](README.md).

**Branch:** `claude/wizardly-mendeleev-d4885b`, worktree `.claude/worktrees/wizardly-mendeleev-d4885b`.

**Ler antes:** [PERIFERICOS.md](../PERIFERICOS.md),
[VIBRACAO-LANTERNA-TESTES.md](../VIBRACAO-LANTERNA-TESTES.md).

## Onde está (2026-12-31)

Nada toca. Na sessão de 2026-12-31 a sonda nível 1 passou e a de nível 2 leu os dois IDs todos em `0xff`:
causa provável, por leitura, o LDO42 desligado, porque nada neste kernel o ligava e os drivers do fabricante
ligam as alimentações antes de soltar o reset. Preparados e só compilados: `troika_snd=3` lê o estado do
trilho sem escrever, `troika_snd=4` com `troika_pm_write=1` liga a 1,8 V só durante a sonda e devolve o
estado encontrado ([PERIFERICOS.md](../PERIFERICOS.md)).

## Próximos passos

Áudio níveis 3 e 4 da fila de [VIBRACAO-LANTERNA-TESTES.md](../VIBRACAO-LANTERNA-TESTES.md) pela RAM, um por
vez e o nível 4 só depois do nível 3 lido; depois produzir som e expor o dispositivo ao iOS
(`HakiosAudio.driver`).

## Atenção

Divide o branch com o microfone: não rodar em paralelo. Volume sempre baixo nos testes.

## Prompt para abrir a sessão

```text
Tópico: Som (alto-falante e fone), no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/som.md e siga-os:
branch claude/wizardly-mendeleev-d4885b, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
