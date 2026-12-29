# Desligar os núcleos ao dormir: onde falha e o que trazer

Escrito em 2026-12-28. O sono está **portado e compila; nada foi testado no aparelho**.

## Onde estamos
O sono do sistema está **recusado de propósito**: `gSleepDisabledFlag = 1` em `IOPMrootDomain.cpp` (patch do HakiOS,
em `core/xnu/hakios.patch`; `syssleep=1` volta a permitir). O comentário de lá diz o que acontecia, em outro aparelho:
com um núcleo, `IOCPUSleepKernel()` voltava na hora, sem parar; com mais de um, parava para sempre esperando um núcleo
que nunca saía. Com a tela apagada o sistema segue acordado.

## A causa, pela leitura do código
`IOCPUSleepKernel()` manda cada núcleo secundário parar (`processor_exit`), e quem manda espera em `cpu_exit_wait()`,
**sem limite de tempo**, o núcleo marcar `cpu_sleep_token = ARM_CPU_ON_SLEEP_PATH`. No Apple quem marca é o
`cpu_sleep()`; aqui o `quiesceCPU` vai direto ao `psci_smp_cpu_off()`, que não marcava. Daí o travamento com mais de um
núcleo. O núcleo de boot, no `haltCPU`, não faz nada: o "sono" volta na hora, que é o caso de um núcleo.

**Passo 1, feito (patch 1525; compila, não testado):** `psci_smp_cpu_off()` marca o token antes do `CPU_OFF`. Sem
`syssleep=1` o boot não muda. A mesma espera existe no desligamento do sistema, se ele passar por `processor_exit`.

Numa versão anterior desta página estava que o IOKit não via os núcleos rodando. **Estava errado**: aqui
`ml_processor_register()` não liga o núcleo; quem liga é o `run()`, depois.

## O que o patch 1525 faz agora (`syssleep=1`)
Portado de [oosexgang/hakios-xnu-kernel](https://github.com/oosexgang/hakios-xnu-kernel) (commit `af2c289`,
`arch/arm64/kernel/psci_smp.c`, APSL 2.0), cujo `Documentation/drivers.md` relata sete sonos seguidos num aparelho
deles.

1. Os núcleos secundários saem por `CPU_OFF`.
2. O de boot agora também passa por `processor_exit()` (antes o "sono" acabava na hora) e fica em `WFI`, só com o timer
   dele passando pela máscara do GIC (**GICv2** aqui; o laço deles é GICv3).
3. 10 vezes por segundo lê o power (`gpa1-7`, só depois de o ver solto) e, a cada 10 s, alimenta o watchdog e o
   heartbeat do loader.
4. Acorda por power, pelo alarme ou manutenção que o `powerd` pedir (compila, não testado; a parte que recebe a hora
   também vem deles, `drivers/iokit/GenericARMPE.cpp`), por `sleep_wake_after=SEGUNDOS` ou a pedido do loader; volta por `arm_init_cpu()`. O aperto que
   acordou vai para o iOS, para a tela acender. A hora do dia soma o tempo dormido.

Não usa `SYSTEM_SUSPEND` nem `CPU_SUSPEND` do firmware. Eles precisam de `ml_cpu_init_completed()`; no nosso XNU
(8796) não achei essa exigência, e não a chamo.

## O que se sabe que falta
- **Threads param**: a proteção térmica do processador (`tmu_stop`) não roda durante o sono, e o nível da bateria não se
  atualiza.
- **`loader_return_after`** não conta o tempo dormido.
- **Tela, USB, UFS:** nenhum driver é avisado do sono; o que acontece com cada um ao acordar não se sabe.
- `CPU_OFF` no EL3 da Motorola e a volta nunca foram vistos no aparelho.

## Carga da bateria durante o sono
Conferido no código em 2026-12-28 (branch `claude/carga-s2mu106`, `CARGA.md` de lá): **o nosso software não controla a
carga**, com o aparelho acordado ou dormindo. O carregador (S2MU106) trabalha sozinho com o que o bootloader deixou, e o
driver só lê. Acordado, o termistor da bateria é lido e o `a50_tmu` avisa aos 45 °C e encerra aos 60 °C; **durante o
sono esse vigia não roda** (é uma thread), como já não rodam as outras proteções por software. Dormir não desliga
nenhuma proteção de carga nossa, porque não há. O que o chip faz sozinho fora da faixa de temperatura **não se sabe**:
não deixar o aparelho no cabo sem alguém por perto.

## Testar
`fastboot boot`, com alguém junto, argumentos `syssleep=1 cpus=2 sleep_wake_after=15 loader_return_after=600`. Bloquear e
seguir no log as linhas `hakios: sleep:`. Depois: acordar pelo power; depois 7 núcleos. O `troika_cpu` prende threads a
cada núcleo: conferir se atrapalha.

A economia ao dormir assim não é conhecida: os núcleos desligados deixam de gastar, mas memória e tela (DECON) seguem
como estão.
