# Resultados no aparelho (2026-12-27)

## Conferência no TWRP (`troika-install.sh --execute check-twrp`, só leitura)
- Passou: produto, TWRP, tamanhos de `boot_b`, `system_b` e `userdata`, todas em `sda`.
- `userdata`: 29046503 blocos de 4096 (para `mkdatavol.py --userdata`).
- `vbmeta_b`: verificação desativada.
- `ufs_native_ref_fnv`: anotado só localmente (identifica o aparelho); rode `check-twrp` para obtê-lo.

## Sonda (`tools/troika-probe`, `fastboot boot`, nada gravado)
Imagem `probe-boot.img`, SHA-256 `d44d05a248eeec3a397155a74bf4064a3b088c8694fd83e40c15ad2ce6fa6856`.
Compilada no macOS com `OBJCOPY=/opt/homebrew/opt/llvm/bin/llvm-objcopy`. **Sem teste no QEMU** (não instalado).

| Tentativa | fastboot | O que aconteceu |
|---|---|---|
| 19:22:46 | `Sending OKAY`, `Booting OKAY` | observado na tela: reiniciou em cerca de 1 s. Depois não apareceu no adb por alguns minutos |
| 19:24:44 | `Sending OKAY`, `Booting OKAY` | voltou ao Android (adb em 33 s, incluindo o boot do Android); a sonda não esperou os 60 s |

Antes da 2ª: `current-slot: b`, `slot-successful` a/b Yes, `slot-retry-count` a/b 6.

No Android depois da 2ª: `/sys/fs/pstore/console-ramoops-0` não tem texto da sonda (traz o log da sessão Linux
anterior). Isso **não prova** que a sonda não rodou: a zona do console pode não ser o início de 0xF9C10000.
`ro.boot.bootreason=reboot` não ajuda a distinguir.

## Observação posterior
O usuário confirmou que **a sonda apareceu na tela** por menos de 1 s nas tentativas (sem foto nem vídeo).
Portanto o bootloader aceita o pacote e o código roda; não se sabe o que exatamente foi desenhado.
O teste de controle com o kernel de fábrica deixa de ser necessário.

## Relatório lido na tela (foto do usuário, 19:28:57, sonda normal)
| Linha | Valor |
|---|---|
| exception level | 1 |
| load address | 0x80080000 |
| device tree | 0x8a000000, tamanho 0x35279 |
| MIDR / MPIDR | 0x410fd034 (Cortex-A53) / 0x80000000 |
| CNTFRQ | **0** |
| SCTLR | 0x30c5183a (MMU e cache de dados desligados) |
| WTCON cluster0 / cluster1 | 0x8000 / **0x8021 (armado)** |
| bootargs | 0x49e bytes; a linha de comando da imagem **é repassada** |
| initrd | 0x84000000 a 0x84ae8307 |

Barras vermelha, verde e azul visíveis e texto reto: **framebuffer em 0xED000000, passo 4320, confirmado**.
As linhas do DMA do display não aparecem nesse quadro (causa não determinada).

## Causa do reinício
Com `CNTFRQ_EL0 = 0` a espera da sonda terminava na hora e ela escrevia o SWRESET. Logo o **SWRESET do PMU
(0x11860400) funciona** na Motorola. Corrigido usando 26 MHz (`clock-frequency` do timer no device tree).
A variante `-DMIN` não é mais necessária.

## Para o port
- `shim.c` pula todas as esperas quando CNTFRQ é 0 (`efi_stall`, `spin_ms`, parada de 10 s): usar 26 MHz como reserva.
- `loader.c` já tem `timer_hz = 26000000` na plataforma a50.
- O watchdog do cluster 1 chega armado: o shim precisa pará-lo cedo.
- `scion.fb=0xed000000,1080,2520,4320` pode ser passado pela linha de comando da imagem.

## Sonda corrigida (19:31:52): execução completa
Imagem `6a73aeaca62972af7359581d9af2203b32b92b8ed16962ce3fdb547977414a0e`. Relatório, 15 s, leituras do display,
60 s e reinício; voltou ao Android em 110 s. Nada gravado.

| Registrador | Lido |
|---|---|
| IDMA_BASE_Y em 0x14881040 | **0xed000000** (o framebuffer que o display varre) |
| IDMA_BASE_Y em 0x14882040, 0x14883040, 0x14884040 | 0 |
| DPU SysMMU CTRL (0x14820000) | **0** (desligado) |

Isso confirma no aparelho a análise de [DISPLAY.md](DISPLAY.md): endereço, IDMA usado e SysMMU desligado.
As leituras do display não travam e a barra de contagem aparece: o timer anda a 26 MHz.

Observado e **não explicado**: faixas verticais fracas na metade de baixo, à esquerda, nas duas fotos, numa
área que a sonda pintou de preto. Ver se aparecem também no Android ou no fastboot com tela escura.
