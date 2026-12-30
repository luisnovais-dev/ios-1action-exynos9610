# GPU do troika: resultados no aparelho

Roteiro: [GPU.md](GPU.md).

## Teste 1, só leitura (`mali=1`), 2026-12-27 23:05: passou
Imagem `41aa58123e97a8e8fa72a6051123c59526d9978557dbf4ffa62a24c8b3599598` (2f7fb5e).
[Log](logs/2026-12-27-gpu-1-console.log).

- Domínio G3D **ligado** (configuração 0xf, status 0x3000f).
- PLL_G3D **enabled, stable, 260 MHz** (M 160, P 4, S 2); a G3D está na PLL.
- Os registradores da GPU não foram lidos. A tabela deste chip pede 581,25 mV em 260 MHz
  ([TABELA-DVFS.md](TABELA-DVFS.md)); a tensão deixada pelo bootloader ainda não foi medida (teste 2).

## Teste 2 (`mali=1 mali_acpm=1 acpm_soc=9610`), 23:10: passou
Imagem `d54e6369aa5e525e456aa6f249bc67e7169be0f13f2a18ea94468f9e587bf13e` (fe508d4).
[Log](logs/2026-12-27-gpu-2-console.log).

- O APM respondeu pelo ACPM, sem plugin `fvp`.
- **BUCK5 (vdd_g3d): CTRL 0x98, OUT 0x2d = 581 mV**, igual ao nível de 260 MHz da tabela deste chip.
- Condições do teste 3 (domínio ligado, PLL estável) atendidas. O teste 3 ainda não rodou.

## Teste 3 (`mali=4 mali_troika=1`), 23:22: passou
Imagem `ba894bab461bf13d358793462521c15d69f88a35e63e87f1511220db6840f7ff` (core/ igual ao de c1931f8; também com os
argumentos do defconfig e `tmu9610=3`). [Log](logs/2026-12-27-gpu-3-console.log).

- **GPU_ID 0x62210010** (arquitetura 6.2, r0p1): 3 núcleos de shader (0x7), 1 tiler, 1 L2.
- MMU_FEATURES 0x2830; espaços de endereço 0xff; slots de job 0x7.
- `came up to step 4 of 9`. Nada escrito na alimentação nem no clock. Máx. 40 °C.

## Testes 4 e 5 (`mali=9 mali_troika=1`), 23:34: **passaram**
Imagem `87fa148e68bd12892e43a4ed472b84f7b7100a35e4bfe49b453531c48102c28f` (kernel do teste 3).
[Log](logs/2026-12-27-gpu-9-console.log).

- Reset e L2, 3 shaders e tiler ligados.
- Trabalho em modo identidade e outro pelas tabelas de páginas da GPU: `the GPU ran it` nos dois.
- `came up to step 9 of 9`; HakiosMali iniciado. 0 jobs de programas (não há userspace que desenhe). Máx. 41,7 °C.
- Ainda não provado: desenhar de verdade (precisa do iOS). O clock continua em 260 MHz.

## Clock variável: `mali_climb` e `mali_gov=1`, 2026-12-28: passaram

Branch `claude/kind-proskuriakova-94541b`, só `fastboot boot`. Logs filtrados em [logs/](logs/), `2026-12-28-gpu-climb*`
e `2026-12-28-ios-dvfs*`.

**Degraus** (carga leve: o job quase não usa os shaders): 338, 385, 455, 572 e 683 MHz, um boot por degrau
([5](logs/2026-12-28-gpu-climb5-usb.log)), e depois os nove até 1053 MHz a 950 mV num boot só, com
`mali_uv_most=950000` ([log](logs/2026-12-28-gpu-climb9-usb.log)). A GPU contou o clock pedido em todos, a tensão foi
lida de volta e voltou a 581,25 mV no fim; 48 °C no máximo.

**iOS desenhando**, um boot por teto, cerca de 5 min de toques pela USB em cada:

