# Primeiro boot do port no aparelho (2026-12-27, 20:12): **chegou ao espaço de usuário**

`fastboot boot` da imagem `0c22dd4b6aaa106da84d94b0abcd415bb67cb9e231d87614c0fbf2ea086a191b`. Nada gravado.
Fonte: vídeo do usuário (quadros guardados fora do repositório). Partes do texto estão borradas.

## Lido na tela, em ordem
- shim: watchdog 1 `0x8021 -> 0x8000`; framebuffer 1080x2520 em 0xed000000, stride 4320; MMU ligada.
- loader: `== XNULOADER v3 ==`, `CurrentEL=1 MIDR=410fd034 CNTFRQ=0`, `platform troika, GICv2`,
  `watchdog: wdt=0: not armed`, linhas `keep-out`, `cmdline: 182 of 607 characters`, `jumping to ...`.
- XNU (Darwin 22.5.0, xnu-8796.121.2): `display 1125x2436 on a panel of 1080x2520`, refresh 55 Hz,
  `hakios-kernel: 9 drivers built in`, `load_init_program: /sbin/launchd`.
- **`Hello from user space on Darwin!`**, `I am process 1, uid 0`,
  `kernel.ver=2.1.13-hakios-darwin22.5-exynos9610-g4dc4caac`.
- `kern.hakios.thermal_max_mc=-273000` repetido: nenhum sensor de temperatura lido.
- Ao fim: o `hello` sai, o coredump do PID 1 falha (`/private/var/cores`), panic, o kernel volta ao loader, que
  repete o log na tela (`== KERNEL LOG ==`, no máximo 20 s) e reinicia.

## O reinício é o esperado
`core/userland/src/hello.c`: o processo 1 sai de propósito depois de `hello_wait` (90 s), o que gera o panic que
encerra o teste. Os quadros finais rápidos são o eco do log.

## Observações
- A lista de drivers embutidos inclui nomes de outros aparelhos (`s6e3ha8`, `mali`, `exynos_dpu`,
  `exynos_keys`...). Sem argumentos de boot que os liguem, não vimos efeito; conferir o defconfig.
- Um núcleo só (`cpus=1`), sem armazenamento, sem temperatura: manter os testes curtos.

## Próximo
Recompilar com o endereço de log corrigido; depois `cpus=2 bootcpu=2`.

## Imagem recompilada (20:22)
No desktop, em 670fa6a (`make loader-open` e `devices/troika/mkimage.sh`; kernel inalterado, `cpus=1`):
SHA-256 `65c2e9e11fee88ede30c35062f867f0c2731d7b87fd2d9b4f0e9c3ff8c1c936f`.

## Segundo boot (20:25), imagem recompilada: **log lido no TWRP**
Volume para baixo no reinício (fastboot), depois `fastboot boot` do `twrp-3.7.0_9-0-troika.img`.
`/sys/fs/pstore` trouxe `console-ramoops-0` (shim, loader e kernel) e `dmesg-ramoops-0` (kernel):
[console](logs/2026-12-27-primeiro-hello-console.log), [dmesg](logs/2026-12-27-primeiro-hello-dmesg.log).
[annotate](logs/2026-12-27-primeiro-hello-annotate.log): o número de série foi trocado por um valor aleatório.

- Endereços 0xF94AF800 e 0xF9410000 **confirmados**; a RAM sobrevive ao SWRESET.
- `pid 1 exited` aos 93,0 s do kernel: o `hello` durou os 90 s pedidos.
- Reinício por SWRESET do PMU; `INFORM2/3` não escritos.
- O cabo precisou ser reconectado para o TWRP aparecer no USB.

## Dois núcleos, 1ª tentativa (20:45): exceção antes do kernel
Imagem `91a3bb2e…a1ab`. Log lido **no Android** (`/sys/fs/pstore/console-ramoops-0`, com root), pois não houve tempo
de entrar no fastboot: [log](logs/2026-12-27-smp-1-console.log).

    core 2: the firmware answers 0 to the request to start it
    EARLY KERNEL EXCEPTION: esr=96000021 elr=a100131c far=bfffe01c lr=0 sp=0

`elr` é o `ldp x9, x10, [x0]` de `other_cpu_entry`; `esr` é falha de alinhamento. O núcleo 2 partiu, mas `x0` não
tinha o `context_id` passado no `CPU_ON` (0xbfffe01c). Correção: o endereço de `other_cpu_start` passa a ser
calculado pelo PC. **Ainda não testada.** O A50 usa `bootcpu=0` e não passa por esse caminho.

## Dois núcleos, 2ª tentativa (20:48): **funcionou**
Imagem `de2f18444029b9253479e4bbf3144a298b039495bf64b536499a4fdbfa2d935a` (commit ed142e8), sem ninguém tocar no
aparelho: o Android voltou sozinho e o log foi lido nele ([log](logs/2026-12-27-smp-2-console.log)).

- O kernel rodou no núcleo 2; `psci_low=0xDA400000` funcionou (`cpu 1 (MPIDR 0x3)`, resposta 0, estágios 1 e 3).
- **`GenericARMPE: the slower cores started too: 2 processors running`** (33,4 s do kernel).
- `pid 1 exited` aos 95,6 s: o fim esperado do teste.
- Confirma a correção do `x0` em `other_cpu_entry`.

## 4, 7 e 8 núcleos (21:18 a 21:23): **todos funcionaram**
| Imagem (SHA-256) | Argumentos | Ordem de partida | Resultado | Máx. |
|---|---|---|---|---|
| `b29bed09…` | `cpus=4 bootcpu=4` | 100 101 102 103 | 4 processors running ([log](logs/2026-12-27-nucleos-4-console.log)) | 42,0 °C |
| `82f22ba5…` | `cpus=7 bootcpu=4` | 100 101 102 103 3 2 1 | 7 processors running ([log](logs/2026-12-27-nucleos-7-console.log)) | 43,0 °C |
| `a35db60f…` | `cpus=8 bootcpu=0` | 0 1 2 3 100 101 102 103 | 8 processors running ([log](logs/2026-12-27-nucleos-8-console.log)) | 42,7 °C |

Todos com `psci_low=0xDA400000 tmu9610=3`; `pid 1 exited` perto de 96 s. Os A73 (MPIDR 0x10x) partem e rodam o
kernel. As temperaturas são com o `hello` parado, **não** sob carga.
