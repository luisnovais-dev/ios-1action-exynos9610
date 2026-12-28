# Toque do troika: Himax HX83112A por I2C

Escrito em 2026-12-27, só com leitura de código e do device tree salvo. **Na data do plano nada tinha sido
compilado nem testado. O driver já foi escrito e a leitura funcionou no aparelho: [TOQUE-TESTE.md](TOQUE-TESTE.md).** Sem toque a tela de bloqueio do iOS não destrava.

## Resumo
- Não encontramos driver XNU para o HX83112 **por I2C**. Há ports iOS com Himax **por SPI**, inclusive um HX83112A.
  O protocolo do chip é o mesmo nos dois barramentos; o que muda é o transporte.
- O transporte já existe no repositório: o I2C por sondagem de `hakios.melfas_mss100.c`, mesmo controlador em
  0x13870000 e mesmo endereço 0x48. Falta a camada Himax, que é pequena.
- O chip do troika **não deve precisar receber firmware do host**: o kernel Android dele nem carrega nem atualiza
  firmware no boot. A confirmar no aparelho.
- A primeira versão pode só ler: sem reset, sem ligar alimentação, sem mexer no painel.

## O que já existe
| Fonte | O que é | Licença | Uso aqui |
|---|---|---|---|
| [vizPilot/kernel_motorola_exynos9610](https://github.com/vizPilot/kernel_motorola_exynos9610) `twelve`, `87c931b`: `drivers/input/touchscreen/hxchipset/`, `himax-hx83112a-i2c.dtsi`, `troika_defconfig` | driver Android da Himax ajustado pela Motorola (`1.2.2.50_moto_05`), o do nosso aparelho | GPL-2.0 | referência principal, só fatos |
| [Linux mainline `himax_hx83112b.c`](https://github.com/torvalds/linux/blob/master/drivers/input/touchscreen/himax_hx83112b.c) (Job Noorman; HX83100A de Felix Kaechele; baseado no código da Himax) | driver I2C enxuto, para HX83112B e HX83100A; não lista o 112A | GPL-2.0-only | o menor retrato do protocolo, só fatos |
| [ElfariaKensington/a21s-ios27](https://github.com/ElfariaKensington/a21s-ios27) `10113d1`: `recovered-a21s/a21s/boot/touch.c` | port iOS do Galaxy A21s: **HX83112A** por SPI, leitura de ICID e da pilha de eventos | nenhum arquivo de licença visto | não copiar; mostra que o formato de 56 bytes vale para o 112A |
| [nicolascuaces/hakios-a22-5g](https://github.com/nicolascuaces/hakios-a22-5g) `0e1639b`: `xnu/files/bsd/dev/redwood_himax.c`, `mtkloader/mtkhimax.h` | port iOS do Galaxy A22 5G: HX83112F por SPI, **sem flash** (o loader envia o firmware) | nenhum arquivo de licença visto (fork do HakiOS) | método e plano B do firmware |
| [neverclover/hakios-xnu-gaokun3](https://github.com/neverclover/hakios-xnu-gaokun3) `cd0835c`: `drivers/input/hakios.himax.c` | MateBook E Go: HX83121A por SPI, quadro bruto de capacitância | `LICENSE` do HakiOS (APSL 2.0 em `drivers/`) | protocolo diferente; só o método em etapas |
| [UniXNU](https://github.com/UniXNU/UniXNU) (TB128FU) e [gta4lunix/UniXNU-gta4l](https://github.com/gta4lunix/UniXNU-gta4l) | tablets com Himax HX83102E por SPI, firmware carregado pelo kernel | não conferida | não aberto além do resultado de busca |
| [HimaxSoftware/HX83112_Android_Driver](https://github.com/HimaxSoftware/HX83112_Android_Driver) | código de exemplo da fabricante (2018) | sem arquivo de licença | não aberto |
| [LineageOS/android_kernel_motorola_exynos9610](https://github.com/LineageOS/android_kernel_motorola_exynos9610) | tem o mesmo diretório `hxchipset` | GPL-2.0 | não comparado com o vizPilot |

Sem driver de toque Himax nas árvores de arquivos (busca por nome) de: nespaces/ios-a50-exynos9610,
oosexgang/hakios-xnu-kernel, Scion-Project/scion-kernel, orhunnx, wardevsa e egemengunel/ios-a5xelte, U-Boot
(só bindings de painel) e uniLoader. dipa-studio/ios-sweet e os forks conferidos (amostra, não todos) trazem os
patches de toque do sweet (Goodix). Busca em 2026-12-27; repositórios podem ter mudado.

### Licença: o que pode entrar no nosso código
O que fica em `core/drivers/` é **APSL 2.0** (ver `core/LICENSE`), incompatível com GPL. Portanto:
- não copiar nem traduzir trechos dos drivers GPL; escrever do zero a partir dos fatos abaixo (endereços, ordem,
  formato), como o `melfas_mss100.c` fez;
- não copiar dos ports sem licença declarada (a21s, a22);
- citar as fontes no cabeçalho do driver e creditar Himax Corporation, Motorola (ajustes), Job Noorman e os
  autores dos ports que ajudaram.

## Ligações (device tree salvo, confere com o dtsi do vizPilot)
| Sinal | Pino ou endereço | Registradores |
|---|---|---|
| I2C | 0x13870000, `samsung,s3c2440-i2c`, endereço 0x48, máx. 400 kHz | como no A50 |
| SDA / SCL | gpp1-0 / gpp1-1, função 2 | TOP 0x139B0000 + 0x20 |
| IRQ | gpa2-4 | ALIVE 0x11850000 + 0x60 |
| Reset (ativo em nível baixo) | gpa1-3 | ALIVE 0x11850000 + 0x40 |
| Coordenadas | X 0 a 1080, Y 0 a 2520 (`himax,panel-coords`) | |

O nó `novatek@62` usa os mesmos IRQ e reset (painel alternativo). O painel instalado é o HX83112A
([DISPLAY.md](DISPLAY.md)), que é TDDI: o toque está no mesmo chip.

**Pinos que o port do A50 aciona e que aqui são outra coisa:** `torch=1` (sm5713) levanta gpa1-3, o reset do
toque; `melfas=1` força gpg3-1 em nível alto, que no troika é uma das saídas de energia do painel. Não ligar
nenhum dos dois.

## Protocolo

### Transporte I2C
Escrita: `[registrador][dados]`. Leitura: escreve `[registrador]`, repeated start, lê N bytes. É o que
`bus_xfer()` do Melfas já faz.

### Ler um registrador interno (AHB, 32 bits)
1. Se ler mais de 4 bytes: `0x13` = `0x31` e `0x0D` = `0x10` (rajada).
2. `0x00` = endereço, 4 bytes, little-endian.
3. `0x0C` = `0x00` (direção: leitura).
4. Lê de `0x08`.

**Identificação:** endereço 0x900000D0; o valor de 32 bits deslocado 8 bits à direita deve dar `0x83112a`. O driver
da Motorola aceita também `2b` e `2e` e para o firmware (`sense_off`) antes de ler; o mainline lê sem parar. Usar o
modo do mainline.

### Ler os pontos (pilha de eventos, registrador 0x30, 56 bytes)
O driver da Motorola escreve `0x11` = `0x00` antes (rajada AHB desligada) e `0x11` = `0x01` depois. O mainline só
lê. Começar como a Motorola, que é o nosso firmware.

| Bytes | Conteúdo |
|---|---|
| 0-39 | 10 pontos de 4 bytes: X e Y, 16 bits **big-endian**. Ponto ausente: 0xFFFF |
| 40-49 | largura de cada ponto |
| 50-51 | folga |
| 52 | número de dedos no nibble baixo; 0xFF = nenhum |
| 53-54 | estado do firmware |
| 55 | ajuste de checksum |

- Válido se a soma dos 56 bytes for 0 módulo 256 **e** não forem todos zero.
- O número do dedo é a posição (0 a 9). Ponto válido: `x <= 1080` e `y <= 2520`; dedo que deixa de vir é UP.
- Todos 0xEB, 0xEC ou 0xED: o chip pede recuperação por ESD (o Android reseta).
- O tamanho 56 vale para 10 dedos, o mesmo do mainline e dos ports SPI.

## Reset
| Fonte | Sequência |
|---|---|
| Motorola, em uso | baixo 20 ms, alto, esperar 50 ms |
| Motorola, na inicialização | baixo 20 ms, alto |
| Mainline | ativo 20 ms, solta, 1 ms |

No primeiro teste **não resetar**: o bootloader deixa o painel (e o chip) funcionando. Só se o ICID não responder,
dar um pulso de 20 ms e esperar 50 ms, observando se a imagem sofre.

## Firmware
No kernel do troika, `HX_ZERO_FLASH` e `HX_AUTO_UPDATE_FW` estão comentados (`himax_common.h`): o driver assume o
firmware já gravado na memória flash do chip, não envia nada depois do reset e não atualiza no boot. Existe
atualização manual (`Himax_firmware.bin`, pelo `/proc`); não vimos se o userspace da Motorola a usa.

Isso não vale para todo Himax: o A22 (HX83112F) e os tablets com HX83102E não têm flash. Se no aparelho o ICID
responder mas não vierem relatórios, o plano B é o host carregar o firmware, obtido **do próprio aparelho ou do
pacote de fábrica dele** (partição `vendor`), convertido na compilação como o `mktouchfw.py` do A22. Nunca commitar
o binário. É um trabalho bem maior que o driver.

## Interrupção ou sondagem
O driver da Motorola escolhe entre nível baixo e borda de descida conforme um campo lido do próprio firmware.
- **Nível baixo:** olhar gpa2-4 a cada 4 a 8 ms e ler enquanto estiver baixo, como o Melfas.
- **Borda (pulso curto):** olhar o pino perde eventos; ler o 0x30 periodicamente (10 ms) e descartar pelo checksum
  ou pelos zeros. O port do A22 teve de fazer assim.

Fazer as duas, com boot-arg para escolher. Não usar EINT/GIC: os outros drivers de toque do port também sondam.

Tempo de barramento: cada relatório são uns 60 bytes mais as duas escritas em `0x11`. Com o divisor do Melfas
(PERI / 512 / 4) isso pode levar vários milissegundos; o clock real não está confirmado. Se o toque atrasar, usar
o divisor de 16 em vez de 512, até os 400 kHz do device tree.

## Alimentação e sleep do painel
- O nó Himax não tem regulador nem GPIO de 3,3 V: a energia é a do painel. No `dsim`, na ordem do device tree:
  gpg1-4 (reset do LCD), gpg3-1, gpg3-0 e gpg2-1 (energia). O driver de toque não deve escrever em nenhum.
- gpg3-4 (`vdd-on`) só aparece no nó Novatek. Não acionar; só registrar o estado na etapa 1.
- No Android, ao apagar a tela: o toque só desliga a própria interrupção; o painel recebe `28`, `10` e o `dsim`
  corta os trilhos (caminho lido em `dsim_set_panel_power`, chamada no suspend não seguida). Ao acordar, o chip
  religa e carrega o firmware da própria flash.
- No port: na primeira versão **apagar só a luz de fundo** (`51 00 00`), sem `28`/`10` nem cortar energia; o toque
  continua vivo e dá para acordar. O sleep de verdade fica para depois do driver de tela, e então o toque precisa
  esperar o `11`/`29`, resetar e voltar a ler o ICID, soltando antes todos os dedos.

## Plano em etapas
Arquivo novo `core/drivers/input/hakios.himax_tp.c` (`hakios.himax.c` já é o nome usado no port gaokun3; e
`hakios.hx83112a.c` está reservado em DISPLAY.md para o brilho). Boot-args `himax=1`, `himax_steps=N`,
`himax_trace=N`, `himax_irq=0|1`. Registrar em `drivers/input/conf`, `hakios.input.c`, `bsd/sys/hakios.input.h` e
`drivers/core/hakios.stubs.c`, como o Melfas.

| Etapa | Faz | Passa quando |
|---|---|---|
| 0 | Sem código: coletar do Android ou TWRP (lista abaixo) | valores anotados |
| 1 | Mapear e **só ler** I2C, gpp1, gpa1, gpa2, gpg3 | reset em nível alto, pinos coerentes |
| 2 | Pinos em I2C, IRQ como entrada. Sem reset, sem alimentação | registradores mudam como esperado |
| 3 | Configurar o barramento | sem bus busy |
| 4 | Ler o ICID; se falhar, um pulso de reset e tentar de novo | `0x83112a`, tela intacta |
| 5 | Ler o 0x30 com `himax_trace` | checksum certo, coordenadas seguem o dedo |
| 6 | Publicar com `hakios_touch_post` (escala para 0 a 65535) | destravar a tela do iOS |
| 7 | Recuperação (ESD, muitos erros, reset) e depois sleep | volta sozinho |

A separação entre transporte e protocolo permite testar no computador a função que interpreta os 56 bytes (checksum,
0xFFFF, DOWN/MOVE/UP), no molde de `core/tools/touch-queue-test.c`. O resto só no aparelho: o QEMU não tem o 9610.

Na etapa 6, a imagem do iOS sai esticada na vertical (1080x2520 contra a proporção do iPhone X). Como o toque é
normalizado, acompanha a imagem. Se um dia houver faixas pretas, o mapeamento do toque muda junto.

## Só se confirma no aparelho
Coletar antes, com o Android no ar e root, só leitura (nada foi feito ainda):
- `dmesg | grep HXTP`: ICID, versão do firmware, `HX_X_RES`/`HX_Y_RES`, `HX_MAX_PT`, `HX_INT_IS_EDGE` e se o
  Himax (e não o Novatek) foi o que respondeu;
- `/proc/interrupts` e `/sys/kernel/debug/gpio` (ou pinctrl) com a tela ligada e apagada;
- arquivos `*himax*`/`*Himax*` em `/vendor/firmware` e `/vendor/bin`, para saber se a Motorola atualiza o chip.

Só com o port rodando:
- se o I2C_4 está com clock depois do bootloader da Motorola (no A50 é automático) e o divisor real;
- se o chip está em varredura sem nenhuma inicialização;
- nível ou pulso no gpa2-4;
- se um pulso de reset no toque perturba a imagem;
- orientação e origem das coordenadas;
- se o toque sobrevive a `51 00 00`, a `28`/`10` e ao corte dos trilhos.
