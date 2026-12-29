# CPU, 8º núcleo e fluidez

Regras comuns: [README.md](README.md).

**Branch:** `claude/frosty-lamport-aa05a5`, worktree `.claude/worktrees/frosty-lamport-aa05a5`.

**Ler antes:** [CPU.md](../CPU.md), [SMP.md](../SMP.md), [TEMPERATURA.md](../TEMPERATURA.md).

## Onde está (2026-12-29)

7 núcleos, clock por carga até 2314/1950 MHz. Acima de 2314 o iOS caiu. 8º núcleo não usado com o iOS.

## Próximos passos

Uso longo; saber por que os quadros não sobem; prender o desenho aos A73; o 8º núcleo (a vigia sem núcleo é o watchdog de hardware, em `investigacao/watchdog-hardware`, só leitura).

## Prompt para abrir a sessão

```text
Tópico: CPU, 8º núcleo e fluidez, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/cpu.md e siga-os:
branch claude/frosty-lamport-aa05a5, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
