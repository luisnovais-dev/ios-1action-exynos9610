# CPU no troika: clocks, núcleos, escalonador

Estado em 2026-12-28: **o `troika_cpu` rodou no aparelho** (resultados abaixo). Nada disso é padrão: sem o argumento,
os clocks continuam os do bootloader. A tabela "Como está hoje" é a situação sem ele.

## Como está hoje

| Item | Situação | Fonte |
|---|---|---|
| Clock dos A53 | 1053 MHz a 762,5 mV; a tabela do chip vai a 2054 | visto, [ENERGIA-RESULTADOS.md](ENERGIA-RESULTADOS.md), [TABELA-DVFS.md](TABELA-DVFS.md) |
| Clock dos A73 | 1456 MHz a 781,25 mV; a tabela vai a 2704 | idem |
| Quem muda o clock | ninguém: fica o do bootloader. `GET` do `fvp` devolve 0 kHz | visto, [FVP.md](FVP.md) |
| Núcleos | 7 de 8 (`cpus=7 bootcpu=4`): o núcleo 0 fica com o loader, que vigia travamentos | [SMP.md](SMP.md) |
| 8 núcleos | partiram com `hello`; iOS com 8 não iniciado; sem vigia | [SMP.md](SMP.md) |
| Entrada dos A53 | 28 s depois do kernel (`small_cores_after=`) | código; no log do iOS a entrada não aparece |
| Escalonador | cada A53 é "secundário" de um A73: recebe thread quando os rápidos estão ocupados, e ela volta à fila a cada reescalonamento | código (`ml_pair_slow_processors`), linhas `is a slower core` nos logs |
| Thread que desenha | roda nos dois tipos de núcleo (`on cpus 0x7f`); até cerca de 49 ms de CPU por quadro em cena pesada | visto, log `ios-dvfs455` da sessão da GPU |
| Gargalo da fluidez | CPU: o tempo de GPU caiu de 32 para 13 ms e os quadros/s quase não mudaram | visto, GPU-RESULTADOS.md (branch da GPU) |
| Ociosidade | só `wfi`; nenhum núcleo ou cluster é desligado (com a sessão de energia) | código |
| Temperatura | nada reduz o clock; devolve ao loader a 85 °C (nunca visto) | [TEMPERATURA.md](TEMPERATURA.md) |

Na numeração do kernel com 7 núcleos, `cpu0` a `cpu3` são os A73 e `cpu4` a `cpu6` os A53.

## `troika_cpu`

Código: `core/drivers/core/hakios.troika_cpu.c`.

| Argumento | Efeito |
|---|---|
| nada | nada |
| `troika_cpu=1` | **só mede**. A cada 5 s (`troika_cpu_ms=`): MHz de cada núcleo, medido nele (cadeia de somas, uma por ciclo), uso, as duas PLLs e o sensor mais quente |
| `troika_cpu=2 troika_pm_write=1` | também sobe os clusters: A73 a `troika_cpu_big=` (1768, padrão, ou 1898) e A53 a `troika_cpu_lit=` (1456, padrão, ou 1326) |
| `troika_cpu=3 troika_pm_write=1` | **escalada até o máximo**, descrita abaixo |
| `troika_cpu_sleep=1` (com `troika_cpu=2`) | **tela apagada**: A73 a 728 e A53 a 403 MHz |
| `troika_cpu_temp=` | a partir deste valor (75; no máximo 80) os dois voltam ao clock do boot; sobem de novo 8 °C abaixo, no mínimo 10 s depois |

Método: o do `cpu9610=` do A50 (mesmo SoC e PMIC), porque o `SET` pelo ACPM não muda nada sem o preparo do Linux. Primeiro
a tensão (a da fvmap para o clock, mais 12,5 mV, escrita no BUCK2/BUCK3 pelo ACPM e lida de volta), depois a PLL na
CMU. Para descer, o contrário. Sem temperatura lida, fica o clock do boot.

| Cluster | Clock | Tensão pedida | Aumento |
|---|---|---|---|
| A73 | 1768 MHz | 918,75 mV | +21 % |
| A73 | 1898 MHz | 962,5 mV | +30 % |
| A53 | 1456 MHz | 918,75 mV | +38 % |

A troca da PLL usa P=3 (o do bootloader) e precisa de `PLL_CON2 = 0x30000003` enquanto trava, como a da GPU: com o
`0x10000001` do boot a PLL nunca indica "estável" (visto, duas tentativas; o driver voltou sozinho ao boot).
`troika_cpu_step=N` escolhe o par de clocks do degrau N da escalada (2: 1898/1638; 5: 2314/1950).

## Escalada (`troika_cpu=3`)

