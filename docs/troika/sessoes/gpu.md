# GPU e OpenGL ES nos aplicativos

Regras comuns: [README.md](README.md).

**Branch:** `claude/kind-proskuriakova-94541b`, worktree `.claude/worktrees/kind-proskuriakova-94541b`.

**Ler antes:** [GPU.md](../GPU.md), [GPU-DVFS.md](../GPU-DVFS.md), [GPU-RESULTADOS.md](../GPU-RESULTADOS.md), [SYSTEMCHECK.md](../SYSTEMCHECK.md), [IMAGENS.md](../IMAGENS.md) (GL=1).

## Onde está (2026-12-29)

A interface do iOS é desenhada pela Mali-G72, com clock até 1053 MHz. A biblioteca de GL do port chega agora a **todo app** (inclusive IPA): `core/xnu/hakios.patch` aceita prefixo de caminho no `kern.exec_inject`, o `build.sh` injeta `libhakios.gl.dylib` e `libhakios.glapp.dylib` em `/Applications/` e em `Bundle/Application/`, e o `glapp` interpõe as funções `gl*` do OpenGLES.framework. O `eagl.c` cobre inicializadores, contexto atual, drawables (`renderbufferStorage:fromDrawable:`/`presentRenderbuffer:`) e passa adiante shaders com `#version` próprio.

No System Check (aba GPU, kernel fix7, `metal=2`, imagem local `glmetal3`): **60 PASS, 11 FAIL, 10 SKIP e 3 CRASHED** em 84 testes, em três execuções (crashes marcados). Passam contextos ES1/ES2/ES3, FBOs ES2/ES3, texturas (inclusive ETC/ASTC), shaders de app, telas GL, `coreimage.eagl`, `metal.device` e `metal.compute`. O `dealloc` do CoreImage foi corrigido (`my_dealloc` só reativa o contexto e solta drawables se o contexto tem drawable; não chama `OSMesaMakeCurrent(NULL)`), o que tirou o crash em `OSMesaMakeCurrent`; `hakios_gl_destroy` continua no-op. Crasham `scenekit.gles2` e `scenekit.gles2.snapshot` (SIGSEGV em SceneKit) e `scenekit.default` (seletor `NBCommandBuffer presentDrawable:afterMinimumDuration:` ausente no frontend Metal). `coreimage.software`/`default` falham preto com Metal. Faltam GLKit (5), `ctx.sharegroup`, `es1.fbo.d24s8`, `es2.screen.msaa` e as compressões PVRTC/DXT.

## Próximos passos

GLKit, sharegroup, FBO de ES1 e MSAA de ES2; investigar o crash do SceneKit GL (`SceneKit+0x114204`) e os FAIL de SpriteKit; corrigir o seletor `NBCommandBuffer presentDrawable:afterMinimumDuration:` no frontend Metal (ou tratar com o agente de Metal); `coreimage.software`/`default` com Metal. Depois, fluidez (o gargalo visto é a CPU) e uso longo. A issue #1 do fork é a origem do tópico.

## Atenção

O ramdisk com GPU é `root-boot-gl.apfs`, gerado com `GL=1` no desktop Linux (nunca rodou no Mac).

## Prompt para abrir a sessão

```text
Tópico: GPU e OpenGL ES nos aplicativos, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/gpu.md e siga-os:
branch claude/kind-proskuriakova-94541b, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
