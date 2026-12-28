# Os 4 GB de RAM (`ram_banks=1`)

**Estado em 2026-12-28: funciona no aparelho com o programa de teste `hello`; e o iOS com `ram_banks=1` chegou à tela inicial (3602 MiB).** Sem `ram_banks=1` nada muda: o XNU
usa só o banco de 0x880000000 (2 GB).

## Como funciona

O XNU inicia numa faixa contínua (a "janela": `physBase` e `memSize` de `boot_args`), que continua sendo o banco alto.
Os outros bancos entram depois:

1. O loader, com `ram_banks=1`, aloca do UEFI (o shim) todo bloco livre fora da janela, arredondado para 2 MiB e com
   pelo menos 32 MiB, menos o que a plataforma proíbe ([rambanks.h](../../core/xnuloader/rambanks.h)). Ele escreve a
   lista em `/chosen/hakios-ram-banks` e limpa o cache desses bancos antes de entrar no kernel.
2. O kernel soma os bancos às páginas que gerencia. A maior parte disso já existia no patch
   [1512](../../core/xnu/patches/1512-sparse-ram-banks.patch) (feito para o Galaxy S9), mas nenhum loader daqui
   gerava a lista. Os buracos entre bancos nunca são mapeados.
3. O patch [1523](../../core/xnu/patches/1523-hakios-ram-banks-low.patch) conserta o que quebrava com bancos
   **abaixo** da janela:
   - `pmap_object` usava `endereço - gPhysBase` como deslocamento: ficava negativo e o kernel entrava em panic
     (`inserted at offset past object bounds`, visto no QEMU);
   - a busca de memória contígua abaixo de um limite parava na primeira página alta;
   - um `assert` de `vm_map_enter_cpm` só aceitava páginas da janela;
   - a folga de endereço virtual da abertura física agora cresce com o número de bancos.