Como o `mali_climb` da GPU. Um processo de cálculo por núcleo, que confere o próprio resultado, primeiro nos clocks
do boot e depois a cada `troika_cpu_step_s=` (30) segundos um degrau: A73/A53 em 1768/1456, 1898/1638, 2080/1742,
2184/1846, 2314/1950, 2496/2054, 2600/2054 e 2704/2054 MHz. Cada degrau registra o clock medido, o trabalho feito em
relação ao do boot e a temperatura. Resultado errado, tensão ou PLL que não pega, ou `troika_cpu_temp=` (no máximo
80): volta aos clocks do boot e termina. Se travar, a última linha `troika_cpu: climb:` diz o degrau.

No topo a tensão é a da tabela do chip (A73 1181,25 mV, A53 1293,75 mV), sem folga, porque o bloqueio de escritas não
passa do maior valor da tabela. O divisor do barramento de cada cluster sobe o bastante para ele não passar de
950 MHz; os valores do fabricante para isso não foram conferidos. São clocks acima dos que o Android costuma usar
neste SoC (conhecimento geral, não conferido neste aparelho).

Passar na escalada não basta para o uso diário: o clock ainda é fixo. Falta o clock por carga e a redução por
temperatura em degraus.

## Clock baixo com a tela apagada (`troika_cpu_sleep=1`)

A cada 100 ms o driver pergunta `hakios_panel_is_on()` (branch da sessão de sono, [SONO.md](SONO.md)). Com a tela
apagada os dois clusters vão a A73 728 e A53 403 MHz, os degraus baixos da tabela do chip; ao acender, voltam. **Só a
frequência muda**: a tensão fica a do boot, sem escrita no PMIC. Assim não há tensão abaixo da de fábrica, e um reinício
com a tela apagada não a herda. Baixar a tensão economizaria mais e fica para depois de medir.
`troika_cpu_big=0 troika_cpu_lit=0` mantém o clock do boot com a tela acesa. Quanto isso poupa de bateria não foi medido.

## Resultados no aparelho (2026-12-28)

Uma execução cada, só `fastboot boot`. MHz medido no próprio núcleo. Os logs filtrados (só as linhas `troika_cpu`,
`fps: cpu` e da temperatura) estão em [logs/](logs/), `2026-12-28-cpu-*`.

**Clock de hoje** ([medir](logs/2026-12-28-cpu-medir.log)): A73 1454 MHz, A53 1052 MHz, nos 7 núcleos.

**Carga total, 7 núcleos a 100%** ([carga](logs/2026-12-28-cpu-carga.log), [escalada](logs/2026-12-28-cpu-escalada7.log)),
30 s por degrau, resultado dos cálculos conferido:

| A73 / A53 | Trabalho (A73 / A53, sobre o boot) | Sensor mais quente | Resultado |
|---|---|---|---|
| 1768 / 1456 | 119% / 134% | 63 °C (67 °C em cerca de 75 s no teste de carga) | passou |
| 1898 / 1638 | 122% / 144% | 68 °C | passou |
| 2080 / 1742 | | 80 °C em 26 s | parado pelo limite, sem erro |

**Carga em 2 núcleos** (um A73 e um A53, `troika_cpu_cores=0x11`, [log](logs/2026-12-28-cpu-escalada2.log)):

| A73 / A53 | Trabalho | Sensor | Resultado |
|---|---|---|---|
| 1768 / 1456 | 121% / 138% | 49 °C | passou |
| 1898 / 1638 | 130% / 155% | 51 °C | passou |
| 2080 / 1742 | 142% / 165% | 54 °C | passou |
| 2184 / 1846 | 149% / 175% | 57 °C | passou |
| 2314 / 1950 | 158% / 185% | 62 °C | passou |
| 2496 / 2054 | 171% / 195% | 66 °C | passou |
| 2600 / 2054 | 178% / 195% | 71 °C | passou |
| 2704 / 2054 | | | **travou na troca** (corrupção de memória), reiniciou sozinho |

**iOS** (GPU com `mali_gov=1` até 338 MHz, o mesmo roteiro de toques pela USB; só segundos com movimento):

| A73 / A53 | CPU por quadro, thread de desenho (mediana) | Quadros desenhados/s (mediana) | Sensor mais quente | Log |
|---|---|---|---|---|
| 1456 / 1053 (hoje) | 27,9 ms | 20 | 58 °C | [log](logs/2026-12-28-cpu-ios-hoje.log) |
| 1898 / 1638 | 22,2 ms (-20%) | 20 | 71 °C | [log](logs/2026-12-28-cpu-ios-1898.log) |
| 2314 / 1950 | 22,8 ms | 22 | **88 °C**, voltou ao boot várias vezes | [log](logs/2026-12-28-cpu-ios-2314.log) |

As cenas não são idênticas entre boots (segundos com movimento: 133, 167, 128), então os números são indicativos.
Os quadros por segundo quase não mudaram: por que, não se sabe. Ninguém olhou a tela nestes testes.

