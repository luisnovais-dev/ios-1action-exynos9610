# Watchdog de hardware: vigia sem ocupar um núcleo

Investigação aberta em 2026-12-28, a pedido do mantenedor. Nada aqui foi testado no troika ainda; os
testes são um por vez, pela RAM, com hash da imagem e log, e nenhum grava no aparelho.

## Por que

Hoje a vigia de travamento é o loader residente no núcleo 0, um A53, acompanhando o heartbeat do kernel
([SMP.md](SMP.md)). Ela já provou funcionar: com `hang_after=45`, registrou `THE KERNEL HUNG on core 100` e
o aparelho reiniciou sozinho. O preço é o núcleo: com 8 núcleos no kernel não há vigia, e travamento do SoC
inteiro ou do próprio loader não é visto por ninguém ([VOLTA.md](VOLTA.md)).

A proposta é o watchdog de hardware do cluster fazer esse papel, alimentado pelo kernel só enquanto houver
progresso de verdade. Assim os 8 núcleos ficam para o sistema, e o travamento que leva o SoC inteiro
também vira reinício.

## O que já existe e o que falta conferir

O loader já sabe armar e alimentar o watchdog Exynos do Galaxy S9: cluster 1 em `0x10060000`, cluster 0 em
`0x10050000`, contando o oscilador de 26 MHz, com `WTCON`, `WTDAT`, `WTCNT` e `WTCLRINT` nos deslocamentos
`+0x0`, `+0x4`, `+0x8` e `+0xC`. No troika ele está desligado: as imagens passam `wdt=0` e o shim para os
dois watchdogs logo na entrada, porque o bit do PMU que libera o reset, em `MASK_WDT_RESET_REQUEST`
(`+0x40C`) e `DISABLE_WDT` (`+0x408`), é o bit 23 herdado do Exynos 9810 e nunca foi conferido no 9610. O
PMU do troika fica em `0x11860000`, não no endereço do S9, e os deslocamentos também são herança a
conferir. A sonda já viu o watchdog do cluster 1 chegar armado do bootloader ([SONDA.md](SONDA.md)), o que
sugere que os endereços estão certos, sem provar o bit nem o reset.

Não se sabe, portanto:

- qual cluster e qual bit do PMU valem no 9610, e se os deslocamentos `+0x408` e `+0x40C` são os mesmos;
- se o vencimento reinicia o aparelho, para onde ele cai e se troca de slot;
- se o log no ramoops sobrevive a esse reset;
- se o motivo de reinício que `restart_to=fastboot` escreve no começo vale para um reset que o loader não
  fez, ou se o PMU é apagado no caminho.

## Etapas, um teste por vez

1. **Só leitura.** Ler os registradores dos dois watchdogs e os do PMU, sem escrever nada, e registrar os
   valores como encontrados. Passa se os valores forem coerentes com um watchdog parado pelo shim e com o
   PMU no endereço esperado. Se não forem, para aqui e revê-se o mapa antes de qualquer escrita.
2. **Armar e deixar vencer.** Numa imagem `hello`, armar com prazo longo e não alimentar, de propósito.
   Passa se o aparelho reiniciar sozinho no prazo, com o destino do reinício e o estado do slot anotados, e
   o log da execução legível no ramoops depois. Ficar com o power à mão: se não reiniciar no dobro do prazo,
   encerrar pelo power e registrar que o vencimento não resetou.
3. **O mesmo com `restart_to=fastboot`.** Passa se o reset do watchdog cair no fastboot, sem troca de slot.
   É o teste que decide se a volta segura cobre também o reset que o loader não faz.
4. **Travamento com 8 núcleos.** Repetir o `hang_after` com `cpus=8 bootcpu=0` e o watchdog alimentado pelo
   kernel enquanto houver heartbeat. Passa se o travamento virar reinício sozinho, com log preservado.
5. **iOS com 8 núcleos.** Só depois das etapas anteriores, e com o governador térmico, em carga longa.

## Cuidados do desenho

- Alimentar só com progresso, não por carimbo automático: se a alimentação ficar numa thread que sobrevive
  a um travamento da interface, a vigia vira enfeite. O heartbeat atual é o primeiro sinal; outros, como a
  thread de desenho e o `launchd` respondendo, entram depois, se fizerem falta.
- No sono do sistema, o watchdog precisa ser pausado ou ter o prazo estendido, senão acorda o aparelho pelo
  reset. O trabalho de sono já prevê alimentar watchdog e heartbeat durante o sono; as duas frentes se
  falam e a ordem de integração importa.
- A parada por temperatura a 85 °C continua existindo e é anterior ao watchdog: quem esquenta deve sair
  pelo caminho limpo, não pelo reset.
- Enquanto a etapa 3 não passar, toda imagem de teste continua levando `restart_to=fastboot`, como hoje.

## Estado em 2026-12-28 à noite, com a `main` atual

Branch atualizada com a `main` em `591b368`, sem conflito. O que a `main` respondeu desde a abertura:
o XNU mora no `boot_b` e liga do zero, `/var` é persistente, Wi-Fi e Bluetooth passaram no aparelho e o
governador térmico de CPU está na `main`. Nada disso responde as etapas acima: o watchdog continua
desligado com `wdt=0` em todas as imagens, o bit do PMU no 9610 continua por conferir e o sono com
núcleos desligados (`syssleep=1`) continua só compilado, sem teste, o que mantém o cuidado com o prazo
durante o sono em aberto. Os 8 núcleos no iOS continuam não iniciados.

Sequência da próxima sessão no aparelho, um teste por vez, parando na primeira etapa que falhar:
etapa 1, só leitura dos registradores dos dois watchdogs e do PMU, sem escrever nada; se os valores
forem coerentes, etapa 2 na mesma sessão, imagem `hello` pela RAM com `restart_to=fastboot`, hash
registrado e log capturado desde o boot. As etapas 3 a 5 ficam para sessões seguintes, cada uma com
autorização própria.