| `mali_gov_max` | Jobs falhos | Sensor mais quente | Quadros/s em movimento (mediana) | Log |
|---|---|---|---|---|
| 338 | 0 | 57 °C | 23 | [log](logs/2026-12-28-ios-dvfs338-usb.log) |
| 455 | 0 | 59 °C | 20 | [log](logs/2026-12-28-ios-dvfs455-usb.log) |
| 683 | 0 | 60 °C | 20 | [log](logs/2026-12-28-ios-dvfs683-usb.log) |
| 764 | 0 | 59 °C | 20 | [log](logs/2026-12-28-ios-dvfs764-usb.log) |
| 1053 | 0 | 60 °C | 24 | [log](logs/2026-12-28-ios-dvfs1053-usb.log) |

- O clock alternou com a carga; a troca mais lenta, com tensão, levou 3,4 ms.
- **Limite térmico** (`mali_gov_temp=45`): a 58 °C o teto caiu para 260 MHz e ficou
  ([log](logs/2026-12-28-ios-dvfs45-usb.log)). A volta ao clock maior não foi vista, nem o limite de 75 °C.
- **Fluidez:** em 338 e em 1053 MHz o tempo de GPU por quadro caiu de cerca de 32 para 13 ms, mas os quadros por
  segundo quase não mudaram, e a thread de desenho gasta cerca de 31 ms de processador por quadro. O gargalo nessas
  cenas é a CPU. As execuções de 455 a 764 mostraram cenas mais leves: não compare as linhas como mesma carga.
- **Não se sabe:** estabilidade em uso longo, temperatura em jogo ou carga pesada contínua, consumo, e outro aparelho.

### A observar conforme o projeto avança

| O quê | Como ver |
|---|---|
| Estabilidade em uso longo | linha `mali: step 9 of 9; ... (M failed)` com `M` em 0; `mali: dvfs:` sem `the governor stops` |
| Temperatura em jogo ou carga pesada contínua | `mali: dvfs:` e `a50_tmu:` |
| Limite de 75 °C e parada de 85 °C | `mali: dvfs: ... MHz at most now`; `TOO HOT` |
| Clock voltando a subir depois de esfriar | outra linha `MHz at most now` com um teto maior |
| Consumo de bateria | `s2mu106:`, comparando tetos com o mesmo uso |

## OpenGL ES nos aplicativos, 2026-12-29: 60 passaram, 8 falharam, 1 travou

Imagem local de teste: `root-gl-ipa.apfs` reconstruído com `libhakios.gl.dylib` e `libhakios.glapp.dylib` novas,
`applog=1`, `/var` limpo por um job de teste no boot. Log: [2026-12-29-systemcheck-gpu-usb.log](logs/2026-12-29-systemcheck-gpu-usb.log).

- **Contextos**: ES1, ES2 e ES3 criados; `glGetString` responde Mesa 25.0.7 / Mali-G72 (Panfrost); 125 extensões;
  `ctx.bundle` (7 nomes) passou.
- **Passaram (60)**: FBOs ES2/ES3, texturas (RGBA, RGB565, 4444, 5551, luminância, alpha, BGRA, half float, float,
  NPOT, mipmap, tamanho máximo, ETC1, ETC2, EAC, ASTC), RTT, VAO, mapbuffer, instancing, MRT, occlusion, fence,
  finish, depth_texture, framebuffer_fetch, derivatives, discard/invalidate, `es1.screen`, `es2.screen`, `es3.screen`,
  `es3.screen.msaa`, `es2.screen.discard`, `es3.screen.invalidate`, `displaylink.*`, `coreimage.eagl`,
  `coreimage.software` e `coreimage.default`.
- **Falharam (8)**: `ctx.sharegroup`, `es1.fbo.d24s8`, `glkit.view`, `glkit.snapshot`, `glkit.base_effect`,
  `glkit.texture_loader`, `glkit.texture_loader.async`, `metal.device`.
