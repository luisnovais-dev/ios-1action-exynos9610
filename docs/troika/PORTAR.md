# Portar para um aparelho sem Qualcomm (e sem UEFI)

Passo a passo tirado do port do Motorola One Action (troika, Exynos 9610). Os guias de
[core/docs/porting](../../core/docs/porting/index.md) partem de um Qualcomm com UEFI; aqui não há nenhum dos dois: um
*shim* de boot faz o que o UEFI faria. O porquê de cada escolha e o que falhou: [DECISOES.md](DECISOES.md).

## O que está provado, e o que não está

No troika, no aparelho, só pela RAM (`fastboot boot`), em 2026-12-27 e 28:

| Confirmado no aparelho | Log |
|---|---|
| **iOS 16.5 iniciado até a tela inicial sobre `system_b` (1 núcleo, renderização por software, `/var` na RAM, sem toque)** | [IOS-BOOT.md](IOS-BOOT.md) (log fora do repositório) |
| bootloader da Motorola → shim → loader → XNU 22.5 → `Hello from user space on Darwin!`, com o `userland/hello` como PID 1, no lugar do `launchd` (nesse teste o `launchd` da Apple não rodou) | [console](logs/2026-12-27-primeiro-hello-console.log), [dmesg](logs/2026-12-27-primeiro-hello-dmesg.log) |
| 2, 4, 7 e 8 núcleos | [2](logs/2026-12-27-smp-2-console.log), [4](logs/2026-12-27-nucleos-4-console.log), [7](logs/2026-12-27-nucleos-7-console.log), [8](logs/2026-12-27-nucleos-8-console.log) |
| temperatura do SoC (sensores 0 e 2) | [log](logs/2026-12-27-tmu-console.log) |
| teclas (volume+, volume-, power) | [log](logs/2026-12-27-teclas-console.log) |
| toque Himax lido, coordenadas certas | [log](logs/2026-12-27-toque-1-console.log) |
| toque publicado em `/dev/hakios-touch`; arraste no barramento rápido (8,2% das leituras com checksum errado) | [publicação](logs/2026-12-27-toque-2-console.log), [arraste](logs/2026-12-28-toque-3-console.log) |
| UFS: controlador, tabelas de partições | [A](logs/2026-12-27-ufs-a-console.log), [B](logs/2026-12-27-ufs-b-console.log) |
| UFS: autoteste de escrita em `userdata`, recusas nas outras | [log](logs/2026-12-27-ufs-escrita-console.log) |
| UFS: leitura até 171 MB/s com 7 núcleos, 95 com 1 (uma execução de cada) | [resultados](UFS-BENCH-RESULTADOS.md) |
| carga de cerca de 90 s com 7 núcleos e reinício sozinho após travamento | [resultados](SMP-RESULTADOS.md) |
| GPU: testes 1 a 5, dois jobs a 260 MHz (nada desenhado) | [resultados](GPU-RESULTADOS.md) |
| energia: leitura do PMIC e dos clocks; o `fvp` anexa, mas `GET` devolve 0 kHz | [resultados](ENERGIA-RESULTADOS.md) |
| sonda do flip (27 quadros em 500 ms) e brilho (`lcd_bl=3`) | [flip](logs/2026-12-28-14-brilho1-console.log), [brilho](BRILHO-RESULTADOS.md) |
| medidor de bateria lido (não comparado com o Android) | [log](logs/2026-12-28-04-bateria-console.log) |
| log do kernel por USB (`usb_gadget=5`), lido num PC | [USB.md](USB.md), [log](logs/2026-12-28-usbE-serial.log) |
| Wi-Fi: o chip e o serviço WLAN iniciam (`scsc=3`; o código usado, commit 3f3d352, **não está na `main`**) | [log](logs/2026-12-28-wifi4-console.log) |

Resumo de cada teste: [PRIMEIRO-BOOT.md](PRIMEIRO-BOOT.md) (boot e núcleos), [TEMPERATURA.md](TEMPERATURA.md),
[TECLAS.md](TECLAS.md), [TOQUE-TESTE.md](TOQUE-TESTE.md) e [UFS.md](UFS.md).

