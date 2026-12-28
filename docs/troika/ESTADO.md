# Estado no aparelho (2026-12-28)

O que já se faz no Motorola One Action (troika) e o que falta. Tudo pela RAM (`fastboot boot`), com o sistema do iOS
gravado em `system_b`. Detalhes e logs: [IOS-BOOT.md](IOS-BOOT.md).

## Já funciona (visto no aparelho)

| O quê | Observação |
|---|---|
| iOS 16.5 até a tela inicial, 7 núcleos | `SpringBoard` em 13 a 21 s; 38 s com 1 núcleo |
| Tela pela GPU (Mesa/Panfrost, `mali=9 mali_troika=1`) ou por software | GPU fixa em 260 MHz; fluidez não medida |
| Toque físico (`himax=1`, imagem `ios3-7n-toque`) | o usuário confirmou; 48 toques no log aos 345 s. Precisão e multitoque não avaliados |
| Abrir os Ajustes, rolar e voltar ao início | feito com os comandos da USB |
| Nível da bateria no iOS | `s2mu106=1`; não comparado com o Android |
| Tecla power | acorda a tela; segurar 6 s encerra a execução |
| Log, captura de tela, toque simulado e reinício pela USB | [IOS-BOOT.md](IOS-BOOT.md#controlar-o-ios-pela-usb-sem-toque-físico) |
| UFS (leitura e autoteste de escrita), temperatura, brilho (`lcd_bl=3`), início do chip Wi-Fi | fora do iOS ([DRIVERS.md](DRIVERS.md)) |

## Pendente

| O quê | Situação |
|---|---|
| Controle de brilho no iOS | não funciona: a imagem não liga o driver (`lcd_bl=3` e o conserto dos pinos estão fora da `main`) |
| Ícone de carregando | leitura do cabo escrita (commit `d4b4d0b`, ainda fora da `main`), não testada |
| `/var` persistente | hoje na RAM; exige gravar `userdata` (apaga os dados do Android) e consertar o instalador |
| GPU com clock variável | não existe; [o que falta](GPU-DVFS.md); `mali_climb` só compila |
| Wi-Fi e Bluetooth no iOS | o chip inicia; busca de redes, conexão e Bluetooth não testados |
| Áudio, vibração, sensores, câmeras, impressão digital | sem driver |
| Carga e USB-PD | o kernel não controla a carga |
| Parada por temperatura (85 °C) | nunca exercitada |
| 4 GB de RAM | `ram_banks=1` funciona com o `hello` (3606 MiB); não testado com o iOS ([RAM.md](RAM.md)) |
| 8 núcleos no iOS | imagem antiga pronta, não iniciada |
| Modem | última etapa |
| Margens da tela | o furo da câmera cobre o relógio |

Logs do iOS: [sem GPU](logs/2026-12-28-ios5-7nucleos-usb.log), [com GPU](logs/2026-12-28-ios6-gpu-usb.log),
[com toque](logs/2026-12-28-ios7-toque-usb.log).

**Cuidados:** segurar o power por 6 s já deixou o aparelho em bootloop e trocou o slot para o `a`
(`fastboot set_active b` resolve). Para reiniciar, prefira `echo return > /dev/ttyACM0` ou volume para baixo + power.

## Continuar pelo MacBook

1. Atualize o clone: `git pull` na `main`.
2. Kernel e imagens `hello` se compilam no Mac ([BOOT.md](BOOT.md)). **As imagens do iOS só foram geradas no Linux
   x86-64** ([IMAGENS.md](IMAGENS.md)); copie as prontas pela rede local. Elas têm o `ref_fnv` do aparelho: não publicar.
3. Boot: `fastboot getvar current-slot` (deve ser `b`) e `fastboot boot xnu-troika-....img`.
4. No Mac a porta é `/dev/cu.usbmodem*`: `cat /dev/cu.usbmodem*` para o log, `echo return > /dev/cu.usbmodem*` para
   reiniciar, e `python3 core/tools/usb-shot.py -n 3 -o tela.png` para capturar a tela. No Mac isso não foi testado com o
   troika.
