# Vários núcleos no troika (Exynos 9610: 4x A53 + 4x A73)

Estado em 2026-12-28: **2, 4, 7 e 8 núcleos partiram no aparelho**; a tabela abaixo é com o `hello` parado, e a carga
(cerca de 90 s, 7 núcleos) está mais adiante. Cada afirmação confirmada cita o arquivo e a linha do log (`logs/2026-12-27-<nome>-console.log`, abreviado
`<nome>:linha`).

Núcleos 0-3 são os A53 (MPIDR 0x000-0x003); 4-7, os A73 (0x100-0x103).

## Confirmado no aparelho

| Argumentos (mais `psci_low=0xDA400000`) | Kernel começa no | Resultado | Fim do teste | Máx. lido |
|---|---|---|---|---|
| `cpus=2 bootcpu=2` | núcleo 2, `smp-2:42` | 2 processadores, `smp-2:450` | `pid 1 exited` aos 95,6 s, `smp-2:452` | sem leitura, `smp-2:68`; noutro boot de 2 núcleos, 37,7 °C (`tmu:187`) |
| `cpus=4 bootcpu=4` | núcleo 0x100, `nucleos-4:42` | 4, `nucleos-4:483` | 95,6 s, `nucleos-4:498` | 42,0 °C |
| `cpus=7 bootcpu=4` | núcleo 0x100, `nucleos-7:42` | 7, `nucleos-7:531` | 96,3 s, `nucleos-7:546` | 43,0 °C |
| `cpus=8 bootcpu=0` | núcleo 0 | 8, `nucleos-8:465` | 95,6 s, `nucleos-8:480` | 42,7 °C |

- O panic `initproc failed to start` depois do `pid 1 exited` é o fim previsto do teste.
- O núcleo 1 não fica retido pelo bootloader: ele entra nas ordens de 7 e 8 (`nucleos-7:39`, `nucleos-7:145`,
  `nucleos-8:60`), ao contrário do que o port do A50 assume para o A50.
- O trampolim em 0xDA400000 é usado em todas (`smp-2:185`, `nucleos-4:145`, `nucleos-7:148`, `nucleos-8:64`). Sem
  `psci_low` o segundo núcleo não entrou (abaixo).
- Os A53 secundários só entram perto dos 33 s: até ali há `1 of 2` (`smp-2:422`), `4 of 7` (`nucleos-7:487`) e
  `5 of 8` (`nucleos-8:420`) processadores.
- Com `bootcpu` diferente de 0, o loader fica no núcleo 0, anota o progresso do kernel nos primeiros 24 s
  (`nucleos-7:122`) e depois vigia em silêncio; o kernel volta a ele no fim (`nucleos-7:128`).
- Com o kernel no núcleo 0 (`cpus=8 bootcpu=0`) o retorno também funciona (`nucleos-8:43`), passando o fim do
  sistema para o processador de boot (`nucleos-8:175`).
- O log no ramoops sobrevive ao reinício por SWRESET (`nucleos-8:48` e os próprios arquivos).

## Sem `psci_low` (`cpus=2 bootcpu=2`): o segundo núcleo não entra

Uma execução, [log](logs/2026-12-28-psci-sem-low-console.log) (`sem-low:linha`).

| | Sem `psci_low` | Com `psci_low` (`smp-2`) |
|---|---|---|
| `CPU_ON` do núcleo 1 | entrada `0x88344a000` (`sem-low:169`), resposta 0 (`sem-low:171`) | trampolim em 0xDA400000, resposta 0 |
| Até onde o núcleo 1 chegou | só o estágio 1, "o firmware aceitou" (`sem-low:172`) | estágio 3, no escalonador (`smp-2:188`) |
| Depois dos 33 s | `1 processors running` (`sem-low:463`), "no sign of it" (`sem-low:462`) | `2 processors running` (`smp-2:450`) |

