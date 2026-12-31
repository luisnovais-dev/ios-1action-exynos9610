# Carga, bateria e temperatura

Regras comuns: [README.md](README.md).

**Branch:** `investigacao/bateria-medidor`, a partir da `main`. A branch antiga `claude/carga-s2mu106` ficou
como registro: o commit dela, `ce683ff`, não é ancestral da `main`.

**Ler antes:** [CARGA.md](../CARGA.md), [BATERIA.md](../BATERIA.md), [TEMPERATURA.md](../TEMPERATURA.md).

## Onde está (2026-12-31)

Nível e cabo lidos no aparelho; o kernel não controla a carga e nenhum registrador de carregador é escrito. A
leitura do termistor da célula existe atrás de `s2mu106_adc=1`, desligada por padrão e ainda não vista no
aparelho, e nada vigia a temperatura da bateria. Um reinício ao recolocar o cabo aconteceu uma vez, sem causa. A
fila de validação da medição contra o TWRP pela RAM, sem iniciar o Android, está pronta em
[BATERIA.md](../BATERIA.md#validação-contra-o-twrp-fila-pronta-em-2026-12-31-ainda-não-rodada) e é pré-requisito
das sessões longas de consumo do sono.

## Próximos passos

Rodar a validação contra o TWRP na vez desta frente na fila do aparelho; depois, com a leitura conferida,
discutir aviso e parada por temperatura da bateria. Controle de carga e USB-PD só com autorização à parte.

## Atenção

Qualquer escrita no carregador pede autorização do mantenedor.

## Prompt para abrir a sessão

```text
Tópico: Carga, bateria e temperatura, no fork github.com/luisnovais-dev/ios-1action-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/carga.md e siga-os:
branch investigacao/bateria-medidor, commit e push conforme avança, logs anonimizados, documentação em dia.
TWRP só pela RAM, nunca iniciar o Android, carregador somente leitura.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
