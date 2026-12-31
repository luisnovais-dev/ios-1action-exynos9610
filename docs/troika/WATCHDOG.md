# Watchdog de hardware: vigia sem ocupar um núcleo

Investigação aberta em 2026-12-28, a pedido do mantenedor. A etapa 1, só leitura, rodou no troika em
2026-12-30; os testes são um por vez, pela RAM, com hash da imagem e log, e nenhum grava no aparelho.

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
   kernel só enquanto houver progresso de verdade, nunca pelo heartbeat de timer sozinho. Passa se o
   travamento virar reinício sozinho, com log preservado. A entrega tardia do núcleo do loader, como o
   Scion faz no S9 com o boot do kernel em outro núcleo, é trabalho posterior e separado desta prova,
   porque o núcleo de boot não pode ser entregue depois.
5. **iOS com 8 núcleos.** Só depois das etapas anteriores, e com o governador térmico, em carga longa.

## Cuidados do desenho

- Alimentar só com progresso, não por carimbo automático: se a alimentação ficar numa thread que sobrevive
  a um travamento da interface, a vigia vira enfeite. O heartbeat atual sobe a cada 10 segundos por timer
  e não prova interface, `launchd` nem thread de desenho vivos, então ele não alimenta nada sozinho. O
  desenho fechado em 2026-12-30 está na seção da etapa 4 abaixo.
- No sono do sistema, o watchdog precisa ser pausado ou ter o prazo estendido, senão acorda o aparelho pelo
  reset. Desde 2026-12-31 o caminho de sono chama o gancho em volta da suspensão e a pausa é no hardware,
  mas só com o argumento explícito `wdt_sleep_pause=1` e ainda sem teste no aparelho; sem ele,
  `wdt_progress` e sono do sistema não se combinam ([SONO-NUCLEOS.md](SONO-NUCLEOS.md)).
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

## Etapa 1 no aparelho, 2026-12-30

Dois boots `hello` pela RAM, um por vez, com retorno sozinho ao fastboot no slot `b` e nenhuma partição
escrita. O primeiro, imagem de 28.985.344 bytes e SHA-256 `9a90aa12…d595`, teve a captura serial vazia
porque a linha de comando não levou `usb_gadget=5`. O segundo, mesmo tamanho e SHA-256 `ef03e38a…2280`,
levou `usb_gadget=5` e o log USB de 56.801 bytes trouxe só kernel e userland, sem as linhas do shim e do
loader. A leitura veio do ramoops: boot do TWRP pela RAM, imagem `twrp-3.7.0_9-0-troika.img` de
45.541.376 bytes e SHA-256 `64613dd3…60ac`, recuperação aberta e `console-ramoops-0` lido em
`/sys/fs/pstore`, com retorno ao fastboot no slot `b` pelo `adb reboot bootloader`. O log anonimizado é
[logs/2026-12-30-wdt-etapa1-ramoops.log](logs/2026-12-30-wdt-etapa1-ramoops.log).