**Compatível com o EL3 guardar só 32 bits da entrada; não é prova.** Cortada, a entrada vira `0x8344a000`, que é RAM
fora da que o XNU usa, e o núcleo executaria o que houver ali. O log mostra só que ele não chegou ao código C do
kernel e não registrou exceção: não mostra para onde saltou. Outra falha do EL3 com entrada acima de 4 GB daria o
mesmo log. Além disso, as duas imagens são de commits diferentes (`g565dfbcc` e `ged7015cc`). Para provar, um teste
teria de pôr um marcador em `0x8344a000` antes do `CPU_ON` e ver o núcleo escrevê-lo (não escrito; conferir antes o
que há nesse endereço). Na prática: **manter `psci_low`**. No fim da execução o núcleo 1 não pôde ser parado
(`sem-low:230`); o reinício encerra.

## Carga e vigia (7 núcleos, `cpus=7 bootcpu=4`)

| Teste | Resultado | Máx. lido |
|---|---|---|
| `hello_burn=1` | 1 processo (`burn1:50`), 7 processadores (`burn1:541`), `pid 1 exited` aos 96 s (`burn1:557`) | 44 °C |
| `hello_burn=7` | 7 processos (`burn7:50`), 7 processadores (`burn7:543`), `pid 1 exited` aos 96 s (`burn7:559`) | 56 °C |
| `hang_after=45` | travou (`hang:211`), o vigia disse `THE KERNEL HUNG on core 100` (`hang:128`) e o aparelho reiniciou sozinho | 44 °C |

Resumo em [SMP-RESULTADOS.md](SMP-RESULTADOS.md). O reinício sozinho foi observado no aparelho.

## UFS (só leitura) e `small_cores_after=0`, 7 núcleos

- **UFS:** 42 partições e GPT certa (`ufs7:577`, `ufs7:580`), `userdata` igual ao teste com um núcleo (`ufs7:622`),
  layout idêntico ao de referência (`ufs7:275`), `0 writes`, 0 erros (`ufs7:292`), 7 processadores depois (`ufs7:659`)
  e `pid 1 exited` aos 96 s (`ufs7:675`). São só 4 pedidos de leitura, feitos perto dos 6 s, quando ainda rodavam
  4 dos 7 núcleos (`ufs7:531`): **não é teste de E/S sob carga com os sete.**
- **`small_cores_after=0`:** `7 of 7 processors are running` aos 6,0 s (`sca0:511`), `pid 1 exited` aos 96 s
  (`sca0:556`), máx. 44 °C. Uma execução; o ganho de tempo de boot do sistema não foi medido.

## Não testado

- **Carga longa.** Cerca de 90 s não provam estabilidade em uso contínuo; a parada por temperatura (95 °C nesses testes, 85 °C hoje) nunca foi alcançada e não há
  redução de clock.
- **Escrita no UFS com vários núcleos.** A leitura com 7 foi medida ([UFS-BENCH-RESULTADOS.md](UFS-BENCH-RESULTADOS.md)).
- `cpus=5` e `cpus=6`.
- Estabilidade: cada contagem rodou uma vez, por cerca de 96 s.

## Qual usar

| Para quê | Argumentos | Por quê |
|---|---|---|
| **Padrão** (nada a acrescentar) | `cpus=7 bootcpu=4 psci_low=0xDA400000` | o kernel começa num A73 e o vigia fica no núcleo 0 |
| Desenvolver um driver | `cpus=1 bootcpu=0` | menos variáveis |
| Os oito | `cpus=8 bootcpu=0` | **sem vigia**: se travar, só o power, e o log pode se perder |

7 núcleos passou a ser o padrão (`core/devices/troika/configs/troika.config`) depois de carga, vigia e leitura do UFS; o iOS iniciou com eles em 2026-12-28 ([IOS-BOOT.md](IOS-BOOT.md)).
Nos roteiros que pedem `cpus=1`, o `mkimage.sh` acrescenta `bootcpu=0`: o kernel fica no núcleo do loader, como em
todos os testes de um núcleo feitos até aqui.

## Gerar

O `mkimage.sh` parte dos argumentos do defconfig (`cpus=7 bootcpu=4 psci_low=0xDA400000`, a temperatura e as teclas) e põe os da linha de
comando por cima, pelo nome: dar argumentos não tira mais a leitura de temperatura nem a parada a 85 °C. Exige o
`.config` do troika. A linha `mkimage.sh: boot-args:` mostra o resultado.

    cd core
    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika-smp.img \
        cpus=7 bootcpu=4 psci_low=0xDA400000
    fastboot boot xnu-troika-smp.img

