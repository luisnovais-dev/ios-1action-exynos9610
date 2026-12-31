# Tela do troika: do modo comando (A50) para o modo vídeo

Escrito em 2026-12-27, só com leitura de código e do device tree salvo. **Nada foi compilado, gravado nem
testado no aparelho**, e nenhum driver foi alterado. Depois disso, o endereço, o passo, o IDMA e o SysMMU desligado
foram confirmados no aparelho ([SONDA.md](SONDA.md)); o passo B (troca de quadros) não foi feito.

## Resumo
- A Motorola deixa o DECON **rodando em modo vídeo** com a imagem do bootloader na tela. Em modo vídeo ele lê a
  memória sem parar, então **escrever no framebuffer já aparece na tela**, sem driver nenhum.
- O que no port impede o troika não é o TE em si: é o endereço e o tamanho do framebuffer fixos no A50 e um
  teste que recusa qualquer DECON que não esteja em modo comando.
- Recomendação: **framebuffer do bootloader primeiro, `fb_flip` adaptado depois**, sem inicializar DECON nem
  DSIM por conta própria.

## O que o bootloader já entrega
| Fato | Fonte | Certeza |
|---|---|---|
| `decon_f` 0x148B0000: `psr_mode=0` (vídeo), `trig_mode=0`, `dsi_mode=0`, `max_win=4` | DT vivo | lido |
| `dsim` 0x148E0000: `ddi_id=0x01047291` = HX83112A (no kernel de referência, `dsim_drv.c`) | DT vivo | lido |
| `lcd_info` do DT aponta para o nó `nt36672a`; o kernel Linux troca pelo nó do `ddi_id` | DT vivo, `dsim_parse_lcd_info` | lido |
| Região `bootloader_fb` 0xEC000000 + 64 MB (`memory-region` do DSIM) | DT vivo | lido |
| **O desenho começa em 0xED000000** (16 MB dentro da região), não em 0xEC000000 | bootloader, 0x5cf5c (limpa a tela) e 0xac41c (superfície gráfica) | confirmado no binário |
| **Passo de linha 4320 bytes** (1080 x 4, sem folga) | bootloader limpa 0xA61D00 = 1080 x 2520 x 4 bytes | confirmado no binário |
| **SysMMU do DPU desligado**: o init do DECON escreve 0 em 0x14820000 | bootloader, 0x839b0 | confirmado no binário |
| Splash ligado (`cont-splash-enabled`), ARGB8888, `hix83112a_displayon` | textos do bootloader | indício forte |
| O Linux não reinicializa o DECON já rodando (`decon_reg_init already called by BOOTLOADER`) | `cal_9610/decon_reg.c` | lido |

Os endereços são posições em `bootloader_a.img`, desmontado com `llvm-objdump`. As mesmas instruções estão nas mesmas
posições em `bootloader_b.img`, o do slot ativo (MBM 2.2 de 220629; o do slot a é de 220530). O que falta é ver no aparelho:
não foi seguida no binário a escrita do endereço no IDMA; o probe do passo 2 lê `IDMA_BASE_Y` e fecha isso.

Painel (nó `hix83112a`): 1080x2520, 55 Hz, 4 lanes, HS 1284 MHz. `h-porch <18 34 8>` é hbp, hfp, hsa;
`v-porch <5 27 5>` é vbp, vfp, vsa. Total 1140 x 2557, 160,3 MHz de pixel, cerca de 962 Mbit/s por lane em média
(o DSIM usa burst a 1284). A leitura contínua da tela custa cerca de 600 MB/s de DRAM (10 886 400 bytes a 55 Hz).

## Modo comando x modo vídeo no código
| | A50 (EA8076, comando) | troika (HX83112A, vídeo) |
|---|---|---|
| Quem segura a imagem | a GRAM do painel | a DRAM: o DECON relê todo refresh |
| Início do frame | TE + gatilho (`HW_SW_TRIG_CONTROL`) | contínuo, sem TE nem gatilho |
| Troca de buffer | vale no próximo TE | vale no próximo vsync |
| Parar o DECON ou o DSIM | a última imagem fica | a tela perde o sinal |

### `core/drivers/gpu/hakios.exynos_dpu.c`
- `hakios_scanout_probe()`: o caminho do A50 só é escolhido com `fb_phys == 0xCA000000`, 1080x2340. Com o
  framebuffer do troika cai no teste do S9 e é recusado. É seguro: os frames vão direto para o framebuffer.
