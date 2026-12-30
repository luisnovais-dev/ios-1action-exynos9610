# Metal nativo, Gate 1 (off-line): fechar a frente atual

Gate 1 da frente Metal nativo (Metal direto sobre Panfrost, AIR para NIR para Mali), executado
off-line em 2026-12-30, sem aparelho. Branch `investigacao/metal-nativo` a partir de
`origin/main` em `5804f76`, em worktree separada; o checkout principal não foi tocado.
`origin/claude/metal` já está toda na `main` (0 commits fora, conferido com `git rev-list`).
Estado, resultados e logs anteriores: [METAL.md](METAL.md), [GPU-RESULTADOS.md](GPU-RESULTADOS.md),
[SYSTEMCHECK.md](SYSTEMCHECK.md), [ESTADO.md](ESTADO.md).

## Base de partida (visto no aparelho, imagem `glmetal8`)

- GPU Check: 84 testes, **69 PASS, 5 FAIL, 10 SKIP, 0 CRASHED**. FAIL: `es1.fbo.d24s8` (GL),
  `coreimage.software`/`coreimage.default` (Metal/CoreImage, pretos), `spritekit.view`
  (14 updates em 1,1 s) e `spritekit.texture` (`0,0,0,0`).
- Aba Metal: 137 testes, **não fechou `done`** em 5 execuções; 4 caíram em MPSCore/MPS
  (`mps.scale`, `mps.blur`, `mps.probe` em SIGSEGV `MPSCore+0x41b9c`; `metal.mps` em SIGABRT
  MPSMatrix) e a 5ª passou por `metal.mem.room` PASS sem fechar. Resumo registrado: 119 testes
  distintos, 93 PASS, 18 FAIL, 4 SKIP, 4 CRASHED. Ressalva de contagem: o log filtrado continua
  depois do corte desse resumo, com 4 FAIL a mais (`metal.msaa.memory`, `metal.apple.packed.read`,
  `metal.msaa.reload`, `metal.prog.overlap`); o total literal de FAIL distintos no arquivo é 22.
- `metal.perf.*` a quente (69–71 °C, 1053 MHz): `control` PASS 2,34 ms, `arrays` FAIL
  920,49 ms, `toon` FAIL 42,97 ms. Não é medição a frio.
- Fluidez atual (relato do mantenedor, confirmado em [GPU-RESULTADOS.md](GPU-RESULTADOS.md)):
  GPU cerca de 13 ms por quadro a 1053 MHz, thread de desenho cerca de 31 ms de CPU por quadro,
  20 a 24 quadros por segundo. É o custo da tradução metal2vulkan para Vulkan/PanVk que o caminho
  nativo deve remover.

## O que foi corrigido off-line

### 1. Conformidade com os protocolos Metal (commit `4589e75`)

Causa provada no log da `glmetal8`: o CoreImage monta um `MTLStitchedLibraryDescriptor` e chama
`newLibraryWithStitchedDescriptor:error:` no nosso device; como o frontend não implementava o
método, quem respondia era a implementação herdada de `_MTLDevice`, que valida
`descriptor.functions` contra o protocolo `MTLFunction` e rejeitou o nosso `NBFunction` com
`descriptor.functions[0] does not conform to MTLFunction`. As classes do frontend implementavam
os seletores, mas **nenhuma declarava o protocolo** que responde (só o encoder paralelo
declarava). Frameworks da Apple verificam conformidade, não só seletores, e podem descartar em
silêncio objetos que não reconhecem como Metal — o que também é candidato a explicar o pipeline
`nil` do SceneKit e parte do comportamento do MPS.

Correção, nas duas cópias do frontend (`metal-wip/frontend/`, que é a que rodou na `glmetal8`
— o log traz `frontend build scion-async-live-1` — e `core/userland/src/metalvk/`): as 20
classes de objeto declaram o protocolo Metal correspondente (`NBFunction <MTLFunction>`,
`NBLibrary <MTLLibrary>`, `NBRenderPipeline <MTLRenderPipelineState>`, encoders, recursos,
eventos, heap, binary archive e o recorder do encoder paralelo). `NBFunction` passa a responder
a reflexão (`vertexAttributes`, `stageInputAttributes`, `functionConstantsDictionary`) vazia em
vez de ausente, para um framework que a leia não morrer em seletor não reconhecido; a bridge
ainda não expõe reflexão de verdade. O encoder de render loga uma vez por processo quem lhe
entrega pipeline estrangeiro ou `nil` (imagem e offset de cada chamador), para a próxima rodada
nomear o caminho do SceneKit em vez de só contar recusas.

