# CPU, 8º núcleo e fluidez

Regras comuns: [README.md](README.md).

**Branch:** `claude/frosty-lamport-aa05a5`, worktree `.claude/worktrees/frosty-lamport-aa05a5`.

**Ler antes:** [CPU.md](../CPU.md), [SMP.md](../SMP.md), [TEMPERATURA.md](../TEMPERATURA.md).

## Onde está (2026-12-29)

7 núcleos, clock por carga até 2314/1950 MHz. Acima de 2314 o iOS caiu. 8º núcleo não usado com o iOS. Os logs de
2026-12-28 mostram dois limitantes nos quadros/s: nos testes de CPU a GPU ficou em 338 MHz (~30 ms por quadro) e nos de
GPU a CPU ficou nos clocks do boot (~33 ms); nenhum teste teve os dois rápidos juntos.

## Próximos passos

Testar `troika_cpu=4` e `mali_gov=1 mali_gov_max=1053 mali_uv_most=950000` juntos (é o primeiro passo para saber por que
os quadros não sobem); depois prender o desenho aos A73 (`fb_cpu`, `fb_rt`), uso longo e o 8º núcleo (a vigia sem
núcleo é o watchdog de hardware, em `investigacao/watchdog-hardware`, só leitura).

## Prompt para abrir a sessão

```text
Tópico: CPU, 8º núcleo e fluidez, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/cpu.md e siga-os:
branch claude/frosty-lamport-aa05a5, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
