# Continuar em outra máquina

Para portar outro aparelho, comece em [PORTAR.md](PORTAR.md). Para retomar o troika, leia: este arquivo, [README.md](README.md) (pesquisa e hardware) e [GUIA.md](GUIA.md) (root e restauração).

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
- IPSW iPhone10,3/10,6, iOS 16.5 (20F66): cada um baixa o seu; como as imagens foram geradas: [IMAGENS.md](IMAGENS.md).
- Os fontes da Apple/Mesa são obtidos pelos scripts citados no README da raiz.

## 3. Estado do aparelho (registrado em 2026-12-27)
Depois disso `system_b` foi regravado com o sistema do iOS, então não há Android no slot b ([IOS-BOOT.md](IOS-BOOT.md)).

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
Já feito no aparelho (só pela RAM): [PORTAR.md](PORTAR.md), "O que está provado".

1. iOS com 7 núcleos e `/private/var` (o iOS já iniciou com 1: [IOS-BOOT.md](IOS-BOOT.md)). Não usar o instalador da raiz (INSTALL.md): é de outro aparelho. O do
   troika está em [INSTALACAO.md](INSTALACAO.md) (só `check-twrp` rodou no aparelho).
2. Depois do primeiro boot: toque recebido pelo iOS, tela sem rasgo, desenho na GPU, redes Wi-Fi; depois carga e áudio
   ([DRIVERS.md](DRIVERS.md), "Ordem de trabalho").
3. Usar os 4 GB de RAM. O XNU usa só 2 GB (o banco alto, 0x880000000), porque só aceita uma faixa contínua; não há
   argumento de boot que resolva. Os outros 2 GB estão em três pedaços abaixo de 4 GB (968, 512 e 499 MiB). Exige mudar
   o pmap do kernel. O A50 tem o mesmo limite.

A imagem de sistema (2 504 351 744 bytes) cabe em `system` (3 GB) e serve de raiz em `system_b` ([IOS-BOOT.md](IOS-BOOT.md)).

## Referências
- https://github.com/Scion-Project/scion-kernel e https://github.com/Scion-Project/scion-starlte
- https://github.com/wardevsa/ios-a5xelte/tree/herolte
- https://github.com/vizPilot/kernel_motorola_exynos9610 (branch twelve)
- https://github.com/vizPilot/edk2-troikane