- **Pulados (11)**: `es1.fbo.d16`, `es1.depth`, `es1.blend`, `es2.screen.msaa`, PVRTC (4), DXT (2) e `metal.compute`;
  os dez primeiros foram tentados e falharam.
- **Crash (1)**: `scenekit.gles2`, SIGSEGV dentro do SceneKit (`SceneKit+0x114204`) depois de `coreimage.eagl` passar;
  os testes seguintes não rodaram. O crash anterior no `dealloc` do CoreImage (`OSMesaDestroyContext` no Panfrost) foi
  corrigido em `gl_osmesa.c`.

## OpenGL ES na tela, 2026-12-29: os 84 testes rodaram

Imagem local `gl1.img` (SHA-256 `d0144b63…`), `fastboot boot`: kernel com Wi-Fi, ramdisk com a biblioteca de GL do
commit `a766b8b`, compilada no macOS. Log filtrado: [2026-12-29-gl-tela-usb.log](logs/2026-12-29-gl-tela-usb.log).

- **Na tela:** o mantenedor rodou todos os testes à mão e viu os quatro quadrantes como descritos. Não há captura
  dos testes (cada desenho dura 1,5 s).
- **84 testes:** 60 passaram, 8 falharam, 11 pulados, 5 travaram (`scenekit.gles2`, `scenekit.gles2.snapshot`,
  `scenekit.default`, `spritekit.view`, `spritekit.texture`, todos com SIGSEGV). As 8 falhas são as da imagem 13; os
  crashes a mais são testes que ela não chegou a rodar.
- **Sem regressão vista:** tela de bloqueio, desbloqueio, tela inicial e apagar sozinho. Wi-Fi: conectou nos Ajustes
  neste boot (relato do mantenedor; o log guardado mostra só a varredura de redes).
- **Calor:** a 75,0 °C o teto caiu para 949 MHz e depois voltou a 1053 MHz (linha a 48,0 C). Isso mostra o limite de
  75 °C e a volta do clock, antes não vistos.
- **Não se sabe:** ES1 (lido pelo processador) visto em separado; apps instalados por IPA; uso longo.

## GPU Check com Metal fix7 e correção do dealloc, 2026-12-29: 84 testes

Imagem local `xnu-troika-glmetal3.img` (SHA-256 `77b1cf10…`), `fastboot boot`: kernel `fix7` (`ccba01ad…`),
`metal=2 applog=1`, `libhakios.gl.dylib` reconstruída com a correção do dealloc (SHA-256 `964cba07…`), SystemCheck em
`etc/inject.conf` e job de teste que apaga o `gpucheck.log` no boot. Log filtrado:
[2026-12-29-systemcheck-gpu-metal-usb.log](logs/2026-12-29-systemcheck-gpu-metal-usb.log). Detalhes da classificação
dos testes em [SYSTEMCHECK.md](SYSTEMCHECK.md).

**Antes da correção** (imagem `glmetal2`, SHA-256 `b3cd6046…`, `libhakios.gl.dylib` `39262f0e…`): com 0 marcadores,
75 testes rodaram (58 PASS, 7 FAIL, 10 SKIP) e o app caiu depois de `coreimage.eagl` com
`systemcheck: crash: signal 11 at pc libOSMesa.8.dylib+0x7cc8a0`, frames terminando em
`libOSMesa.8.dylib+0xb6a0 libhakios.gl.dylib+0x5de7c libhakios.gl.dylib+0x9c94`. O `atos` deu
`hakios_gl_make_current` (+52) chamado de `my_dealloc` (+172): o CoreImage libera um `EAGLContext` interno sem drawable
numa thread do libdispatch e o `dealloc` chamava `OSMesaMakeCurrent`. A correção em `core/userland/src/eagl.c` só
reativa o contexto e solta drawables quando o contexto tem drawable (`renderbuffer != 0`), e não chama
`OSMesaMakeCurrent(NULL)` no `dealloc`; `hakios_gl_destroy` continua sem `OSMesaDestroyContext`. Validado no aparelho.

