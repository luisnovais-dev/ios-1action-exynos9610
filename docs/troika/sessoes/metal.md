# Metal

Regras comuns: [README.md](README.md).

**Branch:** `claude/metal`, worktree `.claude/worktrees/metal`.

**Ler antes:** [METAL.md](../METAL.md), [SYSTEMCHECK.md](../SYSTEMCHECK.md), [../../metal-wip/README.md](../../../metal-wip/README.md).

## Onde está (2026-12-29)

Código na `main`, só compilado. No aparelho, `MTLCreateSystemDefaultDevice` devolve `nil`: nenhum `IOAcceleratorES` nomeia um plug-in. A primeira execução do PanVk deu `NoDevice`; o conserto foi compilado e não testado.

## Próximos passos

Testar o conserto do PanVk com a imagem de teste de 1 minuto; ligar o plug-in (`metal=1`); rodar as abas Metal, Pixels e Scene do System Check. Coordenar com a sessão da GPU (mesma Mali).

## Prompt para abrir a sessão

```text
Tópico: Metal, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/metal.md e siga-os:
branch claude/metal, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
