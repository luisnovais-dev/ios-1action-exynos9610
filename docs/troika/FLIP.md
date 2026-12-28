# Flip sem tearing e brilho no troika: o que foi feito e o primeiro teste

Escrito em 2026-12-27. **No aparelho, em 2026-12-28, a sonda do flip passou
(27 quadros em 500 ms, [log](logs/2026-12-28-14-brilho1-console.log)) e o brilho funcionou
([BRILHO-RESULTADOS.md](BRILHO-RESULTADOS.md)). O flip com algo desenhando não foi testado.**

## Flip (`core/drivers/gpu/hakios.exynos_dpu.c`, boot-arg `fb_flip=1`)

- Reconhece o framebuffer do bootloader (0xED000000, 1080x2520, passo 4320) e segue o caminho do A50 (mesmo DPU),
  aceitando **só** DECON em modo vídeo, rodando, com uma janela e o contador de quadros andando.
- O probe não escreve em registrador nenhum (o do A50 regrava `IDMA_BASE_Y` como teste; no troika não).
- O flip é o mesmo do A50: `IDMA_BASE_Y/C` e `SHADOW_REG_UPDATE_REQ`, atendido no vsync. A espera é a sondagem que
  já existia (100 ms; se estourar, volta ao framebuffer do bootloader).
- Buffers extras em 0xEE000000 e 0xEEA70000, dentro de `bootloader_fb` (reservada no loader).
- `fb_dpp` e `fb_zc` continuam só do S9.
- **Os flips só acontecem quando algo faz swaps** (o window server). Com o `hello` do primeiro boot o serviço de tela
  sobe e faz o probe, mas não há swap: este teste confirma o probe e os buffers, não a ausência de rasgo.

## Brilho (`core/drivers/gpu/hakios.lm36923.c`, boot-arg `lcd_bl=`)

O device tree vivo tem `backlight_i2c@36` em `hsi2c@11D10000` (400 kHz, `gpm2-0`/`gpm3-0`, função 3) e **não diz qual
chip é**. O driver supõe um TI LM36923 (datasheet SNVSA30A); há também um SGM37603A compatível no kernel de
referência, com mapa de registradores não verificado. Por isso ele é em etapas:

| `lcd_bl=` | Faz |
|---|---|
| 1 | lê a palavra de modo do USI (0x11C12004) e o CON de `gpm2`/`gpm3`; não toca no controlador I2C |
| 2 | passa `gpm2-0`/`gpm3-0` para a função 3, sem pull, configura o controlador (100 kHz) e lê os registradores do chip; nada escrito no chip |
| 3 | também aceita brilho (só os registradores 0x18 e 0x19), pela interface de `hakios.backlight.cpp` |

Limite: o menor entre o código que o bootloader deixou e `lcd_bl_max` por cento do fundo de escala (padrão 60, nunca
acima de 80; 25 mA por string no LM36923). Nível 0 vira 1/50 do teto: o driver não apaga a tela.
`lcd_bl_level=0..255` aplica um nível na partida (etapa 3).

Não confirmado: o chip; os clocks do HSI2C estarem ligados
(o driver não mexe na CMU, e **um acesso a bloco sem clock pode travar o SoC**: por isso a etapa 1 vem antes);
clock de entrada de 200 MHz. Se o chip estiver em modo "só PWM" (o painel gerando o PWM por DCS 51), o driver avisa
no log e não escreve: o brilho teria de ir por DCS.

## Qual é o chip: como ter certeza

O kernel de fábrica (`boot_stock.img`) traz **os dois** drivers, `lm36923` e `sgm37603a`, com mensagens
`lm36923 chip` e `sgm37603 chip`: a Motorola usa um ou outro, e o device tree não diz qual. Nenhum log salvo nas
partições cita qualquer um dos dois. Fecha-se isso no aparelho com o **Android de fábrica rodando com root (Magisk)**,
só leitura, de preferência logo depois de ligar (o `dmesg` gira):

    adb shell su -c "dmesg | grep -iE 'lm36923|sgm37603'"
    adb shell su -c "ls -l /sys/bus/i2c/drivers/*/*-0036"

A segunda linha mostra qual driver ficou ligado ao endereço 0x36. Enquanto isso não for feito, **não usar
`lcd_bl=3`**: se o chip for o SGM37603A, os registradores 0x18/0x19 podem significar outra coisa.

## O que o primeiro teste não mostra

Com o ramdisk `hello` nada desenha quadros novos, então não há swap nem flip. O teste confirma a sondagem do DECON
(modo vídeo, janela, DMA, contador) e a reserva dos buffers, **mas não a ausência de rasgo**. Isso só se vê com
interface gráfica (window server) desenhando com `fb_flip=1`.

## Primeiro teste (só pela RAM, `fastboot boot`, nunca `fastboot flash`)

Como em [BOOT.md](BOOT.md). Os argumentos dados ao `mkimage.sh` entram por cima dos do defconfig, pelo nome (desde o commit 9729f3c). A linha abaixo leva o
probe do flip e a etapa 1 do brilho (só leitura):

    cd core
    make troika_defconfig && LC_ALL=C make kernel
    # o passo lldbmacros chama `python`: se só houver python3, ponha um `python` no PATH
    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika.img \
        cpus=1 tmu9610=3 tmu_log=5 fps_log=1 lcd_bl=1

Esperado no log (tela ou `console-ramoops-0`):

- `exynos_dpu: 9610: DECON_F control ... (video mode, running)` e um `(1 on)`;
- `exynos_dpu: troika: N frames in 500 ms`, N perto de 27;
- um bloco DMA com `base ed000000 img 09d80438`, e `probe: window ... reading 0xed000000`;
- `lm36923: step 1: USI mode 4 ...` e os CON dos dois pinos.

Resultado (teste 14, `lcd_bl=1`): USI 4 e **CON 1 nos dois**: o bootloader deixa os pinos como saída GPIO, não no
barramento. Por isso a etapa 2 passa os dois para a função 3 antes de usar o controlador (como o `hakios.tfa9872.c` faz
com os mesmos pinos no A50).

Se o probe disser `left alone`, guardar as linhas `exynos_dpu:` e não seguir.

## Depois, um passo por vez

Os passos 1 e 2 já rodaram ([BRILHO-RESULTADOS.md](BRILHO-RESULTADOS.md)): na etapa 1 os CON de `gpm2`/`gpm3` liam 1, não 3,
e o `lcd_bl=2` os passou a 3. Falta o passo 3.

1. `fps_log=1 fb_flip=1 lcd_bl=2` (só se a etapa 1 mostrou USI 4 e pinos em 3). Comparar o dump com o LM36923:
   `0x10` com o bit 0 ligado, `0x1F` zero, `0x19` diferente de zero. Se o aparelho travar, é o clock do HSI2C: segurar
   o power.
2. Só com o chip confirmado como LM36923 e o dump coerente: `lcd_bl=3 lcd_bl_level=60`, depois `lcd_bl_level=255`. A tela deve escurecer e voltar, sem
   passar do brilho do bootloader.
3. Com interface gráfica desenhando: `fb_flip=1 fps_log=1`. Confirmar ausência de rasgo, nenhum
   `a flip not taken in 100 ms`, e a linha `fps:` com no máximo 55 flips por segundo.