- `probe9610()`: recusa se `!(gc & GC_CMD_MODE)`. **É o bloqueio do modo vídeo.** O resto serve: os quatro IDMA
  (`dma9610_pa`, 0x14881000 a 0x14884000) batem com os nós `dpp` do DT do troika, e o bloco certo é achado pelo
  endereço e tamanho que ele lê.
- `hakios_scanout_flip()` / `hakios_scanout_latched()`: escrevem `IDMA_BASE_Y` e pedem `SHADOW_REG_UPDATE_REQ`,
  sem tocar no gatilho. Em vídeo o pedido é atendido no vsync, como no kernel de referência
  (`decon_reg_set_trigger` sai sem fazer nada em `DECON_VIDEO_MODE`). Não deve precisar mudar.
- `hakios_scanout_attach()`: o ramo `soc9610` já assume linhas de `width * 4`. Serve.
- `hakios_scanout_memory()`: devolve 0xD4000000, a área do S9, também no A50. No troika, usar a própria
  `bootloader_fb`: o buffer 0 é o do bootloader (0xED000000) e os dois extras em 0xEE000000 e 0xEF000000 (cada um
  ocupa 0xA61D00; a região vai até 0xF0000000).

### `core/xnu/files/iokit/Kernel/MiniIOMobileFramebuffer.cpp`
- Desenho no framebuffer de boot e `scanSetup/scanBegin/scanEnd/scanLatch`: não dependem de TE. A espera do flip
  é por sondagem, com limite de 100 ms (`FLIP_STUCK_MS`), folgado para 18,2 ms de frame.
- `kFBRefreshHz` é 60: passar `fb_hz=55`. O A50 usa `fb_ca_hz=120`; no troika começar sem ele.
- Sem flip há rasgo (tearing), como no A50 sem `fb_flip`.

### `core/drivers/gpu/hakios.ea8076.c` e `hakios.backlight.cpp`
- **Não usar `ea8076=1` no troika**: manda chaves Samsung (`F0 5A 5A`) para um painel Himax.
- `dsim_packet()` e o registro em `hakios_panel_register[_power]` podem ser reaproveitados. O kernel de referência
  manda comandos em modo vídeo pela mesma FIFO (`dsim_write_data`), sem tratamento especial.
- Brilho no HX83112A: DCS `51` com 2 bytes, `v = nivel * 16 + 15`, sem chave (`hix83112a_mipi_lcd.c`).
- Há ainda um controlador de luz de fundo `backlight_i2c@36` (LM36923, há um SGM37603A compatível no mesmo
  diretório) em hsi2c 0x11D10000, em modo PWM. Provavelmente o `51` gera o PWM e o brilho funciona sem I2C.
  Não verificado.
- Apagar a tela: o A50 manda `28`, `10` e acorda com `11`, `29`. No LCD é preciso confirmar que a luz de fundo
  apaga (mandar `51 00 00` antes) e que o painel volta sem a tabela de inicialização de
  `hix83112a_lcd_ctrl.c` (`hix83112a_lcd_init`). O chip também é o do toque (TDDI), então o sleep pode afetar o
  toque. Nada disso foi testado.

### `core/devices/a50/soc/shim/shim.c` e `core/xnuloader/loader.c`
Fora do driver de tela, mas sem isto o troika não chega a desenhar:
- `find_framebuffer()`: o DT do troika não traz `s3cfb.bootloaderfb=`, e `is_a50()` testa só
  `samsung,exynos9610`, que o troika também tem. O shim usaria 0xCA000000 1080x2340 e **limparia RAM comum**
  (`stage(0)`). Já existe a saída sem mudar código: `scion.fb=0xed000000,1080,2520,4320` na linha de comando,
  **se** o bootloader da Motorola repassar a linha da imagem para `/chosen/bootargs` (não verificado; o seguro é
  o port do troika trocar os valores fixos).
- `loader.c`: o troika casa com `platform_a50` pelo `compatible` (`platform_from_fdt`). Precisa de plataforma
  própria: `fb_base` 0xED000000, `keep_out` 0xEC000000 + 0x4000000 (para o XNU não usar a memória que o DECON
  lê) e o log em 0xF94AF800 (RAMOOPS.md).

## Proporção da imagem
A50: 1080x2340, a mesma proporção do iPhone X (1125x2436). Troika: 1080x2520, **7,8% mais alto**: sem
correção, a imagem sai esticada na vertical e o furo da câmera cobre o relógio. Proposta inicial, superada:
desenhar 1080x2338 centrado, com faixas de 91 linhas. A decisão do mantenedor (2026-12-28) é alinhar à base
inferior, com as 182 linhas restantes como faixa preta no topo, na linha do furo da câmera
([ROTEIRO.md](ROTEIRO.md)).

