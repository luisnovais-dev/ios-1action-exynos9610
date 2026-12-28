# Wi-Fi e Bluetooth no troika

Mesmo chip e mesmos endereços do A50: SCSC S620 (mx140) no próprio Exynos 9610. Driver:
`core/drivers/wifi/hakios.scsc.c`, ligado pelo boot-arg `scsc=N`. **Nada disto rodou no troika.** Em 2026-12-27 o
kernel (`troika_defconfig`, com o driver) e o loader compilaram.

## O que difere do A50

| Item | troika | O que foi feito |
|---|---|---|
| `abox_rmem` | só 4 MB em 0xE9400000 (no A50, 40 MB) | o loader reserva 0xEA400000 + 24 MB (memória com o chip e palavra de guarda) |
| `.hcf` | `/vendor/etc/wifi/mx140/conf/leman_s620_troika_dualfem/` | script de extração; `scsc_conf=` para ler do `vendor` |
| Base regulatória | não há `slsi_reg_database.bin` no `vendor` | regra fixa: canais 1 a 11, 20 dBm (`a50-scsc-country.py --2g4`) |
| Endereço Wi-Fi | `androidboot.wifimacaddr` nos bootargs de fábrica | o script grava `core/fw-wifi/mac.info` a partir do seu `live-fdt.dtb` |
| Configuração | | `CONFIG_HAKIOS_SCSC`, `WIFI_STA`, `BCM4361_BT` (nó de Bluetooth do iOS), como no A50 |

Nenhuma partição é escrita. Do `vendor`, só leitura.

## Extrair os arquivos

    cd core
    tools/troika-scsc-fw.py /caminho/troika/firmware/XT2013-1_TROIKA_*.xml.zip \
        --dtb /caminho/troika/partitions/live-fdt.dtb --country BR \
        --kernel /caminho/kernel_motorola_exynos9610

`core/fw-scsc/` e `core/fw-wifi/` ficam fora do git. Não publicar, nem imagens feitas com eles.

`--kernel` é o fonte GPL do aparelho ([vizPilot](https://github.com/vizPilot/kernel_motorola_exynos9610), branch
`twelve`), de onde sai o `scsc_ka.bin` (`platform_mif_9610.c`). **Ainda não foi baixado**: a extração de `ka_patch[]`
desse fonte não foi testada, e sem o arquivo `scsc=3` em diante não começa. O resto do script foi testado com o
firmware de fábrica.

## Primeiro teste: `scsc=1` (só leitura)

Serve a imagem `hello`, sem armazenamento e sem firmware. Como argumentos dados ao `mkimage.sh` substituem os da
configuração, repita os de sempre:

    cd core
    make loader-open                 # o loader também mudou (reserva a memória do chip)
    make troika_defconfig && LC_ALL=C make kernel
    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika-scsc.img \
        tmu9610=3 tmu_log=5 exynos_keys=2 scsc=1
    fastboot boot xnu-troika-scsc.img

Só `fastboot boot`, nunca `flash`. Ler o log no TWRP como em [BOOT.md](BOOT.md). Esperado:

| Linha | Significado |
|---|---|
| `scsc: the SCSC S620 (Wi-Fi, Bluetooth), 1 step(s)` | o driver entrou |
| `scsc: 1: PMU WLBT_CTRL_NS (0x11860050) = ...` e as outras dez | o PMU responde |
| `scsc: 1: WLBT is powered` / `not powered` | estado deixado pelo bootloader |

Anote os valores. O `scsc=1` não toca no mailbox (no A50 essa leitura, com o chip desligado, travou o aparelho).

## Segundo teste: `scsc=2` (liga a energia do chip)

Mesma imagem com `scsc=2`. Depois de 20 s, liga o WLBT sem iniciar o processador dele e lê o mailbox. Esperado:
`scsc: 2: the mailbox answers with WLBT powered`. Se travar, segure power: a imagem estava só na RAM. A palavra de
guarda em 0xEBBFF000 evita repetir o passo se a RAM sobreviver ao reinício (não confirmado na Motorola).

## O que ainda depende do armazenamento

| Passo | Precisa de |
|---|---|
| `scsc=1`, `scsc=2` | nada além do `hello` |
| `scsc=3` a `5` (firmware, serviço WLAN, uma varredura) | `scsc_ka.bin` em `fw/` da imagem pequena; `mx140.bin` e `.hcf` em `fw/` **ou** no `vendor` (UFS testado, `ufs_native=4 ufs_native_soc=exynos9610 ufs_native_ro=1`, [UFS.md](UFS.md)) |
| `scsc=6` (en0, redes, WPA2) e Ajustes do iOS | sistema iOS instalado (`userdata`/`system`) e a imagem pequena de `userland/build.sh` |
| `scsc=7`, `8` (Bluetooth) | o mesmo; `8` com `bluetoothd` precisa do iOS |

A imagem `hello` não tem `fw/`: mesmo com o UFS funcionando, falta um lugar para o `scsc_ka.bin`, que não está no
`vendor`. A leitura de `mx140.bin` e dos `.hcf` pelo `vendor` (`scsc_conf=`, já no `troika_defconfig`) também não foi
testada. O `vendor` gravado pelo firmware é `vendor_a`; o driver procura `vendor`, `vendor_a`, `vendor_b`.

## Pendências

- Bluetooth usa um endereço de diagnóstico (`02:50:...`) no BHCS; o de fábrica está em `androidboot.btmacaddr` e
  ainda não é usado.
- Só 2,4 GHz, como no A50.
