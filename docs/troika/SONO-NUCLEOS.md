# Desligar os núcleos ao dormir: onde falha e o que trazer

Escrito em 2026-12-28, **só com leitura de código**. Nada mudado no kernel, nada testado.

## Onde estamos
O sono do sistema está **recusado de propósito**: `gSleepDisabledFlag = 1` em `IOPMrootDomain.cpp` (patch do HakiOS,
em `core/xnu/hakios.patch`; `syssleep=1` volta a permitir). O comentário de lá diz o que acontecia, em outro aparelho:
com um núcleo, `IOCPUSleepKernel()` voltava na hora, sem parar; com mais de um, parava para sempre esperando um núcleo
que nunca saía. Com a tela apagada o sistema segue acordado.

## Causas prováveis, comparando com quem resolveu
[oosexgang/hakios-xnu-kernel](https://github.com/oosexgang/hakios-xnu-kernel) (commit `af2c289`) tem o sono
funcionando: segundo o `Documentation/drivers.md` deles, sete sonos seguidos num aparelho (deles, não o nosso).
[ios-hyper](https://github.com/melvincarroz/ios-hyper) e `hakios-sm7325` não trazem, pelo que li, o laço de sono
(o ios-hyper tem a mesma chave `syssleep`).

| Ponto | No nosso `GenericARMPE.cpp` | No hakios-xnu-kernel |
|---|---|---|
| Estado do núcleo no IOKit | `setCPUState(Uninitialized)` **depois** de `ml_processor_register()`, que já o ligou: o IOKit acha que nenhum roda e não os desliga no sono | antes de registrar (o comentário deles descreve exatamente esta falha) |
| Escalonador | nunca chamamos `ml_cpu_init_completed()` | chamado quando todos os núcleos rodam; sem isso há `panic` em `IOCPUSleepKernel()` |
| Núcleos secundários | `quiesceCPU` faz `CPU_OFF` | `psci_smp_cpu_sleep()`: antes marca `ARM_CPU_ON_SLEEP_PATH`, que quem espera confere |
| Núcleo de boot | nada: volta de `cpu_sleep()` | `psci_smp_sleep_boot_cpu()`: laço em `WFI`, olha o power e o relógio 10 vezes por segundo, acorda por `arm_init_cpu()` |

Não usa `SYSTEM_SUSPEND` nem `CPU_SUSPEND` do firmware: só `CPU_OFF`, `CPU_ON` (que já liga nossos núcleos no boot) e
`WFI`. `CPU_OFF` no EL3 da Motorola nunca foi exercitado num sono.

## O que o troika pede além disso
- **GICv2.** O laço deles usa registradores `ICC_*` (GICv3). Aqui é preciso a variante por `GICC_*`; o
  `gic_v3_irq.c` já atende os dois no resto.
- **Power.** Dormindo não há threads: o laço precisa ler o pino `gpa1-7` direto ([TECLAS.md](TECLAS.md)).
- **Loader no núcleo 0** (`bootcpu=4`): conferir quem vigia e o que ele faz com o núcleo de boot dormindo.
- **Fim por tempo e watchdog** (`loader_return_after`): têm de continuar valendo no laço.
- **Tela, USB, UFS:** o que cada um faz ao dormir e acordar não foi examinado.

## Ordem proposta
1. Consertar a ordem do `setCPUState` e chamar `ml_cpu_init_completed()`. Sem mudar o sono: só conferir no log que o
   boot continua igual.
2. Portar o sono atrás de `syssleep=1`, com `sleep_wake_after=10` (acorda sozinho) e, de início, `cpus=2`.
3. Power como fonte de acordar; depois 7 núcleos.

A economia ao dormir assim não é conhecida: os núcleos desligados deixam de gastar, mas memória e tela (DECON) seguem
como estão.

Licença: os arquivos deles em `arch/arm64/kernel/` são APSL 2.0 (`NOTICE.md`), a mesma do XNU. Ao portar, dar o crédito.
