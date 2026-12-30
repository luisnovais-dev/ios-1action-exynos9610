# System Check no aparelho (2026-12-28; GPU renovado em 2026-12-29)

[ios-system-check](https://github.com/xiongnemo/ios-system-check) 1.11, escrito para o port do Redmi K40, rodado no
troika com a imagem do `boot_b` (iOS 16.5, `SystemCheck.app` em `/Applications`). Os testes foram acionados pela USB; o
Metal e o vídeo também pelo mantenedor. Linhas do console: [log de 2026-12-28](logs/2026-12-28-systemcheck-usb.log) e
[log de 2026-12-29](logs/2026-12-29-systemcheck-gpu-usb.log). Os sensores só aparecem na tela do app e foram lidos por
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
`scenekit.gles2`, o Metal, SceneKit/SpriteKit e o restante não-GL seguem no trabalho de Metal ([METAL.md](METAL.md));
GLKit, sharegroup, FBO de ES1, MSAA de ES2 e PVRTC/DXT são o que resta de GL.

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
