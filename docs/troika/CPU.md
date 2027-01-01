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
2314/1950 MHz. O roteiro é o mesmo nos dois: 20 minutos de gestos repetidos nas mesmas telas, com o
hash da imagem e o log capturado desde o boot, e um teste por vez, parando na primeira falha.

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
| `xnu-troika-sono-c.img` (superada pela c2) | 4 | `wdt=progress60 syssleep=1 wdt_sleep_pause=1 sleep_wake_after=150 troika_cpu_big=1898 troika_cpu_lit=1638`, retorno em 900 s | `7be0caaada1c3c4668abcaf1e96019429fac064b0bc206120d7d984ca56b31e7` |
| `xnu-troika-sono-d.img` | 5, tempos | `wdt=0 troika_cpu_big=1898 troika_cpu_lit=1638 touch_lat=1 cpuload=1000 mali_gov=1`, retorno em 900 s | `f59d2b77723097c9a3b48d864a96e7dc13e4cf0aff9e7d4faba69ec2667dacf7` |
| `xnu-troika-sono-e.img` | 5, pilhas | a D mais `glprof=500`, retorno em 900 s | `06b6878907ff15742a0b1b3ebac31f9b5a05dd1aafc96598da029493a45e6198` |


### Sessão de 2026-12-31: parada no pré-voo por temperatura de partida

Visto no aparelho, só `fastboot boot` pela RAM, slot `b` conferido antes e depois de cada
boot, trava do aparelho adquirida às 17:11:54 -03 e liberada às 17:12:07 -03 na primeira
tentativa e adquirida às 17:13:07 -03 e liberada às 17:15:39 -03 na segunda, com ausência
conferida. As cinco imagens tinham 52.142.080 bytes e SHA-256 iguais aos registrados acima.

A imagem A (`wdt=0 syssleep=1 sleep_wake_after=90`) bootou até a tela inicial
(`finished startup after 16.17s`), bateria de 86,10% na primeira leitura, mas o sensor
mais quente na primeira leitura foi 45,0 °C nos dois boots, e o pré-voo desta fila exige
abaixo de 45 °C. Pelo critério escrito, a sessão parou aí: o aparelho voltou ao fastboot
pelo `return` da consola USB, slot `b` conferido e trava liberada, sem segurar o aparelho
esperando arrefecer. No tempo observado após o `autolock: idle for 30 s` e o
`hx83112a: screen off`, nenhuma linha `hakios: sleep:` apareceu, então o sono sem
watchdog continua não exercitado. A imagem B não foi exercitada porque acordar pelo
power depende do dedo do mantenedor. As imagens C, D e E não foram bootadas nesta
sessão, porque a fila para na primeira falha, que foi o pré-voo. Continua não sabido se o
sono entra, se acorda pelo `sleep_wake_after`, se a pausa do watchdog segura os 150 s e
os números da cena de fluidez.

Divergência registrada para a próxima tentativa: a imagem C leva `autolock=30`, e o
critério do passo 4 pede mais de 120 s ocioso com a tela acesa depois de acordar para
provar o rearme do watchdog. Sem toque, o bloqueio automático apaga a tela aos 30 s,
então ou a imagem C é regerada com `autolock` maior, ou o critério muda antes do boot;
ocioso de tela apagada não prova o mesmo, porque esta branch não tem o job `wdttick` da
etapa 5 e, sem quadros nem tick, o watchdog venceria legitimamente.

### Teto de uso preferido: 2314/1950 MHz (decisão de 2026-12-31)

Decisão do mantenedor em 2026-12-31 às 19:51 -03: trabalhar com a possibilidade de
2314 MHz. O teto de uso preferido passa a ser **2314/1950 MHz**, sabendo que sustentado
ele só aparece em rajada e o governador segura abaixo do topo.