**Só compila ou foi testado no computador:** o instalador ([INSTALACAO.md](INSTALACAO.md), do qual só `check-twrp`,
que apenas lê, rodou no aparelho).

**Não feito ou não sabido no troika:** no iOS já iniciado, toque, GPU, `/private/var` no UFS e 7 núcleos, troca de
quadros sem rasgo com algo desenhando, desenhar com a GPU, subir clocks, redes Wi-Fi e Bluetooth, áudio, carga da
bateria, usar os 4 GB de RAM (o XNU usa 2).

**O que isso diz sobre outro chipset.** A evidência própria é de **um SoC** (Exynos 9610, o mesmo do Galaxy A50 de
onde o port veio) em **outra placa e outro bootloader**. Ela mostra que o método não depende de Qualcomm nem de UEFI,
não que qualquer SoC funcione. Outros projetos relatam ports para Exynos 7580 e 8890
([REFERENCIAS.md](REFERENCIAS.md)) e MediaTek ([TOQUE.md](TOQUE.md)); não os verificamos.

### Outros chips no repositório de origem

**Relatado pelo projeto de origem, não verificado por nós.** O estado é o que cada `device.conf` declara (páginas em
[core/docs/devices](../../core/docs/devices/index.md)).

| Aparelho | SoC | Como inicia | Declarado |
|---|---|---|---|
| [POCO X5 Pro 5G](../../core/docs/devices/redwood.md) | Qualcomm SC7280 | UEFI | tela, toque, 8 núcleos, GPU, armazenamento, áudio, Wi-Fi funcionam |
| [Galaxy S9](../../core/docs/devices/starlte.md) | Exynos 9810 | UEFI | tela, toque, armazenamento, Wi-Fi funcionam; CPU (6 núcleos) e GPU parciais |
| [Galaxy A50](../../README.md) | Exynos 9610 | shim, sem UEFI | o README da raiz relata até o SpringBoard; o [device.conf](../../core/devices/a50/device.conf) está mais atrasado (quase tudo ausente) |
| [Pixel 10](../../core/docs/devices/frankel.md) | Google Tensor G5 | shim, sem UEFI | tela e CPU parciais: tela escrita e não vista, 8 núcleos só no QEMU |
| [Galaxy S9+](../../core/docs/devices/star2lte.md), [Note9](../../core/docs/devices/crownlte.md) | Exynos 9810 | UEFI emprestado do S9 | nada visto no aparelho |
| [QEMU virt](../../core/docs/devices/qemu.md) | nenhum | UEFI | funciona (sem GPU) |

Ou seja: há relatos do projeto de origem em Qualcomm e em Exynos; fora dessas famílias (Tensor) o que está declarado é
parcial. Cada SoC novo ainda exige o seu próprio levantamento.

## Antes de começar: serve o seu aparelho?

| Precisa | No troika | Se faltar |
|---|---|---|
| bootloader desbloqueável que aceite imagem de boot sua | sim | não há port |
| rodar da RAM (`fastboot boot` ou equivalente) | sim, depois de desativar a verificação do `vbmeta` | cada teste grava uma partição: tenha recovery e imagem original |
| núcleos ARMv8 64 bits | ARMv8.0: `isa_floor=1` | ARMv7 está fora |
| GIC e timer genérico ARM | GICv2 | o loader precisa conhecer o controlador |
| um framebuffer que o bootloader deixe ligado | 0xED000000 | precisará de log serial ou só ramoops |
| armazenamento com driver aqui | UFS do Exynos | driver novo (eMMC não foi verificado) |
| fonte GPL do kernel do fabricante e firmware de fábrica | sim | engenharia reversa |

É preciso aceitar perder o Android do aparelho. Máquina: [building.md](../../core/docs/getting-started/building.md).

## 1. Levantar o aparelho (só leitura)

Antes: baixe o firmware de fábrica, copie as partições de identidade e calibração e guarde tudo **fora do
repositório**. Root e restauração no troika: [GUIA.md](GUIA.md).