## Todos os núcleos desde o início (`small_cores_after=0`): passou, como repetir

**Por que é preciso:** por padrão o kernel só liga os A53 28 s depois (`core/xnu/files/iokit/Kernel/GenericARMPE.cpp`),
e até lá roda com 4 de 7 (`nucleos-7:487`). O atraso foi medido na tela de bloqueio do A50, com o sistema inteiro; no
troika não se sabe se ligar tudo de uma vez funciona.

    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika-sca0.img \
        cpus=7 bootcpu=4 psci_low=0xDA400000 small_cores_after=0
    fastboot boot xnu-troika-sca0.img

- **Passa:** `GenericARMPE: 7 of 7 processors are running` logo no início (perto de 6 s), e `pid 1 exited` perto de
  96 s. A linha `the slower cores started too` **não** aparece com `small_cores_after=0`.
- **Falha:** menos de 7, `THE KERNEL HUNG` ou reinício antes dos 90 s do `hello`. Guardar o log.
- Se passar, o ganho de tempo de boot ainda não está provado: compare os tempos do log com `nucleos-7-console.log`.

## Testes de carga, UFS e travamento (como repetir)

Todos pela RAM (`fastboot boot`), com o log lido no TWRP. Um por vez, nesta ordem. Os códigos de carga e travamento
passaram no aparelho, assim como o de UFS (2): resultados acima.

Precisam de kernel e `hello` recompilados (`make troika_defconfig && LC_ALL=C make kernel`, depois
`make hello SHELL=/bin/bash`). Numa árvore `xnu-src` já existente, `loader_return.c` não é recopiado sozinho: copie
`core/xnu/files/osfmk/arm64/loader_return.c` e reaplique os patches, ou refaça a árvore com `xnu/apply.sh`.

    cd core
    I="devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img"
    S="cpus=7 bootcpu=4 psci_low=0xDA400000"
    $I -o xnu-troika-burn1.img $S hello_burn=1
    $I -o xnu-troika-burn7.img $S hello_burn=7
    $I -o xnu-troika-hang.img  $S hang_after=45

1. **Carga com temperatura** (`hello_burn=N`: N processos só calculando até o fim do teste; o máximo é 64). Primeiro
   `burn1`, depois `burn7`. O log diz `hello_burn: processes computing: N`. Passa se `a50_tmu:` e
   `kern.hakios.thermal_max_mc` estabilizarem abaixo de 85 °C e o `hello` terminar os 90 s. Se chegar a 85 °C, o
   aparelho deve voltar ao loader (essa parada nunca foi exercitada). Ficar com o power à mão; não há redução de clock.
2. **UFS com vários núcleos, somente leitura.** Sem código novo: o teste B de [UFS.md](UFS.md) trocando `cpus=1` por
   `cpus=7 bootcpu=4 psci_low=0xDA400000`, sem nenhum argumento de escrita. Passa com o mesmo `FNV-1a`, o GPT certo e
   as mesmas partições do teste com um núcleo. Escrita com vários núcleos só depois disso.
3. **Travamento provocado** (`hang_after=S`): S segundos depois do começo, todos os núcleos do kernel mascaram as
   interrupções e giram. O kernel recusa o argumento sem `bootcpu` diferente de 0, porque ninguém estaria vigiando.
   Passa se aparecer `THE KERNEL HUNG on core 100` cerca de 50 s depois, seguido do log, e o aparelho reiniciar
   sozinho (perto de 100 s no total). Se não reiniciar em 3 minutos, segurar o power.

## Se falhar

| Na tela ou no log | Significado |
|---|---|
| `core N did not start` / `was started but never arrived` | o `CPU_ON` do núcleo em que o kernel começa falhou |
| `psci: cpu N: the firmware answered` diferente de 0 | um núcleo secundário foi recusado |
| `THE KERNEL HUNG on core N` | o vigia viu o kernel parar; o log vem em seguida |
| exceção com `far=` estranho logo após `the firmware answers 0` | ver a 1ª tentativa, `smp-1-console.log`, já corrigida |

Como ler o log: [BOOT.md](BOOT.md#ler-o-log-no-twrp-sysfspstore).
