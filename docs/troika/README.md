# Port de iOS para o Motorola One Action (troika) — estado da pesquisa

**Continuar o desenvolvimento:** [um roteiro e um prompt por tópico](sessoes/README.md).

Atualizado em 2027-01-01. O iOS 16.5 roda no aparelho com 7 núcleos, GPU e toque (8 núcleos numa branch de teste). **O que funciona e o que falta:
[ESTADO.md](ESTADO.md).**

[IOS-BOOT.md](IOS-BOOT.md) · [PORTAR.md](PORTAR.md) (o que está provado e como portar) · [DECISOES.md](DECISOES.md) · [BOOT.md](BOOT.md) ·
[CONTINUAR.md](CONTINUAR.md) · [GUIA.md](GUIA.md) (root e restauração) · [METAL.md](METAL.md)

As seções abaixo são a pesquisa feita antes do primeiro boot; o que já foi visto no aparelho está em [PORTAR.md](PORTAR.md).

## Objetivo
Aparelho só de testes, sem dados: **perder o Android é aceitável**. Foco em desenvolvimento.
Este fork documenta todo o desenvolvimento.

## Status da decisão
- Decidido em 2026-12-27: base `nespaces/ios-a50-exynos9610`, iOS 16.5 (20F66, iPhone X).
- Apoio aceito pelo usuário: Scion (ARMv8.0, armazenamento) e port do S7 (método).

## Hardware (device tree salvo: partitions/live-fdt.dtb; adb)
| Item | Valor | Port do A50 |
|---|---|---|
| SoC | Exynos 9610, 4x A53 + 4x A73, ARMv8.0, PSCI/SMC | igual |
| RAM | 4027 MiB em 4 blocos | |
| DECON_F / DSIM | 0x148B0000 / 0x148E0000 | DECON igual |
| UFS | 0x13520000 | igual |
| GPU Mali-G72 | 0x11500000 | endereço igual |
| GIC-400 | 0x12301000 | igual |
| Wi-Fi/BT Samsung SCSC | 0x119c0000 | igual, driver existe |
| Toque | Himax 0x48 em i2c 0x13870000 (IRQ/RST no DT) | mesmo barramento, A50 usa Melfas |
| Framebuffer reservado | 0xEC000000, 64 MB; desenho em 0xED000000, passo 4320 | 0xCA000000 |
| Log ramoops (console) | 0xF94AF800 (região 0xF9410000, [RAMOOPS.md](RAMOOPS.md)) | 0xF9D10000 |
| Áudio | Cirrus CS47L35 + CS35L41 | TFA9872 + RT5665 |
| Bateria | S2MU106 | SM5713 |
| PMIC | S2MPU09 | |

## Painel: Himax HX83112A (confirmado)
`/sys/class/panel/panel` e dsim `panel_supplier` = `hix83112a`; dmesg idem.
1080x2520, **modo vídeo**, 55 Hz, 4 lanes, HS 1284 MHz, h-porch 18/34/8, v-porch 5/27/5.
Fontes: vizPilot/kernel_motorola_exynos9610 (branch twelve),
`arch/arm64/boot/dts/exynos/exynos9610-display-lcd.dtsi` (nó hix83112a) e
`drivers/video/fbdev/exynos/dpu20/panels/hix83112a_*`.
O nó nt36672a (1080x2246) do DT vivo NÃO é o painel real. Há variante nov36672a no mesmo kernel.
O A50 usa painel em modo comando (com TE): o caminho de flip precisa de adaptação.
Análise e proposta: [DISPLAY.md](DISPLAY.md).

## Partições (MB)
system_a/b 3072, vendor_a/b 768, userdata 113462, boot_a/b 64. Sem `super`.
Sem Android: sistema iOS em SYSTEM (imagem do A50 no QEMU tem 2,5 GB, qemu.md:58; cabe, a conferir),
/private/var em USERDATA, XNU em boot. Não é preciso reparticionar.
Nunca gravar: persist, persist2, efs, modem, bootloader, utags, proinfo, cid, hw.
TWRP está em boot_a e boot_b; gravar XNU só em um slot mantém o outro.

## Boot
`fastboot boot` funcionou com o TWRP após desativar vbmeta (guia local): testar o carregador pela RAM primeiro.
O shim do A50 espera o S-Boot da Samsung; precisa de adaptação.
UEFI alternativo: vizPilot/edk2-troikane (só tela e shell, segundo o README).

## Repositórios avaliados
| Repo | Conclusão |
|---|---|
| nespaces/ios-a50-exynos9610 | base recomendada (mesmo SoC) |
| Scion-Project/scion-starlte, scion-kernel | S9 9810; referência ARMv8.0 (pan=0, isa_floor=1) |
| wardevsa/ios-a5xelte (herolte), orhunnx/ios-a5xelte | S7 8890 / A5 7580; método |
| A51: sudo-apt-update-user/SamsungA51Exynos-iOS, speedyg2200/hakios-device-a51 | 9611, referência |
| oosexgang/hakios-xnu-kernel | tronco; guias de port para Qualcomm |
| melvincarroz/ios-hyper | Xiaomi 17 Pro Max; não serve |
| akshaynexus/OneiOS | roda sobre Android; emulação ARMv8.0; deixa de fazer sentido sem Android |
| samrat1games/ios-hyper-gsi | "GSI" = VM QEMU (HVF no Mac); bare metal só Qualcomm |
| Novicek000/hakios-gsi-linuxlvl4 | fork do HakiOS; README igual ao original (branches não inspecionadas) |

## Emulação
QEMU não tem máquina Exynos 9610 (só Exynos4210): drivers só se testam no aparelho.
Darwin no QEMU pelo A50: Linux x86-64, ~12 GB, IPSW próprio. kernel/env.sh do HakiOS: para ARMv8.0, XNU_CPU_FLAGS vazio.

## Ordem proposta na pesquisa
0. Liberar disco. 1. Compilar o A50 sem mudanças. 2. Framebuffer/log, boot pela RAM.
3. Armazenamento, toque, GPU, Wi-Fi. 4. Bateria, áudio. Onde cada item está: [PORTAR.md](PORTAR.md).

Lanterna, vibração e chips de áudio (só compilado): [PERIFERICOS.md](PERIFERICOS.md).
