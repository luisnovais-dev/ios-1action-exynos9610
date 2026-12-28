# CPU no troika: clocks, núcleos, escalonador

Estado em 2026-12-28: **o código novo (`troika_cpu`) só compila; nada dele rodou no aparelho.** Os números de
"hoje" abaixo vêm de execuções anteriores.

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

Não se sabe: se a escrita nos bucks 2 e 3 funciona no troika (só a do BUCK5 foi feita), se as PLLs travam, se é
estável, quanto esquenta. Os valores que o driver recebe de volta ficam no log.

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

## Testar (um boot por linha, nesta ordem)

Só `fastboot boot`, aparelho na mão, frio. Imagens fora do git, em `imagens-troika/cpu/` (têm dados do aparelho).

| # | Imagem | SHA-256 | Passa se |
|---|---|---|---|
| 1 | `cpu1-hello-medir.img` | `90addf59f2bb1c89aea060e07bf4ad217325b961ef820a8a2d6a74c6299b1456` | linhas `troika_cpu:` com cerca de 1053 nos A53 e 1456 nos A73, nos 7 núcleos |
| 2 | `cpu2-hello-carga.img` (`hello_burn=7`) | `22c565b288e6bda50eb37f93343a7f42db0e86a0bec003c17a724479549ec3cf` | tensão lida igual à pedida, cerca de 1456 e 1768, abaixo de 75 °C, fim aos 96 s |
| 2b | `cpu5-hello-escalada.img` (`troika_cpu=3`, cerca de 6 min; só depois de 1 e 2) | `8d86ab156bf363d95fcdb1e751eb38b81a6dc0850f3a0864a9c6f0ea7f904646` | anotar o último degrau `PASSED`, o trabalho e a temperatura |
| 2c | `cpu6-ios-sono.img` (iOS, só o clock de tela apagada) | `1b06d4467acdadfba97df937da10b31d39299146764c42a9572c49220e1250c8` | power apaga: `screen off: A53 403 MHz` e `A73 728`; acende: volta a 1053 e 1456; o iOS responde |
| 3 | `cpu3-ios-antes.img` (GPU com `mali_gov=1` até 338, `fps_log=1`, só mede) | `120974eaeca808a2e78d51521bb542592593d5ab71f584fc0e526658259050af` | tela inicial; guardar as linhas `fps:` |
| 4 | `cpu4-ios-depois.img` (igual, com os clocks) | `45806c4a7057397e61b6322ee7d8a460b4d3586b76b8b69315bd65353a4b719b` | idem, sem pânico; comparar |

Nos testes 3 e 4, o mesmo roteiro pela USB, com a porta em `P=$(ls /dev/cu.usbmodem*)`, 60 s depois da tela inicial,
repetido 10 vezes: `echo "swipe u 1 300" > $P; sleep 3; echo "button home" > $P; sleep 3` (antes, `touch 614 710` para
abrir os Ajustes). Comparar `the render thread N us a frame`, os quadros `drawn` por segundo e a temperatura.

Gerar de novo: `make troika_defconfig && LC_ALL=C make kernel`, `devices/troika/mkimage.sh` com os argumentos acima
(no Mac, loader e ramdisk do iOS tirados de uma imagem pronta, [IMAGENS.md](IMAGENS.md)).

## Depois das medidas

- Se o teste 4 passar: testar 1898; só então pensar em clock por carga (hoje é fixo).
- Se a thread que desenha ainda passar tempo nos A53: prendê-la aos A73 (o que o port do S7 faz para as threads da
  interface; código não copiado, sem licença vista).
- 8º núcleo: ganha um A53 e perde a vigia; medir o uso dos três A53 antes.