Isto **não** implementa stitching. Declarar a conformidade sozinha faria a validação da Apple
avançar sobre objetos que não são dela; por isso o item seguinte intercepta a chamada.

### 2. Stitching recusado com log do grafo, capacidade respondida (commit `045058b`)

O bloqueio do stitching tem três camadas, e só a primeira é do frontend: o frontend não tinha o
método, a bridge C não tem entrada para biblioteca costurada (biblioteca só nasce de bytes de
metallib ou AIR, função só nasce de nome ou constantes) e o metal2vulkan linka uma função já
costurada, mas não compõe o grafo. Compor exige um stitcher novo — desenho mínimo: frontend
guarda grafos e funções, bridge ganha uma entrada de função costurada e o metal2vulkan-air
sintetiza a função visível do grafo chamando os nós em ordem, reusando o link e o inline que já
existem; a alternativa, sintetizar bitcode AIR na bridge, é mais frágil. O grafo real que o
CoreImage monta ainda não foi observado: o log só prova a recusa, e os nomes de nós citados em
[METAL.md](METAL.md) (`ciKernelMain`, `_ci_early_out` e outros) não aparecem nos logs de
2026-12-30, portanto são hipótese a confirmar, não dado.

Neste gate o frontend passa a implementar `newLibraryWithStitchedDescriptor:error:` (e a forma
com completion handler) recusando com erro próprio e **logando o grafo pedido**: contagem e
nome/tipo de cada função, grafos com nome, nós (função com argumentos e dependências de
controle, ou entrada com `argumentIndex`), atributos, `options` e binary archives. É a
evidência que a sessão do Gate 2 traz para desenhar o stitcher sem chute. O CoreImage continua
sem pixels pelo caminho Metal até o stitcher existir; o que muda é a falha deixar de ser opaca.

No mesmo commit: os seletores de capacidade que nenhuma classe respondia (censo `metal.api` da
`glmetal8`: `recommendedMaxWorkingSetSize`, `currentAllocatedSize`,
`heapBufferSizeAndAlignWithLength:options:`, `heapTextureSizeAndAlignWithDescriptor:`,
`minimumTextureBufferAlignmentForPixelFormat:`, `sparseTileSizeWithTextureType:...` e
`insertDebugCaptureBoundary` na fila) ganham respostas honestas de memória compartilhada, com
alinhamentos conservadores e sparse não oferecido; a primeira resposta de cada query de
capacidade passa a ser logada (antes só a recusa logava), para nomear o que o MPS consulta antes
de cair; e os `nil` silenciosos fecham com log (binary archive estrangeiro, função ausente com
limite de 32 linhas, recusas de linked functions de compute).

### 3. `restart_to=fastboot` forçado na imagem de teste (commit `8cf5e66`)

O [AGENTS.md](../../AGENTS.md) exige `restart_to=fastboot` em toda imagem de teste, mas
`core/devices/troika/mkimage.sh` não o acrescentava: copiar uma linha de comando antiga sem ele
deixava o reinício tentar o slot `b`. Agora ele entra por padrão e outro `restart_to=` é
recusado com erro. Lógica conferida no computador (acrescenta, mantém, recusa) e `bash -n`
limpo.

### Verificação no computador

`python3 core/tools/metal/frontend-conformance-check.py` (novo) confere nas duas cópias as 20
conformidades, os acessores de reflexão, o diagnóstico de pipeline estrangeiro, a recusa de
stitching com log e as respostas de capacidade, mais o `restart_to=fastboot` do `mkimage.sh`:
**todas as verificações passaram**. `python3 core/tools/docs-check.py`: 59 páginas, 149 links,
todos resolvem.