**Tela apagada** (`troika_cpu_sleep=1`, `button lock` pela USB, [log](logs/2026-12-28-cpu-ios-sono.log)): os clusters
foram a 403 e 728 MHz medidos e voltaram a 1053 e 1456, duas vezes apagando e uma acendendo (a execução terminou com a
segunda). Com a tela apagada os núcleos ainda apareceram muito ocupados (38 a 100%): o motivo não se sabe, e a economia
de bateria não foi medida.

## Para o uso diário

| Clock | Situação |
|---|---|
| 1898 / 1638 | melhor candidato: passou com carga total por 30 s e no iOS, até 71 °C |
| 2080 a 2314 | só rajadas: esquenta demais com carga total, e no iOS a 2314 chegou a 88 °C |
| 2496 a 2600 | passou só com 2 núcleos por 30 s, sem folga de tensão |
| 2704 | não funciona |

**Problema de segurança visto:** a 2314 MHz o sensor passou dos 85 °C do `tmu_stop`, porque a temperatura é lida a cada
2 s (`tmu_poll=`) e a parada exige 3 leituras seguidas. Não usar acima de 1898 sem `tmu_poll=500` e redução em degraus.

Não provado: uso longo, jogo, consumo de bateria, aparelho na capa ou carregando.

## Clock por carga (`troika_cpu=4 troika_pm_write=1`)

A cada 100 ms cada cluster segue a carga do seu núcleo mais ocupado (sobe na hora; desce um degrau após meio segundo
de folga), sob um teto que segue o sensor mais quente: um degrau a menos a cada 300 ms a partir de 75 °C
(`troika_cpu_temp=`), no máximo 1898/1638 a partir de 80 e os clocks do boot a partir de 83. O `tmu_poll` passa a 100 ms
e a parada a 85 °C exige pelo menos 1,5 s de leituras. `troika_cpu_sleep=1` vale aqui também. Teto padrão: **2314/1950**
(`troika_cpu_big=`, `troika_cpu_lit=`).

A fvmap dá a mesma tensão (1181,25 mV) a 2314, 2496, 2600 e 2704 MHz: acima de 2314 o clock sobe sem a tensão subir.

| Teste | Teto | Resultado |
|---|---|---|
| Estresse, 7 núcleos a 100% por cerca de 7 min ([log](logs/2026-12-28-cpu-gov-estresse.log)) | 2600/2054 | sem erro; pico de 80 °C no início, depois 67 a 75 °C alternando entre 1456 e 1768 MHz |
| iOS ([log](logs/2026-12-28-cpu-gov-ios-2600-queda1.log)) | 2600/2054 | **o `launchd` morreu (SIGBUS)** 3 s após ligar; o aparelho reiniciou sozinho |
| iOS, mesma imagem ([log](logs/2026-12-28-cpu-gov-ios-2600-queda2.log)) | 2600/2054 | a mesma queda após cerca de 4 min, com os A73 quase sempre em 2496 e 2600 |
| iOS ([log](logs/2026-12-28-cpu-gov-ios-2314.log)) | 2314/1950, 300 µs para a tensão | sem queda; CPU por quadro 19,6 ms (hoje 27,9: -30%), 18 quadros/s, pico de 81 °C |

Uma execução de cada, de poucos minutos. No iOS os A53 quase não saíram de 1053 MHz: a carga fica nos A73. A escalada
com 2 núcleos passou em 2600 porque só fazia contas inteiras; não vale como prova para o sistema. Não se sabe se a
queda é só do clock acima de 2314 (a imagem que passou também mudou o tempo de espera da tensão).

## O que falta

- Uso longo do clock por carga (só minutos até aqui) e torná-lo padrão.
- Medir bateria e temperatura em uso longo a 1898 / 1638.
- Saber por que os quadros por segundo não sobem com a CPU mais rápida e por que há carga com a tela apagada.
- 8º núcleo; prender a thread de desenho aos A73.

## Protocolo de uso sustentado (2026-12-30, ainda não rodado)

Para provar clock sustentado, e não só minutos, a execução é uma só por teto, pela RAM, com
`restart_to=fastboot`, `troika_cpu=4 troika_pm_write=1`, `mali_gov=1`, `fps_log`, `touch_lat=1`,
`cpuload=1000` e `s2mu106=1`, sem cabo, porque com cabo a corrente da bateria não é o consumo do
aparelho. Primeiro o teto de 1898/1638 MHz, o candidato de uso diário, e só se ele passar o de
2314/1950 MHz. O roteiro era 20 minutos de gestos repetidos nas mesmas telas, humanamente
irreproduzível igual duas vezes; desde 2026-12-31 a carga é o programa `cpustress` no ramdisk, em
padrão conhecido e sem gestos, descrito na seção do estresse abaixo, com o hash da imagem e o log
capturado desde o boot, e um teste por vez, parando na primeira falha.

