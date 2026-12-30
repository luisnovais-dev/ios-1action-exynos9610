# Metal

Regras comuns: [README.md](README.md).

**Branch:** `claude/metal`, worktree `.claude/worktrees/metal`.

**Ler antes:** [METAL.md](../METAL.md), [SYSTEMCHECK.md](../SYSTEMCHECK.md), [../../metal-wip/README.md](../../../metal-wip/README.md).

## Onde está (2026-12-29, noite)

Tudo no branch `claude/metal`, **fora da `main`**; o `METAL.md` e os logs atuais estão lá
(`git show origin/claude/metal:docs/troika/METAL.md`).

- **Funciona, visto no aparelho** (`metal=1`): o `m2v_test` passa inteiro na Mali-G72 (autoteste, três kernels, um
  triângulo); a API Metal cria o dispositivo `"Mali-G72"`, buffers, a biblioteca de shaders do sistema e cópias
  pela GPU. Dois defeitos foram corrigidos para isso: o PanVk não enumerava a GPU e travava sozinho ao fechar uma
  cerca (`hakios-native-sync.c`).
- **Funciona, visto no aparelho** (`metal=2`, imagens locais `fix2`/`fix3`): **0 `hakios-guard` e 0 `MESA: error: mmap`**;
  SpringBoard, mediaserverd, backboardd e chronod estáveis; a tela inicial é desenhada; o `HakiosMetalDevice`
  ("Mali-G72") é criado nos processos. A queda em ciclo com `OS_REASON_GUARD` acabou.
- **Correção:** (1) contagem de referências em `hakios_drm_map`/`hakios_drm_unmap` e `hakios_drm_unmap_address`, usado
  pelo `hakios_native_munmap`; (2) mapeamento por faixa em `pan_kmod.h` (mapeia o BO inteiro e devolve `base+offset`);
  (3) o frontend transforma `_MTLFunction` da Apple (de `newLibraryWithSource:`) em `NBFunction` pelo `bitcodeData`/AIR.
  Detalhes em [METAL.md](../METAL.md#correção-do-guard-e-do-panvk-2026-12-29-noite).
- **System Check, visto no aparelho:** aba GPU: `59 pass, 10 fail, 5 crashed, 0 hung, 10 skipped` (84 testes, 108 s);
  `metal.device PASS`. Aba Metal: `fix3` teve 129 resultados de 137 (65 PASS, 59 FAIL, 4 SKIP, 1 CRASHED) e foi
  interrompida por jetsam em `metal.mem.room` (footprint 910 MB); **`fix4` rodou os 137 testes em 110,2 s: 91 PASS,
  35 FAIL, 3 CRASHED (marcados de execuções anteriores) e 8 SKIP** ([log](../logs/2026-12-29-metalcheck-fix4-usb.log)).
  Resumo antigo: [2026-12-29-metal-check-resumo.log](../logs/2026-12-29-metal-check-resumo.log).
- **Não funciona / em aberto:** `metal.mem.room` (jetsam; não reexecutado no `fix4`), `metal.mps`/`metal.gputime`
  (crash marcados de execuções anteriores), `metal.indirect`/`metal.indirect.dispatch` com resultado errado,
  SpriteKit/SceneKit com pixels errados, `metal.restart` (OOM em 32-bit), `metal.enqueue`/`metal.status`,
  `metal.occlusion`, `metal.refused.skip`, `metal.msaa.memory`/`reload`, `metal.apple.packed.read`; ainda faltam
  `parallelRenderCommandEncoderWithDescriptor:`, `NBTexture.swizzle`, `copyFromBuffer:…options:`, `NBCommandBuffer
  userDictionary` e os recursos não suportados pelo PanVk/metal2vulkan (PVRTC, ClipDistance, FramebufferFetch,
  StageStoresAndAtomics, UnknownIntrinsic). CoreImage por Metal preto; Pixels, Scene, Effects e Flutter não rodaram.
- **K40-específico:** o System Check 1.11 foi escrito para o port do Redmi K40. `metal.triangle` espera que o driver
  forneça um quad de ecrã inteiro quando `vertexFunction` é nil; `metal.mem.room`, `metal.maps.satellite` e os gates
  de `metal.perf.*` também são do K40. Não contar esses como regressão de Metal genérico.
- **Testado no `fix4`:** bridge com resolve de MSAA, draw/dispatch indiretos, LOD clamp, depth clip e view com
  swizzle; frontend com `newFunctionWithName:`/constantes zero, `parentRelativeLevel`/`parentRelativeSlice`,
  `useHeap:`/`useHeaps:` e `globalTraceObjectID`. `metal.compute`, `metal.view.range`, `metal.heap`, MSAA e
  `metal.engine` passaram; `metal.lod.clamp` e `metal.depth.clamp` também.
- **Preparado offline no `fix5` (ainda não visto no aparelho):** swizzle no descritor de textura + `NBTexture
  -swizzle`; `NBCommandBuffer -userDictionary`; blits com `options:`/`BlitOption`; `kernelStartTime`/`kernelEndTime` e
  `gpu_times_from_host`; ordem de fila por `enqueue`/`commit`; `MTLSharedEventListener` com init via swizzle; e
  encoder paralelo mínimo para o censo de `metal.api`. Detalhes e hashes em [METAL.md](../METAL.md).
- **Kernel, visto no aparelho:** o patch `1527-vm-guard-stack-dump.patch` escreve `hakios-guard:` com intervalo,
  pid, gap, `pc`, `lr`, `sp`, `fp` e até 24 quadros com o trecho mapeado de cada um. Logs:
  [guard8](../logs/2026-12-29-metal-guard-usb.log), [diagnóstico](../logs/2026-12-29-metal-guard-diag-usb.log).

## Próximos passos

1. Próximo lote offline: `NBCommandBuffer userDictionary` (MPS), `NBTexture swizzle`/swizzle no descritor,
   (feito no `fix5`, offline): `NBCommandBuffer userDictionary` (MPS), `NBTexture swizzle`/swizzle no descritor,
   `copyFromBuffer:…options:` (BlitOption), `kernelStartTime`/`kernelEndTime`/`gpu_times_from_host`, ordem de
   `enqueue`, `MTLSharedEventListener` e stub de `parallelRenderCommandEncoderWithDescriptor:`.
2. Quando o aparelho voltar: subir `xnu-troika-metal-fix5.img`, rodar a aba Metal, guardar log filtrado e comparar;
   separar o que foi visto do que só compilou. Depois investigar `metal.occlusion`, `metal.restart` (OOM 32-bit),
   `metal.indirect`/`metal.indirect.dispatch`, `metal.msaa.memory`/`reload`, `metal.spritekit`/`scenekit` e
   `metal.parallel` (sub-encoders concorrentes).
3. Investigar o footprint antes do `metal.mem.room` (jetsam), limpar os marcadores de crash e reexecutar `metal.mps`,
   `metal.mem.room` e `metal.gputime`.
4. Rodar as abas GPU (com `metal=2`), Pixels, Scene, Effects e Flutter; manter `METAL.md`, `SYSTEMCHECK.md` e
   `ESTADO.md` em dia.
5. Só juntar na `main` quando o mantenedor pedir.

## Prompt para abrir a sessão

```text
Tópico: Metal, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/metal.md e siga-os:
branch claude/metal, commit e push conforme avança, logs anonimizados, documentação em dia.
O estado atual está no branch claude/metal: faça git fetch, entre na worktree, traga a origin/main e leia o METAL.md de lá.
Aparelho: teste só pela RAM; não grave partição sem eu pedir; confira que nenhuma outra sessão usa o celular.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
