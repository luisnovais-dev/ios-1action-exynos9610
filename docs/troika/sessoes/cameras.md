# Câmeras

Regras comuns: [README.md](README.md).

**Branch:** `claude/troika-cameras` (**novo**: criar a partir da `main`, se ainda não existir).

**Ler antes:** [CAMERAS.md](../CAMERAS.md), [SYSTEMCHECK.md](../SYSTEMCHECK.md).

## Onde está (2026-12-29)

Só o estágio 1 escrito (`tcam=`, identificar os sensores), não testado. O iOS não encontra nenhuma câmera.

## Próximos passos

Testar o estágio 1; depois imagem (quadro, ISP em software) e integração com o iOS. O sensor de profundidade precisa dos LDOs 41 e 44 do PMIC.

## Atenção

O código atual veio do branch `claude/upbeat-heyrovsky-2db89f` e já está na `main`: criar este branch a partir da `main`.

## Prompt para abrir a sessão

```text
Tópico: Câmeras, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/cameras.md e siga-os:
branch claude/troika-cameras, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