Passa se o sensor mais quente não ficar acima de 83 °C de forma sustentada, se o teto térmico não
cair aos clocks do boot e deixar de voltar, e se nenhum processo do sistema cair. A parada térmica a
85 °C continua anterior a qualquer reset. O log é lido depois por `core/tools/cpu-sustained.py`, que
soma governador, temperatura, thread de desenho, GPU e bateria do mesmo arquivo e diz o que falta
quando uma dessas linhas não está lá, e por `core/tools/frames.py`, que separa onde o tempo dos
quadros lentos foi entre desenho, GPU, espera antes do desenho e cópia. Relido por essa ferramenta,
o log de 2026-12-28 com teto de 2314/1950 MHz tem 62 períodos do governador, pico de 81 °C, teto
mínimo no nível 2, A73 a 2314 MHz em 43% do tempo contado e thread de desenho com 20,5 ms de CPU por
quadro em média, mas nenhuma leitura de bateria, então o consumo daquela execução não foi medido.

## Onde vão os cerca de 31 ms: cena repetível e leitura junta (2026-12-31, fora do aparelho)

A thread de desenho gastando cerca de 31 ms de processador por quadro, com a GPU entregando o quadro
em cerca de 13 ms a 1053 MHz e 20 a 24 quadros por segundo, foi vista no aparelho
([GPU-RESULTADOS.md](GPU-RESULTADOS.md)). As peças para repartir esses 31 ms já existiam, em linhas e
ferramentas separadas: o `fps_log` dá o tempo de processador da thread de desenho e o da GPU por
segundo, o resumo `hakios-gl: after N frames` do `eagl.c` dá as fases do servidor de janelas
(texturas das IOSurfaces, entregar os comandos, esperar o desenho, copiar para fora), o `glprof`
amostra a pilha da thread enquanto ela está num processador, e o `touch_lat=1` separa desenho, GPU,
espera antes do desenho e cópia quadro a quadro. Faltava juntar isso com a temperatura e o consumo
do mesmo log, e uma cena que se repita igual entre execuções, porque as cenas anteriores não eram
idênticas entre boots e os números eram só indicativos.

`core/tools/draw-breakdown.py` faz a leitura junta de um log e diz o que falta em vez de inventar:
thread de desenho e GPU por quadro, as fases do servidor de janelas diferidas entre resumos
consecutivos (o resumo é média acumulada desde o boot, então a janela entre dois resumos é a cena, e
não o boot), as pilhas mais frequentes do `glprof` como fração do tempo de processador, os estágios
do `touch_lat=1`, e ao lado o governador, o sensor mais quente e a bateria com o consumo quando
está sem cabo. O que as fases não somam sai como "o resto", que são as chamadas de desenho e o não
cronometrado, nunca escondido. Relido por ela, o log de 2026-12-28 com teto de 2314/1950 MHz dá os
mesmos números já registrados: 62 períodos do governador, pico de 81 °C, thread de desenho com
20,5 ms por quadro, e nenhuma leitura de bateria. Teste de bancada:
`python3 core/tools/draw-breakdown-test.py`.

A cena repetível é pela consola USB (`usb_gadget=5`, [IOS-BOOT.md](IOS-BOOT.md)), sempre a mesma
sequência, com o aparelho frio, o brilho anotado, a mesma página inicial e os mesmos widgets, uma
espera fixa depois de a tela inicial aparecer para passar da rajada de partida, e a temperatura do
sensor mais quente anotada na partida de cada execução, comparando só execuções que partirem a menos
de 3 °C uma da outra, como fazem os ports lidos em [REFERENCIAS.md](REFERENCIAS.md). O pid do
`backboardd` não pode mudar durante a cena, porque pid novo é queda dele, e cada configuração roda
pelo menos duas vezes, para a diferença entre configurações ser comparada com o desvio entre
execuções iguais, e não com um número único: abrir os Ajustes (`touch 614 710`), rolar a lista
para cima e para baixo (`swipe ud 20 300 700`), voltar ao início (`button home`) e rolar as páginas
de ícones (`swipe lr 10 300 700`). São duas execuções da mesma cena, porque o `glprof` suspende a
thread a cada olhar e perturba o tempo que mede: a primeira sem ele, com `fps_log`, `touch_lat=1`,
`cpuload=1000`, `troika_cpu=4 troika_pm_write=1` no teto de 1898/1638 MHz, `mali_gov=1` e
`s2mu106=1`, para os tempos; a segunda igual mais `glprof=500`, para as pilhas. Antes de acreditar
nas pilhas, comparar o tempo da thread de desenho entre as duas: se a segunda for muito mais lenta,
a amostragem está pesando e o `glprof` sobe para 1000. Com cabo, a corrente da bateria não é o
consumo do aparelho, então a cena pela USB mede tempo e temperatura, e o consumo continua sendo o
do protocolo de uso sustentado acima, sem cabo, com os mesmos gestos à mão. Com `metal=2` o resumo
`hakios-gl` não existe, porque o desenho não passa pelo `eagl.c`, e a ferramenta diz isso: nesse
caminho restam `fps_log`, `touch_lat=1` e o `glprof` só onde a thread passar pela biblioteca de GL.