**Só compila / não compilado aqui:** este ambiente é Linux x86-64 sem SDK do iOS; compilar o
frontend para aqui com `clang -fsyntax-only -x objective-c++` para em
`fatal error: 'Foundation/Foundation.h' file not found`. Não há theos, IPSW, `boot_stock.img`
nem loader com identidade nesta máquina, e `core/tools/metal/test-ramdisk.sh` é macOS
(`xcrun -sdk iphoneos`). Portanto **nenhuma imagem nova foi gerada neste gate** e nenhum hash
novo existe para registrar; a receita completa está abaixo e a compilação com SDK é o primeiro
passo antes da sessão do Gate 2. Nada do que foi corrigido foi visto no aparelho ainda.

## SceneKit com pipeline `nil` e crashes do MPS: diagnóstico fechado, correção pendente de prova

**SceneKit.** Fatos: `scenekit.default` (Metal) roda 31 updates/s e passa no GPU Check, que não
olha pixels; o snapshot `metal.scenekit` sai branco; o log filtrado tem uma linha
`foreign render pipeline: nil 0x0` (o "32 vezes" de [METAL.md](METAL.md) vem do log bruto, e a
recusa só loga a primeira por command buffer). Sucesso de criação de pipeline é silencioso no
console (só vai ao journal `pipelines.log` do cache), então "sem log de falha nosso" não prova
que o SceneKit não nos chamou. Hipóteses, em ordem: (H1) o SceneKit pede o pipeline por variante
herdada do `_MTLDevice` — stitching, como o CoreImage — ou nem pede, por gate de família
(`supportsFamily:` responde até Apple3 num aparelho que se anuncia `iPhone10,3`), e o `nil`
nasce fora do nosso código, uma vez por frame; (H2) forma assíncrona enfileirada na fila serial
de compilação atrás do CoreImage/SpriteKit, com completion fora da janela de 1 s; (H3) recusa
silenciosa nossa por binary archive estrangeiro no descriptor (agora logada); (H4) cópia do
descriptor perdendo campos, improvável como causa de `nil` sistemático. Descartado: função de
vértice `nil` ou recusa do runtime, que logariam e não apareceram. A instrumentação deste gate
(chamadores do `nil`, log de archive estrangeiro, log do grafo de stitching, journal
`pipelines.log` recuperado na sessão) separa H1/H2/H3 numa rodada só. Não mexer em
`supportsFamily:` sem evidência: afirmar Apple4 sem as linhas da tabela pode trocar `nil` por
crash.

**MPS.** Passam `mps.histogram` e `mps.convolution`, o que prova que o MPSCore inicializa,
aceita o device, cria pipelines e despacha. Caem sempre igual `mps.scale`, `mps.blur` e
`mps.probe` no mesmo `pc MPSCore+0x41b9c`, e `metal.mps` em SIGABRT dentro de MPSMatrix/Metal.
Mesmo `pc` em três testes é helper comum de seleção de kernel/capacidade do MPSImage, não o
kernel de cada filtro; não há exceção de seletor ausente no log, ou seja, o MPS recebeu
respostas — inclusive zeros da base (`gpuCoreCount`, `maxComputeThreadgroupMemory` e outros sem
resposta do runtime ficam 0/NO porque as tabelas privadas não são inicializadas, de propósito).
Hipótese principal, consistente mas **não provada**: a seleção por família/cores/memória de
threadgroup indexa ou divide por contagem zero ou tabela nula e dereferencia nulo em C++.
Nomear a causa exige a sessão com o log de queries deste gate (e, se preciso, simbolizar os
offsets no shared cache 20F66, que não está no repositório). Não inventar `gpuCoreCount` nem
família Apple4 para "ver se passa".

## Testes da aba Metal que são só do fork K40 (excluídos do critério)

Denominador: o aplicativo executado no aparelho tem **137 testes**. O fonte local citado em
[SYSTEMCHECK.md](SYSTEMCHECK.md) tem 194 entradas; 57 testes `metal.*` dele não existem no
aplicativo e não têm resultado, portanto não entram no critério. Excluídos, com justificativa:

