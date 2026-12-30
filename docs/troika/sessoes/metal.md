# Metal

Regras comuns: [README.md](README.md).

**Branch:** `claude/metal`, worktree `.claude/worktrees/metal`.

**Ler antes:** [METAL.md](../METAL.md), [SYSTEMCHECK.md](../SYSTEMCHECK.md), [../../metal-wip/README.md](../../../metal-wip/README.md).

## Onde está (2026-12-29, noite)

Tudo em `main` (merge do branch `claude/metal` em 2026-12-29); o branch e a worktree continuam para o próximo lote.

- **Funciona, visto no aparelho** (`metal=1`): o `m2v_test` passa inteiro na Mali-G72 (autoteste, três kernels, um
  triângulo); a API Metal cria o dispositivo `"Mali-G72"`, buffers, a biblioteca de shaders do sistema e cópias
  pela GPU. O PanVk enumerava a GPU e travava ao fechar uma cerca (`hakios-native-sync.c`), corrigido.
- **Funciona, visto no aparelho** (`metal=2`): as imagens `fix2`…`fix7` sobem com **0 `hakios-guard` e 0
  `MESA: error: mmap`**; SpringBoard, mediaserverd, backboardd e chronod estáveis; a tela inicial é desenhada; o
  `HakiosMetalDevice` (`"Mali-G72"`) é criado nos processos. A queda em ciclo com `OS_REASON_GUARD` acabou.
- **System Check, aba Metal:** `fix4` fez 91 PASS, 35 FAIL, 3 CRASHED, 8 SKIP (137 testes, 110,2 s); `fix5` fez
  **98 PASS, 25 FAIL, 6 CRASHED, 8 SKIP** (80,4 s); `fix6`, **98 PASS, 24 FAIL, 7 CRASHED, 8 SKIP** (79,7 s); `fix7`,
  **99 PASS, 23 FAIL, 7 CRASHED, 8 SKIP** (66,8 s). Na `fix7`, `metal.event` estava marcado de uma execução anterior;
  em **Run again** ele passou (`heard as 1 in 10.1 ms`), e a reexecução parou em `metal.mps` (SIGABRT do MPSCore).
  Contando o `metal.event`, **100 testes já passam**.
- **Passaram a funcionar nas imagens `fix5`/`fix6`/`fix7`:** `metal.swizzle`, `metal.status`, `metal.enqueue`,
  `metal.apple.ds.copy`, `metal.perf.control` (2,82 ms contra gate de 3 ms no `fix5`), `mps.histogram`,
  `mps.convolution`, `metal.parallel`, `metal.api` e `metal.event`.
- **O que ainda falha (23 na `fix7`):**
  - **Recursos/formatação não suportados pelo PanVk/metal2vulkan:** `metal.compressed` (PVRTC), `metal.clip`
    (`ClipDistance`), `metal.features`/`metal.maps.satellite` (`FramebufferFetch`),
    `metal.stencil.levels`/`metal.prog.overlap` (`StageStoresAndAtomics`), `metal.simd2`/`metal.samplepos`
    (`UnknownIntrinsic`) e `metal.apple.packed.read` só em `A1BGR5Unorm`.
  - **Comportamento errado / a investigar:** `metal.indirect` (4096 píxeis pretos), `metal.indirect.dispatch`
    (128 e 192 de 256 errados), `metal.restart` (`OutOfMemory(Device)` com índices de 32 bits; 16 bits passa),
    `metal.occlusion` (`r[1]=2016` em vez de 0), `metal.spritekit`/`metal.scenekit` e `metal.perf.arrays` (NaN).
  - **MPS:** `mps.histogram` e `mps.convolution` passam; `metal.mps` (SIGABRT), `mps.blur`, `mps.scale` e
    `mps.probe` caem no `MPSCore`/`MPSImage` (SIGSEGV/SIGABRT) e ficam marcados até **Run again**.
  - **Crash marcados não reexecutados:** `metal.mem.room` (footprint/jetsam) e `metal.gputime`. `metal.engine.screen`
    passou nas execuções completas, mas falhou uma vez no Run again com `NSRangeException` interno do System Check
    (`index 56 beyond bounds [0 .. 52]`), a confirmar.
  - **K40-específico ou dependente do port:** `metal.triangle.offscreen`/`.layer`, `metal.refused.skip`,
    `metal.msaa.memory`/`metal.msaa.reload`, `metal.perf.toon` (gate de 25 ms; 172,9 ms) e `metal.perf.control`
    (gate de 3 ms: 2,82 ms no `fix5`, 5,45–7,99 ms no `fix6`/`fix7`; medir com o aparelho frio antes de tratar como
    regressão).