Revisão do governador contra este documento, feita fora do aparelho em 2026-12-31: o teto térmico
descia um degrau a cada 300 ms a partir de `troika_cpu_temp=`, chegava ao nível seguro de 1898/1638
a 5 °C acima dele e aos clocks do boot a 8 °C acima, então um `troika_cpu_temp=80` empurrava o nível
seguro para os 85 °C da parada e os clocks do boot para 88 °C, comendo a margem. Agora o nível
seguro vem no máximo aos 80 °C e os clocks do boot no máximo aos 83 °C, qualquer que seja o
`troika_cpu_temp=`, como este documento sempre disse. E se uma troca de clock falhasse com a tela
apagada, o governador saía deixando os clusters nos 403/728 MHz da tela apagada, porque voltar ao
nível 0 não mexia na PLL; agora a saída por falha restaura também as PLLs dos clocks do boot. O
leitor de uso sustentado passou a aceitar a linha `fps: cpu` com `(fb_rt)` e a dizer o tempo no topo
permitido pelo teto da execução, e não só no topo da tabela. Nada disso foi visto no aparelho: só
compila e os testes de bancada passam.

## Fila do sono e da fluidez para quando o aparelho voltar (2026-12-31)

Um teste por vez, pela RAM, parando na primeira falha, com a trava do aparelho, hash da imagem e log
desde o boot registrados, e temperatura e consumo no mesmo log em todos: `tmu9610=3 tmu_stop=85` e
`s2mu106=1` em todas as imagens, e `fps_log` onde houver interface. Toda imagem leva
`restart_to=fastboot`, conferido na linha de comando dentro dela antes do boot, e o slot é conferido
antes e depois. A etapa 5 do watchdog, o iOS com 8 núcleos, continua antes desta fila e com a fila
própria dela em [WATCHDOG.md](WATCHDOG.md): nada aqui mistura 8 núcleos com sono antes de cada um
passar sozinho.

1. **Pré-voo.** Imagem iOS pela RAM com `syssleep=1`, `sleep_wake_after=90`, `cpus=7 bootcpu=4`,
   `wdt=0`, `hx83112a=2 autolock=30`, `usb_gadget=5` e `restart_to=fastboot` conferidos dentro da
   imagem, hash igual nos dois lados, aparelho em fastboot, slot conferido, bateria acima de metade
   e sensor mais quente abaixo de 45 °C na partida. Para se qualquer argumento faltar, o hash
   divergir ou o aparelho partir quente.
2. **Sono sem watchdog, 7 núcleos.** Um único boot até a tela inicial, bloquear pelo power e esperar
   o `sleep_wake_after=90` acordar sozinho. Evidência esperada: as linhas `hakios: sleep: the system
   sleeps` e `awake after ... sleep_wake_after`, a tela de volta e o toque respondendo depois. Para
   se não dormir, se não acordar no dobro do tempo ou se a tela não voltar: encerrar pelo power,
   registrar a última linha do log e não repetir na mesma sessão.
3. **Acordar pelo power.** Mesma imagem sem `sleep_wake_after`, bloquear, esperar 60 segundos e
   acordar pelo power. Evidência esperada: `awake after ... the power key` e a interface respondendo.
   Para se o power não acordar ou se acordar sem tela.
4. **Sono com watchdog pausado, 7 núcleos.** Imagem com `wdt=progress60`, `syssleep=1`,
   `wdt_sleep_pause=1`, `sleep_wake_after=150`, o governador térmico no teto de 1898/1638 MHz e o
   resto como no passo 1. O sono de 150 segundos passa do prazo de 60 do watchdog, então só a pausa
   no hardware explica não resetar. Evidência esperada: a linha do loader armando em 60 segundos, a
   do kernel aceitando alimentar com a pausa de sono anunciada, `wdt_progress: paused for sleep`,
   `resumed after sleep` sem `NOT RE-ARMED`, nenhum reset durante o sono e, depois de acordar, mais
   de 120 segundos ocioso com a tela acesa sem reset, provando o rearme e o tick do `launchd`. Para
   se resetar durante o sono, se a linha de pausa ou de retomada faltar ou se resetar no ocioso
   depois de acordar.
5. **Cena repetível de fluidez.** As duas execuções da cena acima, sem e com `glprof=500`, no teto de
   1898/1638 MHz, lidas por `core/tools/draw-breakdown.py` e `core/tools/cpu-sustained.py`. Passa se
   as duas derem a thread de desenho a menos de 10% uma da outra e a repartição dos milissegundos
   sair completa, com temperatura no mesmo log. Para se algum processo do sistema cair ou o sensor
   passar de 83 °C de forma sustentada.
6. **Uso sustentado.** O protocolo de 20 minutos acima, primeiro 1898/1638 MHz e só se passar
   2314/1950 MHz, sem cabo, com temperatura e consumo no mesmo log. Os critérios de parada são os de
   lá.