**Implementado em 2026-12-31 e visto no aparelho no mesmo dia** (sessão abaixo); toque físico nos cantos e paisagem seguem pendentes de confirmação. Com o boot-arg
`fb_aspect=2`, o presenter (`MiniIOMobileFramebuffer.cpp`) desenha a imagem em 1080x2338 a partir da linha
182 do painel de 1080x2520 (a altura é o piso de 2436 x 1080 / 1125), sem esticar, e a faixa de cima fica
preta. O `fb_aspect=1` continua sendo o caminho do S9 (`fb_dpp`, scaler do DPU, centrado); com `fb_aspect=2`
e `fb_dpp=1` juntos, o presenter usa flip em buffers do tamanho do painel, porque é neles que a faixa
existe. Sem o boot-arg, nada muda: a imagem continua esticada, como antes.

Os três cuidados do roteiro, como ficaram:

- **Toque**: o driver Himax mapeia os dedos no mesmo retângulo, com o deslocamento de 182 linhas
  (`hakios.himax_report.h`): a linha física 182 é o topo da imagem e a 2519 é a base. Dedo que pousa na
  faixa preta, ou desliza para dentro dela, não publica nada até levantar; o que desliza da imagem para a
  faixa levanta onde estava por último na imagem. A faixa não é um pedaço da barra de status, e um gesto
  que começou nela não vira toque ao cruzar para a imagem.
- **Faixa limpa nos buffers do flip**: a faixa é enegrecida em todo buffer em que um quadro é desenhado,
  antes de ele poder ir para a tela: o framebuffer do bootloader ao iniciar e quando o scan-out é
  abandonado, o buffer alvo de cada flip em `scanBegin()` e o framebuffer direto em cada quadro sem flip.
  Buffer reutilizado, resto do log e quadro anterior não sobrevivem na faixa. O desenho das camadas é
  recortado no retângulo, inclusive camadas parciais e o caminho sem escala.
- **Paisagem**: a rotação é do conteúdo dentro da superfície de 1125x2436 e do toque normalizado, que o
  sistema gira; o presenter e o mapeamento do toque trabalham nas coordenadas físicas do painel e não
  giram. A faixa fica sempre na borda física de cima, que é o lado da câmera, seja ele o lado esquerdo ou
  o direito em paisagem, e a imagem fica alinhada à borda oposta. Isto é leitura de código: **a paisagem
  com a faixa não foi vista no aparelho**, e o comportamento do sistema ao girar (barra de status, gestos
  de borda) só se confirma lá.