O contexto medido é o da frente de estresse de CPU no mesmo dia: moderado e máximo de
20 minutos a 2314/1950 MHz completaram sem parada por temperatura, com picos de 78 e
77 °C no programa e 81 e 82 °C no governador, mas o A73 ficou no topo em só 2 a 3% do
tempo contado. Contra 1898/1638 MHz, o moderado rendeu 8% mais blocos por 8 °C a mais
e o máximo rendeu os mesmos blocos por 7 °C a mais. Ou seja, 1898/1638 MHz continua
sendo o teto que se sustenta, e 2314/1950 MHz é o teto preferido para rajada, não uma
promessa de clock contínuo no topo.

Consequência para esta frente: as imagens D e E da cena de fluidez levam teto explícito
de 1898/1638 MHz, então a cena como está mede o teto sustentado, não o preferido.
Decidir se a cena ganha também uma execução a 2314/1950 MHz fica para a próxima sessão;
nenhuma imagem é regerada sem aprovação do mantenedor.

### Imagem C regerada com `autolock=300` (2026-12-31)

Com aprovação do mantenedor em 2026-12-31 às 19:53 -03, a imagem do passo 4 foi
regerada com uma única mudança: `autolock=30` virou `autolock=300`, para a tela ficar
acesa durante o ocioso de mais de 120 s depois de acordar que prova o rearme do
watchdog. Todo o resto é igual ao da C: `wdt=progress60 syssleep=1
wdt_sleep_pause=1 sleep_wake_after=150 troika_cpu_big=1898 troika_cpu_lit=1638`,
retorno em 900 s, `restart_to=fastboot`, sem `metal=2`, mesma base de argumentos,
mesmo kernel, mesmo loader e mesmo ramdisk das imagens da manhã, conferidos por
SHA-256 antes de gerar. A linha de boot-args do `mkimage.sh` foi conferida e ficou
dentro do limite de comprimento. A imagem antiga `xnu-troika-sono-c.img` fica como
superada, sem ser apagada.

| imagem | passo | argumentos que a distinguem | SHA-256 |
|---|---|---|---|
| `xnu-troika-sono-c2.img` | 4 | `wdt=progress60 syssleep=1 wdt_sleep_pause=1 sleep_wake_after=150 troika_cpu_big=1898 troika_cpu_lit=1638 autolock=300`, retorno em 900 s | `5436fb0b29dfeede63df26eb2070ba579243d456bff86285457bc540e8d13dbd` |

A c2 tem 52.142.080 bytes e foi copiada ao MacBook com tamanho e SHA-256 idênticos
dos dois lados, `restart_to=fastboot` e `autolock=300` conferidos dentro da cópia.
Nada foi bootado nesta regeração: a pausa do watchdog no sono de 150 s e o rearme
continuam não exercitados, aguardando a próxima vez na fila com o aparelho partindo
abaixo de 45 °C.

### Curva térmica do Android deste aparelho e degraus para subir a nossa (2027-01-01)

Decisão do mantenedor em 2027-01-01: ser menos conservador e subir a curva térmica
para a realidade do Android deste aparelho, que é de testes. O levantamento abaixo é
da fonte primária pública: o kernel Motorola/LineageOS do Exynos 9610
(`android_kernel_motorola_exynos9610`, branch `lineage-21`), arquivos
`arch/arm64/boot/dts/exynos/exynos9610.dtsi`,
`exynos9610-tmu-sensor-conf.dtsi`, `exynos9610-mot-troika.dtsi`,
`exynos9610_battery_data.dtsi` e `exynos9610_troika_battery_data.dtsi`, todos com
cabeçalho GPL-2.0. Nenhum código foi copiado; só os números, com referência.

O que o Android deste aparelho faz, por sensor:

