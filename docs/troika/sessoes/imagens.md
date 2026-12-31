# Imagens, build e guia para outros aparelhos

Regras comuns: [README.md](README.md).

**Branch:** `claude/recursing-mestorf-7a5e19`, worktree `.claude/worktrees/recursing-mestorf-7a5e19`.

**Ler antes:** [IMAGENS.md](../IMAGENS.md), [BOOT.md](../BOOT.md), [PORTAR.md](../PORTAR.md), [IMAGEM-COMPLETA.md](../IMAGEM-COMPLETA.md), [DECISOES.md](../DECISOES.md).

## Onde está (2026-12-30)

A receita da imagem completa está em [IMAGEM-COMPLETA.md](../IMAGEM-COMPLETA.md#receita-atual-2026-12-30): os
boot-args, o ramdisk e o `mkimage.sh` que a montam, com o hash e o tamanho das imagens de 30/12. A de 64 MB com
rodapé AVB sai como em [Gravação no `boot_b`](../IMAGEM-COMPLETA.md#gravação-no-boot_b). O que continua à mão é o
ramdisk: ele vem do desktop Linux, e os acréscimos de 30/12 (FairPlay e o plugin Metal de Vulkan) foram feitos
extraindo a base com `7z` e remontando com `core/tools/apfs/mkapfs.py` (`-z --plain fw`), conferindo modos,
symlinks e conteúdo por uma extração de ida e volta.

## Próximos passos

Levar o roteiro do ramdisk (que arquivos entram em cada acréscimo e como conferir) para o documento da receita;
revisar `PORTAR.md` com o que se aprendeu, separando o que é do SoC, do aparelho e geral.

## Prompt para abrir a sessão

```text
Tópico: Imagens, build e guia para outros aparelhos, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/imagens.md e siga-os:
branch claude/recursing-mestorf-7a5e19, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
