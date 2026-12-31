# Vibração e lanterna

Regras comuns: [README.md](README.md).

**Branch:** `claude/troika-vibracao` (**novo**: criar a partir da `main`, se ainda não existir).

**Ler antes:** [PERIFERICOS.md](../PERIFERICOS.md), [SYSTEMCHECK.md](../SYSTEMCHECK.md),
[VIBRACAO-LANTERNA-TESTES.md](../VIBRACAO-LANTERNA-TESTES.md).

## Onde está (2026-12-31)

Só compilado; nada rodou no aparelho e no iOS os haptics não vibram. A revisão off-line de 2026-12-31 (branch
`investigacao/audio-vibracao-lanterna`) corrigiu a corrida do `i2c1_ready`, o modo SYS da lanterna e o F0 do
motor, e a fila da primeira sessão ficou em [VIBRACAO-LANTERNA-TESTES.md](../VIBRACAO-LANTERNA-TESTES.md),
incluindo a sonda de áudio. As imagens `perif-*` de 2026-12-28 são anteriores às correções: remontar.

## Próximos passos

Seguir a fila do roteiro pela RAM, um teste por vez do menor risco para o maior; depois, haptics do iOS e
lanterna na Central de Controle (teste 7).

## Atenção

O código atual veio do branch `claude/wizardly-mendeleev-d4885b` e já está na `main`: criar este branch a partir da `main`.

## Prompt para abrir a sessão

```text
Tópico: Vibração e lanterna, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/vibracao.md e siga-os:
branch claude/troika-vibracao, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