**Resultado final:** **60 PASS, 11 FAIL, 10 SKIP, 3 CRASHED** em 84 testes, em três execuções (o app caiu em
`scenekit.gles2` e `scenekit.gles2.snapshot`; o System Check marca o teste e retoma do seguinte).

- **Mudou com Metal (`metal=2`):** `metal.device` e `metal.compute` passaram (Mali-G72); `coreimage.eagl` passou;
  `coreimage.software` e `coreimage.default` falharam preto `(0,0,0,255)` (sem Metal os dois passavam).
- **Falharam (11):** `ctx.sharegroup` (`GL_INVALID_OPERATION` no segundo contexto), `es1.fbo.d24s8`
  (`GL_INVALID_OPERATION`), os 5 `glkit.*`, `coreimage.software`, `coreimage.default`, `spritekit.view`
  (`11 update: calls in 1.0 s`) e `spritekit.texture` (`the sprite's texture (0,0,0,0)`). Na imagem 13
  `spritekit.view` e `spritekit.texture` apareciam como CRASHED; aqui rodaram e falharam.
- **Crasharam (3):** `scenekit.gles2` e `scenekit.gles2.snapshot` com SIGSEGV em `SceneKit+0x114204` (sem frames de
  `libhakios.gl`/`libOSMesa` no stack); `scenekit.default` (Metal) com `NSInvalidArgumentException` por
  `-[NBCommandBuffer presentDrawable:afterMinimumDuration:]` ausente no frontend, seguido de SIGABRT.
- **Pulados (10, tentativa falhou):** `es1.fbo.d16`, `es1.depth`, `es1.blend`, `es2.screen.msaa` (falta
  `GL_APPLE_framebuffer_multisample`), PVRTC (4) e DXT (2).
- **A observar:** um Run again na imagem 2 (sem boot limpo, depois de dois ciclos) terminou com todos os serviços do
  sistema encerrando juntos durante `es3.screen.invalidate`, sem `done` nem stack; não se repetiu nos boots limpos e a
  causa não foi confirmada.

## GPU Check com GLKit, SceneKit e sharegroup corrigidos, 2026-12-30: 69 PASS, 0 CRASHED

Imagem local `xnu-troika-glmetal8.img` (SHA-256 `99d1a0cbaf09b2e3df846cb7f71c53840e1470ebed3a8919b9811fed06b214df`),
`fastboot boot`: mesmo kernel fix7 (`ccba01ad…`), `metal=2 applog=1`, `libhakios.gl.dylib`
`c67bd16a…` e `HakiosMetal` `c295110c…` (compilado com o SDK iPhoneOS 27.3, min 16.0, como o fix7). Log filtrado:
[2026-12-30-systemcheck-gpu-glmetal8-usb.log](logs/2026-12-30-systemcheck-gpu-glmetal8-usb.log).

- **Visto no aparelho:** uma execução, 84 testes, `done 69 pass, 5 fail, 0 crashed, 0 hung, 10 skipped (38.7 s)`.
- **Crashes eliminados (causas):**
  - `scenekit.gles2` e `scenekit.gles2.snapshot` (SIGSEGV em `SceneKit+0x114204`, depois de
    `renderbufferStorage:fromDrawable: … error`): o `EAGLContext` não tinha `_private`; os stubs da Apple
    (GLKit/SceneKit) caíam em tabela nula. Corrigido no `eagl.c` com o prefixo `head[4]` e `_private` apontando para
    ele (a TSD da Apple é limpa no dealloc). Ambos PASS.
  - `scenekit.default` (Metal): faltavam `-[NBCommandBuffer presentDrawable:afterMinimumDuration:]` e
    `-[NBCommandBuffer logs]`. O primeiro causava `NSInvalidArgumentException`/SIGABRT; o segundo surgiu no handler
    de conclusão depois do primeiro. Implementados no frontend (commit `6429508`); agora PASS (31 updates/s). O
    pipeline Metal do SceneKit ainda chega nil (`foreign render pipeline: nil 0x0`), então o desenho em si não está
    validado (ver [METAL.md](METAL.md)).