- **Logs filtrados:** [fix4 completo](../logs/2026-12-29-metalcheck-fix4-usb.log),
  [fix5 completo](../logs/2026-12-29-metalcheck-fix5-usb.log),
  [fix5 MPS](../logs/2026-12-29-metalcheck-fix5-mps-usb.log),
  [fix6 completo](../logs/2026-12-29-metalcheck-fix6-usb.log),
  [fix7 completo](../logs/2026-12-29-metalcheck-fix7-usb.log) e
  [fix7 Run again (evento)](../logs/2026-12-29-metalcheck-fix7-event-usb.log).
- **Código que sustenta isso:** `1527-vm-guard-stack-dump.patch` (pilha do guard pelo kernel); contagem de referências
  no `hakios_drm_map`/`hakios_drm_unmap` e mapeamento por faixa (`pan_kmod.h`); `bitcodeData`/AIR para funções da
  Apple; bridge com MSAA/resolve, indiretos, LOD clamp, depth clip, swizzle no descritor, `userDictionary`,
  `BlitOption`, tempos de kernel/GPU; fila por `enqueue`; `MTLSharedEventListener`; encoder paralelo com replay em
  ordem de criação. O kernel é `core/hakios-kernel` (SHA-256
  `ccba01ada413f0abe8ed6d410da928bb4ea146bd1cbed6695ab0f9c45419374e`), o driver `libhakios.vk.dylib`
  `86ebd738dbc8cded5106faa8ecc22a5ad6fc546f2b86b81d99be533f4b187e43` e o `libmetal2vulkan.dylib`
  `3c31bb91ce7c75dbc1a55bed16c09867604ab51814004c550912451d1b561f35`.
- **Imagens locais (fora do git, em `imagens-troika/`):** `xnu-troika-metal-fix7.img`
  (`c874bd2182aad627b5c9033b17b75d4bf05663448641539184f9eb26c8c57f40`; `HakiosMetal` `667decfd…`) é a última;
  `fix5` e `fix6` também ficaram. A `fix7` é a recomendada para o próximo teste.
- **Kernel, visto no aparelho:** o patch `1527-vm-guard-stack-dump.patch` escreve `hakios-guard:` com intervalo,
  pid, gap, `pc`, `lr`, `sp`, `fp` e até 24 quadros com o trecho mapeado de cada um. Logs:
  [guard8](../logs/2026-12-29-metal-guard-usb.log), [diagnóstico](../logs/2026-12-29-metal-guard-diag-usb.log).
