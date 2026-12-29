# GPU e OpenGL ES nos aplicativos

Regras comuns: [README.md](README.md).

**Branch:** `claude/kind-proskuriakova-94541b`, worktree `.claude/worktrees/kind-proskuriakova-94541b`.

**Ler antes:** [GPU.md](../GPU.md), [GPU-DVFS.md](../GPU-DVFS.md), [GPU-RESULTADOS.md](../GPU-RESULTADOS.md), [SYSTEMCHECK.md](../SYSTEMCHECK.md), [IMAGENS.md](../IMAGENS.md) (GL=1).

## Onde está (2026-12-29)

A interface do iOS é desenhada pela Mali-G72, com clock até 1053 MHz. **Os aplicativos não criam contexto OpenGL ES** (System Check: 74 falhas, 5 travamentos). Hipótese não testada: a biblioteca de GL do port só é injetada em processos escolhidos pelo `core/userland/build.sh`.

## Próximos passos

Confirmar a hipótese; dar a biblioteca aos apps (inclusive os instalados por IPA); rodar a aba GPU do System Check de novo; depois, fluidez (o gargalo visto é a CPU) e uso longo. A issue #1 do fork é a origem do tópico.

## Atenção

O ramdisk com GPU é `root-boot-gl.apfs`, gerado com `GL=1` no desktop Linux (nunca rodou no Mac).

## Prompt para abrir a sessão

```text
Tópico: GPU e OpenGL ES nos aplicativos, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/gpu.md e siga-os:
branch claude/kind-proskuriakova-94541b, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