Testes no computador: `core/tools/exynos-viewport-test.c` (a geometria 1080x2338 a partir de 182, as bordas
do retângulo, paisagem, painel mais largo e a limpeza da faixa em buffers simulados, inclusive o segundo
buffer do flip) e `core/tools/himax-report-test.sh` (os cantos do retângulo, a faixa, o gesto que cruza a
faixa nos dois sentidos). O kernel do troika compila com a mudança. Referências de outros ports e licenças:
[REFERENCIAS.md](REFERENCIAS.md#tela-sem-esticar-2026-12-31).

Fila para quando o aparelho voltar, um teste por vez, sempre pela RAM (`fastboot boot`, nunca gravar),
registrando hash da imagem e log, com `restart_to=fastboot` na linha de comando:

1. Imagem da receita atual com `fb_aspect=2` somado (e `fb_flip=1` se o flip for o objeto do teste; sem ele
   o desenho é direto no framebuffer do bootloader). Confirmar no log as linhas `fb_aspect=2: the picture
   1080x2338 at 0,182` e `himax: fb_aspect=2`, o relógio inteiro abaixo do furo e a faixa preta sem resto
   de log, inclusive depois de vários quadros e de apagar e acender a tela.
2. Toque nos quatro cantos da imagem e na faixa: o topo da imagem responde onde está desenhado, a base
   também, e tocar na faixa não aciona nada; arrastar da imagem para a faixa e de volta não dispara gesto.
3. Girar para paisagem dos dois lados e voltar ao retrato: a faixa do lado da câmera, sem esticar, toque
   alinhado, e a faixa preta de novo no topo ao voltar.
4. Se algo falhar, a mesma imagem sem `fb_aspect=2` é o comportamento anterior, para separar a geometria
   nova do resto.

**Sessão no aparelho (2026-12-31).** Dois boots pela RAM, um por vez, slot `b` conferido antes e depois e
nenhuma partição escrita: imagem direta com `fb_aspect=2` (52.140.032 bytes, SHA-256 `839b2169…`) e a mesma
com `fb_flip=1` somado (52.140.032 bytes, SHA-256 `996b0d15…`), as duas com `restart_to=fastboot` conferido
dentro da imagem e hash idêntico nos dois lados da cópia. No log dos dois: `himax: fb_aspect=2: fingers in the
picture's 1080x2338 at 0,182; the band above it posts nothing`, `memory 3584 MB, 7 cpu`, SpringBoard de pé e
nenhum panic; na segunda, também `fb_flip: 3 buffers of 1080x2520`. A captura do painel inteiro pela USB
(`usb-shot.py -n 3`, 360x840) mostra nos dois casos a faixa preta no topo, o relógio inteiro abaixo dela, a
tela inicial completa e o dock na base; medindo a captura, as primeiras 60 linhas (180 do painel) são pretas
e o conteúdo começa na linha seguinte, como os 182 esperados. Os dois boots voltaram ao fastboot pelo
`return` da console, slot `b`. **Não confirmado nesta sessão:** toque físico nos quatro cantos e na faixa,
arrasto cruzando a faixa, paisagem dos dois lados, apagar e acender a tela e uso longo; a captura é do
framebuffer enviado ao painel, não uma foto dele, então o furo físico sobre a faixa segue para o olho do
mantenedor. Uma primeira tentativa com loader de identidade placeholder panicou no início do `launchd` antes
de qualquer desenho e não conta como teste da geometria; a causa foi a peça errada na montagem, corrigida
antes dos dois boots acima.

## Opções
| Opção | Mudança | A favor | Contra |
|---|---|---|---|
| A. Só o framebuffer do bootloader | shim e loader | nenhum registrador do display é escrito; prova endereço, passo e cor | rasgo; sem brilho nem apagar |
| B. A + `fb_flip` adaptado | `probe9610` e a memória dos buffers | sem rasgo; reaproveita quase tudo | depende de A e do log do probe |
| C. Inicializar DECON/DSIM/painel | driver novo grande (clocks, D-PHY, sequência Himax) | independe do bootloader | caro e arriscado, sem ganho agora |

**Recomendada: A e depois B**, com um `hakios.hx83112a.c` (brilho e apagar, nos moldes do `ea8076.c`) em seguida.
C só se o painel não voltar do sleep sem a inicialização completa, e mesmo então basta a sequência DCS, não o
DECON.

## Passos, cada um com o que confirma
1. **A**: `fastboot boot` com o framebuffer acima. Confirma: imagem reta (passo certo), cores certas, inteira.
   Imagem inclinada ou nada na tela contraria a análise do binário.
2. **Probe só de leitura**: em `probe9610`, aceitar o framebuffer do troika e registrar `GLOBAL_CONTROL` (bit 8 = 0,
   bit 4 = 1), `DATA_PATH_CONTROL_0/1`, o `IDMA_BASE_Y`/`IMG_SIZE` dos quatro IDMA e `FRAME_COUNT` lido duas vezes
   com 1 s (esperado cerca de 55). O probe atual faz uma escrita de teste em `IDMA_BASE_Y` (o mesmo valor); no
   primeiro run, tirar essa escrita.
3. **B**: `fb_flip=1`. Confirma: sem rasgo, sem `a flip not taken in 100 ms`, sem underrun no DSIM.
4. Brilho (`51`), depois apagar e acender.

## Riscos
- Underrun: em vídeo, se algo baixar o clock da memória ou da interconexão, a tela falha na hora. Não mexer em
  clocks do DPU/MIF sem olhar isso.
- Domínio de energia `pd-dispaud` e clocks do display ficam como o bootloader deixou (no Android, o
  `clk_ignore_unused` da linha de comando). Um driver novo do port não deve desligá-los.

## Fontes
- DT vivo (`troika/partitions/live-fdt.dtb`, fora do repositório) e `bootloader_a.img` (textos e código).
- [vizPilot/kernel_motorola_exynos9610](https://github.com/vizPilot/kernel_motorola_exynos9610), branch `twelve`,
  commit `87c931b`: `arch/arm64/boot/dts/exynos/exynos9610-display-lcd.dtsi`,
  `drivers/video/fbdev/exynos/dpu20/` e `drivers/video/backlight/lm36923.c`. GPL: lido pelos fatos, nada copiado.