| Teste | Justificativa |
|---|---|
| `metal.triangle.offscreen`, `metal.triangle.layer` | Hack de quad de tela inteira com função de vértice nula do driver do K40; um iPhone recusa. |
| `metal.refused.skip` | Caso construído em torno do offset 4/fetch 64 observado no K40. |
| `metal.msaa.reload` | Exige retenção de amostras em tiles fora da especificação geral de Metal. |
| `metal.mem.room` | Critério pressupõe ausência do limite de memória que o K40 não impõe (na `glmetal8` passou; a exclusão não esconde falha atual). |
| `metal.stress`, `metal.compute.skinning.frame` | Opt-in do port K40, fora da execução normal (SKIP). |
| `gpu.service`, `gpu.params` | Procuram o serviço `HakiosGPU` do K40, que não existe no troika (SKIP). |
| `gpu.supply`, `gpu.hangs`, `gpu.dropped` | Leem sysctls do kernel do K40 (SKIP). |
| `metal.msaa.memory` | UBWC/tiles/freedreno do K40; excluído como prova isolada, mas o defeito geral de pixels sRGB/MSAA que ele também mostra fica aberto até ser separado. |

Gates de tempo calibrados no K40, separados dos K40-only: os limiares de
`metal.perf.control` (3 ms), `metal.perf.toon` (25 ms) e `metal.perf.arrays` (60 ms) não são
requisito de API e saem do critério; os tempos continuam registrados como medida, e o NaN de
`metal.perf.arrays` é defeito geral de correção, **não** excluído. Arcturus-only ausentes do
aplicativo (`metal.binary.archive`, `metal.binary.archive.payload`, `metal.texture.nocopy`):
sem resultado observado, fora do denominador. `app.no_opengles` é SKIP por desenho do
aplicativo, não K40.

**Não excluídos** (gerais, continuam no critério): `metal.compressed` (PVRTC),
`metal.clip` (`ClipDistance`), `metal.features` e `metal.maps.satellite` (`FramebufferFetch`),
`metal.stencil.levels` e `metal.prog.overlap` (`StageStoresAndAtomics`; o gate final do segundo
é do K40, mas ele falha antes por recurso geral), `metal.simd2` e `metal.samplepos`
(`UnknownIntrinsic`), `metal.apple.packed.read` (`A1BGR5Unorm`), `metal.indirect`,
`metal.indirect.dispatch`, `metal.restart`, `metal.occlusion`, `metal.spritekit`,
`metal.scenekit`, os crashes `metal.mps`/`mps.blur`/`mps.scale`/`mps.probe`, `metal.gputime` e
`metal.engine.screen` (PASS e marcador de crash na mesma rodada: confirmar, não excluir).

## Referências obrigatórias: o que foi aproveitado

Leitura feita em 2026-12-30; as seis referências abriram. Nenhum código foi copiado neste gate;
o aproveitamento é de desenho e de critério, com licença conferida por página/repositório e, onde
indicado, a conferir arquivo a arquivo antes de qualquer cópia futura.