7. **Consumo do sono.** As três execuções de 30 minutos sem cabo de [SONO-NUCLEOS.md](SONO-NUCLEOS.md):
   tela acesa parada, tela apagada acordado e dormindo. Só depois dos passos 2 a 4 passarem, porque
   medir o consumo de um sono que não acorda não mede nada.

### Imagens da primeira sessão, prontas fora do aparelho (2026-12-31)

As cinco imagens dos passos 1 a 5 foram geradas no desktop a partir desta branch
(`1e7f525`), com o kernel compilado dela (SHA-256
`7a7604dab38f72d57ea5056c296de8303ef0219c3d4207df9978bdd4eab14571`), o loader compilado dela
(SHA-256 `143c84f7e35c0e216fdb5ce8823fe41466f9f77a508e23456f1827392b347c3c`) e o ramdisk
corrente `glmetal-root17.apfs` (SHA-256
`be92f765472679b343d50b6adab8d33f5d1830f6eafc9c5fd9d9f2ad23890c57`), sem o job do `wdttick`
da etapa 5 do watchdog. A base de argumentos é a da receita corrente sem `metal=2`, porque
com ele o resumo `hakios-gl` da cena não existe, mais `cpus=7 bootcpu=4`, `troika_cpu=4
troika_pm_write=1`, `autolock=30`, `fps_log`, `tmu9610=3 tmu_stop=85`, `s2mu106=1`,
`hx83112a=2`, `usb_gadget=5` e `restart_to=fastboot` em todas, conferido na linha
`mkimage.sh: boot-args:` de cada uma e dentro de cada cópia. Todas têm 52.142.080 bytes,
estão na pasta da frente no desktop e na pasta `troika-sono` no MacBook, com tamanho e
SHA-256 idênticos dos dois lados. Nada foi bootado: só compila e está pronto.

| Imagem | Passo | Argumentos que a diferenciam | SHA-256 |
|---|---|---|---|
| `xnu-troika-sono-a.img` | 1 e 2 | `wdt=0 syssleep=1 sleep_wake_after=90`, retorno em 600 s | `d2e88270925c5c0e49112600e931e20bdfffb34d02e218d9ab5f022a87f1f483` |
| `xnu-troika-sono-b.img` | 3 | `wdt=0 syssleep=1`, sem `sleep_wake_after`, retorno em 600 s | `24a0b9d31dedaa1c374546da5fe968b243348f78cdc8b3e058005af6fefbdadf` |
| `xnu-troika-sono-c.img` | 4 | `wdt=progress60 syssleep=1 wdt_sleep_pause=1 sleep_wake_after=150 troika_cpu_big=1898 troika_cpu_lit=1638`, retorno em 900 s | `7be0caaada1c3c4668abcaf1e96019429fac064b0bc206120d7d984ca56b31e7` |
| `xnu-troika-sono-d.img` | 5, tempos | `wdt=0 troika_cpu_big=1898 troika_cpu_lit=1638 touch_lat=1 cpuload=1000 mali_gov=1`, retorno em 900 s | `f59d2b77723097c9a3b48d864a96e7dc13e4cf0aff9e7d4faba69ec2667dacf7` |
| `xnu-troika-sono-e.img` | 5, pilhas | a D mais `glprof=500`, retorno em 900 s | `06b6878907ff15742a0b1b3ebac31f9b5a05dd1aafc96598da029493a45e6198` |

## Estresse sem gestos: `cpustress` (2026-12-31, fora do aparelho)

A sessão longa do protocolo acima dependia de gestos repetidos do mantenedor por 20 minutos, que
ninguém repete igual duas vezes. A carga passa a ser um programa nosso no ramdisk,
`core/userland/src/cpustress.c`, rodado pelo job `com.hakios.cpustress` no padrão dos jobs nossos do
launchd, como o `com.hakios.wdt` da etapa 5 do watchdog ([WATCHDOG.md](WATCHDOG.md)). Ele está em
toda imagem e desligado por padrão: sem `cpu_stress=` entre os boot-args, diz isso uma vez no log e
termina. Com ele, estressa os núcleos ativos, os 8 do iOS da etapa 5, uma thread por núcleo e todas
na mesma fase, em ciclos de 60 segundos de carga e repouso, sem depender de conta nem de interface:

| Boot-arg | Efeito |
|---|---|
| `cpu_stress=1` | moderado, parecido com rolagem contínua: 50 s a 60% de serviço (600 ms de trabalho e 400 ms de repouso a cada segundo) e 10 s de repouso |
| `cpu_stress=2` | máximo, para ver onde o teto térmico segura: 55 s a 100% e 5 s de repouso |
| `cpu_stress_s=` | duração da carga em segundos (1200, de 10 a 3600) |
| `cpu_stress_delay_s=` | tempo quieto antes de começar (60, de 0 a 600), para a tela inicial assentar e o log ter uma base |
| `cpu_stress_stop_c=` | parada segura por temperatura (83, de 60 a 84): na hora 1 grau acima, ou após 5 s nela |

