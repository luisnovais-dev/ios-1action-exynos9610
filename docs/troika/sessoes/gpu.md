# GPU e OpenGL ES nos aplicativos

Regras comuns: [README.md](README.md).

**Branch:** `claude/kind-proskuriakova-94541b`, worktree `.claude/worktrees/kind-proskuriakova-94541b`.

**Ler antes:** [GPU.md](../GPU.md), [GPU-DVFS.md](../GPU-DVFS.md), [GPU-RESULTADOS.md](../GPU-RESULTADOS.md), [SYSTEMCHECK.md](../SYSTEMCHECK.md), [IMAGENS.md](../IMAGENS.md) (GL=1).

## Onde está (2026-12-30)

A interface do iOS é desenhada pela Mali-G72, com clock até 1053 MHz. A biblioteca de GL do port chega agora a **todo app** (inclusive IPA): `core/xnu/hakios.patch` aceita prefixo de caminho no `kern.exec_inject`, o `build.sh` injeta `libhakios.gl.dylib` e `libhakios.glapp.dylib` em `/Applications/` e em `Bundle/Application/`, e o `glapp` interpõe as funções `gl*` do OpenGLES.framework. O `eagl.c` cobre inicializadores, contexto atual, drawables (`renderbufferStorage:fromDrawable:`/`presentRenderbuffer:`) e passa adiante shaders com `#version` próprio.

No System Check (aba GPU, kernel fix7, `metal=2`, imagem local `glmetal8`, `xnu-troika-glmetal8.img`): **69 PASS, 5 FAIL, 10 SKIP e 0 CRASHED** em 84 testes, numa execução. Passam contextos ES1/ES2/ES3, FBOs ES2/ES3, texturas (inclusive ETC/ASTC), shaders de app, telas GL, displaylink, **os 5 `glkit.*`**, `ctx.sharegroup`, `coreimage.eagl`, `metal.device`, `metal.compute`, `scenekit.gles2`, `scenekit.gles2.snapshot` e `scenekit.default`. Ficam **5 FAIL**: `es1.fbo.d24s8` (GL/Mesa ES1), `coreimage.software` e `coreimage.default` (Metal/CoreImage: falta MTLFunctionStitching no frontend; `descriptor.functions[0] does not conform to MTLFunction`) e `spritekit.view`/`texture` (Metal/CoreImage). Os 10 SKIP são extensões ausentes no Mesa/Panfrost: FBOs ES1, MSAA de ES2, PVRTC e DXT.

Os três crashes do SceneKit foram resolvidos: `gles2`/`.snapshot` pelo `_private` do EAGLContext (os stubs `gl*` da Apple passam a despachar na nossa tabela), e `scenekit.default` pelos seletores `presentDrawable:afterMinimumDuration:` e `logs` no frontend Metal (commits `699d00a`, `5f29d17`, `6429508`). O `scenekit.default` ainda recebe pipeline nil (`foreign render pipeline: nil 0x0`) — o PASS é de updates/s; `metal.scenekit` segue branco. O sharegroup real (OSMesa com contexto compartilhado + EAGLSharegroup com API em `_private`) destravou `ctx.sharegroup` e `glkit.texture_loader.async`. Logs: [2026-12-30-systemcheck-gpu-glmetal8-usb.log](../logs/2026-12-30-systemcheck-gpu-glmetal8-usb.log) e [2026-12-30-metalcheck-glmetal8-usb.log](../logs/2026-12-30-metalcheck-glmetal8-usb.log).

A aba Metal na mesma imagem não fechou `done`: 4 execuções caíram em `MPSCore`/MPS e a 5ª passou por `metal.mem.room` (PASS, 2524 MB) e ainda rodava; `metal.perf.control` PASS 2,34 ms, `arrays` FAIL 920,49 ms e `toon` FAIL 42,97 ms, com o aparelho já quente (69–71 °C, 1053 MHz). Não houve reinício do aparelho no Run again.

## Próximos passos

1. CoreImage/SpriteKit Metal: implementar (ou decidir) MTLFunctionStitching no frontend/metal2vulkan (`newLibraryWithStitchedDescriptor:error:`) para `ci_stdlib`/`ci_filters`; deve ajudar `spritekit.texture` e possivelmente `spritekit.view`.
2. SceneKit Metal: achar por que `setRenderPipelineState:` recebe nil e o pipeline nunca chega (o `metal.scenekit` está branco) — ver [METAL.md](../METAL.md).
3. GL/Mesa: `es1.fbo.d24s8` e extensões ES1 (`GL_OES_framebuffer_object`/depth/stencil), `es2.screen.msaa`, PVRTC/DXT — ver se o Panfrost oferece as extensões ou se o perfil ES1 do OSMesa pode expô-las.
4. MPS (`metal.mps`/`mps.blur`/`scale`/`probe`) para a aba Metal fechar `done`; `metal.perf.*` a frio (não foi possível nesta rodada: o aparelho vinha quente de outras sessões).
5. Fluidez (o gargalo visto é a CPU) e uso longo. A issue #1 do fork é a origem do tópico.

## Atenção

O ramdisk com GPU é `root-boot-gl.apfs`, gerado com `GL=1` no desktop Linux (nunca rodou no Mac).

## Prompt para abrir a sessão

```text
Tópico: GPU e OpenGL ES nos aplicativos, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/gpu.md e siga-os:
branch claude/kind-proskuriakova-94541b, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