- **Galaxy Note8, Exynos 8895, Mali-G71** (https://hackios.appaiproxy.com/device/note8):
  `HakiosMetal.bundle` com `libhakiosair`, AIR para NIR para Panfrost, Metal nos aplicativos em
  iOS 16.5 e rolagem a 56 quadros por segundo, com o backboardd em GLES. É a prova mais próxima
  do troika (Bifrost G71 vizinha da G72) e o desenho de estado intermediário seguro para o
  Gate 3. Licença: página sem licença; repositório `olivia-hye/scion-greatlte` marcado
  NOASSERTION, patch do XNU em APSL 2.0 e resto pelo cabeçalho de cada arquivo — não copiar sem
  ler o cabeçalho. Agradecimento a @olivia-hye, Scion-Project e HakiOS.
- **Galaxy S20, Exynos 990, Mali-G77** (https://hackios.appaiproxy.com/device/s20): mesmo desenho
  AIR para NIR para Panfrost no repo `jesvi-eulah/Jesvi-iOS`, mas a própria página rotula como
  claim de repositório/post, sem fluidez medida, e a G77 é Valhall, arquitetura diferente da G72.
  Confirma o padrão, não serve de medida. Licença NOASSERTION com APSL 2.0 no XNU; crédito a
  Jesvi-iOS, HakiOS, Mu-Silicium e Mesa.
- **HakiOS, Metal na Adreno** (https://hackios-web.vercel.app/en/docs/reference/metal): comparação
  medida no POCO X5 Pro, nativo 100 a 104 quadros por segundo contra 50 a 57 com metal2vulkan, e
  o desenho do frontend (variantes de uber shader escolhidas pelo label do pipeline, metallib
  sintetizada, cache de shader). Relevante ao Gate 1 pelo sintoma: variante ausente ou label
  errado vira cinza/branco, como no SceneKit. Licença declarada só a do metal2vulkan,
  GPL-2.0-or-later OR LGPL-3.0-or-later, linkado estaticamente e marcado "to verify" para
  distribuição; o link de licenças de terceiros da página deu 404 na leitura. Agradecimento a
  HakiOS/oosexgang, UniXNU e steelbrain.
- **UniXNU NativeMetal e catálogo de drivers** (https://hackios.appaiproxy.com/docs/gpu-drivers):
  Metal nativo sem metal2vulkan/Vulkan/Turnip, AIR por NIR até o código de máquina, e o catálogo
  por modelo. Para a Mali-G72 exata aponta o Galaxy S9 (starlte): Panfrost/GLES provado no
  aparelho, **Metal ainda não rodado** — quem provou Metal em Bifrost foi o Note8/G71. O troika
  não deve assumir Metal pronto para copiar na G72. Página sem licença própria; licença se lê em
  cada repositório alvo. Agradecimento a UniXNU, Scion-Project e HakiOS.
- **Pixel 7a, Mali-G710** (https://github.com/qkuz/hackios-lynx-27.2): bundle HakiosMetal com Mesa
  Panfrost e frontend AIR, incluindo `air_stitch.c` — literalmente o stitching — e patch de
  spilling no alocador Bifrost para os uber shaders do CoreAnimation. É o aproveitamento mais
  direto para o stitcher do item 2, com a ressalva de backend Valhall/CSF contra Bifrost/G72.
  Licença por diretório no `LICENSE`: `drivers/` e `patches/` em APSL 2.0, `lynxld` em MIT e o
  resto, incluindo `metal/mali/`, em MIT; `metal/air-mesa26/` é dito MIT no README mas não é
  nomeado no `LICENSE`, portanto conferir o cabeçalho de cada arquivo antes de copiar.
  Agradecimento a qkuz, HakiOS, ArThirtyFour, PixOS-Project e Mesa/Panfrost.
- **Pesquisa de Metal nativo do iphont**
  (https://git.haxi0.com/haxi0/iphont/raw/branch/main/docs/research/metal-native.md): o que
  existe, quem já fez e qual caminho seguir, incluindo o custo por desenho do runtime do
  metal2vulkan e o mapa de licenças (UniXNU NativeMetal MIT como precedente mais próximo;
  NullMoth PolyForm Noncommercial só como referência de desenho, nenhum código; metal2vulkan
  LGPL-3.0-or-later). Critério de decisão para o Gate 3. O documento não declara a licença do
  próprio iphont. Agradecimento a haxi0/iphont e UniXNU.

## Imagem de teste: receita pronta, geração fora deste ambiente

Como registrado acima, a imagem não pôde ser gerada aqui (sem SDK, theos, IPSW, boot de fábrica
nem loader com identidade; nada disso vai para o git). Receita para a máquina que tem as peças
(Mac com Xcode, como a `glmetal8`, ou Linux com theos), um passo por vez, parando na primeira
falha:

1. Compilar o plug-in com o frontend desta branch: `core/tools/metal/test-ramdisk.sh` já compila
   `metal-wip/frontend/` com `xcrun -sdk iphoneos`, alvo `arm64-apple-ios16.0`; para a imagem de
   aplicativos, trocar só o executável `HakiosMetal` dentro do ramdisk da `glmetal8` pelo novo,
   mantendo kernel fix7, driver e `libmetal2vulkan` iguais, para a comparação ser só do frontend.
2. Montar a imagem com `core/devices/troika/mkimage.sh -b boot_stock.img -k <kernel fix7>
   -r <ramdisk> -o xnu-troika-glmetal9.img -s 1800 metal=2 applog=1 mali=9 mali_troika=1
   mali_acpm=1 mali_gov=1` mais os argumentos da `glmetal8` que a máquina local tiver
   (identidade do aparelho fora do git). O `mkimage.sh` agora força `restart_to=fastboot`;
   conferir na linha `boot-args` que ele imprime e registrar o SHA-256 da imagem e do
   `HakiosMetal` antes de qualquer boot.
3. Nunca gravar partição: só `fastboot boot` pela RAM, slot conferido antes
   (`fastboot getvar current-slot` deve ser `b`), e nada escrito nas partições da lista
   `ufs_never_written` de `core/xnu/files/bsd/sys/hakios.ufs_guard.h`.

### Imagem gerada no desktop em 2026-12-30

As peças da base foram copiadas da máquina onde a `glmetal8` foi montada para o desktop Linux,
em pasta nova, com tamanho e SHA-256 conferidos idênticos dos dois lados: imagem `glmetal8`
(`99d1a0cb…`, 51.709.952 bytes), ramdisk `glmetal-root8.apfs` (`21484c52…`, 22.740.992 bytes),
kernel fix7 (`ccba01ad…`, 16.668.872 bytes), `libmetal2vulkan.dylib` (`3c31bb91…`),
`libhakios.vk.dylib` (`86ebd738…`) e o `HakiosMetal` da `glmetal8` (`c295110c…`). O
`identity.h` não foi encontrado nem foi necessário: os argumentos locais da `glmetal8` vieram no
arquivo de argumentos extra, guardado fora do git com permissão restrita, e o conteúdo dele não
entra neste documento.

O frontend desta branch compilou no desktop com o theos (clang 11, SDK iPhoneOS 16.5, alvo
`arm64-apple-ios16.0`), depois de duas correções de portabilidade: o log de stitching lê
`options`/`binaryArchives` por KVC com guarda, porque os cabeçalhos do SDK 16.5 não declaram
esses campos (commit `66fac9e`), e o `apfs-extract.py` não chama `os.lchmod` no Linux, onde ele
não existe e o `mkapfs.py` fixa o modo dos links em 0777 (commit `7c4a361`). Ressalva de
comparação: o plug-in da `glmetal8` foi compilado com SDK iPhoneOS 27.3 e o novo com SDK 16.5,
portanto a comparação do Gate 2 é do frontend novo também com SDK mais antigo, não só do código.

O ramdisk novo saiu da extração do `glmetal-root8.apfs` trocando só o executável
`lib/HakiosMetal.bundle/HakiosMetal`: o manifesto SHA-256 dos 502 arquivos difere em exatamente
esse arquivo, e a reextração do ramdisk remontado devolve o plug-in novo com o mesmo hash.
`glmetal-root9.apfs`: 22.802.432 bytes, SHA-256
`f08e2899fd7e5f0589f1d00ca3b5b2059fba5853854deb989eafdae2912d1915`. Plug-in novo: 785.400 bytes,
SHA-256 `016b7e584a210d8a7051210f38aef9cbbe34bfc57bfba28611e6f34fa5f93e01`, Mach-O arm64 bundle.

A imagem `xnu-troika-glmetal9.img` foi montada no desktop com `mkimage.sh`, boot de fábrica
local, kernel fix7 acima, ramdisk novo, `-s 1800` e os argumentos da `glmetal8`
(`metal=2 applog=1 mali=9 mali_troika=1 mali_acpm=1 mali_gov=1` entre eles), em arquivo novo,
sem sobrescrever imagem existente e sem tocar o aparelho. Tamanho: 51.771.392 bytes. SHA-256:
`0534c30e9cde9c368d77f374846beb49b20411c6cb025586327f6dd687a9f14e`. O `restart_to=fastboot`
foi confirmado na linha de boot-args impressa pelo `mkimage.sh` e dentro da própria imagem.
A imagem fica guardada no desktop, fora do git, pronta para o `fastboot boot` pela RAM da sessão
do Gate 2, quando o mantenedor disser que o aparelho está livre. Nada dela foi visto no aparelho
ainda: o que está provado é compilação, troca de um arquivo só no ramdisk e montagem da imagem.

## Fila do Gate 2 (sessão única no aparelho, quando o mantenedor disser que está livre)

Um teste por vez, na ordem, parando na primeira falha de cada frente e registrando hash da
imagem e log de cada um. Base de comparação: `glmetal8` (hashes e números acima). Aparelho frio
significa primeiro boot da sessão, temperatura registrada no log antes de qualquer aba rodar; se
o boot já mostrar a faixa de 69–71 °C da rodada anterior, a medição de `metal.perf` não é a frio
e deve ser rotulada como tal, sem repetir até esfriar sem o mantenedor pedir.

1. **Pré-voo.** Objetivo: imagem e slot certos. Evidência: SHA-256 da imagem e do `HakiosMetal`
   registrados, `current-slot` igual a `b`, linha de boot-args com `restart_to=fastboot`.
   Parar se qualquer hash diferir do registrado na montagem.
2. **Boot e tela inicial.** Objetivo: `metal=2` estável com o frontend novo. Evidência: tela
   inicial desenhada, 0 `hakios-guard`, 0 `MESA: error: mmap`, temperatura inicial no log.
   Parar na primeira queda em ciclo; guardar o log inteiro.
3. **`metal.perf` a frio (aba Metal, primeira execução).** Objetivo: medida comparável à base
   quente. Evidência: linhas `metal.perf.control`/`arrays`/`toon` com temperatura e clock do
   trecho. Se o MPS derrubar o app antes do `perf`, registrar, reabrir uma vez e seguir; parar a
   frente de desempenho se a segunda execução também cair antes do `perf`.
4. **CoreImage e SpriteKit (aba GPU).** Objetivo: saber se a conformidade e a recusa logada
   mudam o quadro e capturar o grafo de stitching. Evidência: `coreimage.software`/`default` e
   `spritekit.view`/`.texture` com resultado, mais as linhas `stitched library refused` com
   funções, grafos e nós. Parar a frente se houver crash novo; preto com grafo logado é o
   resultado esperado sem stitcher, não falha da sessão.
5. **SceneKit desenhando.** Objetivo: pipeline válido e pixels, não só updates. Evidência:
   `scenekit.default` sem `foreign render pipeline: nil`, `metal.scenekit` com o meio magenta, e
   o journal `pipelines.log` do cache recuperado. Se o `nil` persistir, a linha de chamadores e
   o journal decidem entre H1/H2/H3; parar aí, sem mexer em família na mesma sessão.
6. **MPS isolado.** Objetivo: nomear a query anterior ao crash. Evidência: execução curta só com
   `mps.probe`/`mps.scale` (e `metal.mps` se o primeiro passar), com as linhas
   `device answer` imediatamente anteriores ao crash. Parar no primeiro crash; um crash com log
   de queries fecha o diagnóstico, repetir não acrescenta.
7. **Aba Metal até o `done`.** Objetivo: fechar a aba contra a base. Evidência: linha `done`
   com PASS/FAIL/CRASHED/SKIP dos 137, ou o ponto exato de parada. Excluídos do critério os
   K40-only e os limiares de tempo acima; FAIL geral novo em relação à `glmetal8` para a frente
   e é registrado como regressão antes de qualquer outra rodada.
8. **Fecho.** Objetivo: voltar ao fastboot e registrar. Evidência: `return` sem panic, logs
   filtrados salvos com hash da imagem, números contra a `glmetal8` em tabela. Sem gravar
   partição e sem reativar job nenhum.

## Provado, só compila, não sabido

- **Visto no aparelho:** nada novo neste gate; a base é a `glmetal8` registrada acima.
- **Provado no computador:** a causa da recusa do stitching é a conformidade não declarada somada
  à ausência do método no frontend, da entrada na bridge e da composição no metal2vulkan; as
  correções estão aplicadas nas duas cópias e conferidas pela verificação estática e pelo
  `docs-check`; o `mkimage.sh` força `restart_to=fastboot`.
- **Só compila:** o frontend compilou no desktop com SDK 16.5 e a imagem `glmetal9` foi montada
  (hashes acima); nada disso rodou no aparelho ainda.
- **Não sabido:** se a conformidade muda SceneKit/MPS no aparelho; o grafo real do CoreImage; a
  query que precede o crash do MPS; se o stitcher no metal2vulkan-air é construível fora do
  parser de bitcode; e qualquer número de fluidez do caminho nativo, que é trabalho dos gates
  seguintes.