- **Passaram a mais em relação à `glmetal3`:** os 5 `glkit.*` (`view`, `snapshot`, `base_effect`, `texture_loader`,
  `texture_loader.async`), `ctx.sharegroup`, `scenekit.gles2`, `scenekit.gles2.snapshot` e `scenekit.default`.
  - `glkit.base_effect`: a reescrita GLSL definia `lowp/mediump` como `highp`, mas `sampler2D` sem qualificador
    ficava em lowp em um estágio e highp no outro (erro `unit2d`). Defaults `precision highp sampler2D/Cube/3D/2DArray`
    fazem o link passar.
  - `ctx.sharegroup`/`glkit.texture_loader.async`: `OSMesaCreateContextAttribs` com contexto compartilhado e objeto
    `EAGLSharegroup` com `_private` de 0x20 bytes (`API` no primeiro campo); `-sharegroup` devolve o objeto e
    `initWithAPI:sharegroup:` compartilha texturas/buffers/programas no Mesa.
- **FAIL (5):** `es1.fbo.d24s8` (GL/Mesa ES1, `GL_INVALID_OPERATION`); `coreimage.software` e `coreimage.default`
  (Metal/CoreImage: falta `MTLFunctionStitching` no frontend — `descriptor.functions[0] does not conform to
  MTLFunction`, `ci_stdlib`/`ci_filters` não carregam; sem Metal os dois passam pelo GL); `spritekit.view`
  (14 updates em 1,1 s) e `spritekit.texture` (`0,0,0,0`) — Metal/CoreImage, não K40.
- **SKIP (10):** FBOs ES1 (3), MSAA de ES2, PVRTC (4), DXT (2) — extensões ausentes no Mesa/Panfrost; GL.
- **Anteriores:** `glmetal5` 65 PASS, 8 FAIL, 10 SKIP, 1 CRASHED; `glmetal7` 67 PASS, 6 FAIL, 10 SKIP, 1 CRASHED
  (`glkit.texture_loader.async` com SIGSEGV em `OpenGLES+0x735c` porque o `EAGLSharegroup` não tinha `_private`);
  `glmetal8` 69 PASS, 5 FAIL, 10 SKIP, 0 CRASHED.
- **Código:** `core/userland/src/eagl.c`, `gl_osmesa.c`, `hakios.gl.h` (commits `699d00a`, `5f29d17`) e
  `metal-wip/frontend/NativeBridgeMetalFrontend.mm` + cópia em `core/userland/src/metalvk/` (commit `6429508`).
  Kernel inalterado (fix7).

**Aba Metal na mesma imagem** (log filtrado
[2026-12-30-metalcheck-glmetal8-usb.log](logs/2026-12-30-metalcheck-glmetal8-usb.log)): 5 execuções; as quatro
primeiras caíram em `MPSCore`/MPS (`MPSCore+0x41b9c` em `mps.scale`, `mps.blur`, `mps.probe`; `SIGABRT` em
`MPSCore`/`MPSMatrix` em `metal.mps`) e a quinta passou por `metal.mem.room` PASS (2,91 s, footprint 2524 MB) e
ainda rodava sem `done` quando a captura terminou (~170 s). 119 testes distintos com resultado em pelo menos uma
execução: 93 PASS, 18 FAIL, 4 SKIP, 4 CRASHED; a aba não fechou `done`. `metal.perf.control` PASS 2,34 ms
(gate 3 ms; 4x MSAA 6,45 ms); `metal.perf.arrays` FAIL 920,49 ms; `metal.perf.toon` FAIL 42,97 ms (controle
2,34 ms = 18,3x). **Não foi a frio:** no boot a temperatura já era 69–71 °C e no trecho do `perf` a Mali ficou a
1053 MHz / 70,2 °C. Não houve reinício do aparelho; só o app caiu e foi reaberto.
