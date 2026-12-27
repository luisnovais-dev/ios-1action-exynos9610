# Motorola One Action (troika) — root, TWRP e restauração

> Cópia do guia local. Os arquivos citados (firmware/, boot/, magisk/, twrp/, partitions/) **não estão no repositório**: copie a pasta `troika/` para a máquina e rode os comandos a partir dela.

Guia para uma IA ou pessoa repetir ou desfazer o procedimento. Registrado em 2026-12-27.
Caminhos relativos a esta pasta. Rode os comandos a partir dela.

## Regras para a IA
- Peça autorização explícita antes de gravar, apagar, desbloquear ou bloquear qualquer coisa.
- Confira antes: `product: troika`, slot ativo (`fastboot getvar current-slot`), versão (`ro.build.display.id`).
- Nunca bloqueie o bootloader com imagem modificada.
- `partitions/` contém IMEI e dados de calibração deste aparelho: não publicar, não usar em outro.

## Aparelho
XT2013-1, carrier retbr, Exynos 9610, 4 GB, A/B (usado: slot b), Android 11, RSBS31.Q1-48-36-26.

## Arquivos
| Pasta | Conteúdo |
|---|---|
| firmware/ | Pacote completo de fábrica (RETEU, mesma build e mesmo modem), flashfile.xml |
| boot/ | boot_stock.img, boot_magisk.img, vbmeta_stock.img |
| magisk/ | Magisk-v31.1.apk |
| twrp/ | TWRP 3.7.0_9-0 (.img e instalador .zip) |
| partitions/ | Cópia das partições com root (SHA256SUMS), feita DEPOIS do root e ANTES de instalar o TWRP; live-fdt.dtb |

Em partitions/: `boot_b.img` = Magisk; `vbmeta_b.img` = verificação desativada; o slot a não foi gravado por nós.
Para o original use boot/boot_stock.img e boot/vbmeta_stock.img.

**Recovery original:** este aparelho não tem partição recovery; ele fica no ramdisk de boot_a/boot_b.
O backup do recovery são essas imagens (boot/boot_stock.img e partitions/boot_a.img).

## Fazer root
1. Desbloquear (APAGA TUDO): `fastboot oem get_unlock_data` → site da Motorola → `fastboot oem unlock CHAVE` (duas vezes).
2. `adb install magisk/Magisk-v31.1.apk`
3. `adb push boot/boot_stock.img /sdcard/Download/boot.img`; no app: Instalar → Patch firmware/image → Select from storage.
4. `adb pull /sdcard/Download/magisk_patched-*.img boot/boot_magisk.img`
5. `adb reboot bootloader`
6. `fastboot --disable-verity --disable-verification flash vbmeta_b boot/vbmeta_stock.img`
7. `fastboot flash boot_b boot/boot_magisk.img` e `fastboot reboot`
8. No app: SuperUsuário → Grant Superuser → Shell. Testar: `adb shell su -c id`.

O passo 6 é obrigatório: sem ele o passo 7 falha com "validation image failed".
Neste aparelho não foi preciso apagar dados.

## Desfazer o root
```
fastboot flash vbmeta_b boot/vbmeta_stock.img
fastboot flash boot_b boot/boot_stock.img
fastboot reboot
```
O boot original já foi restaurado assim uma vez; a restauração do vbmeta ainda não foi testada.
Se não iniciar, pode ser necessário `fastboot -w` (apaga tudo).

## TWRP
- Temporário (só memória): `fastboot boot twrp/twrp-3.7.0_9-0-troika.img`.
  Falhou ("Booting FAILED") antes do vbmeta desativado; funcionou depois.
- Permanente: no TWRP, Install → /sdcard/Download/twrp-installer-3.7.0_9-0-troika.zip.
  Segundo a página oficial, grava no boot dos DOIS slots. Depois conferir o root e, se sumiu, regravar o Magisk.
- Remover o TWRP: gravar de volta boot_stock.img (ou partitions/boot_a.img em boot_a) conforme acima.
- Format Data / `fastboot -w` não são exigidos de início. Só em caso de bootloop, com autorização.

## Estado depois de instalar o TWRP (2026-12-27)
O instalador alterou boot_a e boot_b e removeu o Magisk (o próprio TWRP avisou).
- boot/boot_a_twrp.img, boot/boot_b_twrp.img: boots com TWRP, sem root.
- boot/boot_b_twrp_magisk.img: boot_b com TWRP + Magisk (gravar em boot_b).
Para o root voltar: `fastboot flash boot_b boot/boot_b_twrp_magisk.img`.
Gravado e testado em 2026-12-27: Android inicia e `su -c id` devolve uid=0. É o estado atual do aparelho.
`adb reboot recovery` abre o TWRP instalado, com root.

## Restaurar o firmware completo (APAGA TUDO)
Extrair o zip de firmware/ para uma pasta. Conferir os MD5 contra flashfile.xml. Comandos informados pelo usuário:
```
fastboot flash pit diskmap.pit
fastboot flash fwbl1 fwbl1.img
fastboot flash ldfw_a ldfw.img
fastboot flash ldfw_b ldfw.img
fastboot flash keystorage_a keystorage.img
fastboot flash keystorage_b keystorage.img
fastboot flash bootloader_a bootloader.img
fastboot flash bootloader_b bootloader.img
fastboot flash modem_a modem.bin
fastboot flash vbmeta_a vbmeta.img
fastboot flash oem_a oem.img
fastboot flash oem_b oem_other.img
fastboot flash logo_a logo.bin
fastboot flash dtbo_a dtbo.img
fastboot flash boot_a boot.img
fastboot flash system_a system.img_sparsechunk.0
fastboot flash system_a system.img_sparsechunk.1
fastboot flash system_a system.img_sparsechunk.10
fastboot flash system_a system.img_sparsechunk.11
fastboot flash system_a system.img_sparsechunk.2
fastboot flash system_a system.img_sparsechunk.3
fastboot flash system_a system.img_sparsechunk.4
fastboot flash system_a system.img_sparsechunk.5
fastboot flash system_a system.img_sparsechunk.6
fastboot flash system_a system.img_sparsechunk.7
fastboot flash system_a system.img_sparsechunk.8
fastboot flash system_a system.img_sparsechunk.9
fastboot flash system_b system_other.img_sparsechunk.0
fastboot flash system_b system_other.img_sparsechunk.1
fastboot flash system_b system_other.img_sparsechunk.2
fastboot flash vendor_a vendor.img
```
Complementos (do flashfile.xml e deste aparelho, não testados):
- A lista omite `system_other.img_sparsechunk.3` → `fastboot flash system_b system_other.img_sparsechunk.3`.
- O pacote grava o slot a: depois rodar `fastboot --set-active=a`.
- O flashfile.xml termina com `fastboot erase userdata`.
- Os blocos de system seguem a mesma ordem do flashfile.xml.

## Fontes
- https://xdaforums.com/t/stock-android-11-motorola-one-action.4333227/ (restauração)
- https://xdaforums.com/t/twrp-magisk-root-your-motorola-one-action.3975883/ (root)
- https://twrp.me/motorola/motorolaoneaction.html
- https://mirrors-obs-2.lolinet.com/firmware/lenomola/2019/troika/official/RETBR/ (firmware)
(O XDA recusa leitura automática; o conteúdo veio de trechos colados pelo usuário.)

Relato de usuário (sfoot13), NÃO testado: instalar o zip do TWRP pelo app Franco Kernel, `fastboot -w`,
Recovery, Format Data, reaplicar Magisk e Disable_Dm-Verity_ForceEncrypt.zip. Apaga tudo.
