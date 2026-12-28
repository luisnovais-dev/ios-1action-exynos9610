# Log do kernel pela USB (serial CDC-ACM), lido no Mac

Estado em 2026-12-28: **ainda não funciona**. No aparelho os degraus 1 e 2 rodaram e o 3 falhou
([USB-RESULTADOS.md](USB-RESULTADOS.md)); a correção abaixo **compila e não foi testada**. Desligado sem `usb_gadget=N`.

## Falha de 28/12 e o próximo teste

O que o log mostra:

- reset do DWC3 em 10 µs; o `DEPSTARTCFG` respondeu; o `SETTRANSFRESOURCE` do endpoint 0 ficou em `CMDACT`
  (`DEPCMD 00000402`);
- `GUSB3PIPECTL 00260002` como o boot deixou: bit 17 (`SUSPHY`, suspender o PHY SuperSpeed) posto. O driver só limpava o
  do PHY 2.0;
- a escrita no PMU não pegou (`2a: PMU +0x704 00000000 -> 00000000`): pelo PMU o PHY continua isolado;
- `COMBO_PMA_CTRL` não aceita escrita (só afeta o lado SuperSpeed; não se esperam efeitos no high speed, mas isso é
  suposição).

Hipóteses, nenhuma confirmada:

1. **Principal:** o controlador espera o PHY SuperSpeed, que ninguém liga (o aparelho é `maximum-speed = "high-speed"`),
   para executar o comando. O Linux atual limpa esse bit enquanto configura o core. Contra: no BSP do 9610 não achamos
   quem o limpe.
2. O isolamento do PHY. Mesmo que o passo 3 passe, deve impedir a enumeração (passo 4). O BSP escreve esse bit direto do
   EL1; por que aqui não pega não se sabe.
3. Falta o clock PIPE (`CLKRST LINK_PCLK_SEL`).

A correção (só no 9610): limpar `GUSB3PIPECTL` bit 17 antes do primeiro comando. Se falhar, o log agora traz os
registradores do momento. Um `fastboot boot` por linha, parando na primeira que der `3: reset done` **sem** `failed`:

| Teste | Argumentos | Responde |
|---|---|---|
| A | `usb_gadget=3` | a hipótese 1; e se o `2a` continua `NOT as written` |
| B | `usb_gadget=3 usb_gadget_pmu=1` | se o EL3 tira o PHY do isolamento (linhas `2a: EL3 ...`) |
| C | `usb_gadget=3 usb_gadget_pmu=1 usb_gadget_pclk=1` | a hipótese 3 |

Rode o B mesmo que o A passe, se o `2a` ainda disser `NOT as written`; só então `usb_gadget=5` com os mesmos argumentos.
`usb_gadget_pmu=1` usa uma função SMC conhecida do GS101 (Linux), **não confirmada** no 9610: se não existir, o esperado
é `status` diferente de 0 e nada escrito. Se o aparelho parar na linha do SMC, segure o power.

O celular vira uma porta serial USB (`1209:0001`, "HakiOS kernel log and console"). O log do kernel sai por ela desde
a primeira linha (o que foi escrito antes do driver subir é reenviado), e o texto do panic sai no fim. Driver:
`core/drivers/core/hakios.dwc3.c` (DWC3) e `.exynos_usb.c` (PHY e clocks do 9610).

**Não mostra:** shim, e um travamento antes do driver subir (início do XNU). Para isso continua valendo o ramoops no
TWRP ([BOOT.md](BOOT.md)).

## Gerar a imagem

Como em [BOOT.md](BOOT.md) (`make troika_defconfig && LC_ALL=C make kernel`), e nos argumentos:

    cd core
    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika-usb.img \
        usb_gadget=1 cpus=1 tmu9610=3 tmu_log=5

Argumentos passados ao `mkimage.sh` **substituem** os do defconfig: acrescente os outros que quiser manter
(`exynos_keys=2`). O `usb_gadget_soc=exynos9610` o `mkimage.sh` do troika já põe sozinho. Sem ele o driver usa os
endereços do 9810: não use a imagem de outro jeito sem esse argumento.

## Testar em degraus

Um `fastboot boot` por degrau (nada é gravado). Só suba de degrau se o anterior terminou e o aparelho voltou sozinho.
Deixe o cabo ligado no Mac o tempo todo.

| `usb_gadget=` | O que faz | Onde ler | Esperado |
|---|---|---|---|
| 1 | só lê PMU, clocks, registradores do PHY e do DWC3 | ramoops / tela | `PMU USB PHY +0x704 ...`, `GSNPSID 5533....` |
| 2 | liga o PHY | ramoops / tela | linhas `2a`…`2l` sem `NOT as written` |
| 3 | reseta o DWC3 e o configura | ramoops / tela | `3: reset done in N us` |
| 5 | enumera, envia o log e abre o console | Mac | porta `/dev/cu.usbmodem*` |

Se o degrau 1 parar na linha `1: reading what the boot left`, algum bloco está sem clock ou sem energia: segure o
power e anote a última linha. Se o degrau 1 disser que o gate do `CMU_TOP` está `SHUT`, ou o degrau 3 disser que o
reset não terminou, repita com `usb_gadget_clk=1`.

## Ler no Mac

Abra **antes** do `fastboot boot`, em outro terminal; o laço espera a porta aparecer e grava num arquivo:

```bash
while :; do p=$(ls /dev/cu.usbmodem* 2>/dev/null | head -1); [ -n "$p" ] && cat "$p" | tee -a troika-usb.log; sleep 0.2; done
```

(Ctrl-C para sair.) Para digitar no console do kernel: `screen /dev/cu.usbmodem<N> 115200` (sai com Ctrl-A, K); feche
o `cat` antes, só um programa por vez. O comando `return` devolve o aparelho ao loader.

Sem porta: veja se o Mac enxerga o dispositivo (`system_profiler SPUSBDataType | grep -A8 HakiOS`).

- Não aparece nada: ler no ramoops as linhas `usb: waiting for a host: line ...`. `SE0` é sem host ou sem pull-up.
- Aparece e falha ao enumerar: tentar `usb_gadget_fs=1` (12 Mbit/s).
- O `fastboot` também usa o cabo: um dispositivo "fastboot" no Mac é o bootloader, não o kernel.

## O que veio de onde

| Fato | Valor | Fonte |
|---|---|---|
| DWC3 | 0x13200000 | DT do aparelho |
| USBCON (PHY 2.0) | 0x131D0000, versão 0x300 | DT do aparelho |
| Isolação do PHY | PMU 0x11860000 + 0x704, **bit 3** | `pmu_mask = 3` no DT; o BSP faz `BIT(pmu_mask)` |
| Clock no CMU_TOP | 0x12100000: mux 0x108C, div 0x1894, gate 0x2098 | `cmucal-sfr.c` |
| CMU_USB | 0x13030000: user mux 0x0140, REF_CLK 0x2044, QCH 0x3028–0x3034 | `cmucal-sfr.c` |

Fontes do BSP: `vizPilot/kernel_motorola_exynos9610`, branch `twelve` (lidas pela web, só fatos).

**Não confirmado:** que o EL1 possa escrever no PMU (o driver só escreve se o bit não estiver posto; se a escrita for
ignorada, o degrau 2 mostra o mesmo valor antes e depois); como o ABL deixa clocks e PHY; mux e divisor que o Android
usa (não são alterados); as tensões do PHY (o PMIC é o S2MPU09: o driver não as lê nem muda, `usb_gadget_ldo` não faz
nada); o ajuste `hs_tune_param` do DT (não é escrito).