Valores como encontrados pelo loader, já depois de o shim parar os dois watchdogs na entrada, fato lido
no log:

    watchdog: INFORM2 0, INFORM3 4: not written on this phone; the last reset: RST_STAT 20000000 (a software reset)
    watchdog: PMU DISABLE_WDT ffffffff, MASK_WDT_RESET_REQUEST ffffffff as found
    watchdog: 10050000 as found: WTCON 8000 WTDAT 8000 WTCNT 160db
    watchdog: 10060000 as found: WTCON 8000 WTDAT 8000 WTCNT 8000
    watchdog: wdt=0: not armed (the boot's watchdogs left as they are, their resets masked)

Interpretação, separada do fato: os dois endereços respondem e o PMU chega com todos os bits em 1 nos
dois registradores, ou seja, resets mascarados e desligamento automático pelo PMU ligados para todos os
bits, o que é coerente com o mapa e confirma que armar exige limpar o bit 23 nos dois. O `WTCON 8000`
dos dois é o estado depois de o shim limpar os bits de run e reset, preservando o campo de prescaler.
As linhas do shim como encontradas não estão no `console-ramoops-0`, que começa no loader, então qual
cluster o bootloader deixa armado continua não lido diretamente, e o `WTCNT 160db` do cluster 0, acima
do `WTDAT 8000`, fica registrado sem explicação. A etapa 1 passa na coerência dos valores e não fecha a
pergunta do cluster armado; a etapa 2, em sessão própria e com autorização do mantenedor, continua
armando o cluster 0 pelo mapa de fonte primária, sem trocar de cluster por causa desta leitura. As
etapas 4 e 5 ficam para sessões seguintes, cada uma com autorização própria.

## Etapa 2 no aparelho, 2026-12-30

Um único boot `hello` pela RAM, imagem de 28.985.344 bytes e SHA-256 `747dbb1a…a566`, linha de comando
com `wdt=expire60`, `usb_gadget=5` e `restart_to=fastboot`, hash conferido nos dois lados antes do boot,
aparelho em fastboot no slot `b` antes e depois, nenhuma partição escrita e Android não iniciado. O
aparelho voltou sozinho ao fastboot 64 segundos depois do início do boot, antes do `hello_wait=90` e do
retorno programado de 120 segundos. A leitura do ramoops foi pelo TWRP pela RAM, mesma imagem da etapa 1,
com `console-ramoops-0` de 7.238 bytes lido em `/sys/fs/pstore` e retorno ao fastboot no slot `b` pelo
`adb reboot bootloader`. O log anonimizado é
[logs/2026-12-30-wdt-etapa2-ramoops.log](logs/2026-12-30-wdt-etapa2-ramoops.log). A captura serial USB
desta sessão ficou vazia e não é evidência de nada.

Fatos lidos no log do loader:

    restart_to: PMU +810 fc, +81C 77665500 written now and again before the restart
    watchdog: INFORM2 0, INFORM3 4: not written on this phone; the last reset: RST_STAT 10000
    watchdog: PMU DISABLE_WDT ffffffff, MASK_WDT_RESET_REQUEST ffffffff as found
    watchdog: 10050000 as found: WTCON 8000 WTDAT 8000 WTCNT 16bfc
    watchdog: 10060000 as found: WTCON 8000 WTDAT 8000 WTCNT 8000
    watchdog: armed, 60 s, to expire: nothing here feeds it (WTCON ff39, WTDAT b9f7); DISABLE_WDT ff7fffff, MASK_WDT_RESET_REQUEST ff7fffff; the other's WTCON 0

Interpretação, separada do fato: o cluster 0 foi armado com prazo de 60 segundos, sem nenhuma
alimentação, com o bit 23 limpo nos dois registradores do PMU (`ff7fffff`) e o watchdog do outro cluster
parado. O retorno ao fastboot em 64 segundos, antes de qualquer retorno programado da imagem, é o
vencimento do watchdog resetando o aparelho, e o destino foi o fastboot no mesmo slot `b`, sem troca de
slot, o que também fecha a etapa 3: o motivo que `restart_to=fastboot` escreve antes vale para o reset
que o loader não faz. O log sobreviveu no ramoops. O `RST_STAT 10000` acima é o do reset anterior a esta
execução, lido na entrada; o `RST_STAT` posterior ao vencimento não foi lido, porque isso exigiria outro
boot do loader, e fica para a próxima sessão que subir o port. A etapa 2 passa. As etapas 4 e 5, o
travamento com 8 núcleos e o iOS com 8 núcleos, ficam para sessões seguintes, cada uma com autorização
própria, e a alimentação por progresso continua sendo desenho a fechar antes da etapa 4.

## Desenho da etapa 4, fechado e implementado fora do aparelho em 2026-12-30

Progresso, neste desenho, é a soma de dois sinais reais, e nenhum dos dois é timer: o PID 1 escrevendo
`kern.hakios_wdt_progress` uma vez por segundo enquanto vive, que é o sinal do `hello` da etapa 4, e os
quadros efetivamente apresentados pelo driver de framebuffer, que é o sinal da interface no iOS da
etapa 5. O alimentador do kernel olha a cada 5 segundos e só reescreve `WTCNT` se a soma tiver avançado
desde a última alimentação, então interface travada, PID 1 morto e kernel girando com interrupções
mascaradas param todos a alimentação e o vencimento reseta. A 85 °C ou acima a alimentação para também:
a parada térmica devolve o aparelho pelo caminho limpo primeiro, e o watchdog fica só como reserva se
esse caminho travar dentro do prazo restante. No sono, o gancho `hakios_wdt_progress_pause()` existia sem
chamador nesta etapa; a frente do sono ligou-o em 2026-12-31, com pausa no hardware e argumento explícito,
ainda sem teste no aparelho ([SONO-NUCLEOS.md](SONO-NUCLEOS.md)).

Implementado, padrão seguro desligado e só compilado, sem teste no aparelho: o loader ganhou
`wdt=progressSEGUNDOS`, com as mesmas recusas do `wdt=expire` (fora de 10 a 80 segundos recusa, e no
Motorola sem `restart_to=fastboot` recusa), arma o cluster 0, não alimenta, não pausa nem rearma nada
ele mesmo e passa `wdt_progress=1` ao kernel; o `mkimage.sh` continua forçando `restart_to=fastboot` e
só põe `wdt=0` quando nenhum `wdt=` foi dado. O kernel, com `wdt_progress=1`, confere que o watchdog
está armado (`WTCON` com run e reset, `WTDAT` não zero) antes de aceitar alimentar, e recusa com linha
no log se não estiver. A exceção do `hang_after` é estreita: `bootcpu=0` só é aceito com o alimentador
ativo e o watchdog conferido armado; sem vigia nenhuma, continua recusado. O `hello` escreve o tick a
cada segundo do `hello_wait`, e o framebuffer conta cada quadro apresentado para o mesmo somador.

Decisão que fica para a etapa 5, registrada com recomendação: na tela inicial parada não há quadro novo,
então progresso só de quadros resetaria um aparelho ocioso e saudável. As opções são somar um sinal de
`launchd` respondendo, somar toque e entrada como progresso, ou pausar a alimentação com a tela apagada
e aceitar o prazo máximo de cerca de 82 segundos como janela de vigia no ocioso. A recomendação é a
primeira combinada com a terceira, porque `launchd` morto com a tela apagada é exatamente o travamento
que a vigia existe para pegar, e ela exige um sinal do userland do iOS que hoje não existe; por isso a
etapa 5 não está implementada nesta fatia.

Fila curta da sessão da etapa 4, um teste por vez e parando na primeira falha, com a trava do aparelho e
hash e log registrados:

1. **Pré-voo.** Imagem `hello` pela RAM com `wdt=progress60`, `cpus=8 bootcpu=0`, `hang_after=45`,
   `hello_wait=90`, `usb_gadget=5` e `restart_to=fastboot` conferidos na linha de comando dentro da
   imagem, hash igual nos dois lados, aparelho em fastboot e slot conferido. Para se qualquer argumento
   faltar ou o hash divergir.
2. **Boot e alimentação.** Um único `fastboot boot` pela RAM. Evidência esperada: linha do loader
   armando em 60 segundos para o kernel alimentar só com progresso, linha do kernel aceitando alimentar,
   os 8 núcleos de pé e o `hello` tickando, sem reset antes do `hang_after`. Para se resetar antes dos
   45 segundos, porque isso é alimentação falhando, não travamento provado.
3. **Travamento e retorno.** Aos 45 segundos o `hang_after` mascara interrupções em todos os núcleos e
   o progresso para; passa se o aparelho voltar sozinho ao fastboot dentro do prazo restante do
   watchdog, no mesmo slot, sem power. Se não voltar no dobro do prazo, encerrar pelo power e registrar
   que não resetou, sem repetir na mesma sessão.
4. **Log.** Leitura do ramoops pelo TWRP pela RAM, como nas etapas 1 e 2, conferindo a linha do
   `hang_after`, as linhas do watchdog e o `RST_STAT` da execução seguinte quando houver, com retorno
   ao fastboot e slot conferido. Para se o log não trouxer a linha do travamento.

## Etapa 4 no aparelho, 2026-12-30/31

Um único boot `hello` pela RAM, imagem `xnu-troika-wdt-etapa4-20261230.img` de 27.971.584 bytes e
SHA-256 `2bfe8da7…f68d`, linha de comando com `wdt=progress60`, `cpus=8 bootcpu=0`, `hang_after=45`,
`hello_wait=90`, `usb_gadget=5`, `restart_to=fastboot` e `loader_return_after=180` conferidos dentro da
imagem, hash igual no desktop e no MacBook antes do boot, trava do aparelho adquirida pela frente
watchdog, aparelho em fastboot no slot `b` antes e depois, nenhuma partição escrita e Android não
iniciado. O log anonimizado, com tempos da sessão, ramoops do loader e serial parcial do kernel, é
[logs/2026-12-30-wdt-etapa4.log](logs/2026-12-30-wdt-etapa4.log). A leitura do ramoops foi pelo TWRP
pela RAM, mesma imagem das etapas 1 e 2, com retorno ao fastboot no slot `b` pelo
`adb reboot bootloader` e trava liberada logo em seguida.

Fatos lidos nos logs e nos tempos da sessão:

    watchdog: armed, 60 s, fed by the kernel only on real progress: nothing here feeds it (WTCON ff39, WTDAT b9f7); DISABLE_WDT ff7fffff, MASK_WDT_RESET_REQUEST ff7fffff; the other's WTCON 0
    cores for the kernel, in the order it takes them: 0 1 2 3 100 101 102 103
    cmdline: ... wdt_progress=1 ... cpus=8 bootcpu=0 ... wdt=progress60 ... hang_after=45 ...
    wdt_progress: feeding the cluster 0 watchdog only while progress advances
    Hello from user space on Darwin!

O boot começou às 00:10:59 e o aparelho voltou sozinho ao fastboot às 00:12:47, 109 segundos depois,
no mesmo slot `b`, sem power e antes do retorno programado de 180 segundos. A captura serial USB trouxe
só o começo do boot do kernel, 12.234 bytes, sem a linha do `hang_after`; o `RST_STAT` posterior ao
vencimento também não foi lido, porque isso exigiria outro boot do loader.

Interpretação, separada do fato: o aparelho seguir vivo além dos 60 segundos iniciais do prazo, com o
`hello` tickando, prova a alimentação por progresso, porque sem ela o vencimento teria resetado por
volta dos 64 segundos, como na etapa 2. O retorno aos 109 segundos é compatível com o travamento do
`hang_after` aos 45 segundos parando o progresso e o prazo de 60 segundos vencendo a partir da última
alimentação, com os 8 núcleos no kernel e o núcleo de boot em 0, sem loader residente vigiando. A
etapa 4 passa. Fica não lido diretamente o instante do travamento, pela captura serial parcial, e o
`RST_STAT` do vencimento. A etapa 5, iOS com 8 núcleos, continua sessão própria, com a decisão do
progresso no ocioso registrada acima e o governador térmico em carga longa.

## Etapa 5 fora do aparelho, 2026-12-31: launchd respondendo e tela apagada

Decisão do mantenedor em 2026-12-31: o progresso no ocioso do iOS com 8 núcleos soma um sinal de
`launchd` respondendo com pausa com a tela apagada, a recomendação registrada na etapa 4. O inventário
no código achou as duas peças sem inventar capacidade. Jobs nossos do launchd já existem e rodam no
iOS, como o `com.hakios.thermald`, com programa em `/redwood/bin/` e plist em `root/LaunchDaemons/` do
ramdisk, que é para onde `/System/Library/LaunchDaemons` aponta. E a tela como o iOS pediu já é
conhecida pelo kernel em `hakios_panel_is_on()` (`drivers/gpu/hakios.backlight.cpp`, o estado que o
seletor 12 do `IOMobileFramebuffer` grava, o mesmo que o governador de CPU usa para o sono de tela),
sem depender de driver de painel registrado no troika.

O sinal de `launchd` respondendo é um job periódico novo, `com.hakios.wdt`, com `StartInterval` de
10 segundos e programa `wdttick` (`core/userland/src/wdttick.c`) que escreve
`kern.hakios_wdt_progress` uma vez e sai na hora. Cada tick é o próprio launchd agendando trabalho de
novo; um daemon que ficasse vivo, como o thermald, continuaria tickando depois de o launchd morrer e
não provaria nada sobre ele. Sem `wdt_progress`, o tick é um contador inofensivo, então o job pode
estar sempre instalado e o padrão continua seguro desligado.

O alimentador do kernel separa ticks de quadros e conhece a tela. Com a tela acesa, tick ou quadro
apresentado alimenta, então a tela inicial ociosa é alimentada só pelo launchd e não reseta um
aparelho saudável. Com a tela apagada, os quadros param de contar, a pausa registrada no log como
`frames paused, only the launchd tick feeds`, e só o tick do launchd alimenta: launchd morto com a
tela apagada para a alimentação e o vencimento de 60 segundos reseta, que é o travamento que a vigia
existe para pegar. Interface travada com o launchd vivo continua alimentada pelo tick e não é pega
por esta vigia, e isso fica dito sem fingir o contrário. A parada térmica a 85 °C segue como na etapa 4.
O gancho de sono foi ligado pela frente do sono em 2026-12-31, com `wdt_sleep_pause=1` e pausa no
hardware, só compilado: sono e `wdt_progress` só se combinam com esse argumento e depois do teste dele
no aparelho ([SONO-NUCLEOS.md](SONO-NUCLEOS.md)).

Imagem pronta fora do aparelho em 2026-12-31, no desktop e sem cópia para o MacBook:
`xnu-troika-wdt-etapa5-20261231.img`, 52.150.272 bytes, SHA-256 `4c170c66…3e5e`, gerada da receita
completa atual com kernel de 15.653.400 bytes e ramdisk novo de 24.195.072 bytes, SHA-256
`7130b3f4…11d`, feito da árvore atual do ramdisk mais `bin/wdttick`, de 65.824 bytes, e
`LaunchDaemons/com.hakios.wdt.plist`. A prova dentro da imagem pronta: o ramdisk extraído dela tem o
mesmo hash do ramdisk gerado, e as cadeias `com.hakios.wdt` e `wdttick` estão nele. Linha de comando
conferida dentro da imagem, com `wdt=progress60`, `cpus=8 bootcpu=0`, governador térmico
(`troika_cpu=4 troika_pm_write=1 troika_cpu_big=1898 troika_cpu_lit=1638`), `mali_gov=1`, `fps_log`,
`touch_lat=1`, `cpuload=1000`, `s2mu106=1`, `usb_gadget=5`, `restart_to=fastboot` e os demais
argumentos da receita completa, retorno programado em 1800 segundos. Nada disso foi visto no aparelho
ainda: é imagem montada e conferida no computador.

Fila da sessão da etapa 5 sem o mantenedor, um teste por vez, parando na primeira falha, com a trava
do aparelho, hash e log registrados, e sem prender o aparelho esperando análise. É a sessão que não
depende de gestos, na ordem do aparelho definida em 2026-12-31, Metal, modem e watchdog em terceiro:

1. **Pré-voo.** Espaço do MacBook conferido antes da cópia, imagem acima copiada em arquivo novo com
   hash igual nos dois lados, aparelho em fastboot e slot conferido, captura do log de pé. Para se o
   hash divergir ou faltar espaço, sem apagar nada de outra frente.
2. **Boot e ocioso de tela acesa.** Um único `fastboot boot` pela RAM até a tela inicial, e deixar o
   aparelho ocioso com a tela acesa por mais de 120 segundos, o dobro do prazo. Evidência esperada:
   linha do loader armando em 60 segundos para o kernel alimentar só com progresso, linha do kernel
   aceitando alimentar, os 8 núcleos de pé, ticks do job `com.hakios.wdt` no log e nenhum reset.
   Para se resetar no ocioso, porque isso é o sinal do launchd não chegando.
3. **Tela apagada.** Apagar a tela pelo botão e esperar mais de 120 segundos. Evidência esperada:
   linha `wdt_progress: screen off, frames paused, only the launchd tick feeds`, nenhum reset e, ao
   acordar, a linha de tela acesa e a interface respondendo. Para se resetar com a tela apagada ou
   se a linha de tela apagada não aparecer, porque aí o estado da tela não chegou ao alimentador.
4. **Retorno e trava liberada.** Retorno ao fastboot pelo mecanismo da imagem, slot conferido, trava
   liberada logo em seguida e análise off-line do log recolhido, com os ticks e as transições de tela
   separados por fato e interpretação.

A carga longa fica fora dessa sessão, porque depende de gestos: roteiro repetido por 20 minutos sem
cabo, como no protocolo de uso sustentado do [CPU.md](CPU.md), com temperatura e consumo no mesmo log
e o analisador `core/tools/cpu-sustained.py` ao fim, continua sessão própria com o mantenedor, primeiro
no teto de 1898/1638 e só se passar no de 2314/1950. Para se passar de 83 °C de forma sustentada, se
o teto cair aos clocks do boot e não voltar, ou se algum processo do sistema cair.

## Etapa 5 no aparelho, 2026-12-31

Sessão sem o mantenedor, na ordem do aparelho do dia, Metal, modem e watchdog em terceiro, com a
trava adquirida às 12:20:00 e liberada às 12:29:45, depois do retorno ao fastboot no slot `b`. Um
único `fastboot boot` pela RAM da imagem pronta acima, hash igual no desktop e no MacBook, espaço
livre conferido antes da cópia e nenhuma imagem de outra frente apagada, nenhuma partição escrita e
Android não iniciado. O log anonimizado, com tempos da sessão e as linhas do watchdog, do job e do
retorno, é [logs/2026-12-31-wdt-etapa5.log](logs/2026-12-31-wdt-etapa5.log); o bruto da serial,
2.312.167 bytes, ficou fora do git com o hash registrado no log.

Fatos lidos nos tempos da sessão e na serial: o boot começou às 12:20:47 e a linha do alimentador
apareceu em 6 segundos; o iOS subiu com `hw.ncpu 8` e `hw.activecpu 8`; o ocioso de tela acesa durou
302 segundos do boot sem reset; o `button lock` pela console USB apagou a tela e a linha
`wdt_progress: screen off, frames paused, only the launchd tick feeds` apareceu 2 segundos depois; a
tela ficou apagada 171 segundos sem reset; o segundo `button lock` acendeu, com a linha de tela acesa
3 segundos depois; o `return` pela console devolveu o aparelho ao fastboot no mesmo slot `b` às
12:29:02. O job `com.hakios.wdt` spawnou o `wdttick` 44 vezes no log, a primeira especulativa e as
demais por intervalo de 10 segundos, do boot até 12:28:48, inclusive com a tela apagada. O governador
registrou 118 períodos, pico de 70 °C e teto sem queda, e não houve panic nem respring. A linha de
tela apagada também apareceu uma vez no boot, quando o iOS apagou e acendeu a tela sozinho, com a
linha de tela acesa em seguida. A leitura do sysctl pela console foi recusada com `EPERM`, porque o
sysctl não é marcado `CTLFLAG_KERN`; quem escreve é o userland, como desenhado.

Interpretação, separada do fato: sobreviver ao ocioso de tela acesa por 302 segundos e à tela apagada
por 171 segundos, os dois bem além do prazo de 60 segundos e do dobro dele, com os ticks do launchd
chegando a cada 10 segundos e os quadros pausados com a tela apagada, prova no iOS real o desenho da
etapa 5: tela inicial ociosa alimentada pelo launchd sem resetar aparelho saudável, e tela apagada
alimentada só pelo tick, que é o que faz launchd morto com a tela apagada parar a alimentação e
resetar. Os 8 núcleos no iOS, com o núcleo de boot em 0 e sem loader residente vigiando, estão
provados junto. A etapa 5 passa na sessão sem o mantenedor. Continua não provado o que esta sessão
não exercitou: launchd morto de verdade resetando, interface travada com launchd vivo, que por desenho
não é pega, a parada de alimentação a 85 °C, o sono combinado com `wdt_progress` e a carga longa de
20 minutos, que desde 2026-12-31 não depende mais de gestos: ela é o programa `cpustress` no ramdisk,
em padrão conhecido e com parada segura por temperatura, na fila própria do [CPU.md](CPU.md).
