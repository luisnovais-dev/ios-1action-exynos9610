# Primeiro boot do port no troika (só pela RAM)

Estado em 2026-12-27: imagem compilada e testada no computador (teste de device tree e QEMU). **O port ainda não
rodou no aparelho**; até aqui só a sonda (`tools/troika-probe`, [SONDA.md](SONDA.md)). `fastboot boot` carrega a
imagem na RAM: nada é gravado, e o armazenamento fica desligado.

## Gerar a imagem

    cd core
    make loader-open
    make hello SHELL=/bin/bash          # depois do primeiro `make kernel`, que cria o ld64
    make troika_defconfig && LC_ALL=C make kernel
    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika.img

A imagem leva o ramdisk e o device tree do **seu** boot de fábrica: não publicar, não commitar.

## Rodar

Celular no fastboot (`adb reboot bootloader`), bateria carregada, e uma câmera pronta: a tela é o único registro
garantido.

    fastboot boot xnu-troika.img

**Não usar `fastboot flash`.** Se travar, segure o power até reiniciar.

## O que esperar na tela

Texto cinza em fundo preto. Na ordem:

| Linhas | O que confirma |
|---|---|
| `shim: watchdog 0/1 ... WTCON 0x8021 -> ...` | watchdogs do bootloader parados |
| `shim: Scion's Exynos 9610 boot shim (Motorola One Action, troika), entered at EL1` | device tree reconhecido |
| `shim: framebuffer 1080 x 2520 at 0xed000000, stride 4320` | tela |
| `shim: MMU on`, `payload, ... copied to 0xd0000000`, `loader.efi at ...` | shim terminou |
| `== XNULOADER v3 ==`, `platform troika, GICv2` | loader |
| `watchdog: wdt=0: not armed`, linhas `keep-out ...`, `layout: ...` | memória reservada e janela do XNU |
| texto de boot do XNU (`-v`) | kernel |
| `Hello from user space on Darwin!` e `kernel.ver=...` | **objetivo do primeiro boot** |

`hello` fica 90 s; o loader espera a volta do kernel até 120 s e então reinicia (SWRESET), voltando ao sistema do
slot ativo. A imagem de boot não é alterada.

## Se parar antes

| O que se vê | Onde olhar |
|---|---|
| nada muda na tela e o aparelho reinicia logo | o shim não rodou ou parou antes do framebuffer. Repetir com a sonda para separar imagem de aparelho |
| título diz `Galaxy A50` | o device tree não tem `model = "troika"`: **parar** e anotar a linha `shim: model ...` |
| `shim: exception N at EL1: ESR ... ELR ... FAR ...` | fotografar; reinicia em 30 s |
| `shim: ...: restarting in 30 s` | fotografar a mensagem |
| para depois de `watchdog:` ou de um `keep-out` | acesso ao PMU ou à memória reservada; anotar a última linha |
| para depois de `layout:` | entrada no kernel (MMU, GIC ou timer) |
| XNU começa e congela | fotografar; segurar o power |

## Argumentos usados

Cabeçalho (lidos pelo shim): `scion.fb=0xed000000,1080,2520,4320 scion.kick=0 scion.con=1`.

Kernel: `-v isa_floor=1 ufs_native_ro=1 wdt=0 fb_hz=55 hello_wait=90 cpus=1`, mais `loader_return_after=120`.

- `cpus=1`: kernel no mesmo núcleo do loader, sem depender de PSCI. Se o kernel travar, ninguém reinicia: power.
- `wdt=0`: o loader não arma o watchdog (o bit dele no PMU do 9610 não foi conferido).
- Nenhum `ufs=`/`ufs_native=`: o driver de armazenamento não é nem compilado.

## Ler o log no TWRP (/sys/fs/pstore)

> **Conferido no aparelho: o endereço abaixo está errado.** Ver [RAMOOPS.md](RAMOOPS.md).