- **Aparelho:** foi devolvido ao fastboot em 2026-12-29 22:10 (sem leitores seriais). O System Check agora está na
  **dock, ao lado do telefone** (ícone escuro; toque `339 926` em coordenadas 0–1000). `touch` usa **milésimos da
  tela (0–1000)**, não píxeis. O botão `Run` fica em `917 81` e vira **Run again** depois da primeira execução; o
  segundo toque esquece os marcadores de crash e roda tudo de novo. O aparelho auto-bloqueia em `30 s; para acordar,
  `button home`; o swipe de desbloqueio `touch 500 950 500 300 300` começa em cima da dock e, se a tela já estiver
  desbloqueada, pode arrastar ícones dela — usar só quando a tela estiver bloqueada.
- **Ainda não rodaram:** Pixels, Scene, Effects e Flutter; CoreImage por Metal continua preto.

## Para a sessão de GPU usar daqui

- O dispositivo Metal está funcional com `metal=2`; a `fix7` é a imagem de teste recomendada. O `GPU Check` pode rodar
  com `metal=2` para ver `metal.device`, `metal.compute` e o caminho Metal de SceneKit/SpriteKit/CoreImage.
- Antes de tratar falhas da aba GPU como regressão do GL, **classificar os testes que são só do fork K40** (comentários
  e condições de `gpu.m`/`metal.m`, issues `hakios-alioth`): `gpu.service`, `gpu.params`, `gpu.supply`, `gpu.hangs` e
  `gpu.dropped` dependem de sysctls do kernel do K40; `scenekit.*`, `spritekit.*`, `coreimage.*`, `metal.device`,
  `metal.compute` e os testes de `coreimage` misturam caminhos GL/Metal e podem ter suposições do port K40 (por exemplo
  extensões, UBWC, gates de tempo e famílias de GPU). Registrar a classificação em `SYSTEMCHECK.md`.
- Testes de Metal que ainda falham e afetam apps (indiretos, `restart`, `occlusion`, SpriteKit/SceneKit, CoreImage)
  estão em `METAL.md`; a sessão de GPU pode ajudar com os que são do caminho Metal/GL, mas não deve mexer no kernel nem
  nos arquivos de Metal sem combinar com a sessão de Metal.

## Recebido da sessão de GPU (2026-12-30)

A sessão de GPU (`claude/kind-proskuriakova-94541b`) implementou no frontend, nas duas cópias
(`metal-wip/frontend/` e `core/userland/src/metalvk/`), o que faltava para os apps Metal (commit `6429508`):
`-[NBCommandBuffer presentDrawable:afterMinimumDuration:]`, `-[NBCommandBuffer logs]` (array vazio) e diagnóstico
de recusa de pipeline (`foreign render pipeline: <classe/ponteiro>`, falhas de `renderDescriptor`/`nbFunctionFrom`).

- **Visto no aparelho (imagem local `glmetal8`, kernel fix7, `HakiosMetal` fix10):** o GPU Check fechou 84 testes
  com 69 PASS, 5 FAIL, 10 SKIP e **0 CRASHED**; `scenekit.default` (Metal) deixou de crashar e deu PASS (31
  updates/s). `scenekit.gles2`/`.snapshot` também passam (correção do `_private` do EAGLContext, do lado do GL).
  Logs: [2026-12-30-systemcheck-gpu-glmetal8-usb.log](../logs/2026-12-30-systemcheck-gpu-glmetal8-usb.log) e
  [2026-12-30-metalcheck-glmetal8-usb.log](../logs/2026-12-30-metalcheck-glmetal8-usb.log).
- **Aberto no SceneKit Metal:** o `setRenderPipelineState:` ainda recebe nil 32 vezes no `scenekit.default`
  (`foreign render pipeline: nil 0x0`) sem nenhuma falha registrada do nosso `newRenderPipelineState…`; o
  `metal.scenekit` (snapshot) segue branco. O PASS de `scenekit.default` é só de atualizações/s.
- **CoreImage/SpriteKit Metal:** `coreimage.software`, `coreimage.default` e `spritekit.texture` seguem pretos/zero.
  O CoreImage pede `newLibraryWithStitchedDescriptor:error:` (MTLFunctionStitching); como o frontend não o implementa,
  a chamada cai no `_MTLDevice` da Apple, que rejeita nossos `NBFunction`
  (`descriptor.functions[0] does not conform to MTLFunction`); aparecem `Failed to load
  'ci_stdlib'/'ci_filters'/'ci_filters_stitchable'`. `spritekit.view` roda a ~12,7 updates/s. Classificado como
  **Metal/frontend**, não GL nem K40.
- **Aba Metal na `glmetal8`:** 5 execuções, 4 crashes em `MPSCore`/MPS (`mps.scale`, `mps.blur`, `mps.probe`,
  `metal.mps`; `metal.engine.screen` também aparece) e a 5ª passou por `metal.mem.room` PASS (2,91 s, 2524 MB) e não
  fechou `done` (~170 s). 119 testes distintos com resultado em alguma execução: 93 PASS, 18 FAIL, 4 SKIP, 4 CRASHED.
  `metal.perf.control` PASS 2,34 ms (gate 3 ms), `arrays` FAIL 920,49 ms e `toon` FAIL 42,97 ms — **aparelho já
  quente** (69–71 °C; 1053 MHz/70,2 °C no trecho), não é medição a frio. Não houve reinício do aparelho no Run again;
  só o app caiu em `MPSCore`.
- `metal.triangle.offscreen`/`.layer` registram `render descriptor refused: (null) (v=(null) f=NBFunction)` — testes
  K40 de função de vértice nil; esperado.

## Próximos passos

1. Investigar os indiretos (`metal.indirect`, `metal.indirect.dispatch`) e `metal.restart` (OOM em 32 bits).
2. Atacar `metal.occlusion`, `metal.spritekit`/`scenekit` e `metal.perf.arrays` (NaN); medir `metal.perf.control` com o
   aparelho frio para separar gate/ruído de regressão.
3. Decidir o que fazer com o MPS: `mps.histogram`/`convolution` passam; `metal.mps` (SIGABRT) e `mps.blur`/`scale`/`probe`
   caem no `MPSCore`. Registrar como limitação do MPS da Apple neste dispositivo ou procurar um caminho seguro.
4. Investigar o footprint antes do `metal.mem.room` (jetsam) e reexecutar `metal.mem.room`/`metal.gputime`.
5. Rodar Pixels, Scene, Effects e Flutter (em conjunto com a sessão de GPU); manter `METAL.md`, `SYSTEMCHECK.md` e
   `ESTADO.md` em dia.
6. Só juntar na `main` quando o mantenedor pedir (a primeira junção foi autorizada em 2026-12-29).

## Prompt para abrir a sessão

```text
Tópico: Metal, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/metal.md e siga-os:
branch claude/metal, commit e push conforme avança, logs anonimizados, documentação em dia.
O estado atual já está na main (merge do claude/metal em 2026-12-29): leia docs/troika/METAL.md e os logs de fix5/fix6/fix7
em docs/troika/logs/.
Aparelho: teste só pela RAM; não grave partição sem eu pedir; confira que nenhuma outra sessão usa o celular.
O System Check está na dock ao lado do telefone (toque 339 926; coordenadas 0-1000); Run em 917 81; Run again limpa os marcadores.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
