# Metal no troika: estado (2026-12-29)

**Estado em 2026-12-29 (noite):** a queda `OS_REASON_GUARD` com `metal=2` foi corrigida e vista no aparelho:
SpringBoard, mediaserverd e os outros processos ficam estáveis, a tela inicial é desenhada e os aplicativos recebem o
dispositivo "Mali-G72". O System Check roda as abas GPU e Metal; na aba Metal o `metal.mps` derrubou o app
(SIGABRT no MPSMatrix) e o `metal.mem.room` foi morto por jetsam (footprint de 910 MB antes de alocar 1,5 GB).
Resultados, limites e o que ainda falta estão abaixo. `metal=1` continua como antes.

**Atualização 2026-12-30:** o frontend ganhou `presentDrawable:afterMinimumDuration:` e `logs`; o
`scenekit.default` (SCNView em Metal) deixou de crashar e passou no GPU Check (69 PASS, 5 FAIL, 10 SKIP, 0 CRASHED).
Nova rodada da aba Metal: ver "2026-12-30: frontend, CoreImage por Metal e aba Metal" abaixo.
O Gate 1 off-line da frente Metal nativo (conformidade com os protocolos Metal, stitching recusado
com log do grafo, testes K40 excluídos do critério e fila do Gate 2) está em
[METAL-GATE1.md](METAL-GATE1.md). O Gate 2 (sessão no aparelho com a `glmetal9`: aba Metal
fechando `done` 98/23/8/8, aba GPU 67/4/3/10, crash de `libraryData` no CoreImage/SpriteKit e
`metal.perf` a frio) está em [METAL-GATE2.md](METAL-GATE2.md). O Gate 3 (desenho fechado do
caminho nativo AIR para NIR para Panfrost na Mali-G72 MP3, referências e licenças conferidas e
decisões para validação antes de implementar) está em [METAL-GATE3.md](METAL-GATE3.md). O
fechamento pré-Gate 4, com o Gate 2 como base medida e não frente fechada, o critério único do
Gate 4, a Fatia 1 off-line de `libraryData` honesto e grafo observável e a classificação de
todas as falhas restantes da base, está em [METAL-PRE-GATE4.md](METAL-PRE-GATE4.md).

**Atualização 2027-01-01:** consolidação curada da frente Metal nativo até a `glmetal42`,
última imagem provada: CoreImage e SceneKit desenhando, pool corrigido sem respring, aba
Metal fechando `done` com único crash o SIGABRT nomeado do Lanczos e pré-Gate 4 aberto só
pelo SpriteKit estável. Estado, falta exata e próximos Gate 4 e Gate 5 em
[METAL-PRE-GATE4.md](METAL-PRE-GATE4.md); desenho em [METAL-GATE3.md](METAL-GATE3.md).
O que a branch de investigação tem além da `main` está em [METAL-CONCILIACAO.md](METAL-CONCILIACAO.md).

## O caminho

