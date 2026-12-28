# Vários núcleos no troika (Exynos 9610: 4x A53 + 4x A73)

Estado em 2026-12-27: **2, 4, 7 e 8 núcleos partiram no aparelho**, com o `hello` parado. Nada disso foi testado sob
carga. Cada afirmação confirmada cita o arquivo e a linha do log (`logs/2026-12-27-<nome>-console.log`, abreviado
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
  `psci_low` não foi testado.
- Os A53 secundários só entram perto dos 33 s: até ali há `1 of 2` (`smp-2:422`), `4 of 7` (`nucleos-7:487`) e
  `5 of 8` (`nucleos-8:420`) processadores.
- Com `bootcpu` diferente de 0, o loader fica no núcleo 0, anota o progresso do kernel nos primeiros 24 s
  (`nucleos-7:122`) e depois vigia em silêncio; o kernel volta a ele no fim (`nucleos-7:128`).
- Com o kernel no núcleo 0 (`cpus=8 bootcpu=0`) o retorno também funciona (`nucleos-8:43`), passando o fim do
  sistema para o processador de boot (`nucleos-8:175`).
- O log no ramoops sobrevive ao reinício por SWRESET (`nucleos-8:48` e os próprios arquivos).

## Não testado

- **Carga.** As temperaturas acima são de núcleos quase ociosos. Não há redução de clock, só a parada a 95 °C.
- **O vigia diante de um travamento.** Nenhum `THE KERNEL HUNG` ocorreu; o caminho não foi exercitado no troika.
- **Vários núcleos com armazenamento** (`ufs_native=`): os comandos de [UFS.md](UFS.md) usam `cpus=1`.
- `small_cores_after=0` (usado no A50) e `cpus=5` ou `cpus=6`.
- Estabilidade: cada contagem rodou uma vez, por cerca de 96 s.

## Qual usar

| Para quê | Argumentos | Por quê |
|---|---|---|
| Desenvolver um driver | os do defconfig (`cpus=1`) | menos variáveis |
| Usar os núcleos rápidos | `cpus=7 bootcpu=4 psci_low=0xDA400000` | boot num A73 e o vigia fica no núcleo 0 |
| Os oito | `cpus=8 bootcpu=0 psci_low=0xDA400000` | sem vigia: se travar, só o power, e o log pode se perder |

O padrão (`core/devices/troika/configs/troika.config`, `CONFIG_CPUS=1`) **não foi mudado**. Antes de torná-lo 7:
teste sob carga lendo a temperatura, leitura do UFS com vários núcleos e um travamento provocado para ver o vigia agir.

## Gerar

Passar argumentos ao `mkimage.sh` **substitui** os do defconfig: repita `tmu9610=3 tmu_log=5` (sem eles não há
leitura de temperatura nem a parada) e `exynos_keys=2` se quiser as teclas.

    cd core
    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika-smp.img \
        cpus=7 bootcpu=4 psci_low=0xDA400000 tmu9610=3 tmu_log=5 exynos_keys=2
    fastboot boot xnu-troika-smp.img

A combinação exata acima, com `exynos_keys=2`, foi testada só com dois núcleos ([TECLAS.md](TECLAS.md)).

## Se falhar

| Na tela ou no log | Significado |
|---|---|
| `core N did not start` / `was started but never arrived` | o `CPU_ON` do núcleo em que o kernel começa falhou |
| `psci: cpu N: the firmware answered` diferente de 0 | um núcleo secundário foi recusado |
| `THE KERNEL HUNG on core N` | o vigia viu o kernel parar; o log vem em seguida |
| exceção com `far=` estranho logo após `the firmware answers 0` | ver a 1ª tentativa, `smp-1-console.log`, já corrigida |

Como ler o log: [BOOT.md](BOOT.md#ler-o-log-no-twrp-sysfspstore).