O shim e o loader gravam na zona de **console** do ramoops, `0xF9DAF800` (128 KiB); o começo do log do kernel vai
para o primeiro registro de dump, `0xF9C10000`. O layout vem de `lib/debug-snapshot-pstore.c` e `fs/pstore/ram.c`
do kernel da Motorola ([vizPilot](https://github.com/vizPilot/kernel_motorola_exynos9610), branch `twelve`) e de
`CONFIG_DEBUG_SNAPSHOT_MINIMIZED_MODE=y`, lido no config embutido no kernel de fábrica e no do TWRP:

| Zona | Início em `log_pstore` | Tamanho |
|---|---|---|
| dump (12 registros) | 0x000000 | 0x22A00 cada |
| console | 0x19F800 | 0x20000 |
| ftrace | 0x1BF800 | 0x20000 |
| pmsg | 0x1DF800 | 0x20000 |
| annotate | 0x1FF800 | 0x800 |

A sonda escrevia no começo da região (zona de dump), por isso não apareceu em `console-ramoops-0`.

**Antes do primeiro boot**, conferir o layout no aparelho (só leitura):

    fastboot boot troika/boot/boot_b_twrp.img
    adb shell 'grep . /sys/module/ramoops/parameters/*'
    adb shell 'dmesg | grep -i -e ramoops -e pstore -e debug-snapshot'
    adb shell 'ls -l /sys/fs/pstore'

Esperado: `attached 0x200000@0xf9c10000`. Os arquivos de `parameters` podem mostrar valores padrão, porque o
dispositivo é criado pelo código, não por parâmetros; se o `dmesg` mostrar outro endereço ou tamanho, pare e anote.

**Depois do boot do port**, o log só existe no **primeiro** Linux que iniciar: outro reinício o sobrescreve. Quando o
aparelho reiniciar sozinho, segure volume- para cair no fastboot e então:

    fastboot boot troika/boot/boot_b_twrp.img
    adb shell ls -l /sys/fs/pstore
    adb pull /sys/fs/pstore pstore-port

Se o aparelho já tiver iniciado o Android, não reinicie: leia ali mesmo com
`adb shell su -c 'cat /sys/fs/pstore/console-ramoops-0'`.

**Não confirmado:** que o bootloader da Motorola preserve essa RAM no reinício. Segurar o power (depois de um
travamento) pode apagá-la. Sem `console-ramoops-0` com texto do shim, a tela continua sendo o registro.

## O que o port mudou para o troika

- Shim (`core/devices/a50/soc/shim/`): reconhece o troika pelo `model` do device tree (o `compatible` é o do A50),
  26 MHz quando `CNTFRQ_EL0 = 0`, watchdogs parados primeiro, framebuffer fixo, payload em 0xD0000000
  (0xF0000000 é `modem_if`), sem kick de modo comando.
- Loader (`core/xnuloader/loader.c`): plataforma `troika`, sem escrever INFORM2/3 (são da Samsung).
- Aparelho `core/devices/troika/`: kernel sem os drivers de pinos do A50.
- O caminho do A50 foi conferido no QEMU: mesma plataforma, framebuffer e endereços.

## Testado no computador

- `make -C core/devices/a50/soc/shim test`: árvores do Pixel e do troika. O `fdt-test` também passou no device tree
  lido do aparelho.
- QEMU `virt` em EL1 com `compatible`/`model` do troika: shim, loader, `platform troika` e texto no framebuffer
  0xED000000. Com o kernel no payload, o loader carrega o kernel e o ramdisk, monta a memória e para no `smc` do PSCI
  (`shim: exception 4 ... ESR 0x2000000`): o `virt` não tem EL3. O salto para o kernel não foi testado.

## Linha de base do A50 (sem mudanças), nesta máquina

| Passo | Falha |
|---|---|
| `make kernel` | falta `uuid/uuid.h` (instalar `uuid-dev`) |
| `make kernel` | `hakios.campwr.c` está em `drivers/camera/conf` mas não em `drivers/map` |
| `make kernel` | `hakios.lx_wpa.c` inclui `lx_wpa.h`, gravado na árvore como `hakios.lx_wpa.h` |
| `make hello` | `. ./xnu-env.sh` falha com `/bin/sh` (dash); usar `SHELL=/bin/bash` |
| `make kernel`, de novo depois da falha de `uuid` | o estágio 2 não repete: `library not found for -lfirehose_kernel`; rodar `xnu-deps/setup.sh --stage2` |
| `make kernel` (lldbmacros) | chama `python`, que não existe (só `python3`) |
| `make kernel` com locale pt_BR | `make-kernel.sh` procura `Error` e o make escreve `Erro`: rejeita um kernel pronto; usar `LC_ALL=C` |
| `devices/a50/mkimage.sh` | precisa de `mkbootimg`, que não está instalado |

`make doctor`, o shim (com o teste) e o loader passam. As falhas do A50 não foram corrigidas.

## Depois do primeiro boot

Com o `hello` na tela: `cpus=2 bootcpu=2` (o loader passa a vigiar o kernel; pode precisar de `psci_low=`), depois
teclas, e o armazenamento somente após corrigir as listas de "nunca gravar" ([DRIVERS.md](DRIVERS.md)).
