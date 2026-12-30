# System Check no aparelho (2026-12-28; GPU renovado em 2026-12-29)

[ios-system-check](https://github.com/xiongnemo/ios-system-check) 1.11, escrito para o port do Redmi K40, rodado no
troika com a imagem do `boot_b` (iOS 16.5, `SystemCheck.app` em `/Applications`). Os testes foram acionados pela USB; o
Metal e o vídeo também pelo mantenedor. Linhas do console: [log de 2026-12-28](logs/2026-12-28-systemcheck-usb.log),
[log de 2026-12-29](logs/2026-12-29-systemcheck-gpu-usb.log) e
[log de 2026-12-29 com Metal](logs/2026-12-29-systemcheck-gpu-metal-usb.log). Os sensores só aparecem na tela do app e foram lidos por
captura, sem log.

## GPU e Metal

### 2026-12-29: OpenGL ES nos aplicativos

Com `libhakios.gl.dylib` e `libhakios.glapp.dylib` injetadas nos apps (ver
[GPU.md](GPU.md#nos-aplicativos-open-gl-es-2026-12-29)) e `/var` limpo numa imagem local de teste (ramdisk construído
a partir do `root-gl-ipa.apfs` com as bibliotecas novas):

- **60 passaram, 8 falharam, 11 foram pulados e 1 travou** em 80 linhas `gpucheck` no console; o app caiu em
  `scenekit.gles2` (SIGSEGV dentro do SceneKit) e os testes seguintes não rodaram.
- Passaram os contextos ES1/ES2/ES3, `ctx.bundle`, FBOs ES2/ES3, texturas (inclusive ETC1/ETC2/ASTC, NPOT e mipmap),
  RTT, VAO, mapbuffer, instancing, MRT, occlusion, fence, finish, `depth_texture`, `framebuffer_fetch`, derivatives,
  discard/invalidate, `es1.screen`, `es2.screen`, `es3.screen`, `es3.screen.msaa`, `es2.screen.discard`,
  `es3.screen.invalidate`, `displaylink.*`, `coreimage.eagl`, `coreimage.software` e `coreimage.default`.
  Os `es*.screen` passam pela leitura do renderbuffer: nessa imagem **nada chegava à tela** (corrigido depois,
  ver [GPU-RESULTADOS.md](GPU-RESULTADOS.md)). São 84 testes registrados,
  80 rodados, e o log é da imagem 13.
- Falharam: `ctx.sharegroup` (o segundo contexto não compartilha textura), `es1.fbo.d24s8` (`GL_INVALID_OPERATION`),
  `glkit.view` (drawable 0x0), `glkit.snapshot` (nil), `glkit.base_effect`, `glkit.texture_loader`,
  `glkit.texture_loader.async` e `metal.device` (sem dispositivo Metal).
- Foram pulados e falharam na tentativa: `es1.fbo.d16`, `es1.depth`, `es1.blend`, `es2.screen.msaa`, PVRTC (4) e DXT (2).

O resultado de 2026-12-28 (aba GPU: 4 passaram, 74 falharam, 5 travaram; aba Metal: 3 passaram, 2 falharam, 132
pulados, sem dispositivo Metal) ficou para trás: o app já cria contexto GL e a maior parte da aba GPU passa. O crash do
`scenekit.gles2`, o Metal, SceneKit/SpriteKit e o restante não-GL foram retomados com `metal=2` na seção de
2026-12-29 (fim da noite) abaixo ([METAL.md](METAL.md)); GLKit, sharegroup, FBO de ES1, MSAA de ES2 e PVRTC/DXT são
o que resta de GL.

### 2026-12-29 (noite): Metal em `metal=2`

Com as imagens locais `fix2`/`fix3` (kernel `guard8`, driver com contagem de referências e mapeamento por faixa,
frontend que aceita funções de `newLibraryWithSource:`):

- **Visto no aparelho:** 0 `hakios-guard` e 0 `MESA: error: mmap`; SpringBoard, mediaserverd, backboardd e chronod
  estáveis; a tela inicial aparece; o dispositivo "Mali-G72" é criado nos processos.
- **Aba GPU:** 59 PASS, 10 FAIL, 5 CRASHED, 0 HUNG, 10 SKIP (84 testes, 108 s). `metal.device PASS`;
  `metal.compute FAIL` (`foreign function` no `fix2`); `coreimage.software`/`default` FAIL (preto); os 5
  `scenekit`/`spritekit` CRASHED estão marcados de execuções anteriores.
- **Aba Metal (`fix3`):** 129 resultados de 137: 65 PASS, 59 FAIL, 4 SKIP, 1 CRASHED (`metal.mps`, marcado).
  8 testes não reportaram porque o app foi morto por jetsam em `metal.mem.room` (footprint de 910 MB antes de
  alocar 1,5 GB; no `fix2` passou com 413 MB). `metal.mps` cai com SIGABRT no MPSMatrix.
- **Ainda não rodaram:** Pixels, Scene, Effects e Flutter. O resumo das linhas lidas no console está em
  [2026-12-29-metal-check-resumo.log](logs/2026-12-29-metal-check-resumo.log) (log bruto perdido na limpeza do `/tmp`);
  detalhes, limites e créditos em [METAL.md](METAL.md).

### 2026-12-29 (madrugada): `fix4`

Com o bridge estendido (resolve de MSAA, draw/dispatch indiretos, LOD clamp, depth clip, view com swizzle) e o
frontend com constantes zero/`parentRelative`/`useHeap`/`globalTraceObjectID`:

- **Visto no aparelho:** 0 `hakios-guard`, 0 `MESA: error: mmap`; tela inicial desenhada; a suíte Metal rodou os 137
  testes em 110,2 s: **91 PASS, 35 FAIL, 3 CRASHED, 8 SKIPPED**.
- **Passaram a funcionar:** MSAA e resolve (`metal.msaa`, `msaa.memoryless`, `msaa.drawable`, `msaa.screen`, `msaa.many`,
  `msaa.depth`, `msaa.chain`, `msaa.stencil`, etc.), `metal.view.range`, `metal.heap`, `metal.compute` e
  `metal.compute.unorm8`, `metal.lod.clamp`, `metal.depth.clamp`, `metal.engine`, `metal.engine.screen`,
  `metal.consts.many`, `metal.compute.skinning`.
- **Ainda falham:** os recursos não suportados pelo PanVk/metal2vulkan (PVRTC, `ClipDistance`, `FramebufferFetch`,
  `StageStoresAndAtomics`, `UnknownIntrinsic`), seletores ainda ausentes (`parallelRenderCommandEncoder`, `NBTexture swizzle`,
  `copyFromBuffer:…options:`, `NBCommandBuffer userDictionary`), e comportamento errado em `metal.indirect`,
  `metal.indirect.dispatch`, `metal.spritekit`, `metal.scenekit`, `metal.restart`, `metal.enqueue`, `metal.status`,
  `metal.refused.skip`, `metal.occlusion`, `metal.msaa.memory`, `metal.msaa.reload`, `metal.apple.packed.read`.
- **Crash marcados de execuções anteriores:** `metal.mps`, `metal.mem.room`, `metal.gputime` (não reexecutados).
  `metal.mem.room` continua sem teste válido; Pixels, Scene, Effects e Flutter ainda não rodaram.
- Log filtrado: [2026-12-29-metalcheck-fix4-usb.log](logs/2026-12-29-metalcheck-fix4-usb.log).

### 2026-12-29 (noite): `fix5`, `fix6` e `fix7`

Com o bridge/frontend estendidos (swizzle no descritor, `userDictionary`, blits com `BlitOption`, tempos de
kernel/GPU do host, fila por `enqueue`, `MTLSharedEventListener`, `parallelRenderCommandEncoder`, censo de API e os
retornos nil para argument encoder/ICB):

- **Visto no aparelho:** as três imagens sobem com 0 `hakios-guard` e 0 `MESA: error: mmap`; a tela inicial é
  desenhada. Resultados completos: `fix5` `done 98 pass, 25 fail, 6 crashed, 8 skipped (137 tests, 80.4 s)`;
  `fix6` `done 98 pass, 24 fail, 7 crashed, 8 skipped (137 tests, 79.7 s)`;
  `fix7` `done 99 pass, 23 fail, 7 crashed, 8 skipped (137 tests, 66.8 s)`. Na `fix7`, `metal.event` estava marcado
  de uma execução anterior e passou no **Run again** (`heard as 1 in 10.1 ms`, 256 valores certos); a mesma
  reexecução parou em `metal.mps` (SIGABRT do MPSCore). Contando o evento, **100 testes já passam**.
- **Novos PASS:** `metal.swizzle`, `metal.status`, `metal.enqueue`, `metal.apple.ds.copy`, `metal.perf.control`
  (2,82 ms contra gate de 3 ms no `fix5`), `mps.histogram`, `mps.convolution`, `metal.parallel`, `metal.api` e
  `metal.event`.
- **Ainda falham (23):** recursos não suportados (PVRTC, `ClipDistance`, `FramebufferFetch`, `StageStoresAndAtomics`,
  `UnknownIntrinsic`, `A1BGR5Unorm`), comportamento errado em `metal.indirect`, `metal.indirect.dispatch`,
  `metal.restart`, `metal.occlusion`, `metal.spritekit`, `metal.scenekit` e `metal.perf.arrays`, além dos gates
  K40 de `metal.perf.control`/`metal.perf.toon`, `metal.triangle.*`, `metal.refused.skip` e `metal.msaa.memory`/`reload`.
- **MPS:** `mps.histogram` e `mps.convolution` passam; `metal.mps` (SIGABRT), `mps.blur`, `mps.scale` e
  `mps.probe` caem no `MPSCore`/`MPSImage` e ficam marcados até **Run again**. `metal.mem.room` e `metal.gputime`
  seguem marcados de execuções anteriores.
- Logs filtrados: [fix5](logs/2026-12-29-metalcheck-fix5-usb.log),
  [fix5 MPS](logs/2026-12-29-metalcheck-fix5-mps-usb.log), [fix6](logs/2026-12-29-metalcheck-fix6-usb.log),
  [fix7](logs/2026-12-29-metalcheck-fix7-usb.log), [fix7 Run again](logs/2026-12-29-metalcheck-fix7-event-usb.log).
  Detalhes e hashes em [METAL.md](METAL.md).

### 2026-12-29 (fim da noite): GPU Check com Metal fix7 e correção do dealloc

Imagem local `xnu-troika-glmetal3.img` (SHA-256 `77b1cf10…`), `fastboot boot`: kernel `fix7` (`ccba01ad…`),
`metal=2 applog=1`, `libhakios.gl.dylib` reconstruída com a correção abaixo (SHA-256 `964cba07…`), SystemCheck em
`etc/inject.conf` e job de teste que apaga o `gpucheck.log` no boot. Log:
[2026-12-29-systemcheck-gpu-metal-usb.log](logs/2026-12-29-systemcheck-gpu-metal-usb.log).

**Antes da correção** (imagem `glmetal2`, SHA-256 `b3cd6046…`, `libhakios.gl.dylib` `39262f0e…`): com 0
marcadores, 75 testes rodaram (58 PASS, 7 FAIL, 10 SKIP) e o app caiu depois de `coreimage.eagl` em
`OSMesaMakeCurrent`: `systemcheck: crash: signal 11 at pc libOSMesa.8.dylib+0x7cc8a0`, com
`libOSMesa.8.dylib+0xb6a0 libhakios.gl.dylib+0x5de7c libhakios.gl.dylib+0x9c94` no fim. O `atos` deu
`hakios_gl_make_current` (+52) chamado de `my_dealloc` (+172). O CoreImage libera um `EAGLContext` interno sem
drawable numa thread do libdispatch; o `dealloc` chamava `OSMesaMakeCurrent` mesmo assim. A correção em
`core/userland/src/eagl.c` só reativa o contexto e solta os drawables quando o contexto tem drawable
(`renderbuffer != 0`), e deixa de chamar `OSMesaMakeCurrent(NULL)` no `dealloc`; o contexto Mesa continua retido até o
fim do processo (`hakios_gl_destroy` é no-op). Validado no aparelho.

**Depois da correção:** 84 testes rodados em três execuções (o app caiu em `scenekit.gles2` e
`scenekit.gles2.snapshot`; o System Check marca o teste que caiu e a execução seguinte o pula): **60 PASS, 11 FAIL,
10 SKIP, 3 CRASHED**.

- **Metal (`metal=2`):** `metal.device PASS` (Mali-G72) e `metal.compute PASS` (add_one em 64 floats).
  `coreimage.eagl PASS`; `coreimage.software` e `coreimage.default` **FAIL** (preto, `(0,0,0,255)`) com Metal — na
  imagem sem Metal os dois passavam. As telas GL continuam passando.
- **CRASHED:** `scenekit.gles2` e `scenekit.gles2.snapshot` (SIGSEGV em `SceneKit+0x114204`, sem frames de
  `libhakios.gl`/`libOSMesa` no stack); `scenekit.default` (caminho Metal) caiu com
  `NSInvalidArgumentException: -[NBCommandBuffer presentDrawable:afterMinimumDuration:]: unrecognized selector` e
  SIGABRT — é seletor ausente no frontend Metal, não GL.
- **FAIL (11):** os 7 de GL/GLKit (`ctx.sharegroup`, `es1.fbo.d24s8`, `glkit.view`, `glkit.snapshot`,
  `glkit.base_effect`, `glkit.texture_loader`, `glkit.texture_loader.async`), `coreimage.software`,
  `coreimage.default`, `spritekit.view` (`11 update: calls in 1.0 s`) e `spritekit.texture` (`the sprite's texture
  (0,0,0,0)`). Na imagem 13 `spritekit.view` e `spritekit.texture` apareciam como CRASHED; aqui rodaram e falharam.
- **SKIP (10, com tentativa que falhou):** `es1.fbo.d16`, `es1.depth`, `es1.blend`, `es2.screen.msaa` (falta
  `GL_APPLE_framebuffer_multisample`), PVRTC (4) e DXT (2).
- **A observar:** um **Run again** na imagem 2 (sem boot limpo, depois de dois ciclos) terminou com todos os serviços
  do sistema encerrando juntos durante `es3.screen.invalidate`, sem `done` nem stack; não se repetiu nos boots
  limpos e a causa não foi confirmada.

#### Classificação dos testes: gerais, K40 e Arcturus

A classificação saiu da leitura de `gpu.m` e `metal.m` (fontes em `troika-state/metal/systemcheck-src`, fora do git) e
dos resultados do aparelho. **Atenção:** o `metal.m` local está à frente do app da `fix7`: o `g_tests[]` local tem 194
entradas (182 `metal.*`, 5 `mps.*` e 7 de sistema/`gpu.*`), enquanto o app da `fix7` tem 137 testes (125 `metal.*`).
57 testes `metal.*` do fonte local não existem nesse app e não têm resultado no aparelho. `gpu.service`,
`gpu.params`, `gpu.supply`, `gpu.hangs` e `gpu.dropped` estão em `metal.m` (aba Metal), não em `gpu.m` (aba GPU).

**Aba GPU (`gpu.m`, 84 testes): nenhum é K40-only.**

| Teste/família | Onde e por quê | Resultado com fix7 + Metal |
|---|---|---|
| `ctx.sharegroup` | `gpu.m:1111-1176`, registro em `3939`; geral iOS/GL | FAIL: `in the second context: GL_INVALID_OPERATION` |
| `es1.fbo.d24s8` | `gpu.m:1271-1281,1321`; geral GLES1, gate `GL_OES_packed_depth_stencil` | FAIL: `GL_INVALID_OPERATION` |
| `es1.fbo.d16`, `es1.depth`, `es1.blend` | gate `GL_OES_framebuffer_object`; falta a extensão | SKIP, tentativa falhou (`GL_INVALID_OPERATION`) |
| `es2.screen.msaa` | `gpu.m:2997`, gate `468-479`, MSAA em `2493-2837`; geral | SKIP: falta `GL_APPLE_framebuffer_multisample`; tentativa falhou. `es3.screen.msaa` PASS |
| GLKit (5) | `gpu.m:3004-3339`, registros `4007-4011`; geral iOS | FAIL: `glkit.view` drawable 0x0, snapshot nil, `base_effect`/`texture_loader`; `texture_loader.async` também depende de sharegroup |
| `coreimage.eagl` | `gpu.m:3442-3480`, registro `4019`; geral | PASS |
| `coreimage.software` | `gpu.m:3482-3487`, registro `4020`; geral | PASS sem Metal; FAIL preto com Metal |
| `coreimage.default` | `gpu.m:3489-3493`, registro `4021`; geral, caminho Metal no iPhone | PASS sem Metal; FAIL preto com Metal |
| `metal.device`, `metal.compute` | `gpu.m:3495-3589`, registros `4023-4024`; gerais de Metal | PASS com `metal=2` (Mali-G72; add_one em 64 floats) |
| `scenekit.gles2`, `.snapshot` | `gpu.m:3738-3749`; gerais (GLES2 explícito) | CRASHED: SIGSEGV em `SceneKit+0x114204` |
| `scenekit.default` | `gpu.m:3751-3755`; geral (Metal por padrão) | CRASHED: `NSInvalidArgumentException` por `-[NBCommandBuffer presentDrawable:afterMinimumDuration:]` ausente, depois SIGABRT |
| `spritekit.view`, `.texture` | `gpu.m:3771-3898`; gerais | FAIL: `11 update: calls in 1.0 s`; textura `(0,0,0,0)` |
| PVRTC (4) | `gpu.m:1735-1754`; geral iOS (formato de jogos PowerVR); comentário de Adreno é motivação | SKIP: falta `GL_IMG_texture_compression_pvrtc`; tentativa falhou |
| DXT1/DXT5 | `gpu.m:1770-1815`; sonda opcional geral | SKIP: falta extensão; tentativa falhou |

Passam ainda, entre outros, `ctx.es1/es2/es3`, `ctx.bundle`, `es2.finish`, `displaylink.*`, ETC1/ETC2/EAC/ASTC e as
telas `es*.screen` (inclusive `es3.screen.msaa`, `es2.screen.discard`, `es3.screen.invalidate`).

**Aba Metal (`metal.m`):**

| Categoria | Testes e onde no fonte | Observação/resultado na fix7 |
|---|---|---|
| K40/port | `metal.triangle.offscreen`/`.layer` (`1072-1077,1109-1111`); `metal.refused.skip` (`9303-9306,9344`); `metal.msaa.memory` (`17537-17588,18420-18423`); `metal.msaa.reload` (`19220-19244,19575-19582`); `metal.mem.room` (`20975-20989,21093-21118`); `metal.prog.overlap` (`20774-20787,20896,20954-20972`); `metal.stress` (`13083-13150`); `metal.compute.skinning.frame` (`18884-18942`) | K40-only/port: `triangle.*` FAIL `no pipeline ((null))` (hack de quad do driver K40); `refused.skip` FAIL pixel `(8,0) 0 0 0 0` (offset 4/fetch 64 no K40); `msaa.memory` FAIL (UBWC/tiles/freedreno; inclui pixels errados em sRGB/MSAA que podem ser bug geral); `msaa.reload` FAIL (retenção de amostras em tiles fora da spec); `mem.room` CRASHED marcado (jetsam; K40 não impõe limite); `prog.overlap` FAIL antes do gate por `StageStoresAndAtomics` (gate K40/hang Adreno 650); `stress` e `compute.skinning.frame` SKIP (opt-in K40) |
| Gates de tempo calibrados no K40 | `metal.perf.control` (`11411-11423,12076-12145`; 3 ms); `metal.perf.toon` (`11417-11428,12402-12405,12465-12468`; 25 ms/40x); `metal.perf.arrays` (`12191-12195,12279-12286`; 60 ms/150x/3x) | Não são requisito de API: `control` FAIL 5,45 ms na fix7 (PASS 2,82 ms na fix5); `toon` FAIL 172,89 ms; `arrays` FAIL com NaN (bug geral) |
| Arcturus-only | `metal.binary.archive` (`21898-21903`), `metal.binary.archive.payload` (`24728-24735`), `metal.texture.nocopy` (`24340-24348`) | Gate `hasPrefix:@"Arcturus"`; dariam SKIP no troika; **não existem no app fix7 de 137 testes** (sem resultado observado) |
| Citados como K40, mas gerais | `metal.maps.satellite` (FramebufferFetch) FAIL; `metal.fresh.contents` PASS; `metal.stencil.levels` FAIL (`StageStoresAndAtomics`); `metal.stencil.edges/ref` PASS; `metal.msaa.bins` PASS; `metal.gputime` CRASHED marcado; `metal.simd2` FAIL (`UnknownIntrinsic`); `mps.*`/`metal.mps` CRASHED (MPS/MPSCore), `mps.histogram`/`mps.convolution` PASS; `metal.compressed` FAIL (PVRTC); `metal.apple.packed.read` FAIL (`A1BGR5Unorm`) | Mistura de recursos não suportados pelo PanVk/metal2vulkan e comportamento ainda errado; não são exclusivos do K40 |
| Infra do port que passa no troika | `metal.services`, `metal.private`, `metal.adddevice`, `metal.register`; `app.no_opengles` e `gpu.*` SKIP | `gpu.*` é K40 (serviço/GPU/sysctls do kernel do K40); no troika não há esse serviço/sysctl |

Na fix7 a aba Metal fez `done 99 pass, 23 fail, 7 crashed, 8 skipped (137 tests, 66.8 s)`; `metal.event` passou no Run
again, perfazendo 100 PASS. Detalhes em [METAL.md](METAL.md).

### 2026-12-30: GPU Check com os crashes do SceneKit/GLKit e o sharegroup corrigidos

Imagem local `xnu-troika-glmetal8.img` (SHA-256 `99d1a0cb…`), `fastboot boot`: o mesmo kernel fix7 (`ccba01ad…`),
`metal=2 applog=1`, `libhakios.gl.dylib` `c67bd16a…` (com o `_private` do `EAGLContext`, sharegroup real e defaults
highp de samplers) e `HakiosMetal` `c295110c…` (`presentDrawable:afterMinimumDuration:`, `logs` e diagnóstico de
pipeline). SystemCheck em `etc/inject.conf`. Log filtrado:
[2026-12-30-systemcheck-gpu-glmetal8-usb.log](logs/2026-12-30-systemcheck-gpu-glmetal8-usb.log).

**Visto no aparelho:** 84 testes numa execução, sem crash: `done 69 pass, 5 fail, 0 crashed, 0 hung, 10 skipped
(84 tests, 38.7 s)`.

**Causas dos crashes e correções (vistas no aparelho):**

- `scenekit.gles2` e `scenekit.gles2.snapshot`: o `EAGLContext` não tinha o ivar `_private` preenchido, então os stubs
  `gl*` do OpenGLES.framework (que GLKit e SceneKit chamam em vez do nosso glapp) liam tabela nula e eram no-op; o
  SceneKit dereferenciava o que não recebia. O `struct eagl` ganhou o prefixo de 0x20 bytes que a Apple espera
  (`head[0]` = objeto EAGLContext; bit 0 de `[0x18]` evita retain/release dela) e `_private` passa a apontar para ele;
  no dealloc a TSD da Apple é limpa antes de liberar a memória. Os dois PASS.
- `scenekit.default` (Metal): faltavam `-[NBCommandBuffer presentDrawable:afterMinimumDuration:]` (SceneKit apresenta
  o drawable com duração mínima) e `-[NBCommandBuffer logs]` (o handler de conclusão o lê quando o buffer falha). O
  primeiro causava `NSInvalidArgumentException`/SIGABRT e, corrigido, o segundo causava o mesmo em
  `-[NBCommandBuffer finish]`. No frontend `presentAfterMinimumDuration:` vai ao drawable e `logs` devolve um
  `NSArray` vazio. `scenekit.default` passou a rodar e deu PASS (31 updates/s). **Atenção:** o pipeline Metal do
  SceneKit ainda chega nil (`foreign render pipeline: nil 0x0`, 32 vezes) e o snapshot Metal do SceneKit
  (`metal.scenekit`, na aba Metal) continua branco; o teste da GPU só mede updates/s. O desenho Metal do SceneKit
  segue em aberto (ver [METAL.md](METAL.md)).
- `glkit.base_effect`: o link falhava com `declarations for uniform 'unit2d' have mismatching precision qualifiers`;
  a reescrita GLSL transforma `lowp`/`mediump` em `highp`, mas `sampler2D` sem qualificador ficava no default lowp em
  um estágio e highp no outro. Os defaults `precision highp sampler2D/Cube/3D/2DArray` na reescrita fazem o programa
  linkar; PASS.
- `ctx.sharegroup` e `glkit.texture_loader.async`: `-sharegroup` devolvia nil e `initWithAPI:sharegroup:` ignorava o
  grupo. Agora cada grupo é um `EAGLSharegroup` com `_private` de 0x20 bytes (`API` no primeiro campo, como o
  GLKTextureLoader lê) e os contextos do grupo usam `OSMesaCreateContextAttribs` com o contexto compartilhado do
  primeiro; `-sharegroup` devolve o objeto. Ambos PASS (o loader assíncrono cria um contexto no sharegroup e a
  textura aparece no contexto chamador).

**Resultado por família:** PASS 69 (todos os `ctx.*`, FBOs/texturas/telas ES2/ES3, displaylink, os 5 `glkit.*`,
`coreimage.eagl`, `metal.device`, `metal.compute`, `scenekit.gles2`, `.snapshot` e `.default`); FAIL 5; SKIP 10.

**FAIL (5):**

- `es1.fbo.d24s8` — `GL_INVALID_OPERATION` no FBO RGBA8+DEPTH24_STENCIL8 do contexto ES1 (`es1.fbo.d16`, `es1.depth`
  e `es1.blend` são SKIP pelo mesmo motivo: o perfil ES1 do Mesa não tem as extensões de FBO). **GL/Mesa**; ES2/ES3
  passam.
- `coreimage.software` e `coreimage.default` — pretos `(0,0,0,255)` com Metal. Os dois `CIContext` saem `(metal …)`
  mesmo com `kCIContextUseSoftwareRenderer`; sem Metal (imagem 13) ambos passavam pelo caminho GL. No caminho Metal o
  CoreImage pede `newLibraryWithStitchedDescriptor:error:` (MTLFunctionStitching) e, como o frontend não o
  implementa, a chamada cai no `_MTLDevice` da Apple, que rejeita os nossos `NBFunction`
  (`descriptor.functions[0] does not conform to MTLFunction`); aparecem também `Failed to load
  'ci_stdlib'/'ci_filters'/'ci_filters_stitchable' Metal library`. **Metal/frontend (falta MTLFunctionStitching) +
  caminho Metal do CoreImage**; não é GL.
- `spritekit.view` (14 updates em 1,1 s, ~12,7/s < 30) e `spritekit.texture` (textura `0,0,0,0`) — família
  Metal/CoreImage (as falhas de `ci_*`/stitching aparecem na janela do `spritekit.texture`); não são K40-only. O
  `spritekit.view` não registrou recusa de pipeline do nosso frontend; o ritmo cai. **Metal/CoreImage**.

**SKIP (10, tentativa falhou):** `es1.fbo.d16`, `es1.depth`, `es1.blend` (falta `GL_OES_framebuffer_object` no ES1),
`es2.screen.msaa` (falta `GL_APPLE_framebuffer_multisample`), PVRTC4/PVRTC2 (falta
`GL_IMG_texture_compression_pvrtc`), DXT1/DXT5 (falta S3TC/DXT). **GL/Mesa/Panfrost** (extensões ausentes), não
K40-only.

**Antes destes resultados:** na `glmetal5` (só o `_private` do EAGLContext + `presentDrawable:afterMinimumDuration:`)
foram 65 PASS, 8 FAIL, 10 SKIP, 1 CRASHED (`scenekit.default` em `-[NBCommandBuffer logs]`); `ctx.sharegroup`,
`glkit.base_effect` e `glkit.texture_loader.async` ainda falhavam. Na `glmetal7` (+ sharegroup e precisão) foram
67 PASS, 6 FAIL, 10 SKIP, 1 CRASHED (`glkit.texture_loader.async` SIGSEGV em `OpenGLES+0x735c` porque o
`EAGLSharegroup` não tinha `_private`); `ctx.sharegroup` e `glkit.base_effect` passaram e `scenekit.default` já não
crashava (26 updates). A `glmetal8` corrige o `_private` do sharegroup (`API` em `[0]`).

**Aba Metal (mesma imagem `glmetal8`, aba Metal acionada na tela; log filtrado
[2026-12-30-metalcheck-glmetal8-usb.log](logs/2026-12-30-metalcheck-glmetal8-usb.log)):** 137 testes; cinco
execuções, as quatro primeiras caíram em `MPSCore`/MPS (SIGSEGV `MPSCore+0x41b9c` em `mps.scale`, `mps.blur`,
`mps.probe`; SIGABRT `MPSCore`/`MPSMatrix` em `metal.mps`) e a quinta passou por `metal.mem.room` (PASS 2,91 s,
footprint 2524 MB) e ainda rodava sem `done` quando a captura foi encerrada (~170 s). Resultados vistos em pelo menos
uma execução (119 testes distintos): 93 PASS, 18 FAIL, 4 SKIP, 4 CRASHED; a aba **não fechou `done`** nesta rodada.
Não houve reinício do aparelho: só o app caiu e foi reaberto. `metal.spritekit` continua preto, `metal.scenekit`
branco; `metal.indirect`, `metal.indirect.dispatch`, `metal.restart`, `metal.occlusion`, `metal.compressed`,
`metal.clip`, `metal.features`, `metal.maps.satellite`, `metal.stencil.levels`, `metal.prog.overlap`, `metal.simd2`,
`metal.samplepos`, `metal.apple.packed.read`, `metal.triangle.*` e `metal.refused.skip` seguem falhando como na
`fix7`. **`metal.perf.*`** (5ª execução, **aparelho já quente**: 69–71 °C no início, 69–71 °C e 70,2 °C / 1053 MHz no
trecho): `metal.perf.control` PASS 2,34 ms (gate 3 ms; 4x MSAA 6,45 ms), `metal.perf.arrays` FAIL 920,49 ms,
`metal.perf.toon` FAIL 42,97 ms (controle 2,34 ms = 18,3x; gate 25 ms). **Não é uma medição a frio**: o aparelho
vinha de outras sessões e o teto de 1053 MHz estava ativo; `arrays` e `toon` continuam com as ressalvas de gate K40.
`metal.engine.screen` foi citado como tendo derrubado uma das execuções (ver log).

## Vídeo

`AVPlayer` tocou o vídeo de teste de 640×360 em repetição, com o tempo avançando e `readyForDisplay 1`. **Passou.**

## Sensores e entradas

| Item | O que o app mostrou |
|---|---|
| Tela | 1125×2436 (perfil do iPhone X), máximo e medido 55 quadros/s |
| Toque | disponível, até 5 dedos |
| Bateria | nível e "charging"; estado térmico `nominal`; modo de pouca energia desligado |
| Proximidade | diz "available", mas não há driver ligado: 0 mudanças |
| Brilho da tela | 100 % |
| Luz ambiente | indisponível |
| Acelerômetro, giroscópio, magnetômetro, barômetro, pedômetro | esperando dados; nenhum valor |
| Localização | serviços desligados, permissão negada |
| Microfone | aparece como disponível, mas lê −120 dBFS (silêncio digital) |
| Câmeras | nenhuma encontrada |
| Bluetooth | não suportado |
| Botões de volume | 0 mudanças; nenhum botão foi apertado durante o teste |
| Orientação | retrato, 0 mudanças |
| Vibração (haptics) | **não vibra** (testado pelo mantenedor) |

## O que não foi rodado

GPS, Motion, Effects, Pixels, Scene, Flutter e IR. Pixels, Scene e Effects dependem de Metal. Na noite de
2026-12-29 rodaram as abas GPU e Metal em `metal=2` (seção acima); as outras continuam por rodar.

## Próximos passos sugeridos

1. GLKit (`renderbufferStorage:fromDrawable:`/`presentRenderbuffer:`), sharegroup, FBO de ES1 e MSAA de ES2.
2. Metal: fechar `metal.mps` (SIGABRT) e `metal.mem.room` (jetsam), os recursos de shader/MSAA e os seletores
   ausentes; depois Pixels, Scene, Effects e CoreImage ([METAL.md](METAL.md)).
3. Sensores, áudio e vibração: imagens prontas ainda não testadas ([ROTEIRO.md](ROTEIRO.md)).