A parada do programa vem antes da parada térmica do kernel a 85 °C (`tmu_stop=85`), que continua
anterior a qualquer reset. Sem leitura de temperatura (`kern.hakios.thermal_max_mc`) ele não roda, e
não começa se o aparelho já estiver na temperatura de parada: estresse às cegas ou partindo quente
não mede nada e arrisca o aparelho. O trabalho é uma cadeia inteira e uma de ponto flutuante de
resultado conhecido, conferida em blocos; resultado errado para a execução e entra na conta do log,
como a escalada confere o próprio cálculo. O processo roda com prioridade rebaixada, para a carga não
matar de fome o tick do watchdog nem a interface que ela deve deixar vivos. As linhas `cpustress:` do
log dizem perfil, duração, threads, temperatura de partida, cada fase com a temperatura e os blocos
conferidos, e o motivo da parada; o `core/tools/cpu-sustained.py` passou a lê-las junto com o
governador, a temperatura e a bateria do mesmo arquivo, e diz quando elas não estão lá.

Fora do aparelho, em 2026-12-31: compilou para arm64 do iOS com 66.936 bytes e rodou na bancada nos
dois perfis, com o padrão de fases, a conferência dos blocos e a recusa sem termômetro conferidos; o
teste do leitor, `python3 core/tools/cpu-sustained-test.py`, passa. Naquele momento nada disso tinha
sido visto no aparelho; a sessão do mesmo dia, registrada ao fim desta seção, viu o padrão nos
8 núcleos, a temperatura que ele levanta e onde o teto segura.

### Imagens prontas e fila curta da sessão longa

Cinco imagens geradas no desktop a partir desta branch, com o kernel e o loader compilados dela, o
ramdisk da etapa 5 mais `bin/cpustress` e `LaunchDaemons/com.hakios.cpustress.plist`, e os argumentos
da receita completa com `wdt=progress60`, `cpus=8 bootcpu=0`, governador térmico, `mali_gov=1`,
`fps_log`, `touch_lat=1`, `cpuload=1000`, `s2mu106=1`, `usb_gadget=5` e `restart_to=fastboot`
conferidos na linha de comando de cada uma, sem `troika_cpu_sleep=` e sem `autolock=`, para a tela
acesa não virar clock de sono no meio da carga. Kernel de 15.653.552 bytes (SHA-256 `3a5616e4…`),
loader de 101.376 bytes (`45d50e32…`), ramdisk de 24.207.360 bytes (`dfa0b757…`) e `cpustress` de
66.936 bytes (`b01c7e43…`). Todas as imagens têm 52.162.560 bytes e estão na pasta da frente no
desktop; as longas levam `cpu_stress_delay_s=300`, para partir frio depois da sessão anterior.

| Imagem | Passo | Argumentos que a diferenciam | SHA-256 |
|---|---|---|---|
| `xnu-troika-cpu-smoke.img` | 1 | teto 1898/1638, `cpu_stress=1 cpu_stress_s=120`, retorno em 600 s | `1ce18d65fa89d364f308ec8df5a2441c87b3d3eb3458a0d4675737c1ce697e0a` |
| `xnu-troika-cpu-mod1898.img` | 2 | teto 1898/1638, `cpu_stress=1 cpu_stress_s=1200`, retorno em 1800 s | `7fc3573342ee01ee4dea965637fd5ae89746f9d865863c5e132baf6d748b9ea9` |
| `xnu-troika-cpu-max1898.img` | 3 | teto 1898/1638, `cpu_stress=2 cpu_stress_s=1200`, retorno em 1800 s | `9bc4adf2cbe07758c95c27c7c05d8783c3ee79f290ddcf08a8a9e95b8bb9e901` |
| `xnu-troika-cpu-mod2314.img` | 4 | teto 2314/1950, `cpu_stress=1 cpu_stress_s=1200`, retorno em 1800 s | `d5bd68b9734e4a016132b29efcd1b9999ea9d6b8a3e08699bff59e1cd994307a` |
| `xnu-troika-cpu-max2314.img` | 4 | teto 2314/1950, `cpu_stress=2 cpu_stress_s=1200`, retorno em 1800 s | `e65c4a09e648e74b2762245fafff7020db4a0eed84d038e302fc55b39741de6b` |

Um teste por vez, pela RAM, parando na primeira falha, com a trava do aparelho na ordem do dia,
depois de Metal, modem, watchdog, tela, áudio/vibração/lanterna, sono/fluidez e bateria/medidor,
salvo reposicionamento, hash igual nos dois lados antes do boot, slot conferido antes e depois,
bateria acima de metade e sensor mais quente abaixo de 45 °C na partida:

