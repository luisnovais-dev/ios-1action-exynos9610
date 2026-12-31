# Som (alto-falante e fone)

Regras comuns: [README.md](README.md).

**Branch:** `claude/wizardly-mendeleev-d4885b`, worktree `.claude/worktrees/wizardly-mendeleev-d4885b`.

**Ler antes:** [PERIFERICOS.md](../PERIFERICOS.md),
[VIBRACAO-LANTERNA-TESTES.md](../VIBRACAO-LANTERNA-TESTES.md).

## Onde está (2026-12-31)

Driver só compilado; nada rodou no aparelho e nada toca. A revisão off-line de 2026-12-31 pôs na sonda as
esperas dos drivers do fabricante (boot OTP do CS35L41, janela de boot do CS47L35); a imagem `perif-audio` de
2026-12-28 é anterior e deve ser remontada.

## Próximos passos

Testes 1 e 4 da fila de [VIBRACAO-LANTERNA-TESTES.md](../VIBRACAO-LANTERNA-TESTES.md) pela RAM, respeitando os
limites de segurança do PERIFERICOS.md; depois produzir som e expor o dispositivo ao iOS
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
