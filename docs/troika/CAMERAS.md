# Câmeras

**Estado (2026-12-28): só o estágio 1 escrito (identificar os sensores); nada foi testado no aparelho. Não há
imagem de câmera ainda.** Fontes: device tree do aparelho e o kernel GPL da Motorola
([vizPilot/kernel_motorola_exynos9610](https://github.com/vizPilot/kernel_motorola_exynos9610),
`drivers/media/platform/exynos/fimc-is2`).

## Os quatro sensores

| Sensor | Posição | I2C | Endereço | MCLK | Reset | Alimentações |
|---|---|---|---|---|---|---|
| OV12A10 | traseira, grande angular | `0x138A0000` (gpc0-0/1) | 0x36 | CIS_CLK0, gpc2-0 | gpc1-0 | gpg2-6, gpg2-4, gpg2-5 (e o foco, no PMIC) |
| OV12A10FF | frontal | `0x138B0000` (gpc0-2/3) | 0x10 | CIS_CLK1, gpc2-1 | gpc1-3 | gpg2-3, gpg2-4, gpg2-5 |
| OV16885C | traseira, principal | `0x138C0000` (gpc0-4/5) | 0x10 | CIS_CLK2, gpc2-2 | gpc1-2 | gpm24-0, gpg2-7, gpg2-5 |
| S5K5E9 | profundidade | `0x138D0000` (gpc0-6/7) | 0x2D | CIS_CLK3, gpg3-5 | gpc1-1 | LDOs 41 e 44 do PMIC, gpg2-5 |

A posição de cada um segue o campo `position` e o nome do nó no device tree; **não conferida no aparelho**.

## Estágio 1

[hakios.troika_cam.c](../../core/drivers/camera/hakios.troika_cam.c): liga um sensor por vez, lê os registradores
`0x0000`-`0x0001` e `0x300A`-`0x300C` e desliga. Nada é escrito no sensor. O S5K5E9 fica de fora (precisa do PMIC).

| Argumento | O que faz |
|---|---|
| `tcam=1` | só lê os pinos e os clocks |
| `tcam=2` | liga, identifica e desliga; `tcam_mask=` escolhe (bit 0 grande angular, 1 frontal, 2 principal) |

## Depois

Por implementar (nada disto existe hoje):

0. O sensor de profundidade (S5K5E9): ligar os LDOs 41 e 44 do PMIC (S2MPU09) antes de identificá-lo.
1. CSIS, D-PHY e DMA do Exynos 9610 para um quadro RAW em memória. O estudo do Galaxy S9
   ([hakios.exynos_camera.c](../../core/drivers/camera/hakios.exynos_camera.c)) é o roteiro, mas é outro SoC
   (9810): endereços e domínios de energia precisam ser levantados de novo.
2. Tabelas de modo dos sensores: são do fabricante e **não entram no git**; serão lidas da pasta local.
3. Imagem (ISP em software) e o lado do iOS. O [ios-hyper](https://github.com/melvincarroz/ios-hyper), de outro SoC, tem
   método e integração para reaproveitar, com crédito e respeitando a licença de cada arquivo.