Aplicativo → Metal (plug-in `HakiosMetal.bundle`) → `libmetal2vulkan.dylib` ([metal2vulkan](https://github.com/steelbrain/metal2vulkan)
em `720ef1ce`) → Vulkan **PanVk** (Mesa) → Mali-G72. O `core/` já tem esse caminho para outro aparelho (`METAL=vk`,
[metal-plan.md](../../core/docs/metal-plan.md)); [`metal-wip/`](../../metal-wip/README.md) é a versão mais nova, testada
no Galaxy S9+ pelo autor dela.

## O driver Vulkan (PanVk)

`core/tools/mk-panvk.sh` compila o `libhakios.vk.dylib` para iOS: o PanVk do Mesa 25.0.7 (o mesmo que o
`mk-mesa.sh` fixa) sobre o libdrm do HakiosMali (`core/tools/mesa/hakios-drm`), com o nó de render virtual e os
sync objects do [`metal-wip`](../../metal-wip/README.md), que entram só nesta build (`HAKIOS_NATIVE_SYNC`). As
mudanças no Mesa estão em `core/tools/mesa/panvk/` e `core/tools/mesa/panfrost-darwin.patch`; o transporte IOKit e
a contagem de referências estão em `core/tools/mesa/hakios-drm/hakios.drm.c`, `xf86drm.h` e
`core/tools/mesa/panvk/hakios-native-posix.c`. **O driver acha a GPU; o `m2v_test` passou no aparelho**
(rodadas de 2026-12-29 abaixo).

Duas coisas que o driver faz aqui e o Mesa não faz:

- não pede `PAN_I_WANT_A_BROKEN_VULKAN_DRIVER` na Mali v6 (o Mesa não considera o PanVk testado nela);
- anuncia Vulkan 1.2, porque o `metal2vulkan` recusa menos que isso. **Não é conforme** (o Mesa diz 1.0 na v6): o
  que o runtime usar do 1.2 e o PanVk não tiver vai aparecer como falha no aparelho.

Os pontos de entrada que o PanVk não implementa ficam indefinidos (no Mach-O, `-undefined dynamic_lookup`); o script
confere que nada além deles ficou.

## Teste no aparelho

**Primeira rodada** (2026-12-28, `fastboot boot`, imagem `1a03b7e9…`): o kernel subiu a Mali (9 de 9 passos), o
iOS carregou o plug-in no `metal_test` e o `m2v_test` rodou, mas os dois terminaram em `NoDevice`: o PanVk não
entregou dispositivo, e sem dizer nada. Nada de Vulkan nem de Metal desenhou ou calculou.

Causa: sem `HAVE_LIBDRM`, o `vk_instance.c` do Mesa usa o `util/libdrm.h`, cujo `drmGetDevices2` não acha
nada. Corrigido em `panvk-darwin.patch`, que também faz o driver escrever no log os erros do Vulkan e o que achou
(`hakios-vk:`). **A correção só compila; não foi vista no aparelho.**

**Segunda rodada** (2026-12-29, `fastboot boot`, imagem `0dc70a4b…`, kernel e GL da `main` `ced8330`):

- **Visto no aparelho:** o `NoDevice` sumiu. O PanVk achou a GPU (`1 render device(s)`, `physical device 0:
  VkResult 0`). O System Check vê o plug-in (`metal.services PASS`); `metal.device` falha no app, como esperado
  com `metal=1`.
- **Sem resultado:** o `m2v_test` não escreveu nenhuma linha, nem a do autoteste, em vários minutos, e o
  `metal_test`, que vem depois dele, não apareceu.
- **Inferência, não confirmada:** o `m2v_test` travou depois de achar o dispositivo e antes do fim do autoteste
  (a saída dele é linha a linha). Falta saber em que chamada.

Log: [2026-12-29-metal-teste2-usb.log](logs/2026-12-29-metal-teste2-usb.log).

**Terceira rodada** (`fastboot boot`, imagem `8ae91332…`, `m2v_test` imprimindo a pilha):

- **Visto no aparelho:** o `m2v_test` ainda rodava depois de 40 s, dentro do autoteste, em `vkQueueSubmit` →
  `panvk_queue_submit` → `hakios_native_close` → `hakios_native_sync_close_fd`
  ([log](logs/2026-12-29-metal-teste3-usb.log)).
- **Causa, lida no código:** autotravamento em `hakios-native-sync.c`. O `close` do arquivo é trocado por
  `hakios_native_close`, que pede o cadeado que a função já tem.
- **Correção** (`#undef close` nesse arquivo): **só compila**; imagem de teste `metal-teste4`.

**Quarta rodada** (`fastboot boot`, imagem `metal-teste4`, `7e941afd…`), tudo visto no aparelho
([log](logs/2026-12-29-metal-teste4-usb.log)):

- A correção do autotravamento funcionou.
- **`m2v_test` passou inteiro:** autoteste (cálculo, desenho e importação, 0 erros), três kernels com 0 erros e um
  triângulo com 0 pixels errados, na Mali-G72.
- **API Metal (`metal_test`):** `MTLCreateSystemDefaultDevice()` devolve `"Mali-G72"`; buffers, a biblioteca de
  shaders do sistema (274 funções) e cópias/preenchimento pela GPU funcionam.
- **Não funciona:** CoreImage sobre Metal desenha **preto** (0 0 0, o esperado era 0 128 255).
- **Também visto:** CoreImage sobre OpenGL ES na GPU caiu (`signal 11`), e no Mesa por software desenhou 0 229 255
  em vez de 0 128 255. O teste parou de escrever no `CIContext` por software.
- **Não testado:** Metal desenhando na tela e nos aplicativos (`metal=2` e `3`).

**Metal nos aplicativos** (`metal=2`, imagem `metal-apps1`, `6794e15f…`): **não funciona**.

- **Visto no aparelho:** a tela fica toda preta. O SpringBoard registra o `HakiosMetalDevice` e morre em ciclo, a cada
  7 s, com `OS_REASON_GUARD`, namespace 23, código `0xa000000100000000`
  ([log](logs/2026-12-29-metal-apps1-usb.log)).
- **Causa:** confirmada pela pilha do kernel em 2026-12-29; ver "Pilha pelo kernel" abaixo. A imagem gravada
  (`metal` desligado) não é afetada.
- **Imagem `metal-apps2`** (imprime o relatório de queda): o iOS não grava nenhum relatório do SpringBoard neste
  port. O `mediaserverd` cai do mesmo jeito. Para ter a pilha, o caminho é o kernel escrevê-la em
  `vm_map_guard_exception` (endereço liberado, `pc`, `lr` e a cadeia de quadros).
- Log: [2026-12-29-metal-apps2-usb.log](logs/2026-12-29-metal-apps2-usb.log).

**Pilha pelo kernel (2026-12-29, noite).** O patch `core/xnu/patches/1527-vm-guard-stack-dump.patch` faz
`vm_map_delete`/`vm_map_guard_exception` escreverem no log, com o prefixo `hakios-guard:`, o intervalo pedido,
o pid e o nome do processo, o `gap_start`, o motivo, `pc`, `lr`, `sp`, `fp` e até 24 quadros do usuário
(`backtrace_user`), com o intervalo mapeado `[vme_start, vme_end)` e a proteção de cada endereço. A leitura da
pilha usa `pmap_find_phys_nofault`/`phystokv` em vez de `copyin` (o lock do mapa está em mãos). A escrita usa
`loader_log_line`: `printf` do kernel não chega à serial. O patch é aplicado por `xnu/apply.sh`; o kernel e a
imagem `xnu-troika-metal-guard8.img` (SHA-256 `67223b94…`), montada sobre a `metal-apps2` com o mesmo ramdisk e
`metal=2`, foram testados no aparelho.

- **Visto no aparelho** ([log, trecho filtrado](logs/2026-12-29-metal-guard-usb.log)): o `hakios-guard:` sai para
  `mediaserverd` e `SpringBoard`; por exemplo `pid 45 [mediaserverd] gap 0x1008f4000 reason 1`, `pc` em
  `libsystem_kernel` (`_munmap`), `lr` em `libhakios.vk` (`panvk_FreeMemory+0x64`) e a cadeia em
  `libmetal2vulkan` (`coherence::free_memory` → `release::object<DeviceMemory>` → `device::prime` →
  `Device::assemble` → `device::create::device_of` → `Device::system_default_with` → `nmb_device_open`),
  depois no plug-in `HakiosMetal`, em `Metal.framework`/`libdispatch` e em
  `libhakios.media`/`libhakios.sb` (callback de `dyld`).
- **Causa, lida no código e confirmada com um kernel de diagnóstico**
  ([log](logs/2026-12-29-metal-guard-diag-usb.log)): o PanVk mapeia BOs com `pan_kmod_bo_mmap` →
  `hakios_drm_map` (`IOConnectMapMemory64`, IOKit), mas desmapeia com `os_munmap` →
  `hakios_native_munmap` → `munmap` do sistema. O mesmo BO pode ser mapeado por mais de um caminho
  (`panvk_BindBufferMemory2`, buffer de índice em Mali v6, e `vkMapMemory`), e o IOKit devolve o mesmo
  mapeamento compatível para o mesmo BO: no log de diagnóstico `0x1007fc000` é mapeado duas vezes; o primeiro
  `unmap` (`unmap-ok 0x1007fc000-0x100800000`) remove o mapeamento e o segundo, no mesmo intervalo, cai em
  `gap 0x1007fc000`. O `munmap` também não avisa o IOKit; o par correto seria `IOConnectUnmapMemory64`
  (`hakios_drm_unmap`) ou um rastreamento com contagem no `hakios_native_munmap`.
- **Não testado / falta:** a correção do desmapeamento no PanVk/`hakios-drm` e novas rodadas com `metal=2`; o
  CoreImage preto e as abas Metal, Pixels e Scene do System Check continuam pendentes.

**Como montar as imagens de teste** (parte local, fora do git): `tools/mk-panvk.sh`; `tools/metal/test-ramdisk.sh`
sobre o ramdisk da imagem em uso; e a troca do ramdisk e da linha de comando (`metal=N`,
`loader_return_after=1800`) numa imagem completa já compilada. Para `metal=2`, restaurar o `etc/rc.jobs` original.

**`metal=2` só com o plugin de Vulkan (30/12):** o ramdisk com o plugin simples de `src/HakiosMetal.m` (90 712
bytes, sem `libmetal2vulkan.dylib` nem `libhakios.vk.dylib`) fez o SpringBoard e o `WallpaperKit.CollectionsPoster`
caírem em ciclo com `SIGSEGV` em três execuções da imagem completa, só com a interface em uso; com o plugin de
Vulkan da `METAL=vk` (377 392 bytes, `libmetal2vulkan.dylib`, `libhakios.vk.dylib`) a mesma linha de comando subiu
sem nenhum crash do SpringBoard. Ver [IMAGEM-COMPLETA.md](IMAGEM-COMPLETA.md#o-plugin-metal-de-vulkan-3012).

`core/tools/metal/test-ramdisk.sh` parte de um ramdisk já pronto do port (`root-boot-gl.apfs`) e:

- acrescenta o driver, a biblioteca e o `m2v_test`;
- troca o executável do `HakiosMetal.bundle` pelo plug-in de Metal sobre Vulkan (`metal-wip/frontend/`). O volume de
  sistema **não muda**: ele já aponta `/System/Library/Extensions/HakiosMetal.bundle` para o ramdisk (conferido no
  `system.apfs`);
- troca o `rc.jobs` por `m2v_test` (ponte: autoteste, três kernels e um triângulo, contra a CPU) e, depois, `metal_test`
  (o que a API Metal da Apple faz com o plug-in).

Iniciar com `metal=1`, que mostra o dispositivo só ao `metal_test`: o servidor de janelas não o usa e a tela segue no
OpenGL ES. Metal nos aplicativos (`metal=2` e `metal=3`) só depois desse teste passar.

A imagem comprimida com o `GL=1` e tudo isso deu 51 MB e o `mkimage.sh` aceitou: o limite de 64 MB, que o
`userland/build.sh` cita contra juntar `METAL=vk` e `GL=1`, não impediu este caso.

## Compilar (macOS)

Biblioteca com o patch do `metal-wip` (ele substitui os patches do AdrenoMetal e os de `core/tools/metal/m2v/`),
com o `rustup` da máquina e um toolchain que tenha o alvo `aarch64-apple-ios`:

    cd core
    M2V_WIP=1 HAKIOS_RUST=system RUST_VERSION=1.98.0 tools/metal/mk-metal2vulkan.sh ios

Sem o componente Metal Toolchain do Xcode (`xcodebuild -downloadComponent MetalToolchain`, 840 MB) a biblioteca
compila, mas sem os shaders do autoteste e sem o `m2v_test.metallib`. O driver:

    tools/mk-panvk.sh

| Peça | Resultado |
|---|---|
| `metal2vulkan-wip.patch` sobre `720ef1ce` | aplica limpo nos três crates (os dois arquivos de `docs/` ficam fora do checkout) |
| `metal-wip/frontend/*.mm` | compila (SDK do Xcode, avisos de API obsoleta); usa só funções `nmb_*` que a ponte de `core/` tem |
| Manutenção de cache em bloco no kernel (seletor `0x7b`) | compila no kernel do `troika_defconfig`; nada no userland chama ainda |

A manutenção de cache serve para o PanVk importar um IOSurface com cache: uma chamada limpa o intervalo inteiro, em
vez de uma por linha (163 ms para 12 MiB na medida do autor do `metal-wip`). O rascunho não compilava porque usava um
membro `fTask` que o cliente não tinha.

## Patches de tradução vindos do trabalho com Adreno

Testados com `git apply --check` sobre o `metal2vulkan` já com o patch do `metal-wip`. Vieram do UniXNU (série
`patches/metal2vulkan`, sobre outra revisão do `metal2vulkan`, `555b13d5`) e do OneiOS. **Nenhum foi incluído nem
compilado.**

| Patch | Aplica? | Depende da GPU? |
|---|---|---|
| `0040-rate-map-buffer-reflection` | sim | não (reflexão do AIR) |
| `0041-opaque-indirect-pointer-reflection` | sim | não (reflexão) |
| `0042-identity-texture-swizzle` | sim | não (formatos) |
| `90102-blob-constant-gep-pointers` (OneiOS) | sim | não na regra; foi feito para um defeito visto na Adreno |
| `0023-dont-care-store-switch` | sim | chave de diagnóstico, escrita para o Turnip |
| `0015-unattached-color-reads` | não (conflita) | não; portar se um shader pedir |
| `m2v-compile-deadline` | não | não; é pequeno de refazer |
| `0012`, `0013`, `0019`, `0020`, `0027` a `0031`, `0033`, `0038`, `m2v-idle-memory`, `m2v-spare-command-pools` | não | memória e desempenho; não dependem da GPU em princípio (não conferido um a um) |
| `0011`, `0017`, `0021`, `0024`, `0036`, `0037`, `90101`, `90110` | não | ajustados ao Turnip/Adreno |
## Correção do guard e do PanVk (2026-12-29, noite)

Três mudanças, compiladas e vistas no aparelho nas imagens locais `fix1`/`fix2`/`fix3`:

1. **Contagem de referências no transporte IOKit** (`core/tools/mesa/hakios-drm/hakios.drm.c`): `hakios_drm_map` guarda
   `{address, handle, length, references}`; mapear o mesmo BO outra vez incrementa a contagem e devolve o mesmo endereço;
   `hakios_drm_unmap` e o novo `hakios_drm_unmap_address` só chamam `IOConnectUnmapMemory64` quando a última referência
   cai. `core/tools/mesa/panvk/hakios-native-posix.c` manda o `munmap` dos endereços do driver por
   `hakios_drm_unmap_address` (um endereço dentro do mapeamento conta como o mapeamento); o `munmap` comum fica para o resto.
2. **Mapeamento por faixa** (`pan_kmod.h`, em `core/tools/mesa/panfrost-darwin.patch`): deixou de exigir `size == bo->size`;
   mapeia o BO inteiro e devolve `base + bo_offset`. Sem isso os buffers de índice (tamanho não múltiplo de página)
   recebiam `MAP_FAILED` e `host_ptr` inválido (`MESA: error: mmap`).
3. **Funções de `newLibraryWithSource:` no frontend** (`metal-wip/frontend/NativeBridgeMetalFrontend.mm` e a cópia
   `core/userland/src/metalvk/`): quando um `_MTLFunction` da Apple não é nosso, o frontend lê o `bitcodeData` (AIR do
   módulo), abre uma `NmbLibrary` com `air=true`, cria o `NBFunction` correspondente e mantém a biblioteca em
   `ownedLibrary` até a função ser libertada. Foi o que tirou as falhas `foreign function` de muitos testes. No mesmo
   arquivo, `newFunctionWithName:` sem constantes usa `nmb_function_new_zero_constants` (para o `BlitKernel_Unorm` dos
   shaders do AV1), e as views de textura ganharam `parentRelativeLevel`/`parentRelativeSlice`; `useHeap:`/`useHeaps:`
   são aceites sem efeito e `globalTraceObjectID` devolve o ponteiro do encoder. **Estas últimas mudanças de frontend
   foram feitas offline e ainda não foram testadas no aparelho.**

## `metal=2` e System Check (2026-12-29, noite)

Resumo das linhas lidas no console: [2026-12-29-metal-check-resumo.log](logs/2026-12-29-metal-check-resumo.log) (o log
bruto ficou em `/tmp` e foi apagado pela limpeza do `/tmp` antes de ser copiado; o resumo não é uma transcrição).

**`fix2`** (imagem `31e594b9…`; driver `86ebd738dbc8cded5106faa8ecc22a5ad6fc546f2b86b81d99be533f4b187e43`, frontend ainda
sem `newLibraryWithSource`):

- **Visto no aparelho:** 0 `hakios-guard` e 0 `MESA: error: mmap`; SpringBoard, mediaserverd, backboardd e chronod
  estáveis; a tela inicial aparece e é desenhada; o dispositivo "Mali-G72" é criado nos processos.
- **Aba GPU (`gpucheck`):** `done 59 pass, 10 fail, 5 crashed, 0 hung, 10 skipped (84 tests, 108.0 s)`.
  `metal.device PASS` (Mali-G72); `metal.compute FAIL` (`the kernel does not build: foreign function`);
  `coreimage.software` e `coreimage.default` FAIL (preto); `scenekit.gles2`, `scenekit.gles2.snapshot`, `spritekit.view`,
  `spritekit.texture` e `scenekit.default` CRASHED (marcados de execuções anteriores).
- **Aba Metal (`metalcheck`):** `run: 137 tests`. A primeira execução caiu em `metal.mps` com SIGABRT emergindo de
  `MPSMatrix`; a execução seguinte marcou `metal.mps` e chegou a `metal.mem.room PASS` (3,18 s; footprint 413 MB antes).
  Muitas falhas eram `foreign function` (shaders compilados a partir de fonte).

**`fix3`** (imagem `8f6f11fa…`; driver `86ebd738…`; `HakiosMetal` `3b12f8ddbad196d5f28e739f4033c570c5459952c3ebcda64ebebd388dc0af04` com o
frontend que aceita funções da Apple):

- **Visto no aparelho:** 0 `hakios-guard` e 0 `MESA: error: mmap`; tela inicial desenhada; o app abriu e rodou a aba
  Metal.
- **Aba Metal:** `run: 137 tests` (`metal.gputime` marcado de execução anterior). 129 resultados reportados: **65 PASS,
  59 FAIL, 4 SKIP, 1 CRASHED** (`metal.mps`, marcado de execução anterior); 8 não reportaram porque o processo foi
  encerrado por jetsam em `metal.mem.room`.
- **O que passou a andar:** `metal.triangle` deixou de falhar por `foreign function` (agora falha por função de vértice
  nula; ver abaixo); `metal.engine` chegou ao draw indireto; `metal.features` só falhou em framebuffer fetch;
  `metal.view.range` chegou às views; `metal.compute`/`metal.compute.unorm8` deixaram de dar `foreign function` e
  passaram a falhar só por `Compile(NeedsInput(FunctionConstant { index: 0 }))` (a correção offline de constantes zero
  ainda não foi testada).
- **Falhas restantes, por classe:** seletores ausentes no frontend (draw indireto, `useHeap:`, `parentRelativeLevel`,
  `newTextureViewWithPixelFormat:…swizzle:`, `setSamplerState:lodMinClamp:lodMaxClamp:atIndex:`, `setDepthClipMode:`,
  `globalTraceObjectID`, `parallelRenderCommandEncoderWithDescriptor:` e outros); MSAA (`metal.msaa`, `msaa.*`,
  `metal.stencil.*`, `metal.perf.*`) com pixels a zero/NaN; `metal.spritekit` e `metal.scenekit` com pixels errados;
  `metal.event` (`MTLSharedEventListener -initWithDispatchQueue:` dá nil); `metal.compressed` (PVRTC não suportado pelo
  PanVk); `metal.clip` (`ClipDistance`); `metal.simd2`/`metal.samplepos` (`UnknownIntrinsic`); `metal.maps.satellite`
  (`FramebufferFetch`); `metal.mps` (SIGABRT).
- **`metal.mem.room`:** não completou. Antes da alocação o app tinha **910 MB** de footprint (413 MB no `fix2`); logo
  depois do `before`, o app e vários daemons foram encerrados por `OS_REASON_JETSAM`. Reduzir a memória acumulada antes
  de 1,5 GB é pré-requisito para esse teste passar.
- **K40-específico:** o System Check 1.11 (xiongnemo, MIT) foi escrito para o port do Redmi K40. `metal.triangle` usa
  `vertexFunction = nil` e espera que o driver forneça um quad de ecrã inteiro (o comentário do `metal.m` diz que um
  iPhone recusa); `metal.mem.room`, `metal.maps.satellite`, `metal.binary.archive*` e os gates de `metal.perf.*`
  também citam correções/limites daquele port. É preciso separar esses casos dos recursos gerais de Metal.
- **Ainda não rodaram:** abas Pixels, Scene, Effects e Flutter; Motion/GPS/sensores não são deste tópico. O CoreImage
  por Metal (preto) continua em aberto.

**`fix4`** (imagem `xnu-troika-metal-fix4.img`, SHA-256 `7034cc500babe56c818b9d712c8bef3fc05a9158c018b0df3e5b329d68a8fcb3`;
`libmetal2vulkan.dylib` `0848902946b2eaf2a4980744dcf206fedc18f4d4677a0ac5cd0353560f3d247f`; `HakiosMetal`
`484e35cec40793bd35e806180243aa8c078375a77c20b11c3362af907a9c3238`; driver `86ebd738…`):

- **Mudanças:** o bridge (`core/tools/metal/bridge/NativeMetalObjects.{h,rs}`) ganhou os campos de resolve em
  `NmbPassAttachment` (MSAA/MultisampleResolve), `nmb_texture_new_view_swizzle`, draw indireto e draw indexado
  indireto, dispatch indireto, LOD clamp de sampler e `setDepthClipMode:`. O frontend implementou os seletores
  correspondentes, `setDepthClipMode:`, `newTextureViewWithPixelFormat:…swizzle:`, `useHeap:`/`globalTraceObjectID`,
  `parentRelativeLevel`/`parentRelativeSlice`, e `newFunctionWithName:` com fallback para constantes zero. O log
  filtrado da execução está em [2026-12-29-metalcheck-fix4-usb.log](logs/2026-12-29-metalcheck-fix4-usb.log).
- **Visto no aparelho:** 0 `hakios-guard`, 0 `MESA: error: mmap`; tela inicial desenhada; **137 testes em 110,2 s:**
  `done 91 pass, 35 fail, 3 crashed, 8 skipped`.
- **Passaram a funcionar (além dos 65 PASS do `fix3`):** MSAA e resolve (`metal.msaa`, `msaa.memoryless`,
  `msaa.drawable`, `msaa.screen`, `msaa.many`, `msaa.depth`, `msaa.chain`, `msaa.stencil`, etc.), `metal.view.range`,
  `metal.heap`, `metal.compute` e `metal.compute.unorm8`, `metal.lod.clamp`, `metal.depth.clamp`, `metal.engine` e
  `metal.engine.screen`, `metal.indirect` e `metal.indirect.dispatch` (já executam), `metal.consts.many`,
  `metal.compute.skinning` e `metal.perf` deixou de falhar por seletor.
- **Falhas restantes (35), por classe:**
  - **Recursos não suportados pelo PanVk/metal2vulkan:** `metal.compressed` (PVRTC), `metal.clip` (`ClipDistance`),
    `metal.features` e `metal.maps.satellite` (`FramebufferFetch`), `metal.prog.overlap`/`metal.stencil.levels`
    (`StageStoresAndAtomics`), `metal.simd2` e `metal.samplepos` (`UnknownIntrinsic`).
  - **Seletores ainda ausentes:** `metal.parallel` e `metal.api` (`parallelRenderCommandEncoderWithDescriptor:`),
    `metal.swizzle` (`-[NBTexture swizzle]`), `metal.apple.ds.copy` (`copyFromBuffer:…options:`), `mps.*`
    (`-[NBCommandBuffer userDictionary]`).
  - **Comportamento errado:** `metal.indirect` (4096 píxeis pretos), `metal.indirect.dispatch` (nada escrito),
    `metal.spritekit`, `metal.scenekit`, `metal.restart` (`OutOfMemory(Device)` em 32-bit), `metal.enqueue`,
    `metal.status`, `metal.refused.skip`, `metal.occlusion` (`r[1]=2016` em vez de 0), `metal.msaa.memory`,
    `metal.msaa.reload`, `metal.apple.packed.read` (`B5G6R5Unorm`).
  - **K40-específico / não aplicável em geral:** `metal.triangle.offscreen`/`.layer` (função de vértice nula),
    `metal.event` (`MTLSharedEventListener`), os gates de `metal.perf.control` (6,29 ms contra gate de 3 ms) e
    `metal.perf.toon` (173,88 ms contra 25 ms), e `metal.perf.arrays` (além de NaN).
  - **Crash marcados de execuções anteriores:** `metal.mps`, `metal.mem.room`, `metal.gputime`; não foram reexecutados
    nesta rodada. `metal.mem.room` continua sem teste válido (o footprint alto/jetsam do `fix3` não foi investigado
    nesta rodada).
  - **8 SKIP:** `app.no_opengles`, `gpu.service`, `gpu.params`, `gpu.supply`, `gpu.hangs`, `gpu.dropped` (K40),
    e `metal.stress` / `metal.compute.skinning.frame` (opt-in).
- **Ainda não rodaram:** Pixels, Scene, Effects e Flutter. O CoreImage por Metal (preto) continua em aberto.

**`fix5`/`fix6`/`fix7`** (imagens locais `xnu-troika-metal-fix5.img` `36a6c27e4c5d6564393976dfd77351d781f950a753bcc5190525017133f7edef`,
`fix6` `ddb2c01786e196662d1a698b5a1e3c4c4838321462c96a3ff3f8dd8a49458139`, `fix7` `c874bd2182aad627b5c9033b17b75d4bf05663448641539184f9eb26c8c57f40`;
`libmetal2vulkan.dylib` `3c31bb91ce7c75dbc1a55bed16c09867604ab51814004c550912451d1b561f35`; `HakiosMetal`
`61dbf33ad683506a5b3ba80d22443870cd9ea1d394944ef4b646d2c7eb086e9a` / `bcfb4a9da1661ddfd981b960e3b22b9b4141483cd77a27a47a95e61b506ba1a8` /
`667decfda26936f54ecb67261d85a143c042f7e0088b0228f6681b31fd141a63`; driver `86ebd738…`):

- **Visto no aparelho:** as três imagens sobem com 0 `hakios-guard` e 0 `MESA: error: mmap` e a tela inicial desenha.
  A `fix5` rodou os 137 testes em 80,4 s: **98 PASS, 25 FAIL, 6 CRASHED, 8 SKIP**; a `fix6`, em 79,7 s: **98 PASS,
  24 FAIL, 7 CRASHED, 8 SKIP**; a `fix7`, em 66,8 s: **99 PASS, 23 FAIL, 7 CRASHED, 8 SKIP**.
  Na `fix7`, `metal.event` estava marcado de uma execução anterior; em **Run again** (marcadores limpos) ele passou
  (`heard as 1 in 10.1 ms`, 256 valores certos) e a execução parou depois em `metal.mps` (SIGABRT do MPSCore).
  Contando o `metal.event`, **100 testes já passam**.
- **Logs filtrados:** [fix5 completo](logs/2026-12-29-metalcheck-fix5-usb.log),
  [fix5 MPS](logs/2026-12-29-metalcheck-fix5-mps-usb.log), [fix6 completo](logs/2026-12-29-metalcheck-fix6-usb.log),
  [fix7 completo](logs/2026-12-29-metalcheck-fix7-usb.log) e
  [fix7 Run again (evento)](logs/2026-12-29-metalcheck-fix7-event-usb.log).
- **Passaram a funcionar em relação ao `fix4`:**
  - `fix5`: `metal.swizzle`, `metal.status`, `metal.enqueue`, `metal.apple.ds.copy`, `metal.perf.control`
    (2,82 ms contra gate de 3 ms nessa execução), `mps.histogram` e `mps.convolution`; `metal.apple.packed.read`
    melhorou e só falha em `A1BGR5Unorm`.
  - `fix6`: `metal.parallel` (dois sub-encoders codificados fora de ordem, reproduzidos em ordem de criação).
  - `fix7`: `metal.api` (19 protocolos, 538 métodos; 185 ausentes, 353 respondidos por classes da Apple) e
    `metal.event` no Run again.
- **Mudanças de código:**
  - swizzle no descritor (`NmbTextureDescriptor.swizzle[4]`, `TextureSwizzleChannels`, `nmb_texture_describe` e
    `NBTexture -swizzle`);
  - `NBCommandBuffer -userDictionary`; blits com `options:` / `BlitOption`; `kernelStartTime`/`kernelEndTime` e
    `gpu_times_from_host=true`;
  - fila por `enqueue`/`commit`: só adia comandos que ficaram atrás de outro ainda não submetido; o fluxo normal
    commit-a-commit continua submetendo na hora;
  - `MTLSharedEventListener`: o `+allocWithZone:` da classe pública devolve um `NBSharedEventListener` com a fila;
    a função C leva `__attribute__((ns_returns_retained))` — sem isso o ARC autoreleaseava o objeto e o app morria
    em `objc_autoreleasePoolPop` (visto no `fix6`, corrigido no `fix7`);
  - `computeCommandEncoderWithDescriptor:` / `blitCommandEncoderWithDescriptor:`; `newArgumentEncoderWithArguments:` e
    `newIndirectCommandBufferWithDescriptor:…` respondem nil em vez de chamar SPI privada do `_MTLDevice` base;
  - `parallelRenderCommandEncoderWithDescriptor:` grava as chamadas de cada sub-encoder e as reproduz em ordem de criação
    num único render encoder real ao fechar o pai (não há execução concorrente de fato).
- **Falhas restantes (23 no `fix7`):**
  - **Recursos/formatação não suportados pelo PanVk/metal2vulkan:** `metal.compressed` (PVRTC), `metal.clip`
    (`ClipDistance`), `metal.features`/`metal.maps.satellite` (`FramebufferFetch`),
    `metal.stencil.levels`/`metal.prog.overlap` (`StageStoresAndAtomics`), `metal.simd2`/`metal.samplepos`
    (`UnknownIntrinsic`) e `metal.apple.packed.read` apenas em `A1BGR5Unorm` (mapeia para `R5G5B5A1`/`B5G5R5A1`,
    que o PanVk não oferece; `A1R5G5B5` tem layout de bits diferente).
  - **Comportamento errado / a investigar:** `metal.indirect` (4096 píxeis pretos; o primeiro draw indireto não desenha),
    `metal.indirect.dispatch` (128 e 192 de 256 errados), `metal.restart` (índices de 32 bits terminam em
    `OutOfMemory(Device)` no `endEncoding`; 16 bits passa), `metal.occlusion` (`r[1]=2016` em vez de 0),
    `metal.spritekit`/`metal.scenekit` (píxeis errados) e `metal.perf.arrays` (NaN; 581106/85746 de 981234 píxeis errados).
  - **K40-específico ou dependente do port:** `metal.triangle.offscreen`/`.layer` (função de vértice nil),
    `metal.refused.skip` (buffer em offset 4), `metal.msaa.memory`/`metal.msaa.reload` (UBWC/tile resolve),
    `metal.perf.toon` (gate de 25 ms; 172,9 ms) e `metal.perf.control` (gate de 3 ms: passou com 2,82 ms no `fix5` e
    falhou com 5,45–7,99 ms no `fix6`/`fix7`; medir com o aparelho frio antes de tratar como regressão).
  - **MPS:** `mps.histogram` e `mps.convolution` passam; `metal.mps` (SIGABRT), `mps.blur`, `mps.scale` e
    `mps.probe` caem dentro do `MPSCore`/`MPSImage` (SIGSEGV/SIGABRT). Os crashes ficam marcados e são pulados até
    **Run again**.
  - **Crash marcados não reexecutados:** `metal.mem.room` (footprint/jetsam) e `metal.gputime`. `metal.engine.screen`
    passou nas execuções completas, mas numa reexecução `Run again` falhou com `NSRangeException` interno do System Check
    (`index 56 beyond bounds [0 .. 52]`), a confirmar.
  - **8 SKIP:** `app.no_opengles`, `gpu.service`, `gpu.params`, `gpu.supply`, `gpu.hangs`, `gpu.dropped` (K40),
    `metal.stress` e `metal.compute.skinning.frame` (opt-in).
- **Ainda não rodaram:** Pixels, Scene, Effects e Flutter. O CoreImage por Metal (preto) continua em aberto.

## 2026-12-30: frontend, CoreImage por Metal e aba Metal

**Frontend (`NativeBridgeMetalFrontend.mm`, as duas cópias: `metal-wip/frontend/` e `core/userland/src/metalvk/`):**

- `-[NBCommandBuffer presentDrawable:afterMinimumDuration:]` agenda `[drawable presentAfterMinimumDuration:]` no
  handler de conclusão (ou `present` se o drawable não responder). Era o seletor ausente que derrubava o
  `scenekit.default` com `NSInvalidArgumentException`.
- `-[NBCommandBuffer logs]` devolve um `NSArray` vazio (o protocolo `MTLLogContainer` é `NSObject` +
  `NSFastEnumeration`). Sem ele, o handler de conclusão do SceneKit em `-[NBCommandBuffer finish]` gerava
  `unrecognized selector`. Commit `6429508`; a `glmetal8` foi montada com o plugin recompilado com o mesmo SDK do
  fix7 (iPhoneOS 27.3, min 16.0).
- Diagnóstico novo no console: a recusa de pipeline diz a classe/ponteiro do objeto (`foreign render pipeline: nil
  0x0`); falhas de `renderDescriptor`/`nbFunctionFrom` (função sem `bitcodeData`, AIR recusado, biblioteca recusada)
  agora saem no log em vez de só ficarem em `native_bridge_metal_status`.

**Visto no aparelho (`glmetal8`, GPU Check):**

- `scenekit.default` (Metal) rodou 31 updates/s e deu PASS; antes a `glmetal5` caía em `-[NBCommandBuffer logs]` e a
  `fix7` em `presentDrawable:afterMinimumDuration:`. `scenekit.gles2` e `.snapshot` continuam PASS (GL, com o
  `_private` do `EAGLContext` corrigido do lado da sessão de GPU).
- **Pendente no SceneKit Metal:** no `scenekit.default` o `setRenderPipelineState:` ainda recebe `nil` 32 vezes
  (`foreign render pipeline: nil 0x0`) e **não** há log de falha do nosso `newRenderPipelineState…` — o SceneKit não
  chega ao nosso pipeline ou o perde; por isso o PASS de `scenekit.default` é só de atualizações (o teste não olha
  píxeis) e `metal.scenekit` (snapshot) segue branco. Causa a investigar no caminho Metal/SceneKit.
- `render descriptor refused: (null) (v=(null) f=NBFunction)` aparece nos testes com função de vértice nil (os
  `metal.triangle.offscreen`/`.layer`, que dependem do hack de quad do port K40); é esperado e classificado como
  K40-only.

**CoreImage/SpriteKit por Metal — MTLFunctionStitching ausente:**

- `coreimage.software`, `coreimage.default` e `spritekit.texture` falham pretos/zero com Metal. Os dois CIContext
  saem `(metal 2/3)` mesmo com `kCIContextUseSoftwareRenderer`; sem Metal (imagem 13) ambos passavam pelo GL.
- No log de `SystemCheck`: `Failed to load 'ci_stdlib'/'ci_filters'/'ci_filters_stitchable' Metal library` e
  `Metal library creation failed: Error Domain=MTLLibraryErrorDomain Code=2 "descriptor.functions[0] does not
  conform to MTLFunction."` (com o DAG `ciKernelMain` composto de `_ci_early_out`, `_ci_init_destcoord`,
  `_ci_read_pixel`, `_ci_write_pixel`). O CoreImage moderno compõe os kernels com **MTLFunctionStitching**
  (`newLibraryWithStitchedDescriptor:error:`, iOS 15+); o frontend não implementa esse método, então a chamada cai na
  implementação herdada de `_MTLDevice` da Apple, que só aceita funções dela e rejeita nossos `NBFunction`.
- **Classificação:** Metal/frontend (falta suporte a bibliotecas "stitched" no frontend e/ou no metal2vulkan), não GL
  e não K40. Sem isso, o caminho Metal do CoreImage e o `spritekit.texture` continuam sem pixels; `spritekit.view`
  roda a ~12,7 updates/s sem recusa de pipeline registrada (também Metal/CoreImage).

**Aba Metal na `glmetal8` (log filtrado:
[2026-12-30-metalcheck-glmetal8-usb.log](logs/2026-12-30-metalcheck-glmetal8-usb.log)):**

- 137 testes; cinco execuções acionadas por Run/Run again. As quatro primeiras caíram em `MPSCore`/MPS: SIGSEGV
  `pc MPSCore+0x41b9c` em `mps.scale`, `mps.blur` e `mps.probe`, e SIGABRT em `Metal`/`MPSCore`/`MPSMatrix`
  (`metal.mps`); `metal.engine.screen` também aparece como tendo derrubado uma execução. A quinta passou por
  `metal.mem.room` **PASS** (2,91 s, footprint 472 → 2524 MB) e ainda rodava, sem `done`, quando a captura foi
  encerrada (~170 s).
- Resultados vistos em pelo menos uma execução (119 testes distintos): 93 PASS, 18 FAIL, 4 SKIP, 4 CRASHED; a aba
  **não fechou `done`** nesta rodada. `metal.spritekit` continua preto e `metal.scenekit` branco; as falhas por
  recurso (`metal.compressed`, `metal.clip`, `metal.features`, `metal.maps.satellite`, `metal.stencil.levels`,
  `metal.prog.overlap`, `metal.simd2`, `metal.samplepos`), sinais (`metal.apple.packed.read`), comportamento
  (`metal.indirect`, `.dispatch`, `metal.restart`, `metal.occlusion`) e K40/port (`metal.triangle.*`,
  `metal.refused.skip`, `metal.msaa.*`) seguem como na `fix7`. Os crashes do MPS continuam abertos (Metal/MPS, não é
  K40).
- **`metal.perf.*` (5ª execução, aparelho já quente):** `metal.perf.control` **PASS** 2,34 ms (mediana de 7; 2,28–2,77;
  wall 3,15; gate 3 ms; 4x MSAA resolvido 6,45 ms); `metal.perf.arrays` FAIL 920,49 ms (869,99–978,56; gate de 60 ms);
  `metal.perf.toon` FAIL 42,97 ms (42,73–43,14; wall 43,68; controle 2,34 ms = 18,3x; gate 25 ms).
- **Temperatura/clock:** o aparelho já estava a 69–71 °C no boot e a 69–71 °C no trecho do `perf`; `mali: dvfs: 1053
  MHz (at most 1053), 950000 uV, load 21%, 70.2 C, ... 4 capped`; CPU PLL A73 1456 MHz, 69 °C. **Não é uma medição a
  frio** — o control passou mesmo assim, e a `fix7` (5,45–7,99 ms) não se confirmou como regressão; `arrays`/`toon`
  continuam dependentes dos gates calibrados no K40.
- **Reinício no Run again:** não foi observado nesta rodada. As execuções caíram o app (SystemCheck) em `MPSCore`;
  o aparelho não reiniciou, apenas o app foi reaberto. O reinício visto na imagem 2 em 2026-12-29 continua sem
  reprodução/confirmação.

## Referências e créditos

Trabalho reaproveitado, adaptado ou consultado para este tópico:

- **[metal2vulkan](https://github.com/steelbrain/metal2vulkan)** (steelbrain; `720ef1ce9ae2a2068999a8675717418b9416283e`, licença
  GPL-2.0-or-later OR LGPL-3.0-or-later): runtime Metal→Vulkan e tradutor AIR→SPIR-V; pin e patches em `metal-wip/` e
  `core/tools/metal/`. É o caminho que faz a API Metal chegar ao Vulkan.
- **[AdrenoMetal](https://github.com/UniXNU/AdrenoMetal)** (UniXNU, MIT; `ce5e19e33e05e1873d38d818e23cabfe0ac708c3`):
  bridge C-ABI e frontend `NativeBridgeMetalFrontend.mm` originais; os notices estão em
  `metal-wip/frontend/LICENSE.AdrenoMetal` e `core/tools/metal/bridge/LICENSE.AdrenoMetal`. Os patches de tradução de
  `metal2vulkan` que vieram do trabalho com Adreno estão listados na seção anterior.
- **`metal-wip/`** deste repositório (publicado por danstronics no commit `3a5b49c`): `metal2vulkan-wip.patch`, o
  transporte nativo (`hakios-native-posix.c`, `hakios-native-sync.c`, `hakios-native-map.inc`), o frontend usado nos
  testes e o rascunho de manutenção de cache no kernel; README e licenças em `metal-wip/README.md` e `metal-wip/licenses/`.
- **HakiOS / Scion-Project** (oosexgang e contribuidores): `core/userland/src/metal_drv_test.m` e
  `hakiosmetal_air.m` documentam o uso de `-[_MTLFunction bitcodeData]` e do AIR; `core/docs/air.md` e
  `core/docs/metal-plan.md` descrevem o caminho. O helper de funções da Apple desta noite foi escrito aqui a partir
  dessa API, não copiado.
- **[System Check](https://github.com/xiongnemo/ios-system-check)** 1.11 (xiongnemo, MIT): app usado para medir (está no
  volume de sistema local, não no repositório). O fonte `metal.m`/`README.md` foi baixado e consultado offline para
  separar recursos gerais de Metal das peculiaridades do port do Redmi K40; nenhum código do app foi copiado para este
  repositório. O [hakios-alioth](https://github.com/xiongnemo/hakios-alioth) e o `ios-alioth-devtools` são a origem dos
  shaders/testes do app.
- **Mesa/PanVk 25.0.7** (Mesa contributors, MIT): driver Vulkan; o libdrm de substituição do HakiosMali em
  `core/tools/mesa/hakios-drm` e os patches em `core/tools/mesa/` são do fork HakiOS/Scion.
- **Consultados sem reaproveitamento direto neste tópico:** [OneiOS](https://github.com/akshaynexus/OneiOS) (MIT; patches
  de shader/funções em `userland/metal/` e referências a `metal2vulkan`), `asoft-hosted/metal` (MIT; série Turnip/Adreno),
  `asoft-ios-android` (licenças em `licenses/`) e [Droid-VM/NativeMetal](https://github.com/Droid-VM/NativeMetal) /
  [NativeAdreno](https://github.com/Droid-VM/NativeAdreno) (MIT/BSD-2-Clause-Patent). Eles foram levantados nos
  repositórios irmãos como referência de arquitetura e de créditos; o caminho deste troika é Mali/PanVk, não Adreno.

**Como montar as imagens de teste** (parte local, fora do git): `tools/mk-panvk.sh`; `tools/metal/test-ramdisk.sh`
