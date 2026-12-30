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
  `metal.device PASS`. Aba Metal (`fix3`): 129 resultados de 137 testes: **65 PASS, 59 FAIL, 4 SKIP, 1 CRASHED**
  (`metal.mps`, marcado de execução anterior); **8 não reportaram** porque o app foi morto por jetsam em
  `metal.mem.room` (footprint de 910 MB antes de tentar 1,5 GB). Resumo:
  [2026-12-29-metal-check-resumo.log](../logs/2026-12-29-metal-check-resumo.log).
- **Não funciona / em aberto:** `metal.mps` (SIGABRT no MPSMatrix); `metal.mem.room` (jetsam; no `fix2`, com 413 MB de
  footprint, passava); MSAA e variantes; vários seletores ainda ausentes no frontend/bridge (draw indireto, heap,
  swizzle, LOD clamp, depth clip, parallel encoder, globalTrace); SpriteKit/SceneKit com pixels errados; CoreImage
  por Metal preto; Pixels, Scene, Effects e Flutter ainda não rodaram.
- **K40-específico:** o System Check 1.11 foi escrito para o port do Redmi K40. `metal.triangle` espera que o driver
  forneça um quad de ecrã inteiro quando `vertexFunction` é nil; `metal.mem.room`, `metal.maps.satellite` e os gates
  de `metal.perf.*` também são do K40. Não contar esses como regressão de Metal genérico.
- **Feito offline, ainda não testado no aparelho:** `newFunctionWithName:` com fallback para constantes zero (para
  `BlitKernel_Unorm`), `parentRelativeLevel`/`parentRelativeSlice` das views, `useHeap:`/`useHeaps:` (sem efeito) e
  `globalTraceObjectID` (stub). O frontend de `metal-wip/frontend` e o de `core/userland/src/metalvk` compilam.
- **Kernel, visto no aparelho:** o patch `1527-vm-guard-stack-dump.patch` escreve `hakios-guard:` com intervalo,
  pid, gap, `pc`, `lr`, `sp`, `fp` e até 24 quadros com o trecho mapeado de cada um. Logs:
  [guard8](../logs/2026-12-29-metal-guard-usb.log), [diagnóstico](../logs/2026-12-29-metal-guard-diag-usb.log).

## Próximos passos

1. Gerar imagem `fix4` com o frontend novo e testar no aparelho (quando o aparelho for liberado): confirmar
   `metal.compute`/`.unorm8`, `metal.view.range`, `metal.heap`, MPS com `globalTraceObjectID`.
2. Investigar o footprint de 910 MB antes do `metal.mem.room` (liberar caches/funções entre testes) para o teste não
   ser morto por jetsam; investigar o SIGABRT de `metal.mps`.
3. Expor no bridge do metal2vulkan (e no frontend) o que o runtime já tem: draw indireto, dispatch indireto, `useHeap`,
   views com swizzle, LOD clamp, `setDepthClipMode:`; recompilar `libmetal2vulkan.dylib`.
4. Atacar MSAA/resolve, SpriteKit/SceneKit, `metal.enqueue`/`metal.status`/`metal.restart`; depois CoreImage preto.
5. Rodar Pixels, Scene, Effects e Flutter do System Check; manter `METAL.md`, `SYSTEMCHECK.md` e `ESTADO.md` em dia.
6. Só juntar na `main` quando o mantenedor pedir.

## Prompt para abrir a sessão

```text
Tópico: Metal, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/metal.md e siga-os:
branch claude/metal, commit e push conforme avança, logs anonimizados, documentação em dia.
O estado atual está no branch claude/metal: faça git fetch, entre na worktree, traga a origin/main e leia o METAL.md de lá.
Aparelho: teste só pela RAM; não grave partição sem eu pedir; confira que nenhuma outra sessão usa o celular.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
