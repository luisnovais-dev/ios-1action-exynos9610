# Desligar os núcleos ao dormir: onde falha e o que trazer

Escrito em 2026-12-28, **só com leitura de código**. Nada mudado no kernel, nada testado.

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

## O que falta: o núcleo de boot dormir
[oosexgang/hakios-xnu-kernel](https://github.com/oosexgang/hakios-xnu-kernel) (commit `af2c289`) tem isso, e o
`Documentation/drivers.md` deles relata sete sonos seguidos num aparelho (deles, não o nosso).
[ios-hyper](https://github.com/melvincarroz/ios-hyper) e `hakios-sm7325` não trazem, pelo que li, o laço de sono.
`psci_smp_sleep_boot_cpu()` deles espera os outros desligarem (`AFFINITY_INFO`), fica em `WFI`, olha o power e o
relógio 10 vezes por segundo e acorda por `arm_init_cpu()`. Eles também chamam `ml_cpu_init_completed()` quando todos
os núcleos sobem, o que nós não fazemos (muda a política do escalonador; medir antes e depois).

Não usa `SYSTEM_SUSPEND` nem `CPU_SUSPEND` do firmware: só `CPU_OFF`, `CPU_ON` (que já liga nossos núcleos no boot) e
`WFI`. `CPU_OFF` no EL3 da Motorola nunca foi exercitado num sono.

## O que o troika pede além disso
- **GICv2.** O laço deles usa registradores `ICC_*` (GICv3). Aqui é preciso a variante por `GICC_*`; o
  `gic_v3_irq.c` já atende os dois no resto.
- **Power.** Dormindo não há threads: o laço precisa ler o pino `gpa1-7` direto ([TECLAS.md](TECLAS.md)).
- **Loader no núcleo 0** (`bootcpu=4`): conferir quem vigia e o que ele faz com o núcleo de boot dormindo.
- **Fim por tempo e watchdog** (`loader_return_after`): têm de continuar valendo no laço.
- **Tela, USB, UFS:** o que cada um faz ao dormir e acordar não foi examinado.

## Testar e seguir
1. No aparelho: `syssleep=1 cpus=2`, bloquear e ver no log os núcleos saírem e voltarem (`psci: cpu 1 ... stage`). Sem o
   passo 2 o sistema acorda na hora e o `powerd` pode pedir sono de novo, em laço: é só um teste.
2. Portar o laço do núcleo de boot, com `sleep_wake_after=10` (acorda sozinho).
3. Power como fonte de acordar; depois 7 núcleos. O `troika_cpu` prende threads a cada núcleo: pausar no sono.

A economia ao dormir assim não é conhecida: os núcleos desligados deixam de gastar, mas memória e tela (DECON) seguem
como estão.

Licença: os arquivos deles em `arch/arm64/kernel/` são APSL 2.0 (`NOTICE.md`), a mesma do XNU. Ao portar, dar o crédito.
