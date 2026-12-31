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

O loader já sabe armar e alimentar o watchdog Exynos do Galaxy S9, contando o oscilador de 26 MHz, com
`WTCON`, `WTDAT`, `WTCNT` e `WTCLRINT` nos deslocamentos `+0x0`, `+0x4`, `+0x8` e `+0xC`. No troika ele
está desligado: as imagens passam `wdt=0` e o shim para os dois watchdogs logo na entrada.

Em 2026-12-30, a leitura de outros ports e do kernel Android do próprio Exynos 9610 mostrou que o
pareamento herdado do Exynos 9810 está trocado no 9610, porque o bit segue o compatible da variante, e
não o endereço nem o índice do cluster. Conferido em fonte primária do 9610, ainda não visto no troika
([REFERENCIAS.md](REFERENCIAS.md#watchdog-de-hardware-e-8º-núcleo-2026-12-30)):

| Watchdog | Endereço | Compatible | SPI | Bit no PMU | Papel no Android |
|---|---|---|---|---|---|
| Cluster 0, A53 | `0x10050000` | `samsung,exynos7-wdt` | 232 | 23 | o registrado, o que reseta |
| Cluster 1, A73 | `0x10060000` | `samsung,exynos8-wdt` | 233 | 24 | multistage, só interrupção de aviso |

O PMU fica em `0x11860000`, com `RST_STAT` em `+0x404`, `DISABLE_WDT` em `+0x408` e
`MASK_WDT_RESET_REQUEST` em `+0x40C`. Bit em 1 na máscara significa reset mascarado, e bit em 1 em
`DISABLE_WDT` significa que o PMU desliga o watchdog sozinho, então armar é limpar o bit nos dois. O
loader hoje arma o cluster 1 em `0x10060000` com o bit 23, que no 9610 pertence ao cluster 0, então a
etapa 2 deve armar o cluster 0 em `0x10050000` com o bit 23, que é a escolha do Android do 9610, e não
trocar de cluster sem entender uma falha. Com prescaler 255 e divisor 128 sobre 26 MHz, o prazo máximo
fica em torno de 82 segundos, então vigia maior que isso exige realimentação periódica por progresso.

Fica uma divergência para a etapa 1 resolver: a sonda viu o watchdog do cluster 1 chegar armado do
bootloader ([SONDA.md](SONDA.md)), mas as fontes do 9610 armam o cluster 0. A leitura dos dois `WTCON`
como encontrados, antes de qualquer escrita, decide qual dos dois o bootloader do troika deixa armado.
Nos logs guardados, o loader já imprime `DISABLE_WDT` e `MASK_WDT_RESET_REQUEST` como encontrados mesmo
com `wdt=0`, ambos `ffffffff`, mas `WTDAT` e `WTCNT` dos dois watchdogs ainda não foram lidos.

Não se sabe, portanto:

- qual watchdog o bootloader do troika deixa armado, e se o `DISABLE_WDT` precisa ser limpo pelo loader;
- se o vencimento reinicia o aparelho, para onde ele cai e se troca de slot;
- se o log no ramoops sobrevive a esse reset;
- se o motivo de reinício que `restart_to=fastboot` escreve no começo vale para um reset que o loader não
  fez, ou se o PMU é apagado no caminho. No Galaxy S9 do Scion, visto no aparelho deles, o reset pelo
  watchdog apagou o motivo e caiu no BOOT, enquanto o reset por software o preservou.

## Etapas, um teste por vez

1. **Só leitura.** Ler `WTCON`, `WTDAT` e `WTCNT` dos dois watchdogs e `RST_STAT`, `DISABLE_WDT` e
   `MASK_WDT_RESET_REQUEST` do PMU, sem escrever nada, e registrar os valores como encontrados. Passa se
   os valores forem coerentes com o mapa acima e disserem qual cluster chega armado. Se não forem, para
   aqui e revê-se o mapa antes de qualquer escrita.
2. **Armar e deixar vencer.** Numa imagem `hello` pela RAM, com `restart_to=fastboot`, armar o cluster 0
   em `0x10050000` com o bit 23 limpo nos dois registradores do PMU, prazo longo e nenhuma alimentação, de
   propósito. Passa se o aparelho reiniciar sozinho no prazo, com o destino do reinício, o estado do slot,
   o `RST_STAT` da execução seguinte e o log no ramoops anotados. Ficar com o power à mão: se não
   reiniciar no dobro do prazo, encerrar pelo power e registrar que o vencimento não resetou, sem tentar
   o cluster 1 na mesma sessão.
3. **Destino do reset.** A etapa 2 já leva `restart_to=fastboot`, então ela também decide se a volta
   segura cobre o reset que o loader não faz: passa se cair no fastboot, sem troca de slot.
4. **Travamento com 8 núcleos.** Repetir o `hang_after` com `cpus=8 bootcpu=0` e o watchdog alimentado pelo
   kernel enquanto houver heartbeat. Passa se o travamento virar reinício sozinho, com log preservado. A
   entrega tardia do núcleo do loader, como o Scion faz no S9 com o boot do kernel em outro núcleo, é
   trabalho posterior e separado desta prova, porque o núcleo de boot não pode ser entregue depois.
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

## Estado em 2026-12-30, com a `main` atual

Branch atualizada com a `main` em `8d19514`, sem conflito. O watchdog continua desligado com `wdt=0` por
padrão, e os modos das etapas 1 e 2 estão implementados e só compilam, sem teste no aparelho: o shim
imprime `WTCON`, `WTDAT` e `WTCNT` dos dois clusters como encontrados, antes de parar o que chega
armado; com `wdt=0` o loader também lê os dois clusters e o PMU sem escrever nada; `wdt=expire60` arma
o cluster 0 por 60 segundos sem nenhuma alimentação, recusando prazo fora de 10 a 80 segundos e, no
Motorola, a ausência de `restart_to=fastboot`; e o `mkimage.sh` acrescenta `restart_to=fastboot` quando
ausente, recusa outro destino e só põe `wdt=0` quando nenhum `wdt=` foi dado. A etapa 4 continua
precisando do desenho de alimentação por progresso e da exceção estreita do `hang_after`. O bit do PMU no 9610
deixou de ser herança não conferida e virou fato de fonte primária aguardando a etapa 1, mas o reset, o
destino, o slot e o ramoops continuam não vistos no troika. O sono com núcleos desligados (`syssleep=1`)
continua só compilado, sem teste, o que mantém o cuidado com o prazo durante o sono em aberto. Os 8
núcleos no iOS continuam não iniciados.

Sequência da próxima sessão no aparelho, um teste por vez, parando na primeira etapa que falhar, e só
quando o mantenedor disser que o aparelho está livre: etapa 1, só leitura dos registradores dos dois
watchdogs e do PMU, sem escrever nada; se os valores forem coerentes, etapa 2 em sessão própria, imagem
`hello` pela RAM com `restart_to=fastboot`, hash registrado e log capturado desde o boot. As etapas 4 e
5 ficam para sessões seguintes, cada uma com autorização própria.