O [port do S7](https://github.com/wardevsa/ios-a5xelte/tree/herolte) (patches 0326 a 0329) chegou por conta própria ao
mesmo conserto do `pmap_object`. Ele também relata travamento por um `kprintf` antes de haver console (tirado daqui) e
um erro com a abertura física desalinhada em 16 KiB quando o loader alinha em 4 KiB (o daqui alinha em 16 KiB). O
repositório não tem licença: nada foi copiado.

## Decisão: não recuperar as reservas por enquanto (2026-12-28)

Dos cerca de 420 MiB fora do XNU, não se vai atrás da região do modem (138 MiB) nem da imagem de boot (64 MiB). Primeiro,
testar o iOS com o que `ram_banks=1` já dá.

- **Modem:** o [port do S7](https://github.com/wardevsa/ios-a5xelte/blob/herolte/tools/herolte-adt-ram-banks.py) deixa
  essa região de fora mesmo sem modem funcionando. Uma [proposta para o Linux](https://patchew.org/linux/20250914-exynos9610-devicetree-v1-0-2000fc3bbe0b@chimac.ro/20250914-exynos9610-devicetree-v1-3-2000fc3bbe0b@chimac.ro)
  para o Galaxy Tab S6 Lite (também 9610) a trata como RAM, mas é outro aparelho e não se viu teste. Não se sabe se há
  proteção por hardware, e o modem ainda está nos planos.
- **Imagem de boot:** não se achou exemplo externo. Pelo código, uns 63 MiB parecem reaproveitáveis (o último MiB é o
  log de panic), depois de confirmar que o loader não os lê com o kernel rodando.

O S7 também relata memória corrompida por áreas que o bootloader reservava só na linha de comando. No device tree lido
deste aparelho há `bcm_setup` e `reserve-fimc` com endereços; os 32 bits baixos caem em faixas já não usadas, mas essa
leitura do endereço não foi confirmada.

## O que fica de fora no troika

| Faixa | Motivo |
|---|---|
| 0xC0000000 + 512 KiB | `seclog_mem` |
| 0xD0000000 + 64 MiB | payload e log de panic |
| 0xDA000000 + 6 MiB | memória própria do UFS (0xDA000000) e trampolim de `psci_low` (0xDA400000) |
| 0xE9400000 + 4 MiB | `abox_rmem` |
| 0xEA400000 + 24 MiB | DRAM compartilhada do Wi-Fi/Bluetooth |
| 0xEC000000 + 64 MiB | framebuffer |
| 0xF0000000 a 0xFD050000 (partes) | modem, snapshot e ramoops, GNSS, CHUB |

As regiões protegidas pela TrustZone já ficam fora dos nós `memory` do device tree.

**Previsão para o aparelho**, calculada no computador com o `memmap.c` do shim e o device tree lido do aparelho (não
é o mapa que o loader verá, que ainda desconta as alocações do UEFI):

| Banco | Tamanho |
|---|---|
| 0x80000000 | 968 MiB |
| 0xC0200000 | 254 MiB |
| 0xD4000000 | 96 MiB |
| 0xDA600000 | 90 MiB |
| 0xE0E00000 | 134 MiB |
| 0xFD200000 | 46 MiB |
| **Soma, além dos 2048 MiB da janela** | **1588 MiB (3636 MiB no total)** |

## Visto no aparelho

Um `fastboot boot` (imagem SHA-256 `16dba482...`, 7 núcleos, `ram_banks=1 hello_mem=3000`; [log](logs/2026-12-28-ram-banks-usb.log)):

- `hw.memsize` = **3606 MiB** (a previsão era 3636, antes das alocações do UEFI);
- 2944 MiB escritos e conferidos, 0 palavras erradas; mais que os 2048 da janela;
- 200 processos criados e encerrados, 0 erros;
- o panic `initproc failed to start` no fim é esperado (o processo 1 sai aos 90 s), e o aparelho voltou ao fastboot.

As linhas `ram_banks:` do loader não saem pela USB; o tamanho de cada banco no aparelho não foi registrado.

## Testado no computador (QEMU `virt`, macOS)

Kernel do troika, loader e `hello`; 6 GB de RAM; a janela ficou em 0xF4000000 com três bancos abaixo dela (2742 MiB),
a mesma ordem do aparelho. `hello_mem=MB` faz o processo 1 alocar, escrever e conferir a memória.

| Argumentos | Resultado |
|---|---|
| `hello_mem=2000` (sem bancos) | `hw.memsize` 3232 MiB, 1984 MiB conferidos |
| `ram_banks=1 hello_mem=5500` | `hw.memsize` 5974 MiB, 5440 MiB conferidos, 0 erros |
| `ram_banks=1 cpus=2 hello_mem=4800` e `cpus=4 ... 5500` | 0 erros, **com a nota de depuração do `start.s` desligada** (abaixo) |
| `ram_banks=1 hello_mem=5000`, depois 200 `fork`/`exit` | 4992 MiB conferidos antes e depois, 0 erros |
| `cpus=2 ram_banks=1 hello_mem=4800`, kernel sem alteração | panic em `vm_page_grab_options` |

O panic da última linha não vem dos bancos: o `start.s` e o trampolim de `psci_low` gravam, a cada núcleo secundário,
uma nota no endereço físico fixo 0xF9D90000 (ramoops do A50). No QEMU esse endereço cai na memória do kernel (ali,
sobre a tabela de páginas do VM). No troika ele está reservado, fora do XNU e dos bancos.

Testes de host: `cc core/tests/ram_banks_test.c -o /tmp/t && /tmp/t`.

## iOS com `ram_banks=1` (2026-12-28)

Um `fastboot boot` (imagem SHA-256 `414a2b19bec9c4b3557eeb5d6a8d575c598f9a2b12c04fc9fb17f9f37da291d3`; kernel e loader da
`main` mais este branch; ramdisk e argumentos da `ios3-7n-toque`, mais `ram_banks=1`; UFS só leitura; sem GPU, `/var` na
RAM; [trecho do log](logs/2026-12-28-ram-banks-ios-usb.log)). Visto no aparelho:

- `memory 3602 MB`, 7 núcleos, tela inicial;
- pela USB: Ajustes aberto e rolado, depois duas voltas de toques em 12 ícones da tela inicial, voltando ao início;
- cerca de 7 minutos, sem panic, `SIGSEGV` ou `SIGBUS` no log; sensor mais quente visto nas amostras: 56 °C;
- `return` no fim: de volta ao fastboot, slot `b`.

Não foi medido se cada app abriu, nem quanta memória foi de fato ocupada: os bancos de baixo estão disponíveis ao XNU,
mas este teste não prova que o iOS os encheu (isso só o `hello_mem` fez).

## O que não se sabe

- O iOS com `ram_banks=1` sob pressão de memória, por muito tempo, com GPU ou `/var` persistente, e o desempenho.
- Drivers com páginas abaixo de 4 GB (antes nunca tinham): UFS, GPU, tela, Wi-Fi. No teste só a USB do log trabalhou.
- Os cerca de 660 MiB que o teste não alocou.
- A alocação contígua abaixo de 4 GB (nenhum teste a exercita).

## Repetir o teste (um `fastboot boot`, nada é gravado)

    make troika_defconfig && LC_ALL=C make kernel
    make loader-open hello SHELL=/bin/bash
    devices/troika/mkimage.sh -b boot_stock.img -o xnu-troika-ram.img -s 240 ram_banks=1 hello_mem=3000 usb_gadget=5

Esperado no log: linhas `ram_banks: ...` do loader,
`hello_mem: hw.memsize=` perto de 3600 e `hello_mem: checked MB 2944, wrong words 0` (mais que os 2048 da janela), depois `hello_mem: processes run and ended: 200, wrong words 0`.