1. **Fumaça curta.** A imagem `smoke`, moderado por 120 segundos no teto de 1898/1638 MHz, com cabo
   e log desde o boot. Evidência esperada: o job spawnando, a linha do perfil com 8 threads, as
   fases de carga e repouso no log, os ticks do `com.hakios.wdt` seguindo durante a carga, nenhum
   reset e a linha de parada por tempo cumprido, sem resultado errado. Para se o job não spawnar, se
   as threads não forem 8 ou se resetar, porque aí a carga longa mediria outra coisa.
2. **Moderado longo.** 20 minutos no teto de 1898/1638 MHz. Passa pelos critérios do protocolo:
   sensor sem ficar acima de 83 °C de forma sustentada, teto térmico sem cair aos clocks do boot e
   deixar de voltar, nenhum processo do sistema caído e nenhum resultado errado. Para na primeira
   falha, inclusive na parada por temperatura do próprio programa, que é o teto não segurando.
3. **Máximo longo.** 20 minutos no mesmo teto, só se o moderado passar, partindo frio de novo.
   Mesmos critérios; é aqui que se vê onde o teto térmico segura sob carga quase total nos 8
   núcleos.
4. **Teto de 2314/1950 MHz.** Moderado e depois máximo, 20 minutos cada, só se o teto de
   1898/1638 passar nos dois perfis, um por vez e partindo frio. A 2314 MHz o sensor já passou dos
   85 °C em uso de interface em 2026-12-28, então a parada do programa a 83 °C é esperada como
   possibilidade, não como surpresa.
5. **Leitura.** Cada log lido por `core/tools/cpu-sustained.py`, com governador, temperatura,
   bateria e as linhas do `cpustress` somados do mesmo arquivo, e o resultado registrado aqui
   separando visto no aparelho, só compila e não sabido.

Com cabo, a corrente da bateria não é o consumo do aparelho, então as sessões acima com log pela USB
medem clock e temperatura, e o consumo continua sem número até uma execução sem cabo com o log
recolhido de um jeito provado, que hoje não existe para 20 minutos: o ramoops guardou logs curtos de
reset, e se ele guarda uma sessão longa inteira é não sabido.


### Sessão no aparelho (2026-12-31)

A fila rodou inteira no aparelho em 2026-12-31, na vez do estresse depois de Metal, modem,
áudio/vibração/lanterna, sono/fluidez e bateria/medidor, um boot pela RAM por vez com log desde o
boot, trava adquirida às 17:21:17 e liberada às 19:48:30 com ausência conferida e aparelho em
fastboot no slot `b` ao fim de cada imagem. A primeira fumaça reprovou no critério das threads: o
job spawnou cedo e `hw.activecpu` ainda lia 5 de 8, então a carga rodou em 5 threads com o padrão
certo, pico de 60 °C e nenhum resultado errado. A contagem passou a `hw.ncpu`, que lia 8 desde o
início, as imagens foram remontadas com os hashes da tabela acima e a fumaça corrigida passou com
8 threads. Todos os testes terminaram por tempo cumprido, sem parada por temperatura, sem reset e
sem resultado errado; lidos pelo `core/tools/cpu-sustained.py`, com o tempo contado incluindo a
espera inicial e o retorno:

| Execução | Pico do programa | Pico do governador | Blocos conferidos | A73 no topo permitido | A73 médio |
|---|---|---|---|---|---|
| fumaça, moderado 120 s a 1898/1638 | 60 °C | 72 °C | 30.010 | 27% | 1583 MHz |
| moderado 1200 s a 1898/1638 | 65 °C | 73 °C | 300.836 | 59% | 1723 MHz |
| máximo 1200 s a 1898/1638 | 75 °C | 75 °C | 552.193 | 64% | 1746 MHz |
| moderado 1200 s a 2314/1950 | 78 °C | 81 °C | 324.694 | 2% | 1826 MHz |
| máximo 1200 s a 2314/1950 | 77 °C | 82 °C | 550.892 | 3% | 1786 MHz |

Visto no aparelho: o teto de 1898/1638 MHz sustenta os dois perfis por 20 minutos nos 8 núcleos
sem o teto térmico cair, com platô de 73 a 74 °C no máximo. O teto de 2314/1950 MHz também
completa os dois perfis sem parada por temperatura, mas o governador segura o teto abaixo do topo
quase o tempo todo, com o A73 no topo em 2 a 3% do tempo contado: no moderado ele entrega 8% mais
blocos que o teto seguro por 8 °C a mais de pico do governador, e no máximo entrega os mesmos
blocos, 550.892 contra 552.193, por 7 °C a mais. Para uso sustentado, 1898/1638 MHz é o teto que
se sustenta; 2314/1950 MHz só aparece em rajada. Os ticks do `com.hakios.wdt` seguiram durante as
cargas e nenhum processo do sistema caiu. Com cabo para o log, a corrente da bateria não é o
consumo do aparelho, então o consumo segue sem número, como registrado acima.
