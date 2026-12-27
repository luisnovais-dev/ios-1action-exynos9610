# Continuar em outra máquina

Leia nesta ordem: este arquivo, [README.md](README.md) (pesquisa e hardware) e [GUIA.md](GUIA.md) (root e restauração).

## 1. Copiar à mão (nunca publicar)
A pasta local `troika/` (~3,4 GB): firmware de fábrica, imagens de boot, TWRP, Magisk, backups das partições
(contêm IMEI e calibração) e `partitions/live-fdt.dtb`. Use disco externo ou rede local.
Depois de copiar, dentro de `troika/`:

    shasum -a 256 -c SHA256SUMS
    (cd partitions && shasum -a 256 -c SHA256SUMS)

## 2. Preparar a máquina
- `git clone https://github.com/luisnovais-dev/ios-a50-exynos9610`
- adb e fastboot. No primeiro uso, autorize a depuração USB na tela do celular.
- Compilação: ver `core/docs/getting-started/building.md` (Linux ou macOS; no Windows, usar Linux/WSL2, não testado).
- Gerar as imagens do iOS e rodar no QEMU pede Linux x86-64 (`core/docs/getting-started/qemu.md`).
- IPSW **ainda não baixado**: iPhone10,3/10,6, iOS 16.5 (20F66).
- Os fontes da Apple/Mesa são obtidos pelos scripts citados no README da raiz.

## 3. Estado do aparelho (2026-12-27)
Bootloader desbloqueado; TWRP em boot_a e boot_b; Magisk em boot_b; slot ativo b; vbmeta_b sem verificação.
`adb reboot recovery` abre o TWRP.

## 4. Valores lidos do device tree
| Item | Valor |
|---|---|
| RAM | 0x80000000+0x3c800000; 0xc0000000+0x20000000; 0xe0d00000+0x1f300000; 0x880000000+0x80000000 |
| Framebuffer reservado | 0xec000000 + 0x4000000; desenho em 0xed000000, passo 4320 ([DISPLAY.md](DISPLAY.md)) |
| Toque Himax | i2c 0x13870000, endereço 0x48, IRQ gpa2-4, reset gpa1-3 (/pinctrl@11850000) |
| Teclas | gpa1-6 volume-, gpa1-5 volume+, gpa1-7 power |

## 5. Próximos passos
1. Shim, loader e kernel adaptados e imagem gerada: rodar o primeiro `fastboot boot` de [BOOT.md](BOOT.md), sem gravar.
   Não usar o instalador do A50 (INSTALL.md): é de outro aparelho. O do troika está em [INSTALACAO.md](INSTALACAO.md)
   (ainda não usado no aparelho).
2. Armazenamento, toque, GPU, Wi-Fi; depois bateria e áudio.
3. Depois de armazenamento e toque: usar os 4 GB de RAM. O XNU usa só 2 GB (o banco alto, 0x880000000), porque só
   aceita uma faixa contínua; não há argumento de boot que resolva. Os outros 2 GB estão em três pedaços abaixo de
   4 GB (968, 512 e 499 MiB), separados do banco alto por um vão grande. Exige mudar o gerenciamento de memória
   (pmap) do kernel. O A50 tem o mesmo limite.

Não verificado: se o shim inicia pelo bootloader da Motorola, onde ele desenha no framebuffer, e se a
imagem do sistema cabe em `system` (3 GB).

## Referências
- https://github.com/Scion-Project/scion-kernel e https://github.com/Scion-Project/scion-starlte
- https://github.com/wardevsa/ios-a5xelte/tree/herolte
- https://github.com/vizPilot/kernel_motorola_exynos9610 (branch twelve)
- https://github.com/vizPilot/edk2-troikane
