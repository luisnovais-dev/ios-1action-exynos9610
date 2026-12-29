# Primeira imagem completa (2026-12-28)

Junta na mesma imagem o que foi validado em separado. Parâmetros escolhidos pelo mantenedor.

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
