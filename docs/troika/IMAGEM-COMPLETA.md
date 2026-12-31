# Primeira imagem completa (2026-12-28)

Junta na mesma imagem o que foi validado em separado. Parâmetros escolhidos pelo mantenedor.

> **A tabela abaixo é a receita de 2026-12-28 e não é a que se usa hoje:** ela fica sem o Metal (29/12) e sem o
> Bluetooth com AWDL (30/12), que dependem de outros boot-args. A receita corrente está em
> [Receita atual (2026-12-30)](#receita-atual-2026-12-30).

| Item | Argumentos |
|---|---|
| 7 núcleos, clock por carga até 2314/1950 | `cpus=7 bootcpu=4 troika_cpu=4 troika_pm_write=1 troika_cpu_sleep=1` |
| GPU com clock variável até 1053 MHz | `mali=9 mali_troika=1 mali_acpm=1 acpm_soc=9610 troika_pm=2 mali_gov=1 mali_gov_max=1053 mali_uv_most=950000` |
| 4 GB de RAM | `ram_banks=1` |
| `/var` persistente | `ufs_native_ro=0 ufs_native_write=userdata ufs_native_data=1 var_hfs=ufs_userdata_data var_save_ms=0` |
| Toque, brilho, painel, bloqueio em 30 s | `himax=1 himax_div16=1 himax_scale=15 himax_lift=1 lcd_bl=3 hx83112a=2 autolock=30` |
| Wi-Fi | `scsc=6 wifi=1` |
| Volta ao fastboot | `loader_return_after=36000` (600 min) e `restart_to=fastboot` |

Ramdisk: `root-boot-gl.apfs`. O volume do sistema do iOS não mudou. A linha de comando passou do limite antigo, então
`BOOT_LINE_LENGTH` foi de 608 para 1024 no kernel (patch 1526) e no loader, que precisam ser do mesmo commit.
Compilar exige `xnuloader/identity.h` (gerado do seu IPSW) e `drivers/wifi/hakios.scsc_ka.h`, que não vão no git.

**Visto no log do aparelho** (um boot pela RAM): iOS com SpringBoard, `memory 3594 MB, 7 cpu`, `/private/var` de
`userdata`, governador da GPU ligado, governador da CPU com o teto caindo a 75 °C ou mais (pico lido de 81 °C), painel
apagando e o chip Wi-Fi iniciando o serviço WLAN. Nenhum panic nos primeiros 90 s.

Depois, o mantenedor informou que a imagem funcionou na tela ([trecho do log](logs/2026-12-28-imagem-completa-usb.log)).

**Ainda não conferido:** uso longo; 4 GB, GPU e `/var` sob
carga. A temperatura da bateria não é vigiada.

A data (`epoch=`) é a de quando a imagem foi montada: gravada numa partição, o relógio volta a ela a cada boot.

## Receita atual (2026-12-30)

Mesma estrutura da de cima, com os avanços de 29/12 (Metal) e de 30/12 (Bluetooth e AWDL). Os argumentos do
`troika_defconfig` (`tmu9610=3 tmu_log=5 tmu_stop=85 scsc_conf=leman_s620_troika_dualfem s2mu106=1
psci_low=0xDA400000 exynos_keys=2`) entram sozinhos, e o `mkimage.sh` põe na frente
`usb_gadget_soc=exynos9610 -v isa_floor=1 wdt=0 fb_hz=55 hello_wait=90`, mais `loader_return_after=` e `epoch=`.

| Item | Argumentos |
|---|---|
| 7 núcleos, clock por carga até 2314/1950 | `cpus=7 bootcpu=4 troika_cpu=4 troika_pm_write=1 troika_cpu_sleep=1` |
| GPU com clock variável até 1053 MHz | `mali=9 mali_troika=1 mali_acpm=1 acpm_soc=9610 troika_pm=2 troika_pm_write=1 mali_gov=1 mali_gov_max=1053 mali_uv_most=950000` |
| 4 GB de RAM | `ram_banks=1` |
| `/var` persistente | `ufs_native_ro=0 ufs_native_write=userdata ufs_native_data=1 var_hfs=ufs_userdata_data var_save_ms=0` |
| Toque, brilho, painel, bloqueio em 30 s | `himax=1 himax_div16=1 himax_scale=15 himax_lift=1 lcd_bl=3 hx83112a=2 autolock=30` |
| Tela sem esticar (31/12, só compilado) | `fb_aspect=2`: imagem 1080x2338 alinhada à base, faixa preta de 182 linhas no topo e toque deslocado junto ([DISPLAY.md](DISPLAY.md#proporção-da-imagem)); sem ele, a imagem esticada de antes |
| Wi-Fi e Bluetooth (30/12) | `scsc=8 wifi=1 bt_airdrop=2 awdl_cap=1 awdl_stub=1` |
| Console pela USB | `usb_gadget=5` |
| Metal nos aplicativos (29/12) | `metal=2`, com o plugin de Vulkan ([abaixo](#o-plugin-metal-de-vulkan-3012)) |
| Armazenamento do sistema | `ufs_native=4 ufs_native_soc=exynos9610 ufs_native_ref_fnv=SEU_VALOR system_apfs=ufs_system_b` |
| Volta ao fastboot | `restart_to=fastboot`, com `-s 36000` (`loader_return_after=36000`) |

A linha de comando de 30/12 tem 786 caracteres; o limite é 1024 (`BOOT_LINE_LENGTH`, patch 1526 no kernel e no
loader, do mesmo commit). Em `core/`, com o `.config` do `troika_defconfig` e `root.apfs` sendo o ramdisk:

    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -r root.apfs -o xnu-troika.img -s 36000 \
      ufs_native=4 ufs_native_soc=exynos9610 ufs_native_ref_fnv=SEU_VALOR system_apfs=ufs_system_b \
      ufs_native_ro=0 ufs_native_write=userdata ufs_native_data=1 var_hfs=ufs_userdata_data var_save_ms=0 \
      usb_gadget=5 himax=1 himax_div16=1 himax_scale=15 himax_lift=1 lcd_bl=3 hx83112a=2 autolock=30 fb_aspect=2 \
      scsc=8 wifi=1 ram_banks=1 \
      mali=9 mali_troika=1 mali_acpm=1 acpm_soc=9610 troika_pm=2 troika_pm_write=1 mali_gov=1 \
      mali_gov_max=1053 mali_uv_most=950000 troika_cpu=4 troika_cpu_sleep=1 restart_to=fastboot metal=2 \
      bt_airdrop=2 awdl_cap=1 awdl_stub=1

`ufs_native_ref_fnv` é o do aparelho (o mesmo das imagens anteriores); não publicar o valor. A imagem de 64 MB
para gravar é a de cima completada como em [Gravação no `boot_b`](#gravação-no-boot_b).

### Ramdisk de 30/12

Base `root-wifi-bt6.apfs` (GL/Mesa, `bluetoothd` e `BlueTool`, job do `wifip2pd`), com três acréscimos:

- **FairPlay**: `sbin/fairplayd.H2`, `lib/libhakios.store.dylib`, `lib/libhakios.anisette.dylib`, as duas linhas
  novas no `etc/inject.conf` e `OS_ACTIVITY_DT_MODE=YES` em seis jobs da loja (`appstored`, `itunesstored`,
  `amsaccountsd`, `amsengagementd`, `akd`, `adid`).
- **Plugin Metal de Vulkan**: `lib/HakiosMetal.bundle/HakiosMetal`, `lib/libmetal2vulkan.dylib` e
  `lib/libhakios.vk.dylib`, os três de uma imagem montada com `METAL=vk`.
- O resto do `bt6`, inclusive o `etc/rc.jobs`, sem mudança.

### O plugin Metal de Vulkan (30/12)

`metal=2` mostra o dispositivo Metal a todo processo menos `backboardd` (`userland/src/hakios_metal_shown.c`).
O `root-wifi-bt6` traz o plugin simples de `src/HakiosMetal.m` (90 712 bytes, sem Vulkan): com ele a imagem
`completa-7` (SHA-256 `2edcb1df47de04cb61f9bae685d7f0dd7397e4c849fdf804ae37244e8c7f1005`, 55 750 656 bytes)
fez o SpringBoard e o `WallpaperKit.CollectionsPoster` caírem em ciclo (`SIGSEGV`, até nove seguidos), **só com
a interface em uso**; parado de mexer, os crashês paravam. A mesma imagem com o plugin de Vulkan deu a
`completa-7b-vk` (SHA-256 `e3437d174c1742723dc8512f6492ba403e02a628f8a985a7caf876edf36acb9a`, 65 990 656 bytes;
64 MB: `0065540327ee3187c74fd4ee2c21eb898cb171ae71206a6388b5dff017c37486`).

**Visto no aparelho** (boot pela RAM de 2026-12-30, sem gravar nada): `HakiosMetal: … Metal on Vulkan:
metal2vulkan through libmetal2vulkan.dylib` em `mediaserverd` e em `SpringBoard`, `memory 3570 MB, 7 cpu`,
`/private/var` de `userdata`, o toque classificado como `builtin` com 43 toques entregues ao iOS, GL e o
governador da GPU no ar, Wi-Fi e Bluetooth iniciando e `fairplayd.H2` subindo. **SpringBoard e
`WallpaperKit.CollectionsPoster sem nenhum crash**; ficaram fora do ciclo `Safari.History`, `appstored`,
`WebKit.GPU` e uma extensão `UIKitApplication`, que já tinham caído nas imagens anteriores. O crash do
SpringBoard não deixa relatório neste port (não há job do `ReportCrash`) nem `hakios-guard:` (o patch 1527 não
está na árvore).

**Ainda não conferido:** se os crashês do SpringBoard não voltam com uso longo da `completa-7b-vk`, e o toque,
que numa execução da `completa-7` nasceu como `accessory` (955 eventos ignorados pelo `backboardd`) enquanto
nas outras nasceu `builtin` — a causa dessa classificação não foi achada.

## Gravação no `boot_b`

2026-12-28, de um Mac (fastboot 37.0.3), com o `vbmeta_b` gravado antes com a verificação desativada
(`fastboot --disable-verity --disable-verification flash vbmeta_b vbmeta_stock.img`).

| Imagem | Resultado |
|---|---|
| 40 923 136 bytes, sem rodapé AVB | falhou 2 vezes: `Writing 'boot_b' FAILED (usb_read failed with status e00002ed)`, `reason: Last time flashing failed` |
| completada a 64 MB, com rodapé AVB (SHA-256 `97974aa3…`) | `Sending` e `Writing` com `OKAY` na primeira tentativa |

**O aparelho iniciou pela partição** (`fastboot reboot`): a porta USB apareceu em 8 s, com `memory 3594 MB, 7 cpu`,
`/private/var` de `userdata` e o governador da GPU ligado ([trecho do log](logs/2026-12-28-boot-b-usb.log)). O
mantenedor informou o boot completo.

A imagem de 64 MB é a de 41 MB, zeros até o fim da partição, o bloco `vbmeta` copiado do rodapé do `boot_stock.img`
logo depois do conteúdo e, nos últimos 64 bytes, o rodapé `AVBf` apontando para ele. O hash desse bloco não é o da
nossa imagem: só serve com o aparelho desbloqueado e a verificação desativada. O que o bootloader exige (tamanho,
rodapé ou os dois) não foi separado.

**Ligar do zero funcionou** (2026-12-28, relato do mantenedor, sem log): aparelho desligado, sem cabo, ligado pelo
power.

**Não conferido:** quantas vezes o bootloader aceita um slot que
nunca se declara bem-sucedido (se o slot voltar para `a`, `fastboot set_active b`). Para voltar ao estado anterior:
`fastboot flash boot_b boot_b_twrp_magisk.img`.

## Aplicativo novo não aparecia, e o instalador de IPA

O `SystemCheck.app` ([ios-system-check](https://github.com/xiongnemo/ios-system-check) 1.11, MIT) foi posto em
`/Applications` de um volume do sistema novo, gravado em `system_b`, e não apareceu: a lista de apps guardada no
`/var` persistente não era refeita (num boot com o `/var` na memória ele aparecia).

A solução veio do port do Redmi K40 ([hakios-alioth](https://github.com/xiongnemo/hakios-alioth), commit 9bba4d7,
MIT): `ipainstall.m`, `adhoc_sign.c` e o app IPA Installer, agora em `core/userland/` e no `build.sh`. O serviço
`com.hakios.apps` registra de novo os apps do sistema quando `/Applications` muda e registra o instalador a cada
imagem. Tudo vai no ramdisk: a `system_b` não muda.

**Visto num boot pela RAM** ([log](logs/2026-12-28-ipainstall-usb.log)): 174 apps registrados em 86 s (só no primeiro
boot depois de uma mudança), o System Check na tela inicial, o IPA Installer instalado e aberto. **Não conferido:**
instalar um IPA (por URL ou pelo Arquivos) e abrir o app instalado; o envio de IPAs pelo computador não foi ligado
(sem `apps_token=`).

**Gravado no `boot_b`** (2026-12-28): `vbmeta_b` e depois a imagem de 64 MB (SHA-256 `7279fef5…`), as duas com `OKAY`. No boot
pela partição: `memory 3594 MB`, `/private/var` de `userdata`, "175 in /Applications, as at the last rescan: nothing to
do" e o IPA Installer registrado.

## Imagem com OpenGL ES nos aplicativos (2026-12-29)

`completa-6-gl` (64 MB, SHA-256 `2d6b55f4…`), montada em 2026-12-29. Parâmetros iguais aos da tabela acima;
kernel e ramdisk da `main` `ced8330`. Difere da `completa-5-gl`, testada pela RAM ([GPU.md](GPU.md)), só na data
(`epoch=`). O Metal fica desligado. No `boot_b`, por enquanto, segue a imagem de 2026-12-28 (`7279fef5…`), que serve
para voltar atrás.

A temperatura da bateria continua sem vigilância nessa imagem: o trabalho que a lê está no branch
`claude/carga-s2mu106`, fora da `main`.

**Gravada no `boot_b`, entrou em bootloop** (2026-12-29): `vbmeta_b` e `boot_b` com `OKAY`; depois do
`fastboot reboot`, o mantenedor viu reinícios em ciclo, e a porta USB não apareceu. **A mesma imagem iniciada pela
RAM** (`fastboot boot`) ficou de pé por 3 min, com o SpringBoard no ar
([log](logs/2026-12-29-completa6-ram-usb.log)). **A causa não se sabe.**

Ao voltar para a `completa-3` (`7279fef5…`), a primeira gravação foi recusada (`validation image failed`) e a
segunda deu `OKAY`. Depois de reiniciar, a `completa-3` **ligou normal pela partição** (relato do mantenedor). O
bootloop é, portanto, da `completa-6` iniciada pelo `boot_b`, não do início pela partição em geral.

**Segunda gravação da `completa-6`** (2026-12-29, a mesma imagem): `vbmeta_b` e `boot_b` com `OKAY`, e desta vez
**ligou pela partição** (relato do mantenedor). Sem log: a porta USB não apareceu no computador em 100 s. O bootloop
da primeira vez não se repetiu e fica **sem causa conhecida**; pode voltar.
