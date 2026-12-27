# Sonda de boot do troika

Programa mínimo, sem XNU, para ver no aparelho como o bootloader da Motorola entrega o controle.
**Ainda não rodou no celular**; só no QEMU (EL1 e EL2), com os registradores do Exynos desligados.

    cd tools/troika-probe
    make image STOCK=../../troika/boot/boot_stock.img     # out/probe-boot.img
    make qemu-test                                        # out/screen-el*.png
    adb reboot bootloader
    fastboot boot out/probe-boot.img                      # roda da RAM, não grava nada

Na tela, por 60 s: barras vermelha, verde e azul (da esquerda para a direita), nível de exceção, endereço de carga,
device tree, ramdisk, se a linha de comando da imagem chegou, watchdogs e o endereço que o display lê. Fotografe.
Depois o aparelho reinicia sozinho (escrita no SWRESET do PMU, não confirmada na Motorola).

| O que se vê | O que indica |
|---|---|
| relatório completo | o boot funciona e o framebuffer é 0xED000000 |
| faixa magenta no topo, sem texto | a varredura começa em 0xEC000000 |
| nada na tela, reinício após cerca de 60 s | o código rodou, o endereço da tela está errado |
| `fastboot` recusa a imagem ou volta na hora | formato ou carga a investigar |
| travado | segure Power até reiniciar |

Uma cópia do texto vai para a RAM do pstore (0xF9C10000); não está confirmado que o TWRP a mostre.

A ideia da sonda antes do XNU vem de [wardevsa/ios-a5xelte](https://github.com/wardevsa/ios-a5xelte/tree/herolte)
e [orhunnx/ios-a5xelte](https://github.com/orhunnx/ios-a5xelte). O código é próprio; a fonte é a font8x8 (domínio
público), a mesma do shim.