| Levantar | De onde | Por que |
|---|---|---|
| device tree vivo | `adb shell su -c 'cat /sys/firmware/fdt' > live.dtb`, depois `dtc` | RAM, reservas, GIC, timer, `compatible` e `model`, pinos |
| reservas de memória | `reserved-memory` | o que o XNU nunca pode usar |
| ramoops **em uso** | `/sys/module/ramoops/parameters/*` | o device tree pode ter mais de um nó ([RAMOOPS.md](RAMOOPS.md)) |
| painel realmente montado | sysfs e `dmesg`, não só o DT | o DT do troika aponta outro painel ([README.md](README.md)) |
| framebuffer do bootloader | registradores do display; desmontagem do bootloader | endereço, passo, modo comando ou vídeo ([DISPLAY.md](DISPLAY.md)) |
| cabeçalho do `boot.img` | versão, endereços, DTB, ramdisk | empacotar a sua imagem |
| partições | `/dev/block/by-name`, tamanhos | lista de proibição e destino |
| chips (toque, PMIC, áudio...) | DT, `dmesg`, fonte GPL | [DRIVERS.md](DRIVERS.md). Um nó no DT não prova que o chip existe |

Faça uma tabela "seu aparelho x o mais parecido já portado", como a de [README.md](README.md).

## 2. Sonda antes do XNU

[`tools/troika-probe`](../../tools/troika-probe/README.md): sem kernel, mostra na tela o nível de exceção, o DTB,
`CNTFRQ_EL0`, os watchdogs e o endereço que o display lê. Copie, troque os endereços, teste no QEMU e depois
`fastboot boot`. Resultado do troika: [SONDA.md](SONDA.md).

**Pronto quando** você tem, lido no aparelho: EL de entrada, frequência do timer, endereço e passo da tela, qual
watchdog chega armado e como reiniciar.

## 3. Ter um log antes de precisar dele

A tela some no reinício. Grave o log do shim e do loader na RAM do ramoops e leia no **primeiro** Linux que iniciar
(TWRP ou Android com root) em `/sys/fs/pstore`. Confirme o endereço em uso antes; calcule a zona de console como em
[BOOT.md](BOOT.md). **Pronto quando** um texto seu aparece em `console-ramoops-0` depois de um reinício.

## 4. Shim de boot (no lugar do UEFI)

[`core/devices/a50/soc/shim`](../../core/devices/a50/soc/shim/shim.c) recebe o controle do bootloader em EL1, lê o
device tree, para os watchdogs, liga a MMU, monta o mapa de memória, abre o framebuffer e entrega o loader. Para outra
placa (no troika, tudo sob `board_troika`):

- como reconhecer o aparelho (o troika tem o mesmo `compatible` do A50: distingue pelo `model`);
- framebuffer fixo (endereço, largura, altura, passo);
- frequência do timer se `CNTFRQ_EL0 = 0` (26 MHz);
- onde pôr o payload sem cair em região reservada (o do A50 caía no modem);
- watchdogs, endereço do log, regiões extras a reservar.

Acrescente o seu device tree ao teste do shim (`make -C core/devices/a50/soc/shim test`, árvore em `tests/`).
SoC sem relação com este pede outro shim; este serve de modelo, e `socs/lga` é outro caso citado em
[mkxnuimg.py](../../core/mkxnuimg.py).

## 5. Plataforma no loader

Em [`core/xnuloader/loader.c`](../../core/xnuloader/loader.c), uma `struct platform` (veja `platform_troika`): faixa de
I/O, GIC, núcleos e MPIDRs, timer, framebuffer, ramoops, reinício (PMU), watchdogs, partição de dados e `keep_out`
(todas as reservas do DT). Se o `compatible` repete outro aparelho, venha **antes** dele na lista e compare o `model`.
Não copie o que é do fabricante do outro (no troika: não escrever `INFORM2/3`, que são da Samsung).

## 6. Configuração e imagem

