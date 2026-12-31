# GPU do troika (Mali-G72): estado e primeiro teste

Estado em 2026-12-27: **os testes 1 a 5 passaram** ([GPU-RESULTADOS.md](GPU-RESULTADOS.md)): Mali-G72 r0p1 com 3 núcleos, passo 9 de 9 e dois jobs executados, a 260 MHz. Com o iOS, o CoreAnimation usou o OpenGL ES do Mesa na GPU
([IOS-BOOT.md](IOS-BOOT.md#com-gpu-mesa-panfrost-na-mali-g72)). O driver é o do A50 (`core/drivers/gpu/hakios.mali.c/.cpp`),
com travas próprias para o troika. Sem `mali=N` ele não toca em nada.

## Device tree do troika contra o port do A50

| Item | Device tree do troika | Driver (`mali_soc=9610`) |
|---|---|---|
| GPU | `mali@11500000`, 0x5000 bytes | igual |
| Domínio de energia | `pd-g3d@11864060`, `need_smc` 0x11410204 | igual |
| Status do domínio | `gpu_pmu_status_reg_offset` 0x4064, máscara 0xF | igual |
| Regulador `vdd_g3d` | S2MPU09 **BUCK5**, limites 500000 a 1200000 uV | BUCK5 (CTRL 0x20, OUT 0x21) |
| Clocks da tabela DVFS (MHz) | 260, 338, 385, 455, 572, 683, 764, 839, 949, 1053 | o troika não muda o clock |
| Tensão por clock | não está no device tree; lida da fvmap do chip ([TABELA-DVFS.md](TABELA-DVFS.md)) | o troika não muda a tensão |
| `gpu_default_voltage` | 800000 uV (margem `gpu_voltage_offset_margin` 37500 uV) | não usado |

As tensões por clock vêm das tabelas ASV/fvmap de **cada chip**. As do A50 (`mali_mhz=683 mali_uv=750000`) são
daquele exemplar: não usar no troika. Neste chip, 683 MHz pede 700 mV e 260 MHz pede 581,25 mV.

## O que o driver faz no troika

O troika é reconhecido pelo nome da plataforma do loader (`/arm-io` `device_type`). Vale para qualquer boot-arg:

- Endereços do 9610, mesmo sem `mali_soc`/`acpm_soc`. Antes, `mali=1` sozinho usava os do S9.
- Sem `mali_climb` ([abaixo](#subir-o-clock-mali_climb)), a tensão nunca é escrita (`mali_uv` é ignorado) e a
  PLL_G3D nunca é programada: ficam como o bootloader
  deixou. Antes, o padrão era subir o BUCK5 a 950 mV.
- Sem governador (`mali_gov` ignorado).
- ACPM só com `mali_acpm=1 acpm_soc=9610`, e só para ler o BUCK5.
- `mali=2` ou mais exige `mali_troika=1`; sem isso, roda só o passo 1.
- Domínio G3D desligado só é ligado com `mali_troika=2`.
- Um domínio ligado pelo driver fica ligado até reiniciar: os registradores do desligamento no código são os do S9.

## Primeiro teste: só leitura (`mali=1`)

Aparelho frio, carregado, na mão. Só `fastboot boot` (RAM), nunca `flash`.

    cd core
    make troika_defconfig && LC_ALL=C make kernel
    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika.img tmu9610=3 tmu_log=5 mali=1
    fastboot boot xnu-troika.img

O `mkimage.sh` junta os argumentos dados aos do defconfig. A linha `mkimage.sh: boot-args:` deve mostrar `tmu9610=3`
e `mali=1`. Se faltar `loader.efi` ou `userland/hello`, ver [BOOT.md](BOOT.md).
Os oito núcleos já passaram no aparelho, mas os testes da GPU ficam em um só (o padrão), para mudar uma coisa por
vez. Se o `make kernel` falhar em `lldbmacros` com `'python': No such file or directory`, ponha no `PATH` um `python`
apontando para o `python3`.

O passo 1 lê o PMU e o CMU_G3D. Não escreve e não lê a GPU.

### O que esperar no log

Na tela e depois em `console-ramoops-0` pelo TWRP (ver [BOOT.md](BOOT.md)):

    mali: the Motorola One Action's Mali-G72: steps 1 to 1 of 9 (mali=1)
    mali: step 1: what the boot left, read only
    mali: 1: mapping the PMU (0x11860000), CMU_G3D (0x11430000) and the GPU (0x11500000); ...
    mali: 1: reading the PMU's G3D configuration (0x11864060) and status (0x11864064)
    mali: 1: G3D configuration 0x..., status 0x...: the domain is on | off
    mali: 1: PLL_G3D as found: PLL_CON0 0x...: M .., P .., S .., ... MHz from 26 MHz; enabled, stable; ...
    mali: 1: CMU_G3D +0x100 ..., MUX_CLK_G3D_BUSD ..., DIV_CLK_G3D_BUSD ..., DIV_CLK_G3D_BUSP ...
    mali: step 1: done
    mali: came up to step 1 of 9: not there for programs

Anotar: domínio `on` ou `off`, e se a PLL está `enabled, stable` e em quantos MHz. Se o log parar numa linha
`reading ...`, aquele bloco não responde: segurar o power e não avançar.

## Testes seguintes, um por boot

Só avançar com o log do anterior em mãos.

| Teste | Argumentos (além de `tmu9610=3 tmu_log=5`) | Faz | Condição |
|---|---|---|---|
| 2 | `mali=1 mali_acpm=1 acpm_soc=9610` | lê CTRL e OUT do BUCK5 (mensagem ao APM pelo ACPM; para repetir, acrescentar `troika_pm=2`, ver [ENERGIA.md](ENERGIA.md)) | teste 1 sem travar |
| 3 | `mali=4 mali_troika=1` | lê GPU_ID; com o domínio já ligado, nada é escrito | domínio `on`, PLL `enabled, stable` |
| 4 | `mali=6 mali_troika=1` | reset e liga os núcleos | teste 3 leu um G72 |
| 5 | `mali=9 mali_troika=1` | dois jobs e o serviço para programas | teste 4 |

No teste 2, esperar `ACPM: BUCK5 (vdd_g3d) as found: CTRL ..., OUT ... = ... mV`. Comparar com a tabela: o OUT deve
ser pelo menos a tensão do clock em que o teste 1 achou a PLL (260 MHz: 581,25 mV). Se for menor, **não** fazer o teste 3. No teste 3, nesta ordem:

    mali: 2: troika: the rail is left as the boot loader set it
    mali: 2: PLL_G3D runs at 260 MHz already, the G3D on it: not touched
    mali: 2: the domain is on already: no power-on; it is left on whatever happens
    mali: 3: the boot left the domain on: ... nothing done
    mali: 4: GPU_ID 0x6221....
    mali: came up to step 4 of 9: not there for programs

Se o log parar em `mali: 4: reading GPU_ID`, a GPU não respondeu: segurar o power e não repetir. No teste 4, o primeiro que escreve na GPU:

    mali: 5: writing GPU_INT_MASK = 0, GPU_CMD = 1 (soft reset; ...
    mali: 5: reset; COHERENCY_ENABLE reads 0x1f, L2_MMU_CONFIG 0x...
    mali: 6: writing L2_PWRON 0x1, then SHADER_PWRON 0x7, then TILER_PWRON 0x1, each waited for
    mali: 6: GPU_ID 0x62210010 (Mali-G72 r0p1), 3 shader cores 0x7, tiler 0x1, L2 0x1: all powered
    mali: came up to step 6 of 9: not there for programs

Se aparecer `did not finish a reset` ou `did not power up`, ou se o log parar no passo 5 ou 6, não repetir nem
avançar: guardar o log. No teste 5, `the GPU ran it` duas vezes.

Se o teste 1 disser `off`, **parar** e revisar antes de usar `mali_troika=2`: ligar o domínio (PMU, SMC ao EL3,
divisores de barramento) não foi conferido no troika.

## Subir o clock (`mali_climb`)

**Os nove degraus rodaram no aparelho** ([resultados](GPU-RESULTADOS.md)). Sem `mali_climb` nada muda: 260 MHz e a tensão do bootloader.

Com `mali_climb=N` (1 a 5), depois do passo 8 o driver sobe os N primeiros degraus, um por vez, segura cada um por
`mali_climb_s` segundos (10; de 1 a 60) repetindo o job pequeno e **volta a 260 MHz e à tensão do boot antes do
passo 9**, sempre. A tensão de cada degrau vem da fvmap lida do APM na própria execução (os valores abaixo são os
de [TABELA-DVFS.md](TABELA-DVFS.md)), arredondada para cima no passo de 6,25 mV, nunca abaixo da do boot e nunca
acima de 700 mV. Sobe a tensão antes do clock; desce o clock antes da tensão. Para se o sensor mais quente chegar a
`mali_climb_temp` (70 °C; de 45 a 80) ou deixar de ser lido, ou se um job falhar.

| `mali_climb` | MHz | mV (deste chip) | Escreve |
|---|---|---|---|
| 1 | 338 | 581,25 | só a PLL_G3D |
| 2 | 385 | 587,5 | PLL e BUCK5 |
| 3 | 455 | 612,5 | PLL e BUCK5 |
| 4 | 572 | 656,25 | PLL e BUCK5 |
| 5 | 683 (feito como 682,5) | 700 | PLL e BUCK5 |

764 MHz ou mais não são oferecidos.

### Argumentos, um por imagem

Aparelho frio, carregado, na mão, só `fastboot boot`. Cada imagem só depois do log da anterior.

    devices/troika/mkimage.sh -b boot_stock.img -o gpu-clk1.img tmu_log=5 mali=9 mali_troika=1 mali_acpm=1 acpm_soc=9610 troika_pm=2 mali_climb=1
    devices/troika/mkimage.sh -b boot_stock.img -o gpu-clk2.img tmu_log=5 mali=9 mali_troika=1 mali_acpm=1 acpm_soc=9610 troika_pm=2 troika_pm_write=1 mali_climb=2
    devices/troika/mkimage.sh -b boot_stock.img -o gpu-clk3.img tmu_log=5 mali=9 mali_troika=1 mali_acpm=1 acpm_soc=9610 troika_pm=2 troika_pm_write=1 mali_climb=3
    devices/troika/mkimage.sh -b boot_stock.img -o gpu-clk4.img tmu_log=5 mali=9 mali_troika=1 mali_acpm=1 acpm_soc=9610 troika_pm=2 troika_pm_write=1 mali_climb=4
    devices/troika/mkimage.sh -b boot_stock.img -o gpu-clk5.img tmu_log=5 mali=9 mali_troika=1 mali_acpm=1 acpm_soc=9610 troika_pm=2 troika_pm_write=1 mali_climb=5

`troika_pm_write=1` destrava no filtro do ACPM as tensões e taxas que estão na fvmap ([ENERGIA.md](ENERGIA.md));
só este driver pede uma escrita com estes argumentos.

### O que esperar no log

    mali: step 8: done
    mali: climb: N rates, 10 s each, stop at 70 C; BUCK5 581250 uV, the GPU counts ~260 MHz, ... C
    mali: climb: rate 1 of N: 338 MHz at 581250 uV
    mali: climb: ACPM: BUCK5 OUT = 0x.. (... uV)          (só do degrau 2 em diante)
    mali: climb: 338 MHz set; the GPU counts ~338 MHz
    mali: climb: 338 MHz: ... jobs so far, ... C
    mali: climb: 338 MHz: held after ... jobs, ... C
    mali: climb: back at 260 MHz; BUCK5 581250 uV, the GPU counts ~260 MHz
    mali: came up to step 9 of 9: the GPU is there for programs (HakiosMali)

`the GPU counts` é o contador de ciclos da própria GPU em 10 ms. **Se ele não acompanhar o clock pedido**, o clock
dos núcleos não vem da PLL_G3D como suposto: não avançar.

| Linha | Significado |
|---|---|
| `climb: not made: ...` | faltou argumento, leitura ou temperatura; nada foi escrito |
| `troika_pm: refused` seguido de `BUCK5 not written` | o filtro negou a tensão; o clock não subiu |
| `TOO HOT or not read`, `job ... failed`, `STOPPED` | parou e voltou a 260 MHz; guardar o log e não avançar |
| `260 MHz did NOT come back` | desligar o aparelho |

### Risco de cada degrau

- **1 (338 MHz):** primeira vez que o troika troca a PLL_G3D (vai ao oscilador, trava de novo e volta). Sem escrita de
  tensão. Risco: a PLL não travar (o driver tenta repor) ou o SoC travar.
- **2 (385 MHz):** primeira escrita no PMIC (BUCK5, um passo acima do boot). Risco: o APM recusar, escrever o
  registrador e a fórmula de 300 mV + 6,25 mV estarem errados. A leitura do teste 2 bateu com a fvmap só em 260 MHz.
- **3 a 5 (455 a 683 MHz):** mais tensão, corrente e calor. Os M/P/S são calculados aqui (os de 455 e 572 são do
  port do S9+); os limites da PLL do 9610 não foram conferidos em documentação. Os divisores de barramento ficam como o
  boot deixou (BUSD = PLL, BUSP = 1/4), então o barramento da GPU sobe junto. Risco maior de job falhar ou travar.
- A carga é leve: o job grava uma palavra e quase não usa os núcleos de shader. **Passar aqui não prova que o clock é
  estável nem que a temperatura é segura desenhando.**

**Se travar:** segurar o power até reiniciar; não repetir a imagem. Nada é gravado. Espera-se que tensão e PLL voltem ao
valor do boot, mas isso não foi conferido: desligue por completo. Deixe o aparelho desligado alguns minutos se estiver quente e recupere o `console-ramoops-0` pelo
TWRP: a última linha `mali: climb:` diz o degrau.

## Clock variável (`mali_gov=1`)

**Rodou no aparelho em 2026-12-28, até 1053 MHz** ([resultados](GPU-RESULTADOS.md)). Sem `mali_gov=1` nada muda.

O governador usa 260 MHz e os degraus da tabela deste chip até `mali_gov_max`. A cada 16 ms mede a carga: sobe na hora
(tensão antes do clock) e desce depois de 12 janelas seguidas (clock antes da tensão). A tensão vem da fvmap lida do
APM, nunca abaixo da do boot nem acima de 700 mV. Um nível acima da tensão do boot só entra com `troika_pm_write=1`.

| Argumento | Padrão | Faz |
|---|---|---|
| `mali_gov_max=<MHz>` | 338 | teto (260, 338, 385, 455, 572, 683); até 338 não escreve no PMIC |
| `mali_uv_most=<uV>` | 700000 (até 950000) | maior tensão permitida; acima de 700000 entram 764, 839, 949 e 1053 MHz (também em `mali_climb`, agora até 9) |
| `mali_gov_min=<MHz>` | 0 | piso, para testar um clock só (junto de `mali_gov_max`) |
| `mali_gov_frame=<MHz>` | 338 | piso enquanto há quadros |
| `mali_gov_temp=<C>` | 75 (45 a 80) | no limite, desce um nível a cada 2 s; 5 C acima ou sem leitura, 260 MHz; 5 C abaixo, volta um nível |

A temperatura é a do sensor mais quente do SoC (`tmu9610`, lida a cada 2 s). A parada a 85 °C (`tmu_stop`) continua.
Uma troca de clock ou tensão que falhe, ou um job que falhe, leva a 260 MHz na tensão do boot e desliga o governador.

A cada 10 s com atividade sai no log:

    mali: dvfs: N MHz (at most N), N uV, load N%, N C, N switches (...), ms per MHz: ...

Com `fps_log=1`, as linhas `fps:` dão os quadros por segundo, o clock e a temperatura.

    devices/troika/mkimage.sh ... mali=9 mali_troika=1 mali_acpm=1 acpm_soc=9610 troika_pm=2 mali_gov=1 fps_log=1
    devices/troika/mkimage.sh ... mali=9 mali_troika=1 mali_acpm=1 acpm_soc=9610 troika_pm=2 troika_pm_write=1 mali_gov=1 mali_gov_max=455 fps_log=1

O XNU corta a linha de comando em 608 caracteres. Uma imagem do iOS com esses argumentos passa disso se levar também
os de Wi-Fi e bateria; o `mkimage.sh` agora recusa a linha longa demais.

## Nos aplicativos (OpenGL ES, 2026-12-29)

A biblioteca de GL do port chega agora a **todo aplicativo**, inclusive os instalados por IPA:

- `kern.exec_inject` aceita, além do nome do executável, um **prefixo de caminho** (`/Applications/` e
  `/private/var/containers/Bundle/Application/`); o `build.sh` põe `libhakios.gl.dylib` e `libhakios.glapp.dylib` em
  `etc/inject.conf`. O `libhakios.gl.dylib` continua a ser carregada pelo `backboardd` por `dlopen`.
- `src/eagl.c` substitui também `initWithAPI:`, `initWithAPI:sharegroup:`, `+setCurrentContext:` e `+currentContext:`.
  `renderbufferStorage:fromDrawable:` usa `bounds x contentsScale` (ou a tela, quando o GLKit pergunta antes do layout)
  e as três formas de `presentRenderbuffer:` copiam o renderbuffer para uma de três IOSurfaces (pela GPU, ou lendo de
  volta) e a põem como `contents` da camada. Visto na tela em 2026-12-29 (os quatro quadrantes, na posição e nas cores certas, relato do mantenedor).
  `gldrawflip=0` inverte a ordem das linhas. Shaders que já trazem `#version` passam sem o preamble do
  CoreAnimation; ES1 usa OSMesa.
- `src/glapp.c`, gerado por `userland/mkglapp.py`, interpõe as 455 funções `gl*` exportadas pelo OpenGLES.framework
  (`+libhakios.glapp.dylib`) para a tabela do contexto atual (`hakios_gl_current_table`).
- `hakios_gl_destroy` deixou de chamar `OSMesaDestroyContext`: o CoreImage libera o `EAGLContext` numa thread do
  libdispatch e o `OSMesaDestroyContext` estourava dentro do Panfrost; o contexto fica até o fim do processo.
- O `dealloc` também deixou de reativar contexto sem drawable: o CoreImage libera um `EAGLContext` interno sem
  drawable numa thread do libdispatch e `OSMesaMakeCurrent` estourava ali (crash em `libOSMesa.8.dylib+0x7cc8a0`, via
  `hakios_gl_make_current`/`my_dealloc`). Agora `my_dealloc` só chama `hakios_gl_make_current` e solta os drawables
  quando o contexto tem drawable (`renderbuffer != 0`); não chama `OSMesaMakeCurrent(NULL)`. Validado no aparelho.

Os PASS de `es*.screen` com a imagem 13 vieram da leitura do renderbuffer, na qual nada chegava à tela (corrigido
depois na `a766b8b`). São 84 testes registrados. O job de teste `clean_gpucheck` e a injeção no System Check não estão
no repositório. Cada `EAGLContext` liberado deixa o contexto do Mesa vivo até o fim do processo (vazamento conhecido).

No System Check de 2026-12-29 com `metal=2`, kernel fix7 e a correção do dealloc (`glmetal3`, log filtrado em
[2026-12-29-systemcheck-gpu-metal-usb.log](logs/2026-12-29-systemcheck-gpu-metal-usb.log)): **60 passaram, 11
falharam, 10 pulados e 3 travaram** em 84 testes, em três execuções (os crashes ficam marcados). `metal.device` e
`metal.compute` passam; `coreimage.eagl` passa; `coreimage.software` e `coreimage.default` falham preto com Metal.
Crasham `scenekit.gles2` e `scenekit.gles2.snapshot` (SIGSEGV em `SceneKit+0x114204`) e `scenekit.default` (seletor
`NBCommandBuffer presentDrawable:afterMinimumDuration:` ausente no frontend Metal, seguido de SIGABRT). Ainda falham em
GL: `ctx.sharegroup`, `es1.fbo.d24s8`, os 5 `glkit.*`; `es1.fbo.d16`, `es1.depth`, `es1.blend`, `es2.screen.msaa`,
PVRTC e DXT ficam em pulados com falha na tentativa. Resultados completos em [SYSTEMCHECK.md](SYSTEMCHECK.md).

## Riscos

Na tensão e no clock do bootloader não há sobretensão. O risco é a GPU não responder: no S9, ler e resetar a GPU
na tensão do boot travou o SoC. A recuperação é segurar o power; nada é gravado.

## Pendências

- Clock variável (DVFS): [`mali_gov=1`](#clock-variável-mali_gov1) funciona; falta uso longo e carga pesada.
- Desenhar: o CoreAnimation usou a GPU numa execução do iOS, sem falha no log
  ([IOS-BOOT.md](IOS-BOOT.md#com-gpu-mesa-panfrost-na-mali-g72)). Carga, fluidez, uso longo e Metal não foram medidos.
- O desligamento do domínio usa offsets do PMU do 9810 também quando `mali_soc=9610` no A50.