| sensor | o que a fonte diz |
|---|---|
| SoC, cluster grande (TMU 0) | governador `power_allocator`; controle passivo a 83 °C (histerese de 5 °C), ligado a 63 °C (histerese de 2 °C), alertas a 95, 100, 105 e 110 °C e trip quente a 115 °C, todos com histerese de 5 °C |
| SoC, cluster pequeno (TMU 1) | alertas a 76, 81, 91, 96, 101 e 106 °C e trip quente a 115 °C, histerese de 5 °C; os comentários dos mapas de resfriamento nomeiam tetos de 1534, 1326, 1118, 910, 702 e 403 MHz, mas os mapas em si levam estado 0 em todos, então o teto exato por faixa do cluster pequeno não se prova desta fonte |
| GPU (TMU 2) | controle passivo a 88 °C, ligado a 80 °C, alertas a 95, 100, 105 e 110 °C, trip quente a 115 °C |
| TMU em si | trip padrão de hardware a 115 °C (`samsung,tmu_default_trip_temp`), segundo ponto de calibração a 85 °C |
| Bateria (termistor da célula, ADC canal 1, NCP15XH103) | carga limitada a partir de 45 °C (recuperação a 45 °C no `temp_high_recovery` de 450, com `temp_high` de 500, em décimos), quente a 60 °C, ponto quente a 50 °C; a mitigação térmica de carga do troika desce a corrente em degraus de 2000 a 600 mA |
| Pele/carcaça | não sabido: há termistores de placa, CPU, PA e conector USB no ADC, mas nenhum limite de pele apareceu nas fontes primárias lidas; a configuração do HAL térmico, se existir, é do vendor e não foi conferida |

Ou seja: no Android o cluster grande só começa a ser controlado a 83 °C e o
desligamento por hardware fica a 115 °C. A nossa curva atual começa a baixar o teto
a 75 °C, força 1898/1638 MHz aos 80 °C, os clocks do boot aos 83 °C e para de
alimentar o watchdog aos 85 °C: ela é mais conservadora que a do Android em todos
os pontos, e o teto de uso preferido continua 2314/1950 MHz.

Degraus propostos, um por vez, sem sessão comparativa de tetos e só depois da
integração do Metal, quando a coordenação liberar. Implementados atrás de
`troika_thermal_curve=` no governador (`troika_cpu=4`), padrão 0 sem mudar nada do
que roda hoje; a parada dura continua sendo o `tmu_stop=` de cada imagem, nomeado
por degrau:

| degrau | teto começa a baixar | 1898/1638 forçado | clocks do boot | parada dura (`tmu_stop=`) |
|---|---|---|---|---|
| 0, o de hoje | 75 °C | 80 °C | 83 °C | 85 °C |
| 1 | 83 °C | 88 °C | 93 °C | 95 °C |
| 2 | 83 °C | 90 °C | 97 °C | 100 °C |
| 3 | 83 °C | 95 °C | 105 °C | 110 °C |

O degrau 3 ainda fica abaixo do trip de hardware do Android, 115 °C, e o começo a
83 °C é o controle do cluster grande no Android, não um número genérico. A histerese
de volta continua a de hoje, um nível por segundo 5 °C abaixo do começo; a do
Android é de 5 °C nos trips, o que é compatível.

Guarda da bateria, separada e ainda não implementada: hoje este kernel não lê o
termistor da célula, e a temperatura do S2MU106 é a do chip, não a da bateria,
então ela não serve de guarda. Antes do degrau 2, ler o termistor pelo ADC canal 1
somente leitura e parar a sessão se a célula passar de 50 °C, o ponto quente do
Android, com 60 °C como nunca passar. Sem essa leitura, os degraus rodam sem cabo
de carga e com a bateria conferida antes e depois, e isso fica registrado como
limite do teste, não como guarda.

Sessão de cada degrau, desenhada e elencada, sem A/B de tetos: imagem com
`troika_cpu=4`, teto 2314/1950 MHz, `troika_thermal_curve=` do degrau e o
`tmu_stop=` da tabela, `restart_to=fastboot`, estresse reproduzível de 20 minutos
no perfil máximo, um degrau por vez, parando na primeira anomalia, que é resultado
errado, reset, parada por temperatura antes do fim, sensor passando da parada dura
ou bateria fora da faixa acima. Passou um degrau, o seguinte só em outra vez na
fila. Nada disto foi visto no aparelho ainda: o que existe é o levantamento, o
argumento atrás de opt-in e o teste de bancada `thermal-curve-test.py`.