- `core/devices/<nome>/`: `device.conf`, defconfig e um fragmento que **deixa fora todo driver com pinos de outro
  aparelho** ([troika.config](../../core/devices/troika/configs/troika.config)). No troika, `torch=1` do A50 acionaria o
  reset do toque e `vib=1`, um pino de interrupção.
- `mkimage.sh` e o empacotamento em `mkxnuimg.py`: o formato que o **seu** bootloader aceita. A imagem leva ramdisk e
  DTB do seu boot de fábrica: nunca publicar.
- Confira o caminho no QEMU. Ele não tem o seu SoC: vale até o `smc` do PSCI.

## 7. Primeiro boot

Um núcleo, armazenamento somente leitura, watchdog não armado, PID 1 = `userland/hello`, posto em `/sbin/launchd` (nenhum binário da Apple). Comandos e
o que esperar linha a linha: [BOOT.md](BOOT.md). Câmera pronta; **nunca `fastboot flash`**.

**Pronto quando** o `hello` aparece e o log sai no pstore. Resultado do troika: [PRIMEIRO-BOOT.md](PRIMEIRO-BOOT.md).

## 8. Os outros núcleos

`cpus=N bootcpu=K`, subindo aos poucos (2, 4, todos).

- `psci_low=` (um trampolim em RAM livre abaixo de 4 GB): vem do port do A50, onde o EL3 da Samsung guarda só 32 bits
  da entrada do `CPU_ON` ([README do A50](../../core/devices/a50/README.md)). No troika funcionou **com** `psci_low`;
  sem ele o segundo núcleo não entrou, embora o `CPU_ON` responda 0 ([log](logs/2026-12-28-psci-sem-low-console.log)).
  Isso é compatível com o mesmo limite no EL3 da Motorola, sem prová-lo ([SMP.md](SMP.md)).
- Visto no troika: o EL3 não entregou o `context_id` em `x0` ([log](logs/2026-12-27-smp-1-console.log),
  [DECISOES.md](DECISOES.md)).

## 9. Drivers, um por vez

Ordem usada no começo: temperatura (antes de qualquer subida de clock), teclas, toque, armazenamento. Para cada um:

1. achar no seu DT e na fonte GPL os fatos (endereço, pinos, IRQ); **não copiar código GPL** para `core/drivers`, que é
   APSL 2.0 ([TOQUE.md](TOQUE.md), "Licença");
2. nada acontece sem o boot-argument ([drivers.md](../../core/docs/porting/drivers.md));
3. primeira versão só lê, em etapas (`himax_steps=N`, `ufs_native_step=1`), dizendo no log onde parou;
4. o que dá para interpretar fora do aparelho ganha teste no computador;
5. um teste por vez; resultado, hash da imagem e log no documento do driver.

## 10. Proteger o armazenamento antes de escrever

Um erro aqui apaga IMEI e calibração. Antes da primeira escrita ([UFS.md](UFS.md)):

- somente leitura por padrão;
- lista de **permissão** por nome exato de partição, além da lista de proibição;
- as partições **do seu aparelho** na proibição (os nomes mudam de fabricante para fabricante);
- janela de blocos conferida no controlador;
- teste no computador (`core/tools/ufs-guard-test.sh`), depois ler o controlador, depois as tabelas, e só então o
  autoteste de escrita numa partição que pode ser perdida;
- o identificador do aparelho (`ufs_native_ref_fnv`) nunca vai para o repositório.

## 11. O iOS

Imagens a partir do **seu** IPSW ([qemu.md](../../core/docs/getting-started/qemu.md), [IMAGENS.md](IMAGENS.md)),
sistema numa partição e `/private/var` noutra ([INSTALACAO.md](INSTALACAO.md)). No troika o iOS iniciou com o
sistema em `system_b`; `/private/var` no UFS ainda não tem resultado registrado ([IOS-BOOT.md](IOS-BOOT.md)).

## Antes de publicar

Nenhum IMEI, número de série, MAC, `ufs_native_ref_fnv`, caminho da sua máquina ou endereço de rede; nada da Apple nem
do fabricante. Revise os logs: o `annotate` do pstore pode trazer o número de série.
