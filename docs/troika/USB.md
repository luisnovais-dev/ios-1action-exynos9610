# Log do kernel pela USB (serial CDC-ACM), lido no Mac

Estado em 2026-12-28: **funciona no aparelho**. Com `usb_gadget=5` o celular enumera como `1209:0001`, vira
`/dev/ttyACM0` no Linux e envia o log do kernel ([teste E](logs/2026-12-28-usbE-serial.log)). Desligado sem
`usb_gadget=N`.

A captura do teste E começa depois da abertura da porta, não na primeira linha do boot. Para pedir o log desde o
começo, mande `log` ao console: `echo log | sudo tee /dev/ttyACM0`. No Linux, leia com
`sudo sh -c 'stty -F /dev/ttyACM0 raw -echo; cat /dev/ttyACM0'`.

Para despejar também o buffer de `printf`/`IOLog` do kernel (as linhas de `apple80211`, `wifi stat`, etc.) **sem
encerrar a execução**, mande `msgbuf` ao console (`echo msgbuf | sudo tee /dev/ttyACM0`; no Mac,
`printf 'msgbuf\n' > /dev/cu.usbmodem*`). O despejo do msgbuf no fim da execução continua acontecendo com `return`.

Pela mesma porta se captura a tela, se simulam toques e botões e se encerra a execução:
[IOS-BOOT.md](IOS-BOOT.md#controlar-o-ios-pela-usb-sem-toque-físico).

## A causa e o teste D

O driver escrevia o bit errado para tirar o PHY do isolamento. O kernel original do aparelho é compilado com
`phy-exynos-usbdrd3.c` (`CONFIG_PHY_EXYNOS_USBDRD3=y`, lido no `boot_stock.img`), que usa o `pmu_mask = 0x3` do DT
como máscara (**bits 0 e 1**) e liga também o **bit 16** (buffer do TCXO para o USB). Escrevíamos o bit 3, que lia de
volta 0 (`2a: PMU +0x704 00000000 -> 00000000`): o PHY ficou isolado em todos os testes. Com os bits certos o `SETTRANSFRESOURCE`
responde (teste D).

O kernel do TWRP confirma o valor (log dele, com o driver original): `exynos_usbdrd_utmi_phy_isol val : 0x3 / mask :
0x3`, `exynos_usbdrd_usb_txco_enable ... USB DEVCTRL reg 0x10003` (o PMU `0x704`) e `USB3.0 PHY is isolated`.

Descartado: suspensão do PHY SuperSpeed (usbA, e o TWRP funciona com ela ligada), `LINK_PCLK_SEL` (usbC), SMC
(o firmware não atende), reset `GCTL CORESOFTRESET` (o BSP não o faz). Os boot-args `usb_gadget_pmu` e
`usb_gadget_pclk` saíram.

**Teste D:** um `fastboot boot` com `usb_gadget=3`.

| O log diz | Quer dizer |
|---|---|
| `2a: ... -> 00010003 (the PHY out of isolation)` e `3: reset done` sem `failed` | causa confirmada; siga com `usb_gadget=5` e o Mac ligado |
| `out of isolation` e o passo 3 falha igual | o isolamento não era tudo |
| `NOT as written` | a escrita no PMU não pega também nesses bits |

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

Os argumentos dados ao `mkimage.sh` entram por cima dos do defconfig, pelo nome (desde o commit 9729f3c); `name=` retira um.
O `usb_gadget_soc=exynos9610` o `mkimage.sh` do troika já põe sozinho. Sem ele o driver usa os
endereços do 9810: não use a imagem de outro jeito sem esse argumento.

## Testar em degraus

Roteiro usado nos testes; o resultado está no topo desta página. Os comandos abaixo são de macOS; no Linux, use os do topo.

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
| Isolação do PHY | PMU 0x11860000 + 0x704, **bits 0, 1 e 16** | `pmu_mask = 3` no DT, usado cru por `phy-exynos-usbdrd3.c` |
| Clock no CMU_TOP | 0x12100000: mux 0x108C, div 0x1894, gate 0x2098 | `cmucal-sfr.c` |
| CMU_USB | 0x13030000: user mux 0x0140, REF_CLK 0x2044, QCH 0x3028–0x3034 | `cmucal-sfr.c` |

Fontes do BSP: `vizPilot/kernel_motorola_exynos9610`, branch `twelve` (lidas pela web, só fatos).

**Não confirmado:** como o ABL deixa clocks e PHY; mux e divisor que o Android
usa (não são alterados); as tensões do PHY (o PMIC é o S2MPU09: o driver não as lê nem muda, `usb_gadget_ldo` não faz
nada); o ajuste `hs_tune_param` do DT (não é escrito).

## Arquivos e aplicativos pelo cabo: `usb_msc=1` (2026-12-31, só bancada)

Portado da [PR #1165 do Scion](https://github.com/Scion-Project/scion-kernel/pull/1165) (baxino, arquivos
MIT-0, com agradecimento; ver [REFERENCIAS.md](REFERENCIAS.md)), onde foi visto no Galaxy S9 com Windows 11.
Aqui o gadget é um arquivo só com o console CDC-ACM, então a função foi adaptada, não copiada por cherry-pick:
`core/drivers/core/hakios.usb_msc.c` e `.h` são os do Scion com os caminhos e as dependências trocados pelos
deste kernel (`hakios.dwc3.h` é a ponte), e os ramos `usb_msc` de `hakios.usb_acm.h` seguem os de lá.

Com **`usb_msc=1`** (desligado por padrão; sem ele nada muda e os endpoints físicos 6 e 7 nunca são tocados) o
aparelho ganha uma terceira interface, armazenamento em massa Bulk-Only (bulk OUT 0x03, bulk IN 0x83, identidade
`1209:0003`), ao lado do console. O disco é um volume FAT32 em RAM (`usb_msc_mb=N`, 64 por padrão, 64 a 2048;
memória paginável, só o escrito custa): o armazenamento do telefone nunca é entregue como dispositivo de bloco.
`usb_msc_media=1` começa mostrando os arquivos; sem ele começa em só carregar, sem mídia, e a troca é uma unit
attention, sem reenumerar. Em tempo de execução, `kern.hakios.usb_msc_media` é a chave (só root escreve),
`usb_msc_data` lê e escreve os bytes do volume (só root, escrita recusada enquanto o computador o vê) e
`usb_msc_format` esvazia. Os contadores `usb_msc_cmds`, `usb_msc_wrote`, `usb_msc_ejects` e os demais dizem o
que o computador fez.

O `usbdropd` (`core/userland/src/usbdropd.c`, job `com.hakios.usbdropd`) pergunta, como um Android, **Charge
only** ou **Transfer files** quando um computador configura a porta, mantém a pasta HAKIOS de "No Meu iPhone"
no Arquivos e o disco em sincronia nos dois sentidos, e oferece instalar um `.ipa` que chegue, em
`/var/jb/Applications`. Sem `usb_msc=1` ele sai na hora. O Remove App de aplicativo sideloaded
(`sideload_uninstall.h`, dentro do `libhakios.sb.dylib`) pergunta apagar, só tirar da tela inicial ou cancelar,
e apaga de verdade só o que vive em `/var/jb/Applications`; ele vale mesmo sem `usb_msc=1`. Limites herdados:
a pergunta pode ser respondida na tela bloqueada sem senha, abrindo só a pasta HAKIOS; aplicativo da App Store
(criptografado) é recusado; no máximo metade do volume é preenchida com arquivos que já estão no telefone.

**Só bancada:** `tools/usb-msc-test.sh` passa com 403 checagens e 0 falhas, `tools/usb-acm-test.sh` com 16.631
e 0, e `tools/usbdrop-test.sh` passa inteiro (os dois sentidos, cópia cortada, link não seguido, 12 arquivos
hostis recusados e 800 danificados sobrevividos), com mtools e dosfstools extraídos em `/tmp` porque esta
máquina não os tem instalados. `usbdropd.c` e `inject_sb.c` compilaram como objeto arm64 contra o SDK 16.5; o
link e a assinatura com o entitlement entram na montagem da imagem. **Não sabido:** tudo no aparelho. Se o
Exynos 9610 aceita os endpoints físicos 6 e 7 como o 9810 do S9, se o Mac e o Windows enumeram o composto com o
console junto, se a pergunta aparece e se o disco sobe. A fila da sessão confere primeiro o console e o tipo do
cabo, e só depois o disco, para uma falha do MSC não esconder o resto.
