# Carga, bateria e temperatura

Regras comuns: [README.md](README.md).

**Branch:** `claude/carga-s2mu106`, worktree `.claude/worktrees/carga-s2mu106`.

**Ler antes:** [CARGA.md](../CARGA.md), [BATERIA.md](../BATERIA.md), [TEMPERATURA.md](../TEMPERATURA.md).

## Onde está (2026-12-28)

Nível e cabo lidos; o kernel não controla a carga. **A temperatura da bateria agora é lida**: o termistor da célula
(ADC do SoC, canal 1) foi implementado em `hakios.s2mu106.c` e `hakios.a50_tmu.c` ganhou o aviso em 45 °C e a parada
em 60 °C (`tmu_batt_stop=60`, com `/var` salvo antes de voltar ao loader). A conversão passou no teste de host e o
kernel compila; **o teste no aparelho aguarda autorização** ([CARGA.md](../CARGA.md#temperatura-da-bateria)). Um
reinício ao recolocar o cabo aconteceu uma vez, sem causa.

## Próximos passos

Com a autorização, rodar os dois boots curtos de teste (abaixo), gravar o log anonimizado e atualizar o
`ESTADO.md`/logs. Depois: controle de carga e USB-PD (qualquer escrita no carregador pede autorização à parte).

## Atenção

Qualquer escrita no carregador pede autorização do mantenedor.
O teste no aparelho (mesmo pela RAM) também aguarda autorização; o aparelho é um só e pode estar em uso por outra sessão.

## Teste no aparelho, quando autorizado (dois boots curtos pela RAM)

Objetivo: confirmar a leitura do termistor e a ausência de regressão no medidor/cabo em cerca de **2 minutos** de
aparelho. Nada é gravado (só `fastboot boot`, com `restart_to=fastboot`). Antes: `fastboot devices` responde, slot
`b`, ninguém lê `/dev/cu.usbmodem*` e a bateria está em nível razoável.

1. **Leitura normal (45 s):** imagem do branch com os argumentos do `troika.config`
   (`tmu9610=3 tmu_log=5 tmu_stop=85 tmu_batt_stop=60 s2mu106=1`), mais `usb_gadget=5 restart_to=fastboot` e
   `mkimage.sh -s 45`. Ler o log USB (`/dev/cu.usbmodem*`) do início ao retorno ao fastboot. Esperado:
   - `s2mu106: thermistor: CMU_CMGP ADC gate ..., QCH ...; sysreg AP ... CHUB ... INIT ...`
   - `s2mu106: now: ..., battery thermistor raw NNN = XX.XX C` (em repouso, uns 20 a 35 °C; raw cresce quando esfria)
   - `a50_tmu: ... battery NN C` na linha periódica (`tmu_log=5`)
   - `hello` segue mostrando `kern.hakios.thermal_max_mc` do SoC (a bateria não entra no máximo do SoC)
   - sem `thermistor: no reading`, sem `WARNING: battery`, sem `TOO HOT`; volta ao fastboot sozinho.
   Guardar hash da imagem e o log; comparar o valor com a temperatura ambiente (não há Android no aparelho para
   comparar no mesmo instante).
2. **Leitura desligada (30 s):** mesma imagem com `s2mu106_adc=0 tmu_batt_stop=0` e `mkimage.sh -s 30`. Esperado:
   `s2mu106: thermistor: off (s2mu106_adc=0)`, `battery thermistor: not read`; o medidor e o cabo seguem
   funcionando (`s2mu106: now: ...`), sem aviso/parada falsos. Volta ao fastboot.

Não tentar aquecer a bateria até 45/60 °C. O teste de host cobre a conversão e os limiares (raw 191/192 = 45 °C e
119/120 = 60 °C) e a faixa conhecida (-40 a 130 °C, inclusive 100 e 125 °C); a histerese do aviso (rearme abaixo de
43 °C) e a parada em si continuam sem ser vistas no aparelho.
Se um dos boots falhar, não repetir às cegas: guardar o log e parar (não gravar, não iniciar Android).

## Prompt para abrir a sessão

```text
Tópico: Carga, bateria e temperatura, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/carga.md e siga-os:
branch claude/carga-s2mu106, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
