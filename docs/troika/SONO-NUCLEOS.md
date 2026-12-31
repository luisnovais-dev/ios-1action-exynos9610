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
driver só lê. O termistor da bateria não é lido, então `tmu_batt_stop` não vigia nada no troika. Dormir não desliga
nenhuma proteção de carga nossa, porque não há. O que o chip faz sozinho fora da faixa de temperatura **não se sabe**:
não deixar o aparelho no cabo sem alguém por perto.

## Testar
`fastboot boot`, com alguém junto, argumentos `syssleep=1 cpus=2 sleep_wake_after=15 loader_return_after=600`. Bloquear e
seguir no log as linhas `hakios: sleep:`. Depois: acordar pelo power; depois 7 núcleos. O `troika_cpu` prende threads a
cada núcleo: conferir se atrapalha.

A economia ao dormir assim não é conhecida: os núcleos desligados deixam de gastar, mas memória e tela (DECON) seguem
como estão.

## O watchdog durante o sono (2026-12-31, fora do aparelho)

Com o watchdog de hardware armado e alimentado só com progresso (`wdt=progress60`, [WATCHDOG.md](WATCHDOG.md)), o sono
para todas as threads que poderiam alimentá-lo, e só parar de alimentar garantiria o vencimento e o reset no meio do
sono. O caminho de sono agora chama `hakios_wdt_progress_pause()` em volta da suspensão (patch 1525, no início e no fim
de `psci_smp_sleep_boot_cpu()`), e a pausa é no hardware, pelo método do `s3c2410_wdt` do Linux (salvar `WTCON`/`WTDAT`,
mascarar o reset, restaurar na volta; [REFERENCIAS.md](REFERENCIAS.md)): ao dormir, o bit 23 é posto em
`MASK_WDT_RESET_REQUEST` antes de parar a contagem no `WTCON`, para nenhuma ordem das duas escritas resetar o aparelho;
ao acordar, a contagem é recarregada inteira, o watchdog é rearmado com o `WTCON` que o loader deixou, o bit é limpo em
`DISABLE_WDT` e em `MASK_WDT_RESET_REQUEST` por último, e a fotografia do progresso é tirada de novo, então o período
depois de acordar continua tendo de ser merecido por ticks ou quadros novos. As linhas no log são
`wdt_progress: paused for sleep` e `wdt_progress: resumed after sleep`, esta com `NOT RE-ARMED` se a leitura de volta
não mostrar o watchdog armado e desmascarado.

É desligado por padrão e só liga com o argumento explícito `wdt_sleep_pause=1`, ao lado de `wdt_progress=1` e
`syssleep=1`: sem ele, nada toca no PMU e o comportamento é exatamente o de antes, vencimento no sono incluído, então
sono e `wdt_progress` continuam sem se combinar sem esse argumento. Com ele, o alimentador ainda confere na partida que o
PMU está como o loader o deixou armado, com o bit 23 limpo nos dois registradores, e recusa a pausa no log se não estiver.
Durante o sono não há vigia nenhuma: a proteção térmica também não roda, como já estava dito acima, e é o preço de dormir
mais que o prazo do watchdog. Só compila, sem teste no aparelho.

## Medir o consumo do sono

Falta, e o desenho da medição é este: sem cabo, porque com cabo a corrente da bateria não é o consumo do aparelho, três
execuções do mesmo tempo, 30 minutos cada, com `s2mu106=1` e o log desde o boot, lidas por `core/tools/cpu-sustained.py`
e `core/tools/draw-breakdown.py`, que somam as leituras de bateria do mesmo arquivo e dizem o consumo em watts fora do
cabo. Uma com a tela acesa e parada na tela inicial, uma com a tela apagada pelo power e o sistema acordado, e uma
dormindo com `syssleep=1`. A percentagem no início e no fim e a corrente mediana são o número; a precisão do medidor
não foi conferida contra um medidor externo, então o que vale é a comparação entre as três, não o valor absoluto.

## O que os outros ports ensinam, e o que não transfere (2026-12-31)

Lidos antes de codar, com licença conferida arquivo a arquivo em [REFERENCIAS.md](REFERENCIAS.md). No Galaxy S10
(Exynos 9820) o sono de sistema já foi demonstrado no aparelho com o mesmo desenho daqui, secundários por `CPU_OFF` e
boot em `WFI`, e dois custos apareceram: cada sono gravava o volume de dados antes de dormir, centenas de MB nos
testes deles, e painel, toque, GPU, Wi-Fi e Bluetooth seguiam alimentados porque ninguém os desligava. Se o iOS aqui
também gravar o `/var` a cada sono e acordar por manutenção a cada poucos minutos, o custo de flash pode passar o ganho
de energia, e isso só a medição de consumo acima decide. Há ainda três watchdogs diferentes para não confundir: o de
hardware do SoC, o do root domain do iOS durante dormir e acordar, e o do carregador, que no S10 parava o carregamento
depois de alguns minutos dormindo no cabo porque ninguém o respondia. Aqui o carregador é o S2MU106 e o que ele faz
dormindo não se sabe.

No Galaxy S9 (Exynos 9810), o Scion resolveu o watchdog no sono do outro jeito: alimentando-o no próprio laço de espera
do núcleo de boot, porque sono acima do prazo resetava o aparelho. Isso mantém uma vigia durante o sono, a do laço, e
não mexe na PMU; o preço é alimentar por timer, que acordado é proibido aqui porque não prova progresso, e no sono prova
só que o laço do boot está vivo, não o `launchd`. A pausa no hardware implementada acima foi a escolha desta frente
porque era o desenho registrado em [WATCHDOG.md](WATCHDOG.md) e porque o período depois de acordar continua tendo de ser
merecido; se ela falhar no aparelho, alimentar no laço é a alternativa pronta, com o compromisso dito sem fingir o
contrário.

Idle profundo por núcleo, fora do sono de sistema, continua trabalho futuro: o kernel Android do 9610 usa o estado c2
com `arm,psci-suspend-param = <0x0010000>`, residência mínima de 750 µs nos A53 e 2.000 µs nos A73, e uma tabela de PMU
própria do 9610, diferente das sequências dos Exynos 9810, 9820 e 990 dos ports lidos, então nenhuma sequência deles
pode ser copiada sem conferência. O método que transfere é o deles: primeiro modo seco medindo sem desligar núcleo
nenhum, depois um núcleo com limite de entradas, com contadores que separam retorno por reset, retorno inline e erro do
firmware, e recusa de desligar durante rendezvous do depurador. Nada disso foi implementado nesta frente.
