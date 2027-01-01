# Metal: fechamento pré-Gate 4 (registro vivo)

Este documento é o registro vivo do fechamento que antecede o Gate 4 do Metal nativo. Ele nasce
na Fatia 1, executada off-line em 2026-12-30, sem aparelho, sem a bridge nativa do Gate 4, sem
PR e sem merge, e ganha uma seção por fatia seguinte conforme cada uma fechar. O histórico dos
gates anteriores não é apagado nem reescrito: [METAL-GATE1.md](METAL-GATE1.md) fechou a frente
atual off-line, [METAL-GATE2.md](METAL-GATE2.md) mediu a base no aparelho com a imagem
`glmetal9`, e [METAL-GATE3.md](METAL-GATE3.md) fechou o desenho do caminho nativo, com cinco
decisões ainda aguardando validação do mantenedor. O estado geral continua em
[METAL.md](METAL.md).

## Direção que governa o fechamento

O Gate 2 é **base medida, não frente fechada**. A aba Metal fechou `done` na `glmetal9`, mas o
MPS não executou de verdade, o CoreImage e o SpriteKit caíram em `libraryData` e o SceneKit
continuou branco com pipeline `nil`; tratar o Gate 2 como encerrado esconderia exatamente o que
falta. Este documento corrige o estatuto dele para base de comparação medida, sem apagar o
registro da sessão.

O critério único para o Gate 4 é o seguinte, e nenhum item dele é opcional:

- a aba Metal fecha `done` com os testes de MPS realmente executados nesta imagem, sem crash
  novo;
- o CoreImage e o SpriteKit funcionam, com `libraryData` respondido e o stitching implementado
  de verdade, não recusado;
- o SceneKit desenha com pipeline válido;
- as falhas restantes estão todas classificadas como K40-only ou como recurso conhecido do
  frontend atual que o caminho nativo reimplementa, e uma falha fora dessa classificação
  bloqueia o fechamento.

A ordem do trabalho é `libraryData` e o grafo real observável, depois o stitching, depois o MPS
isolado e na aba, e por último o pipeline `nil` do SceneKit. O trabalho é off-line primeiro, com
imagem e fila prontas, e o aparelho só entra em sessão única quando o mantenedor liberar. O
`metal.perf` só vale como medida com clock e temperatura registrados durante a medição, porque
a base a frio da `glmetal9` não isolou o clock exato. Em cada fatia se separa o que foi visto no
aparelho, o que só compila e o que não se sabe.

## Base medida (Gate 2, imagem `glmetal9`)

Os números abaixo são os da sessão registrada em [METAL-GATE2.md](METAL-GATE2.md) e no log
filtrado [2026-12-30-gate2-glmetal9-usb.log](logs/2026-12-30-gate2-glmetal9-usb.log). A aba
Metal fechou `done` com 98 PASS, 23 FAIL, 8 CRASHED e 8 SKIP em 137 testes, e os 8 CRASHED são
marcadores de aberturas anteriores, não crashes novos daquela imagem, o que também significa
que o MPS não executou naquela sessão. A aba GPU fechou com 67 PASS, 4 FAIL, 3 CRASHED e 10
SKIP em 84 testes, contra 69/5/0/10 de uma execução da `glmetal8`. O `coreimage.software`, o
`coreimage.default` e o `spritekit.texture` caíram com
`-[NBFunction libraryData]: unrecognized selector` depois das linhas de falha ao carregar
`ci_stdlib`, `ci_filters` e `ci_filters_stitchable`, e o log do grafo de stitching não apareceu
porque a chamada morreu antes de montar o descriptor costurado. O SceneKit em Metal continuou
branco com pipeline `nil` e chamadores todos do próprio SceneKit. O `metal.perf` a frio mediu
`control` em 8,01 ms, `arrays` em 1.009,49 ms com NaN e `toon` em 172,79 ms, sem clock isolado
durante a medição, portanto sem valor comparável de fluidez.

## Fatia 1 (off-line): `libraryData` honesto, grafo observável e classificação

A Fatia 1 é só off-line. Ela não implementa a bridge nativa, não implementa o stitcher, não gera
imagem final e não toca o aparelho. O que ela entrega é a peça que destrava a observação do
grafo real na próxima sessão, o log completo desse grafo quando ele aparecer e a classificação
de todas as falhas restantes da base, para as fatias seguintes saberem o que é alvo, o que é
conhecido e o que bloqueia.

### `libraryData` honesto nas duas cópias do frontend

As duas cópias do frontend atual, `metal-wip/frontend/NativeBridgeMetalFrontend.mm` e
`core/userland/src/metalvk/NativeBridgeMetalFrontend.mm`, passam a guardar os bytes reais de que
cada biblioteca e cada função foram feitas. A biblioteca guarda os bytes e o tipo deles, que é
`metallib` quando ela nasce de dados, de arquivo ou de URL, `air` quando nasce de AIR puro pela
entrada de fixtures e `air-bitcode` quando a função é embrulhada a partir do compilador da Apple
e carrega o módulo AIR dela. Cada função criada, especializada, simples ou com constantes zero,
herda os bytes e o tipo da biblioteca dela, e a função embrulhada carrega o `bitcodeData` de
origem. Nos dados vindos de `dispatch_data`, os bytes são guardados sem cópia, com o dado
mapeado vivo no deallocator, e nos arquivos eles são o `NSData` mapeado da leitura.

O `-[NBFunction libraryData]` responde esses bytes reais em `NSData`, como o `bitcodeData`
responde, e nunca finge uma biblioteca costurada. Quando a função não carrega bytes, a resposta
é uma recusa nomeada e logada, com `nil`, em vez da exceção de seletor não reconhecido que
derrubou o CoreImage e o SpriteKit na `glmetal9`. O `-[NBFunction bitcodeData]` só responde
quando a função carrega o AIR próprio dela, no caso `air-bitcode`; uma função de metallib
carrega a biblioteca inteira, que não é o bitcode dela, e esse caso é recusado pelo nome em vez
de fingido, porque a bridge ainda não expõe o módulo de uma função só de dentro de um metallib.
Cada resposta distinta gera uma linha de censo, uma só por função, tipo, tamanho e chamador, com
o nome da função, o tipo e o tamanho dos bytes e a imagem e o offset de quem chamou, para a
sessão nomear quem pede o quê sem inundar o log a cada quadro. Se o tipo `NSData` é o que o
chamador espera, isso só a sessão no aparelho prova, e a linha de censo com o chamador é a
evidência que separa uma recusa do chamador de um crash novo.

### Grafo real de stitching observável, com recuperação nomeada

A recusa de stitching continua existindo nesta fatia, porque compor o grafo é a fatia seguinte,
mas ela deixa de ser uma linha única resumida. O `newLibraryWithStitchedDescriptor:error:` loga
o descriptor inteiro, linha a linha: a classe do descriptor, as `options`, os binary archives
com classe e label, cada função com classe, nome, tipo, options e o que ela carrega de
`libraryData`, cada grafo com nome, contagem de nós, nó de saída e atributos com classe e
descrição, e cada nó com nome da função, argumentos e dependências de controle nomeados um a
um, ou o `argumentIndex` do nó de entrada, fechando com uma linha de fim com os totais de
funções, grafos, nós, options e archives. Nada do essencial é truncado; só a descrição livre de
um atributo ou de um nó desconhecido é cortada em 256 caracteres, e os nomes, tipos, argumentos
e dependências vão inteiros.

O caminho de recuperação do log na sessão é duplo, e os dois lados são nomeados aqui para a fila
da sessão não depender de memória. O primeiro é a captura serial da sessão, onde as linhas saem
pelo `NSLog` com os prefixos `native-metal: libraryData`, `native-metal: bitcodeData` e
`native-metal: stitch`, e a linha de recusa `native-metal: stitched library refused` abre o
bloco. O segundo é o journal `pipelines.log` do diretório de cache do processo, o mesmo do
journal de pipelines, onde as mesmas linhas são acrescentadas com os prefixos `CENSUS t=` e
`STITCH t=`, com o tempo em milissegundos desde a abertura do device; o diretório de cache é o
que a linha de abertura do plug-in imprime como `shaders cached in`, dentro da pasta `m2v` do
cache do usuário do processo. Se a captura serial tiver buracos, como teve na sessão do Gate 2,
o journal é a cópia recuperável do grafo, e a fila da sessão deve recolher os dois.

### Teste de conformidade estendido e compilação provada no computador

O `core/tools/metal/frontend-conformance-check.py` foi estendido para cobrir, nas duas cópias, a
presença de `libraryData` e de `bitcodeData` com as linhas de resposta e de recusa, os tipos de
bytes guardados, as sete atribuições dos bytes nos sítios de criação de biblioteca e de função,
para nenhum caminho perder os bytes em silêncio, e as linhas do log completo do grafo com os
prefixos do journal. Rodado neste computador e também no desktop, ele aprovou todas as
verificações nas duas cópias, incluindo as vinte conformidades de protocolo, os acessores de
reflexão, o diagnóstico de pipeline estrangeiro, a recusa de stitching e o
`restart_to=fastboot` forçado do `mkimage.sh`.

A compilação foi provada no desktop, pelo SSH já autorizado, no clone da branch
`investigacao/metal-nativo`, com o theos, clang 11.1.0, SDK iPhoneOS 16.5 e alvo
`arm64-apple-ios16.0`, ligando contra a `libmetal2vulkan.dylib` das peças do Gate 1, em pasta
nova e sem gerar imagem final. As duas cópias compilaram como bundle Mach-O arm64, cada uma com
336 avisos, o mesmo número da compilação do Gate 1, e nenhum erro. A primeira tentativa achou um
erro real, o seletor de `NSData` sem cópia com deallocator é de instância e não de classe, e a
correção entrou nas duas cópias antes da compilação aprovada. Os binários compilados ficam no
desktop, fora do git, com SHA-256 `5be95b0fd29f7703315e6598bc2b72578b257eceb995848995f444044b484053` e `1bf1f36875e46971cbb4dd9e58981380e52d10b50caf99c947d3b3f38c0f43f3` e tamanhos
`787.016` e `782.992` bytes, respectivamente para a cópia `metal-wip` e para a
cópia `core`. Isto prova que compila; não prova nada no aparelho.

Os commits desta fatia são `04f54b2`, que traz o `libraryData` honesto, o log completo do grafo
e o teste estendido, `726c144`, que corrige o seletor de `NSData` achado pela compilação, e
`054b0a2`, que leva o censo e o grafo também ao journal com tempo. Todos estão empurrados em
`investigacao/metal-nativo`, sem PR.

### Classificação das falhas restantes da base

A classificação abaixo usa a lista real de FAIL, CRASHED e SKIP do log da `glmetal9` e dos
documentos da branch, sem inventar teste nem resultado. As classes são quatro. **Alvo do
fechamento** é o que esta frente vai corrigir, `libraryData` e stitching, MPS e SceneKit, e
entra marcado como alvo, não classificado para fora. **K40-only** é o teste ou o limiar que só
existe pelo port do K40, como já justificado no [METAL-GATE1.md](METAL-GATE1.md).
**Conhecido** é o recurso ou comportamento conhecido do caminho atual, metal2vulkan sobre PanVk,
que o caminho nativo reimplementa; conhecido não é passe livre na saída do Gate 4, onde cada um
precisa estar suportado, emulado ou recusado pelo nome com justificativa, e se ele se reproduzir
no caminho nativo ele vira bloqueante. **Fora** é o que não tem causa nomeada, é intermitente ou
é marcador antigo não reexecutado nesta imagem, e portanto bloqueia o fechamento do critério até
ser separado. Os SKIP da aba GPU são de extensões de OpenGL ES ausentes no Mesa/Panfrost e estão
marcados como conhecidos fora do Metal, porque o caminho nativo de Metal não os reimplementa e
eles não bloqueiam o Gate 4, embora continuem contando na aba GPU.

#### Aba Metal: FAIL

A execução fechada da `glmetal9` tem 23 FAIL. O `metal.ui.text` passou numa execução e falhou
numa execução posterior do mesmo log, por isso ele entra na tabela como vigésimo quarto nome,
marcado como intermitente, e o total do `done` continua sendo o da execução fechada.

| Teste | Classe | Justificativa |
|---|---|---|
| `metal.apple.packed.read` | Conhecido | Só o `A1BGR5Unorm` falha, com a textura não criada; o formato não é oferecido pelo PanVk e o nativo precisa mapear, emular ou recusar pelo nome. |
| `metal.clip` | Conhecido | `ClipDistance` recusado como recurso não suportado pelo metal2vulkan; a tradução AIR do nativo reimplementa o intrínseco. |
| `metal.compressed` | Conhecido | PVRTC recusado por extensão de formato ausente no PanVk; se o hardware não tem PVRTC, o nativo precisa de emulação por descompressão ou recusa nomeada justificada, e isso ainda não está provado. |
| `metal.features` | Conhecido | `FramebufferFetch` recusado pelo metal2vulkan; o `es2.framebuffer_fetch` da aba GPU passa pelo Gallium, o que é evidência a favor do caminho nativo, não prova dele. |
| `metal.indirect` | Conhecido | O draw indireto executa e desenha 4096 pixels pretos; a codificação indireta é reimplementada pelo backend nativo e precisa ser reprovada lá. |
| `metal.indirect.dispatch` | Conhecido | O dispatch indireto escreve errado em parte dos 256 valores; idem, reimplementado e a ser reprovado no nativo. |
| `metal.maps.satellite` | Conhecido | A mesma recusa de `FramebufferFetch` do `metal.features`, numa cena de mapa. |
| `metal.msaa.memory` | K40-only e fora | O teste é do K40 e sai do critério como prova isolada, mas o defeito geral de pixels sRGB/MSAA que ele mostra, com centenas de milhares de pixels errados no passe sRGB, continua sem causa nomeada e bloqueia até ser separado do teste. |
| `metal.msaa.reload` | K40-only | Exige retenção de amostras em tiles fora da especificação geral de Metal. |
| `metal.occlusion` | Conhecido | O resultado de oclusão devolve 2016 onde devia devolver 0; a query de visibilidade é reimplementada pelo nativo. |
| `metal.perf.arrays` | Conhecido e K40-only | O NaN nos pixels é defeito de correção conhecido do caminho atual e continua no critério; o limiar de tempo de 60 ms é calibrado no K40 e sai do critério, com o tempo registrado como medida. |
| `metal.perf.control` | K40-only | O limiar de 3 ms é do K40; os 8,01 ms a frio ficam como medida sem clock isolado, e a próxima medida exige clock e temperatura durante a medição. |
| `metal.perf.toon` | K40-only | O limiar de 25 ms é do K40; os 172,79 ms a frio ficam como medida nas mesmas condições do item anterior. |
| `metal.prog.overlap` | Conhecido | `StageStoresAndAtomics` recusado pelo metal2vulkan; o portão final do teste é do K40, mas ele falha antes, por recurso geral. |
| `metal.refused.skip` | K40-only | Caso construído em torno do comportamento de offset observado no K40. |
| `metal.restart` | Conhecido | Índices de 32 bits terminam em `OutOfMemory(Device)` no fim da codificação; o tratamento de índices é reimplementado pelo nativo. |
| `metal.samplepos` | Conhecido | Intrínseco AIR desconhecido no metal2vulkan; a tradução AIR do nativo reimplementa o lowering. |
| `metal.scenekit` | Alvo do fechamento | Snapshot branco com pipeline `nil`; é a frente do SceneKit desenhando com pipeline válido. |
| `metal.simd2` | Conhecido | Intrínseco AIR desconhecido, o `simd2_ballot`, no metal2vulkan; idem ao `metal.samplepos`. |
| `metal.spritekit` | Alvo do fechamento | Snapshot preto pelo caminho do SpriteKit/CoreImage; é a frente de `libraryData` e stitching. |
| `metal.stencil.levels` | Conhecido | `StageStoresAndAtomics` recusado pelo metal2vulkan, num passe memoryless cortado por draw indireto indexado. |
| `metal.triangle.layer` | K40-only | Hack de quad de tela inteira com função de vértice nula do driver do K40. |
| `metal.triangle.offscreen` | K40-only | O mesmo hack do item anterior, fora da tela. |
| `metal.ui.text` | Fora | Intermitente no mesmo log, PASS numa execução e FAIL em outra com pixels sRGB errados no atlas; sem causa nomeada e possivelmente ligado ao defeito sRGB/MSAA do `metal.msaa.memory`, bloqueia até ser separado. |

#### Aba Metal: CRASHED

Os 8 CRASHED são marcadores de aberturas anteriores, não crashes novos da `glmetal9`, e nenhum
deles executou na sessão da base.

| Teste | Classe | Justificativa |
|---|---|---|
| `metal.mps` | Alvo do fechamento | Crash histórico dentro do MPS, em execuções anteriores; o critério exige o MPS realmente executado nesta imagem, isolado e na aba. |
| `mps.blur` | Alvo do fechamento | Idem, no mesmo ponto do MPSCore das execuções anteriores. |
| `mps.probe` | Alvo do fechamento | Idem, e é o teste isolado que nomeia a query anterior ao crash. |
| `mps.scale` | Alvo do fechamento | Idem ao `mps.blur`. |
| `metal.compute.skinning` | Fora | Marcador antigo não reexecutado nesta imagem; já passou em imagem anterior registrada em [METAL.md](METAL.md), mas nesta base não há resultado, e bloqueia até reexecutar. |
| `metal.consts.many` | Fora | Marcador antigo não reexecutado nesta imagem, nas mesmas condições do item anterior. |
| `metal.engine.screen` | Fora | Marcador antigo, com PASS e marcador de crash na mesma rodada histórica; confirmar reexecutando, não excluir. |
| `metal.gputime` | Fora | Marcador antigo não reexecutado nesta imagem; confirmar reexecutando, não excluir. |

#### Aba Metal: SKIP

| Teste | Classe | Justificativa |
|---|---|---|
| `app.no_opengles` | Desenho do aplicativo | SKIP por desenho do System Check, que liga OpenGL ES para a aba GPU; não é falha nem K40. |
| `gpu.dropped` | K40-only | Procura contagem de submissões descartadas do kernel do K40. |
| `gpu.hangs` | K40-only | Procura contagem de hangs do kernel do K40. |
| `gpu.params` | K40-only | Procura o serviço `HakiosGPU` do K40, que não existe no troika. |
| `gpu.service` | K40-only | O mesmo serviço do item anterior. |
| `gpu.supply` | K40-only | Lê velocidades e níveis de alimentação do kernel do K40. |
| `metal.compute.skinning.frame` | K40-only | Opt-in do port do K40, fora da execução normal. |
| `metal.stress` | K40-only | Opt-in do port do K40, fora da execução normal. |

#### Aba GPU: FAIL, CRASHED e SKIP

| Teste | Resultado na base | Classe | Justificativa |
|---|---|---|---|
| `coreimage.default` | CRASHED | Alvo do fechamento | Caiu em `libraryData` depois de falhar ao carregar as bibliotecas do CoreImage; é a frente desta fatia e do stitching. |
| `coreimage.software` | CRASHED | Alvo do fechamento | Idem, mesmo seletor e mesma sequência. |
| `spritekit.texture` | CRASHED | Alvo do fechamento | Idem, pelo caminho do SpriteKit sobre CoreImage. |
| `scenekit.default` | FAIL | Alvo do fechamento | Vinte e cinco updates em 1,0 s, abaixo do limiar do teste, com o pipeline `nil` por trás; ritmo e pipeline são a frente do SceneKit. |
| `spritekit.view` | FAIL | Alvo do fechamento | Onze updates em 1,0 s; o SpriteKit funcionando inclui ritmo, além de pixels. |
| `es1.fbo.d24s8` | FAIL | Conhecido fora do Metal | Framebuffer ES1 recusado pelo Mesa; é caminho de OpenGL ES, não do Metal nativo. |
| `scenekit.gles2` | FAIL | Conhecido fora do Metal | Dezesseis updates em 1,0 s na sessão fria de clock baixo, tendo passado na base anterior; é ritmo do caminho GL, a remediar com clock e temperatura registrados. |
| `es1.blend` | SKIP | Conhecido fora do Metal | Sem `GL_OES_framebuffer_object` no Mesa/Panfrost. |
| `es1.depth` | SKIP | Conhecido fora do Metal | A mesma extensão ausente do item anterior. |
| `es1.fbo.d16` | SKIP | Conhecido fora do Metal | A mesma extensão ausente do item anterior. |
| `es2.screen.msaa` | SKIP | Conhecido fora do Metal | Sem `GL_APPLE_framebuffer_multisample` no Mesa/Panfrost. |
| `tex.dxt1` | SKIP | Conhecido fora do Metal | Sem extensão de compressão DXT no Mesa/Panfrost. |
| `tex.dxt5` | SKIP | Conhecido fora do Metal | A mesma família de extensão ausente do item anterior. |
| `tex.pvrtc2.rgb` | SKIP | Conhecido fora do Metal | Sem `GL_IMG_texture_compression_pvrtc` no caminho GL; o PVRTC do Metal está classificado na aba Metal. |
| `tex.pvrtc2.rgba` | SKIP | Conhecido fora do Metal | A mesma extensão ausente do item anterior. |
| `tex.pvrtc4.rgb` | SKIP | Conhecido fora do Metal | A mesma extensão ausente do item anterior. |
| `tex.pvrtc4.rgba` | SKIP | Conhecido fora do Metal | A mesma extensão ausente do item anterior. |

### Bloqueantes nomeadas ao fim da Fatia 1

Fora da classificação, e portanto bloqueando o fechamento do critério até serem separadas, ficam
o defeito geral de pixels sRGB/MSAA que o `metal.msaa.memory` mostra, o `metal.ui.text`
intermitente com pixels sRGB errados, que pode ser o mesmo defeito, e os quatro marcadores
antigos não reexecutados nesta imagem, `metal.compute.skinning`, `metal.consts.many`,
`metal.engine.screen` e `metal.gputime`. Os alvos do fechamento não são bloqueantes desta fatia,
são o trabalho das fatias seguintes, mas nenhum deles pode ser dado como fechado sem a prova na
sessão: o MPS executado de verdade, o CoreImage e o SpriteKit com stitching composto e pixels, e
o SceneKit desenhando com pipeline válido. Os conhecidos também não estão fechados; eles estão
classificados, e cada um precisa de suporte, emulação ou recusa nomeada justificada no caminho
nativo, com o PVRTC dependendo ainda de saber se há suporte de hardware ou se a emulação por
descompressão é o caminho.

## Fatia 2 (off-line): stitching composto onde é provável, trava nomeada onde não é

A Fatia 2 é só off-line, no caminho atual, sem aparelho, sem a bridge nativa do Gate 4, sem PR
e sem merge. Ela implementa o `newLibraryWithStitchedDescriptor:error:` de verdade nas duas
cópias do frontend para todo grafo cuja composição é provável no backend atual, e recusa o
resto pelo motivo exato, com o grafo inteiro logado como na Fatia 1. Ela não declara o
stitching do CoreImage pronto, porque o grafo real continua não observado e a forma que os
documentos hipotetizam para ele trava num ponto nomeado abaixo, com evidência de código.

### Como o stitching compõe

A decisão mora num cabeçalho único e compartilhado, `core/tools/metal/bridge/NBStitchGraph.h`,
escrito para esta fatia, sem código copiado e sem material da Apple ou do fabricante, e as
duas cópias do frontend o incluem pelo mesmo caminho de include da bridge. O frontend traduz
o descriptor para dados simples, funções com nome e com ou sem bytes carregados, grafos com
nós, argumentos, dependências de controle, atributos, `options` e binary archives, e o
cabeçalho devolve o plano de composição ou a recusa exata. O log completo do grafo da Fatia 1
continua saindo antes da decisão, na captura serial e no journal, e a linha de abertura passa
a dizer `native-metal: stitched library asked`, seguida de
`native-metal: stitched library composed` com cada nome composto e a função de origem, ou de
`native-metal: stitched library refused` com o motivo exato; a recusa genérica anterior saiu.

Um grafo compõe quando a função composta é provadamente a única função que ele chama: um nó
de função de saída, cujos argumentos são as entradas do grafo `0, 1, 2, ...` em ordem, sem
dependências de controle e sem atributos, chamando uma função que o descriptor carrega e que
carrega os bytes reais de que foi feita. Um descriptor sem grafos compõe como a biblioteca das
suas funções sob os próprios nomes, e vários grafos, vindos de várias bibliotecas de origem,
compõem numa biblioteca só. A biblioteca costurada não tem handle próprio na bridge, porque a
bridge só faz biblioteca de um blob de bytes; ela guarda os nomes compostos na ordem do
descriptor e a função de origem de cada um, e cada função pedida a ela, simples, especializada
com constantes ou com constantes zero, é feita de novo a partir dos bytes que a função de
origem carrega, o metallib da biblioteca dela ou o AIR dela, numa biblioteca nova da bridge
que a função composta passa a possuir, sob o nome do grafo. O `functionNames` responde os
nomes compostos, e pedir um nome que a biblioteca costurada não tem é recusado pelo nome. É
função executável no backend atual, metal2vulkan sobre PanVk pela bridge existente, porque é
a função de origem feita pelo mesmo caminho que já a fazia, e não um objeto fingido.

Fora desse subconjunto, nada é composto por aproximação. Um nó de função aninhado, entradas
permutadas, repetidas, faltantes ou não usadas, dependências de controle, atributos do grafo,
`options` do descriptor, binary archives, um nó desconhecido, uma função que o descriptor não
carrega, uma função de origem sem bytes e nomes duplicados são recusados um a um, com o grafo
e o nó nomeados na linha de recusa e no erro devolvido ao chamador.

### Onde a composição completa trava, com evidência de código

A trava é a ABI de stitching das funções visíveis, e ela está provada no código deste
repositório, não presumida. A bridge atual, em `core/tools/metal/bridge/NativeMetalObjects.h`,
só faz biblioteca de um blob de bytes de metallib ou de AIR e função de um nome dentro dessa
biblioteca; não há entrada para biblioteca costurada nem para grafo. A implementação dela, em
`NativeMetalObjects.rs`, confirma o mesmo limite, porque a biblioteca nasce de
`Library::from_air` ou de `new_library_with_data` sobre a fatia AIR64 de um metallib, e o
metal2vulkan linka uma função já costurada, mas não compõe o grafo. Compor um nó aninhado
exige chamar uma função visível de dentro de outra pela ABI que os metadados dela descrevem,
o `air.stitching_info` com `load_argument`, `copy_from_buffer`, `store_return_value` e
`destroy` e o tamanho e o alinhamento de cada argumento, como o `core/docs/air.md` registra
para os kernels costuráveis do CoreImage; nem a bridge nem o runtime implementam essa ABI, e
o invólucro de teste do frontend AIR é convenção inventada para medir os corpos, não essa ABI.
A dobra do grafo em NIR desenhada no [METAL-GATE3.md](METAL-GATE3.md) é peça da bridge nativa
do Gate 4, que esta fatia não implementa, e sintetizar bitcode AIR na bridge continua a
alternativa frágil descartada no desenho. Portanto, se o grafo real do CoreImage for a forma
hipotetizada nos documentos, um `ciKernelMain` com escrita envolvendo leitura aninhada, ele
será recusado nomeando o nó aninhado exato, e isso é mecanismo pronto com trava nomeada, não
stitching pronto. Se o grafo real, ou o do SpriteKit, for da forma de um nó só com entradas em
ordem, ele já compõe nesta fatia e a sessão só precisa provar a aceitação e os pixels.

O que a sessão precisa capturar é o bloco inteiro do pedido, pelos dois caminhos da Fatia 1:
na captura serial, as linhas `native-metal: libraryData`, `native-metal: bitcodeData` e
`native-metal: stitch`, com a linha `stitched library asked` abrindo e a linha
`stitched library composed` ou `stitched library refused` fechando, e no journal
`pipelines.log`, as mesmas linhas com os prefixos `CENSUS t=` e `STITCH t=`. Do bloco importam
as funções do descriptor com nome, tipo e bytes carregados, cada grafo com nome, nós,
argumentos e dependências de controle, os atributos, as `options` e os binary archives, e
também o que acontece depois: se a biblioteca composta é aceita, se a função do grafo é
pedida e feita, se o pipeline nasce e se os pixels do CoreImage e do SpriteKit conferem
contra o caminho GL. Com o grafo capturado em mãos, o passo seguinte depende da forma dele:
forma de um nó só já está composta e o trabalho passa a ser prova de pixels e de ritmo; forma
aninhada pede a ABI de stitching implementada onde o desenho a pôs, na dobra do grafo do
frontend AIR da bridge nativa, usando os nomes, tipos e bytes capturados para localizar os
módulos e o `air.stitching_info` de cada função, e nenhuma dessas duas conclusões pode ser
tirada antes da captura.

### Testes sintéticos e compilação provada no computador

Os testes são sintéticos e rotulados assim, em `core/tools/metal/stitch-graph-test.cpp`, sobre
a decisão compartilhada, sem inventar grafo real. Eles provam, no computador, que funções sem
grafos compõem sob os próprios nomes, que um grafo de um nó com entradas em ordem compõe sob
o nome do grafo, que vários grafos sobre funções de várias bibliotecas compõem numa biblioteca
só, incluindo grafo sem argumentos, e que cada forma fora do subconjunto é recusada pelo nome:
o nó aninhado da forma hipotetizada do `ciKernelMain`, entradas permutadas e repetidas,
entrada não usada, dependências de controle, atributos, `options`, binary archives, nó
desconhecido, função ausente do descriptor, função sem bytes, nome duplicado e descriptor
vazio. O que o teste sintético prova é a decisão de composição sobre essas formas; ele não
prova qual é o grafo real do CoreImage ou do SpriteKit, não prova aceitação pelo chamador e
não prova pixels. O `core/tools/metal/frontend-conformance-check.py` foi estendido para exigir
a composição e a recusa exata nas duas cópias, sem a recusa genérica, e para compilar e rodar
os grafos sintéticos; ele aprovou neste computador e no desktop.

A compilação foi provada no desktop, pelo SSH já autorizado, no clone da branch
`investigacao/metal-nativo` já com esta fatia, com o theos, clang 11.1.0, SDK iPhoneOS 16.5 e
alvo `arm64-apple-ios16.0`, ligando contra a `libmetal2vulkan.dylib` das peças do Gate 1, em
pasta nova e sem gerar imagem final. As duas cópias compilaram como bundle Mach-O arm64, cada
uma com 336 avisos, o mesmo número da Fatia 1, e nenhum erro. Os binários compilados ficam no
desktop, fora do git, com SHA-256 `40e85884ef33c991c922014846da89181bec0b42e9d152d3530f9fd4c7baaf04` e `7a0f184653e54c33b5d744e5b7610db92ee306530c9e5332cbba08307a4e336f` e tamanhos
`894.400` e `890.376` bytes, respectivamente para a cópia `metal-wip` e para a cópia `core`.
Isto prova que compila; não prova nada no aparelho. O commit desta fatia é `f858754`, com a
decisão compartilhada, o teste sintético, a conformidade estendida e as duas cópias do
frontend, empurrado em `investigacao/metal-nativo`, sem PR.

## Fatia 3 (off-line): MPS realmente executável e pipeline válido do SceneKit

A Fatia 3 é só off-line, sem aparelho, sem a bridge nativa do Gate 4, sem PR e sem merge. Ela
não declara o MPS executado nem o SceneKit desenhando, porque isso é prova da sessão. O que ela
entrega é o mecanismo para os testes marcados executarem nesta imagem, as correções de query que
a evidência sustenta sem inventar capacidade, e a instrumentação decisiva que nomeia, na sessão,
a query anterior a um novo crash do MPS e a hipótese vencedora do pipeline `nil` do SceneKit.

### Onde os marcadores persistem e o mecanismo de execução

Os marcadores do System Check persistem no arquivo de log da aba dentro do container do
aplicativo, em `/var/mobile/Containers/Data/Application/<UUID>/Documents/`, como a linha
`gpucheck: log ..., 84 tests, N marked from earlier launches` e a linha `resume: the last launch
died in ...` do log da `glmetal9` provam para a aba GPU, e o `/var` é persistente na partição
`userdata`, portanto não vem do ramdisk e a imagem não o controla. O que a imagem controla é o
ramdisk, com os jobs de boot e o `etc/inject.conf`, e há precedente medido: a imagem `glmetal3`
levava um job de teste que apagava o `gpucheck.log` no boot e a execução seguinte partiu de zero
marcadores. O mecanismo desta frente é, portanto, duplo e nomeado para a fila da sessão. O
primeiro é o job de boot do ramdisk da próxima imagem, no mesmo desenho do job anterior,
apagando os arquivos de log das duas abas no container do System Check antes da primeira
abertura, para todos os testes, incluindo os quatro marcadores antigos e os quatro do MPS,
executarem nesta imagem sem marcador antigo contando como resultado; o nome exato do arquivo da
aba Metal se confirma na primeira linha de execução da sessão, porque o log filtrado da
`glmetal9` só prova o nome do arquivo da aba GPU, e o job apaga só esses dois arquivos de log de
teste, nada mais do container. O segundo é a instrução de sessão provada na `fix7`: depois do
`done`, na mesma abertura e sem sair do aplicativo, o **Run again** limpa os marcadores e
reexecuta a aba inteira, que foi como o `metal.event` marcado passou e a reexecução parou em
seguida no `metal.mps`. Se um teste derrubar o aplicativo, a progressão dos marcadores isola o
seguinte por abertura: reabrir, rodar até o `done` com o teste que caiu marcado e pulado, e
**Run again** na mesma abertura executa o próximo marcado, um crash por abertura, cada um com o
log de queries imediatamente anterior. Não há mecanismo conhecido de executar um teste isolado
fora da aba, e esta fatia não inventa um; o isolamento do MPS é essa progressão, na ordem da
aba, `metal.mps` antes de `mps.blur`, `mps.scale` e `mps.probe`, com `mps.histogram` e
`mps.convolution` já passando na base.

### Queries do device: resposta honesta e primeira pergunta nomeada

Nas imagens anteriores o MPS recebia zeros da classe base nas queries sem resposta do runtime, e
a janela da `glmetal9` só mostrou a escada `supportsFamily:` 1008, 1006 e 1005 respondendo
zero, o alinhamento linear 16 e `supportsTextureWriteRoundingMode:` respondendo um, sem nomear
qual query o helper comum de seleção por capacidade consumiu antes do `MPSCore+0x41b9c`. As duas
cópias do frontend passam a logar a primeira pergunta de cada query do device, com o chamador em
imagem e offset, na captura serial e no journal `pipelines.log` com o prefixo `CENSUS t=`, e as
queries com argumento, como `supportsFamily:`, ganham o chamador na linha que já existia. As
seis queries sem resposta do runtime deixam de ficar sem método instalado, respondendo em
silêncio zero ou `NO` pela classe base ou sendo puladas por um chamador que testa
`respondsToSelector:`, e passam a ser respondidas pelo nome, sem inventar família Apple4,
`gpuCoreCount` ou capacidade: `maxComputeThreadgroupMemory` responde o
`maxThreadgroupMemoryLength` do próprio runtime, que é a mesma quantidade sob o nome privado, e
deixa de ser o zero que um helper de seleção pode usar como divisor ou tamanho de tabela;
`maxVertexAmplificationCount` responde um, que é ausência de amplificação e não capacidade nova;
`isLargeMRTSupported`, `supportsComputeCompressedTextureWrite` e `supportsConditionalLoadStore`
respondem `NO`, não oferecidos; e `gpuCoreCount` continua zero, como a classe base respondia,
até um log de sessão mostrar um chamador dependendo dele. Se o MPS cair de novo, a última linha
de primeira pergunta antes do crash, com o chamador dentro do MPSCore, nomeia a query exata, e
se nenhuma pergunta nova aparecer entre a escada de famílias e o crash, a evidência aponta para
tabela interna do MPS ou para query pulada por guarda, e não para uma resposta nossa. A hipótese
do helper recebendo zeros continua consistente e não provada; a correção do
`maxComputeThreadgroupMemory` é a única mudança de valor sustentada por evidência, e o resto é
observabilidade.

### SceneKit: onde o `nil` trava e a instrumentação que decide

A evidência de código separa o que já se sabe do que falta. A criação de pipeline de render com
sucesso só ia ao journal, a recusa ia à captura serial, e o log da `glmetal9` não traz recusa
nenhuma na janela do `scenekit.default`, só os chamadores do `nil`, todos do próprio SceneKit,
portanto da captura serial sozinha não se separava nunca pediu, pediu e foi recusado, pediu e
foi feito mas descartado, ou pediu de forma assíncrona e a completion caiu fora da janela de um
segundo. As duas cópias passam a censurar cada pedido distinto de criação de pipeline, de render
e de compute, com label, funções, amostras, formatos e resultado, feito ou recusado com o
motivo, e o chamador, na captura serial e no journal, com teto de linhas por processo para não
inundar o log. As formas assíncronas são cronometradas do pedido à entrega da completion, uma
linha por tipo, label e resultado, com o chamador que pediu, para a hipótese assíncrona ter
tempo medido contra a janela do teste; na cópia `metal-wip`, que é a que rodou, a compilação
assíncrona passa pela fila serial única do frontend, atrás de qualquer compilação do CoreImage
ou do SpriteKit enfileirada antes, e na cópia `core` ela é inline no chamador, divergência
registrada e não unificada nesta fatia. As variantes que a classe base respondia sem o frontend
ver o pedido, pipeline de tile, pipeline de mesh e biblioteca dinâmica, passam a ser recusadas
pelo nome com o chamador, com o mesmo `nil` de antes, agora atribuível. Cada pipeline `nil`
entregue ao encoder é jornalado com o tempo desde a abertura do device, com teto, e a primeira
entrega de pipeline válido depois de `nil` gera uma linha de recuperação com a contagem e o
tempo, para a sessão alinhar os desenhos `nil`, os pedidos de criação e as completions na mesma
linha do tempo do journal. O journal continua sendo o `pipelines.log` do diretório de cache do
processo, a pasta `m2v` do cache do usuário que a linha de abertura do plug-in imprime como
`shaders cached in`, e a fila da sessão deve recolhê-lo junto da captura serial, porque na
sessão do Gate 2 ele não foi recuperado. Com isso, a sessão decide sem chute de família: nenhum
pedido de criação e nenhuma pergunta de família do SceneKit é gate antes do pedido; pedido de
tile, mesh ou biblioteca dinâmica nomeia a variante herdada; recusa nomeia a causa nossa,
incluindo archive estrangeiro; completion depois da janela, com recuperação em seguida, é a
hipótese assíncrona; e pipeline feito sem recuperação é descarte pelo chamador, que pede
investigação do objeto entregue e não de família. Nenhuma família nova é afirmada nesta fatia, e
o SceneKit desenhando continua por provar no aparelho.

### Bloqueantes da Fatia 1: destino off-line

O defeito de pixels sRGB/MSAA do `metal.msaa.memory`, com centenas de milhares de pixels
errados no passe sRGB, e o `metal.ui.text` intermitente, que passou e falhou no mesmo log com
pixels sRGB errados no atlas, têm uma causa provável comum nomeada no código e nenhuma correção
provável dentro do escopo desta fatia. A tradução do descriptor de pipeline de render para a
bridge não carrega campos que o descriptor do Metal tem: alpha-to-coverage e alpha-to-one,
funções ligadas de vértice e fragmento, contagem de amplificação, suporte a indirect command
buffers, validação de shader e tessellation, e o descriptor de passe não carrega tile,
imageblock nem memória de threadgroup, portanto um pipeline feito sem esse estado pode desenhar
pixels errados exatamente nos passes MSAA e sRGB, e a intermitência é compatível com o estado
presente só em algumas execuções ou ordens de criação. Corrigir exige alargar a ABI da bridge, o
que está fora dos limites desta fatia, então o frontend passa a nomear, uma vez por combinação,
cada campo fora do padrão que ele descarta, com o chamador, na captura serial e no journal, e as
store actions postas no encoder e as posições de amostra programáveis, que antes morreriam em
seletor não reconhecido, são recusadas pelo nome no command buffer com o chamador. A evidência
que a sessão precisa capturar é a linha de campos descartados na janela do `metal.msaa.memory`
e do `metal.ui.text`, junto do resultado de cada um: campo nomeado no passe que erra fecha a
causa provável e pede a ABI alargada na fatia seguinte; nenhum campo nomeado com o erro presente
aponta para a bridge e o backend, e o defeito continua bloqueante até ser separado. Os quatro
marcadores antigos, `metal.compute.skinning`, `metal.consts.many`, `metal.engine.screen` e
`metal.gputime`, têm o mesmo mecanismo de execução do MPS acima, job de boot apagando os logs
das abas ou **Run again** na mesma abertura depois do `done`, e nenhum deles é dado como
passado sem executar nesta imagem. Nenhum teste K40-only foi perseguido nesta fatia.

### Testes no computador e compilação provada

O `core/tools/metal/frontend-conformance-check.py` foi estendido para exigir, nas duas cópias, o
censo de primeira pergunta com chamador, as respostas nomeadas das seis queries sem a tabela
silenciosa anterior, o censo de criação de pipeline e das formas assíncronas, as recusas de
tile, mesh e biblioteca dinâmica, o journal do `nil` com recuperação e o censo de campos
descartados com as recusas do encoder. Rodado neste computador e também no desktop, ele aprovou
todas as verificações nas duas cópias, incluindo os grafos sintéticos de stitching. A compilação
foi provada no desktop, pelo SSH já autorizado, no clone da branch `investigacao/metal-nativo`
já com esta fatia, com o theos, clang 11.1.0, SDK iPhoneOS 16.5 e alvo `arm64-apple-ios16.0`,
ligando contra a `libmetal2vulkan.dylib` das peças do Gate 1, em pasta nova e sem gerar imagem
final. As duas cópias compilaram como bundle Mach-O arm64, cada uma com 333 avisos, três a menos
que nas Fatias 1 e 2 porque métodos de protocolo antes ausentes passaram a existir, e nenhum
erro. Os binários compilados ficam no desktop, fora do git, com SHA-256
`d5de6afb8b097861431262efb56b806d8319778a2f56a36d0c372c544985cb00` e
`ce4b50658270b84d3d0947001cda268f207fd0f68b4fa72172b1daf96143fc23` e tamanhos `916.152` e
`895.456` bytes, respectivamente para a cópia `metal-wip` e para a cópia `core`. Isto prova que
compila; não prova nada no aparelho. O commit de código desta fatia é `bf20a9b`, empurrado em
`investigacao/metal-nativo`, sem PR.

## Fatia 4 (off-line, final): imagem pronta e fila da sessão única

A Fatia 4 é só off-line, sem aparelho, sem a bridge nativa do Gate 4, sem PR e sem merge. Ela
fecha o fechamento pré-Gate 4 no computador: a imagem nova está gerada e conferida, a fila
completa da sessão única está elencada abaixo, na ordem, e o critério pré-Gate 4 está conferido
item a item com o que só a sessão prova. A sessão em si não rodou nesta fatia e só roda quando o
mantenedor disser que o aparelho está livre.

### Imagem `glmetal10`, gerada no desktop pela receita comparável

A imagem foi gerada no desktop, pelo SSH já autorizado, em pasta nova e arquivo novo, sem
sobrescrever nada e sem tocar o aparelho, pela mesma receita comparável da `glmetal9`: peças da
pasta do Gate 1 no desktop, ramdisk novo a partir da extração do `glmetal-root8.apfs`, plug-in
compilado da branch atual, `mkimage.sh` com o boot de fábrica local, o kernel fix7, `-s 1800` e
os argumentos da `glmetal8`, com o arquivo de argumentos locais fora do git, com permissão
restrita e sem conteúdo reproduzido aqui. Nenhuma peça faltou no desktop, portanto nada foi
copiado de outra máquina nesta fatia. O clone da branch no desktop foi atualizado para o commit desta
fatia, limpo, e o teste de conformidade aprovou lá e neste computador antes da compilação.

O plug-in compilou com o theos, clang 11.1.0, SDK iPhoneOS 16.5 e alvo `arm64-apple-ios16.0`,
ligando contra a `libmetal2vulkan.dylib` das peças do Gate 1, nas duas cópias, cada uma com 333
avisos, o mesmo número da Fatia 3, e nenhum erro. Os hashes são idênticos aos da Fatia 3, porque
o código do frontend não mudou desde lá: a cópia `metal-wip`, que é a que entra na imagem, tem
916.152 bytes e SHA-256
`d5de6afb8b097861431262efb56b806d8319778a2f56a36d0c372c544985cb00`, e a cópia `core` tem 895.456
bytes e SHA-256 `ce4b50658270b84d3d0947001cda268f207fd0f68b4fa72172b1daf96143fc23`, ambas Mach-O
arm64 bundle, fora do git.

O job de boot que apaga os logs das duas abas entrou no ramdisk no desenho nomeado na Fatia 3,
com fonte e plist versionados em `core/tools/metal/clean_checklogs.c` e
`core/tools/metal/com.hakios.cleanchecklogs.plist`, e o teste de conformidade passou a exigir que
ele apague só esses dois arquivos de log e nada além deles. O binário compilado para arm64 tem
66.328 bytes e SHA-256 `b7af0d99153f7e2ac105bcd23b5b00326f66cf7e5caf34df08745c5790a10884`, e o
plist tem SHA-256 `b54bb5c9b7583159b628f86d6deb4d4f7d1e58ba329b13bee9f13d8189950587`. O job roda
no carregamento, como o `clean_gpucheck` anterior, que continua no ramdisk sem alteração, e
imprime no console cada arquivo que remover, fechando com a contagem. Ele apaga `gpucheck.log`,
nome provado pela linha que o próprio aplicativo imprime, e `metalcheck.log`, nome simétrico da
aba Metal que ainda não está provado off-line, porque a primeira linha da aba Metal imprime a
execução e o teste marcado, mas não o caminho do log; os dois são apagados no `Documents` de
cada container de aplicativo e em `/private/var/mobile/Documents`, exatamente os lugares do job
anterior, e nenhum outro arquivo é tocado. Se o nome da aba Metal estiver errado, a primeira
abertura da sessão mostra marcador antigo, a fila registra isso como resultado do job e segue
pelo mecanismo do **Run again** na mesma abertura depois do `done`, sem reiniciar o aparelho só
por isso.

O manifesto de diferença do ramdisk contra o `glmetal-root8.apfs` nomeia cada arquivo trocado ou
acrescentado, e são exatamente três: `lib/HakiosMetal.bundle/HakiosMetal` trocado, de
`c295110c01bd23f8a254ecb2e6008ce6b60317f4f52321c0c495a9a612f57568`, o plug-in da `glmetal8`, para
`d5de6afb8b097861431262efb56b806d8319778a2f56a36d0c372c544985cb00`, o plug-in desta branch;
`bin/clean_checklogs` acrescentado, com o hash acima; e
`LaunchDaemons/com.hakios.cleanchecklogs.plist` acrescentado, com o hash acima. A árvore passa
de 502 para 504 arquivos, e a reextração do ramdisk remontado devolve manifesto idêntico ao da
árvore montada, com os três arquivos conferidos pelos mesmos hashes. O ramdisk novo,
`glmetal-root10.apfs`, tem 22.843.392 bytes e SHA-256
`24942f9ff2455486a9d061cea1cc7eb785d3dec153a11e3bc3d6b765d9c9ae29`, contra 22.740.992 bytes e
`21484c520a4c166185d75f1310b7ee3d4cbba6fc7be46824cd3e78285bd6d7e3` do `glmetal-root8.apfs`. O
kernel continua o fix7, com SHA-256
`ccba01ada413f0abe8ed6d410da928bb4ea146bd1cbed6695ab0f9c45419374e`.

A imagem `xnu-troika-glmetal10.img` tem 51.812.352 bytes e SHA-256
`508750530116d93aa597b72ac943d2aec18fab9276bad5f1ce2c37fff3de54d6`. O `restart_to=fastboot` foi
confirmado na linha de boot-args da montagem e dentro da própria imagem. Ela fica guardada no
desktop, na pasta nova desta fatia, fora do git, pronta para o `fastboot boot` pela RAM da sessão
única. Nada dela foi visto no aparelho ainda: o que está provado é compilação, o manifesto de
três arquivos do ramdisk, a reextração idêntica e a montagem da imagem.

### Fila completa da sessão única, na ordem

Um teste por vez, na ordem abaixo, parando na primeira falha de cada frente e registrando o hash
da imagem e o log de cada passo. Só `fastboot boot` pela RAM, nunca flash, nunca escrever
partição e nunca iniciar o Android. A imagem retorna ao fastboot sozinha pelo `-s 1800`, portanto
a sessão inteira cabe em trinta minutos de aparelho ligado e a captura serial começa antes do
boot e só termina depois do retorno. Em cada passo, o objetivo, a evidência esperada e o critério
de parar estão nomeados, e nenhuma frente nova começa com a anterior em falha sem registro.

1. **Pré-voo de hash, slot e `restart_to`.** Objetivo: imagem certa, slot certo e retorno
   garantido. Evidência: SHA-256 e tamanho da imagem conferidos contra os registrados acima na
   máquina que vai dar o boot, com cópia em arquivo novo e hash idêntico dos dois lados se ela
   sair do desktop; `fastboot getvar current-slot` igual a `b`; `restart_to=fastboot` confirmado
   dentro da imagem que vai subir. Parar se qualquer hash diferir, se o slot não for `b` ou se o
   `restart_to` não aparecer, sem dar boot.
2. **Boot e temperatura inicial.** Objetivo: `metal=2` estável com o frontend novo e os dois
   logs apagados antes da primeira abertura. Evidência: tela inicial desenhada, 0
   `hakios-guard`, 0 `MESA: error: mmap`, temperatura inicial de GPU e CPU no log, e as linhas
   `clean_checklogs: removed` com a contagem final no console, nomeando os arquivos apagados.
   Parar na primeira queda em ciclo ou panic que não seja o retorno programado, guardando o log
   inteiro; se nenhuma linha do job aparecer, registrar e seguir, porque a conferência dos
   marcadores no passo seguinte decide se ele funcionou.
3. **`metal.perf` a frio e a quente, com clock e temperatura durante a medição.** Objetivo:
   medida comparável, que a base da `glmetal9` não isolou. Evidência a frio: a primeira abertura
   da aba Metal parte de zero marcadores, o que também prova o job do passo anterior, ou a linha
   de execução nomeia o marcador que sobreviveu, o que prova o nome do log errado e manda a
   frente para o mecanismo do **Run again**; as linhas `metal.perf.control`, `metal.perf.arrays`
   e `metal.perf.toon` com as linhas de clock e temperatura do DVFS imediatamente antes, durante
   e depois do trecho do `perf` na captura serial, e a temperatura de abertura registrada.
   Evidência a quente: repetições da aba pelo **Run again** na mesma abertura até a temperatura
   entrar na faixa quente da base da `glmetal8`, de 69 a 71 °C, ou até três repetições, com as
   mesmas linhas de clock e temperatura durante a medição em cada repetição e o rótulo honesto da
   temperatura alcançada, sem chamar de quente o que não chegou lá. Parar a frente se o aplicativo
   cair antes do `perf` duas aberturas seguidas fora dos quatro testes de MPS conhecidos, se
   nenhuma linha de clock acompanhar o trecho do `perf`, caso em que o número não vale como
   medida e não é repetido até valer, ou se a temperatura se aproximar do teto do kernel. Os
   limiares de tempo do K40 continuam fora do critério e o NaN do `metal.perf.arrays` continua
   defeito de correção conhecido, registrado com os pixels errados.
4. **CoreImage e SpriteKit, com grafo, biblioteca composta ou recusa nomeada e pixels.**
   Objetivo: o CoreImage e o SpriteKit funcionando com `libraryData` respondido e stitching de
   verdade. Evidência: o bloco inteiro do pedido de biblioteca costurada na captura serial, com
   as linhas `native-metal: libraryData`, `native-metal: bitcodeData` e `native-metal: stitch`,
   a linha `stitched library asked` abrindo e `stitched library composed`, com cada nome composto
   e a função de origem, ou `stitched library refused`, com o motivo exato e o nó nomeado,
   fechando; o mesmo bloco no journal `pipelines.log` com os prefixos `CENSUS t=` e `STITCH t=`,
   recolhido junto da captura serial; e os resultados de `coreimage.software`, `coreimage.default`,
   `spritekit.texture` e `spritekit.view` com pixels conferidos contra o caminho GL e o ritmo de
   updates registrado. Parar a frente no primeiro crash novo, com o chamador da linha de censo
   nomeado; recusa nomeando o nó aninhado é a trava da ABI já conhecida, fecha a frente como
   mecanismo pronto sem stitching pronto e não é contornada na mesma sessão.
5. **SceneKit desenhando, com censo de pipelines e recuperação do `pipelines.log`.** Objetivo:
   pipeline válido e pixels, não só updates. Evidência: `metal.scenekit` com o meio magenta e
   `scenekit.default` sem `foreign render pipeline: nil`, o censo de pedidos de criação de
   pipeline com label, funções, formatos, resultado e chamador, as completions assíncronas
   cronometradas, as recusas nomeadas de tile, mesh e biblioteca dinâmica se aparecerem, e o
   journal `pipelines.log` recuperado do diretório de cache do processo, a pasta `m2v` que a
   linha de abertura do plug-in imprime como `shaders cached in`, alinhado com a captura serial
   pela mesma linha do tempo. Parar a frente se o `nil` persistir, com a hipótese vencedora
   nomeada pelo censo entre nunca pediu, pediu e foi recusado, pediu e foi feito mas descartado,
   completion fora da janela ou variante herdada; não mexer em família nem em perfil na mesma
   sessão.
6. **MPS isolado pelo mecanismo e na aba, com progressão de marcadores.** Objetivo: os quatro
   testes de MPS, `metal.mps`, `mps.blur`, `mps.scale` e `mps.probe`, realmente executados nesta
   imagem, isolados pela progressão e depois na aba inteira. Evidência: cada um executando sem
   marcador antigo, com resultado próprio, junto de `mps.histogram` e `mps.convolution` que já
   passavam na base; se um cair, a última linha de primeira pergunta de query do device antes do
   crash, com o chamador dentro do MPSCore, nomeia a query exata, e a progressão segue um crash
   por abertura: reabrir, rodar até o `done` com o que caiu marcado e pulado, e **Run again** na
   mesma abertura executa o próximo marcado, na ordem da aba. Parar a frente no primeiro crash
   novo fora dos quatro conhecidos, ou quando os quatro tiverem executado ou caído cada um com o
   log de queries imediatamente anterior; repetir o mesmo crash não acrescenta e não é feito.
7. **Aba Metal até o `done`, contra 98/23/8/8, com MPS executado e classificação conferida.**
   Objetivo: fechar a aba contra a base medida, com o critério conferido no resultado.
   Evidência: a linha `done` com PASS, FAIL, CRASHED e SKIP dos 137 testes, sem nenhum CRASHED
   de marcador antigo, com os quatro testes de MPS executados nesta imagem e os quatro marcadores
   antigos, `metal.compute.skinning`, `metal.consts.many`, `metal.engine.screen` e
   `metal.gputime`, também executados e com resultado próprio; cada FAIL restante conferido
   contra a classificação da Fatia 1, incluindo as bloqueantes nomeadas, o defeito de pixels
   sRGB/MSAA do `metal.msaa.memory` com a linha de campos de descriptor descartados na janela
   dele, o `metal.ui.text` intermitente com a mesma linha na janela dele, e qualquer FAIL fora da
   classificação registrado como bloqueante novo. Parar a frente se a aba não fechar `done`, se
   houver crash novo ou se aparecer falha fora da classificação, registrando o ponto exato antes
   de qualquer outra rodada.
8. **Aba GPU contra 67/4/3/10.** Objetivo: fechar a aba GPU contra a base, com CoreImage,
   SpriteKit e SceneKit já julgados nas frentes anteriores. Evidência: a linha `done` dos 84
   testes contra 67 PASS, 4 FAIL, 3 CRASHED e 10 SKIP da `glmetal9`, com `coreimage.software`,
   `coreimage.default` e `spritekit.texture` sem o crash de `libraryData`, `spritekit.view` e
   `scenekit.default` com ritmo e pixels, e os SKIP de extensões de OpenGL ES e os FAIL do caminho
   GL conferidos contra a classificação de conhecidos fora do Metal. Parar a frente no primeiro
   crash novo ou em regressão de PASS da base sem causa nomeada, com a progressão de marcadores
   do passo 6 valendo também aqui se o aplicativo cair.
9. **Retorno ao fastboot, logs filtrados e estado final conferido.** Objetivo: voltar sem
   escrever nada e deixar a sessão auditável. Evidência: retorno ao fastboot pelo mecanismo da
   imagem ou pelo mantenedor, sem panic de outra origem, slot `b` conferido de novo, captura
   serial inteira e journal `pipelines.log` salvos, log filtrado sem identificadores, sem
   segredos e sem material da Apple ou do fabricante, com SHA-256 do log filtrado e da imagem
   registrados, e os números das duas abas contra a base em tabela. Parar e registrar se o
   retorno não for limpo, sem tentar flash, sem escrever partição e sem iniciar o Android em
   nenhum ponto da sessão.

### Critério pré-Gate 4, item a item, e o que falta provar na sessão

- **Aba Metal fecha `done` com os testes de MPS realmente executados nesta imagem, sem crash
  novo.** No computador está provado o mecanismo: o job de boot apaga os logs das duas abas, com
  o nome da aba GPU provado e o da aba Metal simétrico e a confirmar, e o **Run again** na mesma
  abertura depois do `done` executa os marcados, com a progressão isolando um crash por abertura;
  as queries do device logam a primeira pergunta com o chamador e as seis sem resposta do runtime
  são respondidas pelo nome sem inventar capacidade. Falta provar na sessão: os quatro testes de
  MPS executando nesta imagem, o `done` sem marcador antigo e sem crash novo, e, se um cair, a
  query nomeada pela última linha de censo antes do crash.
- **CoreImage e SpriteKit funcionam, com `libraryData` respondido e stitching de verdade.** No
  computador está provado que o `libraryData` responde os bytes reais guardados nos sete sítios
  de criação, com recusa nomeada quando não há bytes, que o grafo inteiro é logado na captura
  serial e no journal, e que o stitching compõe todo grafo de um nó só com entradas em ordem e
  todo descriptor sem grafos, recusando cada forma fora disso pelo motivo exato, com a trava da
  forma aninhada nomeada na ABI de stitching que a bridge não implementa. Falta provar na sessão:
  o chamador aceitando o `NSData`, qual é o grafo real do CoreImage e do SpriteKit, se ele compõe
  ou trava nomeando o nó, e os pixels e o ritmo dos dois.
- **SceneKit desenha com pipeline válido.** No computador está provado o censo de cada pedido
  distinto de pipeline e de cada forma assíncrona, com chamador, resultado e tempo, as recusas
  nomeadas de tile, mesh e biblioteca dinâmica, e o journal do `nil` com tempo e recuperação.
  Falta provar na sessão: o SceneKit desenhando com pipeline válido e o meio magenta no snapshot,
  ou a hipótese vencedora nomeada pelo censo e pelo `pipelines.log` recuperado.
- **Falhas restantes todas classificadas K40-only ou recurso conhecido que o nativo
  reimplementa, e falha fora disso bloqueia.** No computador está provada a classificação de
  todos os FAIL, CRASHED e SKIP da base, com as bloqueantes nomeadas fora dela: o defeito de
  pixels sRGB/MSAA, o `metal.ui.text` intermitente e os quatro marcadores antigos, com os campos
  de descriptor descartados nomeados para a sessão ligar ou desligar a causa provável. Falta
  provar na sessão: a classificação conferida no resultado novo, os quatro marcadores antigos
  executados, as linhas de campos descartados nas janelas do `metal.msaa.memory` e do
  `metal.ui.text`, e nenhuma falha fora da classificação.

## Provado, só compila, não sabido

- **Visto no aparelho:** nada novo nas Fatias 1 a 4; a base continua sendo a sessão da
  `glmetal9` registrada no [METAL-GATE2.md](METAL-GATE2.md), e a imagem `glmetal10` ainda não
  subiu no aparelho.
- **Provado no computador:** os marcadores persistem no log da aba no container do aplicativo,
  no `/var` persistente que a imagem não controla, e o mecanismo de execução é o job de boot do
  ramdisk apagando os logs das duas abas, com precedente medido, mais o **Run again** na mesma
  abertura depois do `done`, provado na `fix7`, com a progressão de marcadores isolando um crash
  por abertura. O `libraryData` responde os bytes reais guardados nos sete sítios
  de criação, com recusa nomeada quando não há bytes, o log do grafo cobre descriptor, archives,
  funções, grafos, atributos, nós, argumentos e dependências com linha de fim, e o teste de
  conformidade estendido aprova as duas cópias neste computador e no desktop. A classificação
  acima cobre todos os FAIL, CRASHED e SKIP da base, com as bloqueantes nomeadas. O stitching
  compõe, pela decisão compartilhada e testada com grafos sintéticos rotulados assim, todo
  grafo de um nó só com entradas em ordem e todo descriptor sem grafos, refazendo a função dos
  bytes da origem sob o nome do grafo, e recusa cada forma fora disso pelo motivo exato, com a
  trava da forma aninhada nomeada na ABI de stitching que a bridge não implementa. Cada query do
  device loga a primeira pergunta com o chamador, as seis sem resposta do runtime são respondidas
  pelo nome sem inventar capacidade, cada pedido distinto de pipeline e cada forma assíncrona
  são censurados com chamador, resultado e tempo, tile, mesh e biblioteca dinâmica são recusados
  pelo nome, o `nil` é jornalado com tempo e recuperação, e os campos de descriptor descartados
  são nomeados quando fora do padrão, tudo conferido pelo teste de conformidade estendido nas
  duas cópias neste computador e no desktop. A imagem `glmetal10` está gerada no desktop pela
  receita comparável, com o ramdisk diferindo do `glmetal-root8.apfs` em exatamente três arquivos
  nomeados, o plug-in trocado e o job de boot com o plist acrescentados, a reextração idêntica,
  o `restart_to=fastboot` confirmado dentro da imagem e os hashes e tamanhos registrados na
  seção da Fatia 4, e a fila completa da sessão única está elencada na ordem, com objetivo,
  evidência esperada e critério de parar em cada passo.
- **Só compila:** as duas cópias do frontend e o job `clean_checklogs` compilam no desktop com o
  SDK 16.5, com os hashes e tamanhos registrados nas seções das Fatias 1 a 4, e a imagem final
  `glmetal10` está montada e conferida no computador; nada disso rodou no aparelho.
- **Não sabido:** se o nome `metalcheck.log` é o arquivo de log da aba Metal e o job de boot
  parte as duas abas de zero marcadores, se o chamador do `libraryData` aceita `NSData`, qual é o grafo real de
  stitching do CoreImage e do SpriteKit e se ele é da forma que já compõe ou da forma aninhada
  que trava na ABI nomeada, se a biblioteca composta é aceita pelo chamador com pixels, se o MPS
  executa nesta imagem sem crash novo e qual é a query anterior se ele cair, qual é a hipótese
  vencedora do pipeline `nil` do SceneKit e se ele desenha, se os campos descartados nomeados
  explicam o defeito sRGB/MSAA e o `metal.ui.text` intermitente, se os quatro marcadores antigos
  passam nesta imagem e qualquer número do caminho nativo. Tudo isso é prova da sessão única,
  quando o mantenedor liberar o aparelho.

## Sessão única no aparelho (2026-12-30, imagem `glmetal10`)

A sessão rodou na ordem da fila, só com `fastboot boot` pela RAM, slot `b`, sem flash, sem
escrever partição e sem iniciar o Android. O pré-voo conferiu a imagem no desktop e a cópia em
arquivo novo no MacBook com tamanho e SHA-256 idênticos dos dois lados, 51.812.352 bytes e
`508750530116d93aa597b72ac943d2aec18fab9276bad5f1ce2c37fff3de54d6`, com `restart_to=fastboot`
confirmado dentro da imagem e `current-slot` igual a `b`. O boot subiu estável, com zero
`hakios-guard` e zero `MESA: error: mmap`, e o job de boot imprimiu a remoção de
`gpucheck.log` e de `metalcheck.log` no container do System Check, fechando com três arquivos
removidos, o que prova o nome do log da aba Metal e que as duas abas partiram de zero
marcadores: a primeira abertura da aba Metal anunciou `run: 137 tests` sem marcador. O aparelho
começou quente da sessão anterior, com GPU a 72 °C no início do boot e teto de DVFS reduzido, e
esfriou para a faixa de 40 °C durante a sessão. O retorno ao fastboot foi pelo mecanismo da imagem, com o slot `b` conferido de novo ao fim e nenhuma partição escrita. O log filtrado é o
[2026-12-30-pregate4-glmetal10-usb.log](logs/2026-12-30-pregate4-glmetal10-usb.log), com SHA-256
`eee2ef06967d6bde5ca88794fcaaf3bfa2d9f79044d828f74bb4d3e669a207a7`; o log bruto ficou fora do
git. O journal `pipelines.log` não foi recuperado, porque a console USB não expõe leitura de
arquivo do container; as linhas de censo equivalentes estão na captura serial filtrada.

### Números das duas abas contra a base

| Aba | `glmetal9` (base) | `glmetal10` (sessão) |
|---|---|---|
| Metal, 137 testes | 98 PASS, 23 FAIL, 8 CRASHED, 8 SKIP | 101 PASS, 25 FAIL, 3 CRASHED, 8 SKIP, `done` em 72,4 s |
| GPU, 84 testes | 67 PASS, 4 FAIL, 3 CRASHED, 10 SKIP | 67 PASS, 4 FAIL, 3 CRASHED, 10 SKIP, `done` em 2,5 s |

Os 3 CRASHED da aba Metal são marcadores desta própria sessão, de testes que executaram e
caíram nela, `metal.mps`, `mps.scale` e `metal.gputime`, e não marcadores antigos. Os quatro
marcadores antigos executaram: `metal.consts.many` e `metal.compute.skinning` passaram,
`metal.engine.screen` passou numa abertura anterior da sessão e `metal.gputime` executou e
derrubou o aplicativo, virando marcador na abertura que fechou `done`. O `metal.ui.text` passou
na abertura que fechou `done`, sem deixar de ser intermitente entre aberturas. O
`metal.msaa.memory` continua falhando com 669.763 pixels errados no passe sRGB, e a única linha
de campos de descriptor descartados na sessão nomeia `maxTessellationFactor=16`, que não explica
o defeito; a causa provável dos campos descartados fica desligada para esse passe e o defeito
continua bloqueante, agora apontando para a bridge e o backend.

O `metal.perf.control` mediu 2,30 ms numa abertura com o aparelho ainda quente, passando o
limiar de 3 ms do K40, e 8,00 ms nas aberturas seguintes já frias, o mesmo valor da base a frio.
As linhas de DVFS com clock e temperatura não acompanharam o trecho do `perf` na captura, só
resumos esparsos anteriores, portanto o clock exato durante a medição continua não isolado e os
números ficam como medida com temperatura de CPU registrada na faixa de 40 a 48 °C, sem valor
comparável de fluidez além da repetição do par quente e frio.

### Critério, item a item, depois da sessão

- **Aba Metal `done` com MPS realmente executado, sem crash novo: não fechou.** A aba fechou
  `done` e os quatro testes de MPS executaram nesta imagem pela progressão de marcadores, mas
  `metal.mps` e `mps.scale` caíram em SIGABRT e `mps.blur` e `mps.probe` falharam com exceção
  nomeada, `-[NBTexture makeAliasable]: unrecognized selector`, enquanto `mps.histogram` e
  `mps.convolution` passaram. A última query antes da queda do `metal.mps` foi
  `supportsTextureWriteRoundingMode:(2) = 1` com chamador no MPSCore, depois da escada de
  famílias 1008, 1006 e 1005 respondendo zero e das primeiras perguntas nomeadas, incluindo
  `maxComputeThreadgroupMemory = 32768`. O próximo passo off-line é responder `makeAliasable` e
  a superfície que o MPS pede em seguida, sem inventar capacidade, e repetir a progressão.
- **CoreImage e SpriteKit funcionando, com `libraryData` e stitching de verdade: não fechou.**
  O `libraryData` foi aceito pelo chamador, respondendo os bytes reais da biblioteca do
  CoreImage, e a falha avançou para o seletor seguinte, `-[NBFunction bitCodeOffset]:
  unrecognized selector`, que derrubou `coreimage.software`, `coreimage.default` e
  `spritekit.texture`. Nenhum pedido de biblioteca costurada apareceu, porque a chamada morre
  antes de montar o descriptor, portanto o grafo real continua não observado e o stitching
  continua sem prova no aparelho, com `metal.spritekit` preto e `spritekit.view` em 12 updates.
  O próximo passo off-line é responder `bitCodeOffset` com o deslocamento real do módulo dentro
  dos bytes guardados, ou recusa nomeada sustentada, e repetir até o grafo aparecer.
- **SceneKit desenhando com pipeline válido: não fechou.** O censo mostra pipeline de render
  feito para o SceneKit e, na mesma janela, entregas de pipeline `nil` ao encoder com chamadores
  todos do próprio SceneKit; o snapshot continua branco e `scenekit.default` ficou em 23 updates.
  A hipótese de nunca pediu e a de recusa nossa estão desligadas para esse pedido; resta pipeline
  feito mas descartado ou variante herdada pedida por outro caminho. O próximo passo off-line é
  ligar o objeto entregue ao que o SceneKit espera, a partir do censo, sem chute de família.
- **Falhas restantes todas classificadas: não fechou.** As falhas da abertura que fechou `done`
  conferem com a classificação da Fatia 1, K40-only e conhecidos que o nativo reimplementa, com
  três exceções bloqueantes: o defeito sRGB/MSAA sem causa nomeada, com a hipótese dos campos
  descartados desligada nesta sessão; os crashes novos do MPS e do `metal.gputime` executados; e
  as exceções nomeadas `makeAliasable` e `bitCodeOffset`, que são superfície do frontend atual
  ainda não respondida. Nenhuma falha nova fora dessas apareceu.

Portanto o critério pré-Gate 4 não fechou nesta sessão e o Gate 4 continua fechado. O avanço
provado é de mecanismo e de nomeação: as abas partem de zero marcadores pelo job de boot, a
progressão executa cada marcado um por abertura, o `libraryData` é aceito e cada frente agora
trava num seletor ou objeto nomeado, `bitCodeOffset` no CoreImage e no SpriteKit, `makeAliasable`
e SIGABRT no MPS e pipeline feito mas não usado no SceneKit. As cinco decisões do Gate 3 seguem
aguardando validação, e nenhuma delas abre o Gate 4 sem este critério cumprido, documentado e
commitado.

## Provado, só compila, não sabido (depois da sessão)

- **Visto no aparelho:** a `glmetal10` subiu pela RAM com as duas abas partindo de zero
  marcadores, a aba Metal fechou `done` em 101/25/3/8 e a aba GPU em 67/4/3/10, os quatro testes
  de MPS e os quatro marcadores antigos executaram nesta imagem, o `libraryData` foi aceito e a
  falha do CoreImage e do SpriteKit avançou para `bitCodeOffset`, o MPS travou em `makeAliasable`
  e em SIGABRT com a última query nomeada, o SceneKit recebeu pipeline feito e mesmo assim
  entregou `nil` ao encoder com snapshot branco, e o defeito sRGB/MSAA persistiu sem campo
  descartado que o explique.
- **Só compila:** nada novo nesta sessão; o conjunto das Fatias 1 a 4 continua provado só no
  computador até onde a sessão o exercitou.
- **Não sabido:** o grafo real de stitching e se ele compõe, a superfície seguinte do MPS depois
  de `makeAliasable`, por que o SceneKit descarta o pipeline feito, a causa do defeito sRGB/MSAA,
  o clock exato durante o `metal.perf` e qualquer número do caminho nativo.

## Rodada off-line seguinte (a partir da sessão `glmetal10`)

Esta rodada é só off-line, sem aparelho, sem abrir o Gate 4, sem PR e sem merge. Ela parte do
resultado provado da sessão com a `glmetal10` acima, em que nenhum dos quatro itens do critério
fechou, e executa, na ordem, as frentes que a sessão nomeou: `bitCodeOffset` e a superfície
vizinha do stitching, `makeAliasable` e os SIGABRT do MPS, o pipeline do SceneKit, o defeito
sRGB/MSAA e o `metal.gputime`, o `metal.perf` com clock e temperatura durante a medição, e por
último a imagem nova com a fila da próxima sessão única. Em cada fatia se separa o que foi visto
no aparelho, o que só compila e o que não se sabe, e nada novo é visto no aparelho nesta rodada.

### Fatia 1 da rodada: `bitCodeOffset` derivado dos bytes e superfície vizinha

O `-[NBFunction bitCodeOffset]` passa a responder, nas duas cópias do frontend, o deslocamento
real do módulo da função dentro dos bytes que ela carrega, derivado dos próprios bytes e sem
inventar valor. A derivação mora num cabeçalho único e compartilhado,
`core/tools/metal/bridge/NBMetallibFunction.h`, escrito para esta fatia, sem código copiado e
sem material da Apple ou do fabricante, com a mesma leitura do contêiner MTLB que
`core/tools/metallib.py` e `core/userland/src/hakios_metallib.c` já fazem neste repositório:
cada entrada de função nomeia a função em `NAME`, o deslocamento do módulo desde o início da
seção de módulos no terceiro campo de `OFFT` e o tamanho do módulo em `MDSZ`, e o cabeçalho
nomeia onde a seção de módulos começa. Num metallib universal, a fatia AIR64 é a escolhida,
como o Metal e a bridge já fazem, e o deslocamento respondido é desde o início do blob inteiro
que o `libraryData` entrega, fatia incluída, de modo que o intervalo
`libraryData[bitCodeOffset .. bitCodeOffset+bitCodeLength]` é o módulo da função. Cada
deslocamento e tamanho é conferido contra o tamanho dos bytes antes de ser usado, porque os
bytes são o que um programa entregou ao device. Uma função que carrega o próprio módulo AIR,
embrulhada do compilador da Apple ou de AIR puro, responde deslocamento zero e o tamanho dos
bytes dela, que é o fato desses bytes. Um nome que o contêiner não carrega, um contêiner que
não se sustenta, um blob universal sem fatia AIR64 e uma função sem bytes são recusados pelo
nome no censo, com o motivo, e respondidos `NSUIntegerMax`, valor que nenhum deslocamento real
toma, em vez de um zero plausível apontando para o cabeçalho do contêiner. A função composta do
stitching carrega os bytes da função de origem sob o nome do grafo, portanto cada função passa
a guardar também o nome dela dentro dos bytes, nos quatro sítios de criação de função, para a
busca no contêiner usar o nome de origem e não o nome composto.

A superfície vizinha que o chamador pode pedir em seguida fica respondida honestamente ou
recusada pelo nome, para o grafo de stitching finalmente ficar observável em vez de a chamada
morrer no seletor seguinte. O `bitCodeLength` responde o tamanho do mesmo módulo, e
`bitcodeLength` responde o mesmo sob a outra grafia. O `patchType` responde nenhum e o
`patchControlPointCount` responde zero, porque nenhuma função daqui é de tessellation. O
`newArgumentEncoderWithBufferIndex:`, com e sem reflection, é recusado pelo nome com `nil` e
linha de censo com o chamador, porque argument buffers são tier 0 neste device e um objeto
encoder que não codifica seria capacidade fingida. O `installName` da biblioteca responde
`nil` nomeado uma vez, porque nenhum nome de instalação é carregado para biblioteca feita de
bytes, arquivo ou URL aqui, e um caminho inventado poderia ser reaberto pelo chamador. Cada
resposta distinta de `bitCodeOffset` gera uma linha de censo com função, deslocamento, tamanho,
tipo e tamanho dos bytes e chamador, na captura serial e no journal, como o `libraryData` já
faz, para a sessão provar a aceitação e nomear quem pediu.

Os testes são sintéticos e rotulados assim, em `core/tools/metal/metallib-function-test.cpp`,
sobre contêineres MTLB montados byte a byte no próprio teste, sem material da Apple. Eles
provam, no computador, que duas funções de um contêiner fino têm deslocamento e tamanho
derivados de `NAME`, `OFFT` e `MDSZ` e contíguos até o fim do blob, que o mesmo contêiner como
fatia AIR64 de um blob universal depois de uma fatia estrangeira responde o deslocamento desde
o início do blob inteiro, e que nome ausente, bytes ausentes, contêiner truncado e bytes que
não são MTLB são recusados pelo nome. O teste sintético prova a derivação sobre essas formas;
ele não prova que o chamador aceita o deslocamento, não prova qual é o grafo real do CoreImage
ou do SpriteKit e não prova pixels. O `core/tools/metal/frontend-conformance-check.py` foi
estendido para exigir, nas duas cópias, o `bitCodeOffset` derivado com as linhas de resposta e
de recusa, o `bitCodeLength`, o nome dentro dos bytes nos sítios de criação e a superfície
vizinha, e para compilar e rodar os contêineres sintéticos; ele aprovou neste computador.

### Fatia 2 da rodada: `makeAliasable`, superfície de recurso e os SIGABRT do MPS

O `makeAliasable` passa a ser respondido nas duas cópias do frontend, em textura e em buffer,
com a semântica que o backend sustenta e sem inventar capacidade. A alocação continua sendo a
dedicada que o runtime fez; marcar o recurso como aliasable permite ao chamador, o cache de
temporários do MPS, reutilizar a memória desse recurso para outro temporário quando terminar
com ele, o que é seguro no nível do objeto porque a reutilização passa pela mesma alocação e
pelo rastreamento de vida do próprio chamador. Nenhum aliasing de placement em heap é
afirmado: o `isAliasable` responde a marca que o `makeAliasable` pôs, que nasce desligada, e
nada mais muda. Cada classe gera uma linha de censo na primeira marca, com o chamador, para a
sessão provar que o MPS passou desse ponto. A superfície vizinha que o censo `metal.api` da
sessão nomeou faltante em textura e buffer fica respondida ou recusada pelo nome, para a
pergunta seguinte do MPS não morrer em seletor não reconhecido: `hazardTrackingMode` das
opções do recurso, `isSparse` e `isShareable` não oferecidos, `firstMipmapInTail` e
`tailSizeInBytes` zero porque não há cauda esparsa, `compressionType` lossless,
`allowGPUOptimizedContents` respondido sem mudar o conteúdo, `allocatedSize` de textura zero
nomeado uma vez porque a bridge não o reporta e um tamanho de tiling inventado seria pior,
`newSharedTextureHandle` recusado pelo nome com `nil` porque não há handle de textura entre
processos neste caminho, `rootResource` o próprio recurso, marcadores de debug de buffer como
operações vazias nomeadas no código, e `gpuResourceID` estável por objeto, atribuído de um
contador único e nunca reutilizado no processo, porque frameworks indexam caches por ele e
zero ou valor mutável aliasaria recursos distintos; ele nomeia o objeto e não afirma
capacidade de GPU.

Os SIGABRT de `metal.mps` e `mps.scale` foram investigados a partir do log filtrado commitado
da sessão, e a evidência separa os dois. No `mps.scale`, o pipeline `bilinear_scale_r_fp32` foi
feito, o pipeline `lanczosVerticalFullUpScale` foi recusado pelo nome com
`Unsupported TexelOffset`, recurso que o metal2vulkan sobre o PanVk não oferece, e o aplicativo
caiu em SIGABRT logo depois, sem linha de exceção: a leitura sustentada é o MPS abortando sobre
o pipeline `nil` recusado, em vez de degradar para outro kernel. Nenhuma correção de frontend
cria o `TexelOffset`; ele entra classificado como recurso conhecido do frontend atual que o
caminho nativo reimplementa no lowering, e a fila da próxima sessão isola o `mps.scale` depois
de `mps.blur` e `mps.probe` para o abort não esconder o avanço dos outros. No `metal.mps`, a
última linha antes da queda é a pergunta `supportsTextureWriteRoundingMode:(2) = 1` com
chamador no MPSCore, numa thread diferente da que fez a escada de famílias 1008, 1006 e 1005
respondendo zero e as primeiras perguntas nomeadas, e nenhum pedido de pipeline do MPS aparece
entre as perguntas e a queda: o abort é anterior a qualquer pipeline, dentro da seleção do
MPS, e nenhuma resposta nossa entre a escada e a queda é um zero novo que a evidência condene,
porque `supportsSIMDReduction` e `supportsSIMDShuffleAndFill` respondendo zero são respostas
do runtime e afirmá-las sem prova seria inventar capacidade. O que esta fatia corrige é o que
a evidência sustenta, o `makeAliasable` que derrubou `mps.blur` e `mps.probe` por exceção
nomeada, e o que ela não faz é declarar os SIGABRT resolvidos: eles continuam por provar na
sessão, isolados pela progressão de marcadores, com a última pergunta e o último pipeline
nomeados imediatamente antes de cada queda. O teste de conformidade foi estendido para exigir
o `makeAliasable` e a superfície vizinha nas duas cópias e aprovou neste computador. A
compilação da Fatia 1 no desktop, pelo SSH já autorizado, com o theos, SDK iPhoneOS 16.5 e
alvo `arm64-apple-ios16.0`, aprovou nas duas cópias com 329 avisos cada, quatro a menos que os
333 da `glmetal10` porque métodos de protocolo antes ausentes passaram a existir, com
SHA-256 `9378c384a946c36c1540d3ed7264129f58bc5992778e7be097155526810148c9` e
`d61710df4f61a44c16e61e84eec9a50614a00d1d20b91d80568efd9b3ddadb88` e tamanhos 917.376 e 913.056
bytes para as cópias `metal-wip` e `core`; isto prova que compila, não prova nada no aparelho.

### Fatia 3 da rodada: pipeline do SceneKit ligável ao objeto entregue

A evidência da sessão é relida antes de codar, porque ela separa mais do que o resumo. No
`metal.scenekit`, um pipeline de render foi feito para o SceneKit, com amostras 1, cor 81 e
profundidade 252, e dez milissegundos depois o snapshot voltou branco. No `scenekit.default`,
o campo descartado nomeado foi `maxTessellationFactor=16`, um `nil` foi entregue ao encoder com
chamadores todos do SceneKit e um pipeline válido foi usado em seguida, com a recuperação
registrada em 477 ms, sem linha de pipeline feito naquela janela do log filtrado e sem o
snapshot desenhado. As hipóteses de nunca pediu e de recusa nossa seguem desligadas para o
pedido feito; restam pipeline feito mas descartado, variante herdada pedida por outro caminho
e o pipeline válido da recuperação ser outro pipeline, de fundo, e não o da caixa. O censo
anterior não separava essas três porque as linhas eram anônimas e o nome das funções do
SceneKit saía só como a classe estrangeira delas.

Esta fatia liga o objeto feito ao que o SceneKit espera a partir do censo, sem chute de família
nem capacidade inventada. Cada pipeline de render e de compute passa a carregar uma identidade
única no processo, e três momentos geram linha com o mesmo id, na captura serial e no journal,
com teto por processo: a criação, com label, nomes reais das funções, amostras, formatos e
chamador; o primeiro uso no encoder, com o mesmo resumo e o chamador; e a destruição sem uso,
com o resumo, que é a linha que nomeia o descarte. O censo passa a dizer o nome real também de
função estrangeira, porque a função do SceneKit se nomeia e só a classe dela escondia qual
shader o pipeline feito carregava. O pipeline de render passa a guardar o label do descriptor,
como o de compute já guardava. A superfície de pipeline que o censo `metal.api` nomeou faltante
fica respondida honestamente ou recusada pelo nome nas duas classes: larguras de mesh e object
zero porque esses estágios não são oferecidos, `imageblock` zero, `threadgroupSizeMatchesTileSize`
e `supportIndirectCommandBuffers` não oferecidos, `staticThreadgroupMemoryLength` zero, e
tabelas de função visível e de interseção, handles de função e pipelines com binary functions
adicionais recusados pelo nome com o chamador, porque function pointers, ray tracing e dynamic
libraries não são oferecidos neste caminho. Se o SceneKit descartava o objeto por conferir
essa superfície antes de guardá-lo, ele agora recebe resposta; se descarta por outro motivo, a
linha de destruição sem uso com o id e o resumo nomeia o objeto exato e a janela, e a variante
herdada continua recusada pelo nome como na Fatia 3 anterior. Nenhuma família nova é afirmada e
o SceneKit desenhando continua por provar no aparelho. O teste de conformidade foi estendido
para exigir a identidade e a superfície nas duas cópias e aprovou neste computador. A
compilação da Fatia 2 no desktop aprovou nas duas cópias com 315 avisos cada, com SHA-256
`41a25f39bb5d4ee3e20320445ca4c98f112c30391be97c53b42bf708b289d48e` e
`b400148d50c1ed63e7d0be7fa10294b40cdbcfceaa1fa1be2be3e50088204471` e tamanhos 918.888 e 914.576
bytes para as cópias `metal-wip` e `core`; isto prova que compila, não prova nada no aparelho.

### Fatia 4 da rodada: defeito sRGB/MSAA e `metal.gputime`, instrumentação que fecha

O defeito sRGB/MSAA continua sem causa provada off-line, e esta fatia não o declara resolvido.
A evidência nova da sessão estreita o defeito: nas três aberturas registradas, o passe sRGB do
`metal.msaa.memory` desenhou magenta uniforme, 255, 0, 255, exatamente nos pixels desenhados
no passe, com zero pixels só carregados errados, e a única linha de campos descartados da
sessão nomeia `maxTessellationFactor=16`, que não explica o passe. O `metal.ui.text` passou na
abertura registrada, com atlas e cadeia sRGB certos, portanto o caminho sRGB em si não está
sempre errado; o que erra é o passe que amostra a cena RG11B10Float 4x resolvida e carregada.
As hipóteses que restam são o pipeline do passe sRGB não casar com o passe em formato de cor
ou amostras, o alvo de resolve ou a textura carregada chegarem errados à bridge, ou a bridge e
o backend resolverem ou amostraram errado essa combinação. Para a próxima sessão fechar entre
elas, cada forma distinta de passe de render passa a ser censurada uma vez, na captura serial e
no journal, com formato, tamanho e amostras de cada anexo de cor, load e store, cor de clear,
formato, tamanho e amostras do alvo de resolve, e profundidade e stencil com load e store, e
um pipeline cujo formato de cor ou contagem de amostras não casa com o passe em que ele
desenha é nomeado uma vez por combinação, com o id do pipeline, o resumo dele, o resumo do
passe e o chamador. Com isso, a janela do `metal.msaa.memory` na sessão mostra o passe sRGB
inteiro e qualquer mismatch nomeado; mismatch presente fecha a causa no frontend, e passe e
pipeline casando com o magenta presente apontam para a bridge e o backend, com o defeito
continuando bloqueante até ser separado. Nenhuma correção de pixel é afirmada sem essa prova.

O `metal.gputime` executou nesta imagem e derrubou o aplicativo, virando marcador, sem linha
de exceção no log filtrado que nomeie a superfície pedida. A superfície de tempo de GPU que ele
pode pedir fica respondida honestamente: o `sampleTimestamps:gpuTimestamp:` responde o relógio
do hospedeiro dos dois lados, nomeado uma vez com o chamador, que é o mesmo relógio que a
bridge já usa para `GPUStartTime` e `GPUEndTime` porque o driver Mali não escreve timestamps
de GPU, em vez da resposta da classe base para um driver que não está lá. O `counterSets`
responde vazio e o `supportsCounterSampling:` responde não pelo nome, porque counter sampling
não é oferecido neste caminho. Se o `metal.gputime` cair de novo, a última linha de censo antes
da queda nomeia a superfície, e se ele passar, o resultado é dele na sessão, não desta fatia. O
teste de conformidade foi estendido para exigir o censo de passe, o mismatch nomeado e a
superfície de tempo nas duas cópias e aprovou neste computador. A compilação da Fatia 3 no
desktop aprovou nas duas cópias com 296 avisos cada, com SHA-256
`5781bcce5e27034285b04934859520f31097ecc170569b6f308bfea35af50cd1` e
`7519e97cef440a32acb19cdedf72a3a18727f8cffa772b351e895040d9f86ca0` e tamanhos 938.184 e 917.488
bytes para as cópias `metal-wip` e `core`; isto prova que compila, não prova nada no aparelho.

### Fatia 5 da rodada: `metal.perf` com clock e temperatura durante a medição

O mecanismo é um bracket no frontend, porque o resumo de DVFS do kernel já diz clock, teto,
carga, temperatura da GPU e milissegundos por MHz, mas sai a cada dez segundos no console e sem
timestamp próprio, e na sessão da `glmetal10` nenhuma linha dele caiu dentro do trecho do
`metal.perf`. Enquanto command buffers continuam commitando, o frontend passa a imprimir uma
linha com timestamp a cada dois segundos, `native-metal: perf bracket`, com o tempo, a
contagem de commits e de passes e o sensor térmico mais quente que o kernel publica em
`kern.hakios.thermal_max_mc`, ou `unreported` quando o sysctl não responde, sem inventar
temperatura. Processo ocioso não diz nada, porque a linha só sai quando os commits andaram
desde a anterior. Com isso, uma linha de DVFS entre duas linhas de bracket está dentro do
trecho medido por construção, com o clock e a temperatura dela registrados durante a medição, e
um trecho sem linha de DVFS dentro do bracket não vale como medida e não é repetido até valer,
que é o critério que a fila da próxima sessão aplica ao `metal.perf` a frio e a quente. O
bracket não afirma clock nenhum por si; quem diz o clock é a linha de DVFS do kernel dentro
dele. O teste de conformidade foi estendido para exigir o bracket nas duas cópias e aprovou
neste computador. A compilação da Fatia 4 no desktop aprovou nas duas cópias com 296 avisos
cada, com SHA-256 `4f0adf5a350d71df91a55559d18ea9b5e200682c4c6a1a3196806d89cf66e155` e
`ae9221b16b0d377a49a0e8b4a8f67b2a9b26dd15052c96c2b382b11d3d4cf800` e tamanhos 939.384 e 935.064
bytes para as cópias `metal-wip` e `core`; isto prova que compila, não prova nada no aparelho.

### Fatia 6 da rodada: imagem `glmetal11` pronta e fila da próxima sessão única

A imagem nova foi gerada no desktop, pelo SSH já autorizado, em arquivo novo e sem sobrescrever
a `glmetal10`, pela mesma receita comparável: peças da pasta do Gate 1 no desktop, ramdisk novo
a partir da extração do `glmetal-root8.apfs`, plug-in compilado desta branch no commit da Fatia
5, `mkimage.sh` com o boot de fábrica local, o kernel fix7, `-s 1800` e os argumentos da
`glmetal8`, com o arquivo de argumentos locais fora do git, com permissão restrita e sem
conteúdo reproduzido aqui, e o job que apaga os logs das duas abas mantido. O plug-in compilou
nas duas cópias com 296 avisos cada e nenhum erro; a cópia `metal-wip`, que entra na imagem,
tem 944.824 bytes e SHA-256
`9c656a360f2798ed5de2c8fdcd6375f2cfdf642aed455bb917ef79eb3ad6c1cb`, e a cópia `core` tem
940.504 bytes e SHA-256 `af11856020360658d4c9eb0d35b65386ea7f809f52e8b1752c5c870208234ae5`,
os mesmos hashes da compilação da Fatia 5, porque o código não mudou desde lá. O manifesto de
diferença do ramdisk contra o `glmetal-root8.apfs` nomeia exatamente três arquivos, o plug-in
trocado de `c295110c01bd23f8a254ecb2e6008ce6b60317f4f52321c0c495a9a612f57568` para o hash
acima, `bin/clean_checklogs` acrescentado com SHA-256
`b7af0d99153f7e2ac105bcd23b5b00326f66cf7e5caf34df08745c5790a10884` e
`LaunchDaemons/com.hakios.cleanchecklogs.plist` acrescentado com SHA-256
`b54bb5c9b7583159b628f86d6deb4d4f7d1e58ba329b13bee9f13d8189950587`, a árvore passa de 502 para
504 arquivos e a reextração do ramdisk remontado devolve manifesto idêntico. O ramdisk novo,
`glmetal-root11.apfs`, tem 22.855.680 bytes e SHA-256
`4324466e889e7c8afd7a785a7ab8a07f308fc4fff84cd296ecdff9b23578d236`, o kernel continua o fix7
com SHA-256 `ccba01ada413f0abe8ed6d410da928bb4ea146bd1cbed6695ab0f9c45419374e`, e a imagem
`xnu-troika-glmetal11.img` tem 51.824.640 bytes e SHA-256
`f5a4a9c8546b55b4eb2def9e518ffc8013ffd48a148b1904460250503aebba5f`, com `restart_to=fastboot`
confirmado na linha de boot-args da montagem e dentro da própria imagem. Ela fica guardada no
desktop, na pasta nova desta rodada, fora do git, pronta para o `fastboot boot` pela RAM da
sessão única quando o mantenedor disser que o aparelho está livre. Nada dela foi visto no
aparelho: o que está provado é compilação, o manifesto de três arquivos, a reextração idêntica
e a montagem.

#### Fila da próxima sessão única, na ordem

Um teste por vez, na ordem abaixo, parando na primeira falha de cada frente e registrando o
hash da imagem e o log de cada passo. Só `fastboot boot` pela RAM, nunca flash, nunca escrever
partição e nunca iniciar o Android. A imagem retorna ao fastboot sozinha pelo `-s 1800`, a
captura serial começa antes do boot e só termina depois do retorno, e o journal
`pipelines.log` continua não recuperável pela console USB, portanto as linhas de censo da
captura serial são a cópia da sessão, como na `glmetal10`. Em cada passo, o objetivo, a
evidência esperada e o critério de parar estão nomeados, e nenhuma frente nova começa com a
anterior em falha sem registro.

1. **Pré-voo de hash, slot e `restart_to`.** Objetivo: imagem certa, slot certo e retorno
   garantido. Evidência: SHA-256 e tamanho da `glmetal11` conferidos contra os registrados
   acima na máquina que vai dar o boot, com cópia em arquivo novo e hash idêntico dos dois
   lados se ela sair do desktop; `fastboot getvar current-slot` igual a `b`;
   `restart_to=fastboot` confirmado dentro da imagem que vai subir. Parar se qualquer hash
   diferir, se o slot não for `b` ou se o `restart_to` não aparecer, sem dar boot.
2. **Boot, logs apagados e temperatura inicial.** Objetivo: `metal=2` estável com o frontend
   novo e as duas abas partindo de zero marcadores pelo job de boot, como provado na
   `glmetal10`. Evidência: tela inicial desenhada, zero `hakios-guard`, zero
   `MESA: error: mmap`, as linhas `clean_checklogs: removed` com a contagem, e a primeira
   abertura da aba Metal anunciando a execução sem marcador. Parar na primeira queda em ciclo ou
   panic que não seja o retorno programado, guardando o log inteiro.
3. **CoreImage e SpriteKit, com `bitCodeOffset`, grafo capturado e pixels.** Objetivo: o
   CoreImage e o SpriteKit funcionando com `libraryData` e `bitCodeOffset` respondidos e o
   stitching de verdade, que é o segundo item do critério. Evidência: as linhas
   `libraryData answered` e `bitCodeOffset answered` com função, deslocamento, tamanho e
   chamador; o bloco inteiro do pedido de biblioteca costurada, com `stitched library asked`
   abrindo, cada função, grafo, nó, argumento e dependência, e `stitched library composed` com
   cada nome composto e a função de origem ou `stitched library refused` com o motivo exato e
   o nó nomeado fechando; e os resultados de `coreimage.software`, `coreimage.default`,
   `spritekit.texture`, `spritekit.view` e `metal.spritekit` com pixels conferidos contra o
   caminho GL e o ritmo de updates. Parar a frente no primeiro crash novo, com o seletor e o
   chamador da linha de censo nomeados; recusa nomeando o nó aninhado é a trava da ABI já
   conhecida, fecha a frente como mecanismo pronto sem stitching pronto e não é contornada na
   mesma sessão.
4. **SceneKit desenhando, com identidade de pipeline.** Objetivo: pipeline válido desenhando,
   que é o terceiro item do critério. Evidência: `metal.scenekit` com o meio magenta e
   `scenekit.default` sem `nil` entregue ao encoder, ou, persistindo o branco, as linhas de
   identidade do mesmo id ligando criação, primeiro uso no encoder e destruição sem uso, com o
   resumo do descriptor, os nomes reais das funções e os chamadores, separando feito e usado,
   feito mas descartado e variante herdada recusada pelo nome. Parar a frente se o `nil`
   persistir com a hipótese vencedora nomeada pelas linhas de identidade; não mexer em família
   nem em perfil na mesma sessão.
5. **MPS isolado pela progressão e na aba.** Objetivo: os quatro testes de MPS realmente
   executados nesta imagem, que é metade do primeiro item do critério. Evidência: `mps.blur` e
   `mps.probe` passando da linha `makeAliasable answered` sem exceção, `mps.histogram` e
   `mps.convolution` continuando a passar, e `metal.mps` e `mps.scale` executando isolados
   pela progressão de marcadores, um crash por abertura, com a última pergunta de query e o
   último pipeline nomeados imediatamente antes de qualquer queda; no `mps.scale`, a recusa
   `TexelOffset` do kernel Lanczos registrada como recurso conhecido se o abort se repetir
   sobre ela. Parar a frente no primeiro crash novo fora dos dois SIGABRT conhecidos, ou quando
   os quatro tiverem executado ou caído cada um com o log imediatamente anterior; repetir o
   mesmo crash não acrescenta e não é feito.
6. **`metal.perf` a frio e a quente, com DVFS dentro do bracket.** Objetivo: medida comparável
   com clock e temperatura durante a medição. Evidência: as linhas `metal.perf.control`,
   `metal.perf.arrays` e `metal.perf.toon` com linhas `perf bracket` antes, durante e depois
   do trecho e pelo menos uma linha `mali: dvfs:` entre duas linhas de bracket dentro do
   trecho, com o clock, a temperatura da GPU e os milissegundos por MHz dela, a frio na
   primeira abertura e a quente em repetições pelo **Run again** até a faixa quente registrada
   ou até três repetições, com o rótulo honesto da temperatura alcançada. Parar a frente, sem
   contar o número como medida, se nenhuma linha de DVFS cair dentro do bracket do trecho, e
   registrar o NaN do `metal.perf.arrays` como defeito de correção conhecido; os limiares de
   tempo do K40 continuam fora do critério.
7. **Aba Metal até o `done`, contra 101/25/3/8, com classificação conferida.** Objetivo: fechar
   a aba contra a sessão da `glmetal10`, com o primeiro e o quarto itens do critério conferidos
   no resultado. Evidência: a linha `done` dos 137 testes sem marcador antigo, com os quatro
   testes de MPS e os quatro marcadores antigos executados nesta imagem, incluindo o
   `metal.gputime` com a linha `sampleTimestamps answered` ou a última linha de censo antes de
   uma nova queda; cada FAIL restante conferido contra a classificação, K40-only e conhecidos
   que o nativo reimplementa; e as bloqueantes nomeadas com a evidência nova, o defeito
   sRGB/MSAA do `metal.msaa.memory` com o censo do passe sRGB e qualquer linha
   `pipeline/pass mismatch` na janela dele, e o `metal.ui.text` com o mesmo censo na janela
   dele. Parar a frente se a aba não fechar `done`, se houver crash novo ou se aparecer falha
   fora da classificação, registrando o ponto exato antes de qualquer outra rodada.
8. **Aba GPU contra 67/4/3/10.** Objetivo: fechar a aba GPU contra a base, com CoreImage,
   SpriteKit e SceneKit já julgados nas frentes anteriores. Evidência: a linha `done` dos 84
   testes, com `coreimage.software`, `coreimage.default` e `spritekit.texture` sem o crash de
   `bitCodeOffset`, `spritekit.view` e `scenekit.default` com ritmo e pixels, e os SKIP e FAIL
   do caminho GL conferidos contra a classificação de conhecidos fora do Metal. Parar a frente
   no primeiro crash novo ou em regressão de PASS sem causa nomeada, com a progressão de
   marcadores valendo também aqui se o aplicativo cair.
9. **Retorno ao fastboot, log filtrado e critério item a item.** Objetivo: voltar sem escrever
   nada e deixar a sessão auditável, com o critério pré-Gate 4 julgado item a item e o Gate 4
   aberto só se os quatro itens fecharem. Evidência: retorno ao fastboot pelo mecanismo da
   imagem ou pelo mantenedor, slot `b` conferido de novo, captura serial inteira salva, log
   filtrado sem identificadores, sem segredos e sem material da Apple ou do fabricante, com
   SHA-256 do log filtrado e da imagem registrados, os números das duas abas contra a
   `glmetal10` em tabela e cada falha restante classificada ou nomeada bloqueante. Parar e
   registrar se o retorno não for limpo, sem tentar flash, sem escrever partição e sem iniciar
   o Android em nenhum ponto da sessão.

## Provado, só compila, não sabido (rodada off-line seguinte)

- **Visto no aparelho:** nada novo nesta rodada; a base continua sendo a sessão da `glmetal10`
  registrada acima, e a imagem `glmetal11` ainda não subiu no aparelho.
- **Provado no computador:** o `bitCodeOffset` e o `bitCodeLength` são derivados dos bytes
  carregados pela leitura MTLB compartilhada e testada com contêineres sintéticos rotulados,
  com recusa nomeada onde o contêiner não carrega a função, e a superfície vizinha do
  stitching responde ou recusa pelo nome; o `makeAliasable` marca o recurso sem mudar a
  alocação e a superfície de textura e buffer nomeada faltante responde ou recusa pelo nome; os
  SIGABRT do MPS estão separados pela evidência do log, o do `mps.scale` sobre a recusa
  `TexelOffset` classificada como recurso conhecido e o do `metal.mps` anterior a qualquer
  pipeline, sem resposta nossa condenada pela evidência; cada pipeline carrega identidade
  ligável entre criação, primeiro uso e destruição sem uso, com nomes reais de função e a
  superfície de pipeline faltante respondida ou recusada pelo nome; cada forma distinta de
  passe é censurada e mismatch de pipeline e passe é nomeado, e o `sampleTimestamps` responde
  o relógio do hospedeiro pelo nome; o bracket de perf imprime timestamp, commits, passes e
  temperatura enquanto há commits, para a linha de DVFS cair dentro do trecho medido; e a
  imagem `glmetal11` está gerada no desktop pela receita comparável, com manifesto de três
  arquivos, reextração idêntica, `restart_to=fastboot` confirmado dentro da imagem e hashes e
  tamanhos registrados na Fatia 6, com a fila da próxima sessão única elencada na ordem. O
  teste de conformidade estendido aprovou neste computador e no desktop em cada fatia, e o
  `python3 core/tools/docs-check.py` aprovou antes de cada commit.
- **Só compila:** as duas cópias do frontend compilam no desktop com o SDK 16.5 em cada fatia,
  com avisos, hashes e tamanhos registrados nas seções das Fatias 1 a 6, e a imagem final
  `glmetal11` está montada e conferida no computador; nada disso rodou no aparelho.
- **Não sabido:** se o chamador aceita o `bitCodeOffset` e qual é o grafo real de stitching e
  se ele compõe, a superfície seguinte do MPS depois do `makeAliasable` e se os SIGABRT se
  repetem, por que o SceneKit descarta ou não usa o pipeline feito, a causa do defeito
  sRGB/MSAA, se o `metal.gputime` passa com a superfície de tempo respondida, o clock exato
  durante o `metal.perf` até uma linha de DVFS cair dentro do bracket e qualquer número do
  caminho nativo. Tudo isso é prova da próxima sessão única, quando o mantenedor liberar o
  aparelho, e o critério pré-Gate 4 continua sem fechar até lá.

## Sessão única no aparelho (2026-12-30, imagem `glmetal11`)

A sessão rodou na ordem da fila, só com `fastboot boot` pela RAM, slot `b`, sem flash, sem
escrever partição e sem iniciar o Android, depois de o mantenedor liberar o aparelho às 23:07.
O pré-voo conferiu a imagem no desktop e a cópia em arquivo novo no MacBook com tamanho e
SHA-256 idênticos dos dois lados, 51.824.640 bytes e
`f5a4a9c8546b55b4eb2def9e518ffc8013ffd48a148b1904460250503aebba5f`, com `restart_to=fastboot`
confirmado dentro da cópia que subiu e `current-slot` igual a `b`. O boot subiu estável, com a
tela inicial desenhada, zero `hakios-guard` e zero `MESA: error: mmap`, GPU a 44 °C na primeira
linha de DVFS e sensor térmico máximo na faixa de 71 a 74 °C no início. O job de boot imprimiu
a remoção de um único arquivo, o `metalcheck.log` do container do System Check, e a primeira
abertura da aba Metal anunciou `run: 137 tests` sem marcador, provando de novo o zero da aba
Metal; o `gpucheck.log` não apareceu entre os removidos nesta sessão, e a aba GPU abriu mostrando
0 de 84 sem marcador visível, mas não chegou a rodar, como registrado abaixo. O log filtrado é o
[2026-12-30-pregate4-glmetal11-usb.log](logs/2026-12-30-pregate4-glmetal11-usb.log), com SHA-256
`469248035942fe71594189f02dd4a1f32f18e77919150a4f1a993192d9dc4230`; o log bruto ficou fora do git. O journal `pipelines.log` continua não recuperável
pela console USB, e as linhas de censo da captura serial são a cópia da sessão.

A progressão de marcadores executou três aberturas da aba Metal. A primeira partiu de zero e
caiu no `metal.mps` em SIGABRT, a segunda, com o `metal.mps` marcado e pulado, caiu no
`mps.scale` também em SIGABRT, e a terceira, com os dois marcados, chegou a 130 dos 137 testes,
com 102 PASS, 22 FAIL, 2 CRASHED de marcadores desta própria sessão e 4 SKIP, sem fechar o
`done`: logo depois do `metal.mem.room` passar, com footprint de 2.567 MB, uma onda de jetsam
derrubou serviços do sistema, o System Check foi terminado pelo backboardd para respawn e o
SpringBoard terminou, com o novo shell registrado em seguida e a tela parada no spinner de
loading por minutos, sem recuperação, o que o mantenedor também viu no aparelho às 23:20. A
frente foi parada nesse ponto conforme o critério de parar, sem forçar reboot nem novo boot, e
os sete testes que faltaram na terceira abertura são `metal.gputime`, `metal.consts.many`,
`metal.compute.skinning` e os quatro SKIP de fim de aba, `metal.stress`,
`metal.compute.skinning.frame`, `gpu.hangs` e `gpu.dropped`. A aba GPU não rodou nesta sessão
por causa dessa parada, portanto CoreImage e SpriteKit pelo caminho da aba GPU, e os números
da aba GPU contra 67/4/3/10, ficaram sem prova nova. O retorno ao fastboot ficou pelo mecanismo da imagem, o `-s 1800` do boot das 23:09, sem reboot forçado e sem novo boot, e a conferência do slot depois do retorno ficou para o mantenedor ou para a próxima sessão, porque esta frente foi parada e documentada com o aparelho ainda ocupado na tela de loading.

### O que a sessão provou, frente a frente

O MPS avançou onde a evidência da `glmetal10` apontava e nomeou os dois abortos restantes. O
`makeAliasable` foi respondido ao MPSCore e o `mps.blur` passou, o `mps.probe` passou na
terceira abertura, e `mps.histogram` e `mps.convolution` continuaram passando. O `metal.mps`
caiu em SIGABRT com a causa agora nomeada na asserção do próprio MPS: o `default.metallib` do
`MPSMatrix` não foi encontrado, depois da escada de famílias 1008, 1006 e 1005 respondendo
zero e da última pergunta `supportsTextureWriteRoundingMode:(2) = 1` com chamador no MPSCore.
O `mps.scale` caiu em SIGABRT sobre a recusa já classificada: o pipeline
`bilinear_scale_r_fp32` foi feito, o `lanczosVerticalFullUpScale` foi recusado pelo
`TexelOffset` que o metal2vulkan sobre o PanVk não oferece, e a asserção do MPS nomeia esse
kernel e esse motivo. Nenhum dos dois abortos é crash novo fora dos conhecidos, mas os dois
continuam crash, e o critério do mantenedor para o Gate 4, nenhum teste crashando, não se
cumpre.

O CoreImage e o SpriteKit não avançaram nesta sessão, porque a prova deles mora na aba GPU,
que não rodou: nenhuma linha `libraryData answered`, `bitCodeOffset answered` ou
`stitched library` apareceu na captura, o grafo real de stitching continua não observado e o
`metal.spritekit` continuou preto. A aceitação do `bitCodeOffset` pelo chamador continua,
portanto, não provada, e nada nesta sessão a substitui.

O SceneKit separou a hipótese sem desenhar: o censo de identidade mostra o pipeline de render
do SceneKit feito e usado em seguida no encoder, com as funções reais
`commonprofile_vert` e `commonprofile_frag`, amostras 1, cor 81 e profundidade 252, sem
nenhuma entrega de pipeline `nil` na sessão e sem nenhuma destruição sem uso, e mesmo assim o
snapshot do `metal.scenekit` voltou branco. As hipóteses de nunca pediu, recusa nossa, descarte
sem uso e `nil` entregue estão desligadas para esse pedido; o que resta é pipeline feito e
usado desenhando branco ou vazio, e o próximo passo off-line é ligar o que esse draw escreve,
ou não escreve, no alvo de 192x192 do passe censurado, sem chute de família.

O `metal.perf` mediu com DVFS dentro do bracket pela primeira vez: o `metal.perf.control`
passou com 2,31 ms, abaixo do limiar de 3 ms do K40, o `metal.perf.arrays` falhou com NaN em
238.322 pixels e 1.009,50 ms e o `metal.perf.toon` falhou com 173,01 ms contra o limiar de
25 ms do K40, e entre duas linhas de bracket do trecho do perf caiu a linha de DVFS com
1.053 MHz, o clock máximo, GPU a 63 °C e os milissegundos por MHz dela, com o bracket anterior
registrando sensor térmico de 61 °C. É uma medida só, no clock máximo e com o aparelho já
quente do trabalho da aba, sem repetição a frio nesta sessão por causa da parada; os limiares
do K40 continuam fora do critério e o NaN continua defeito de correção conhecido.

As falhas da terceira abertura conferem com a classificação da Fatia 1, K40-only e conhecidos
que o nativo reimplementa, com as exceções nomeadas: o defeito sRGB/MSAA do
`metal.msaa.memory` persistiu com 675.395 pixels errados no passe sRGB, o censo de passes
mostra o passe sRGB e a única linha `pipeline/pass mismatch` da sessão é a do pipeline
depth-only de sombra entrando no passe de profundidade, que não é o passe sRGB e não explica
o magenta, portanto o defeito continua bloqueante apontando para a bridge e o backend; o
`metal.ui.text` passou nesta abertura, sem deixar de ser intermitente entre sessões; e o
respring por jetsam depois do `metal.mem.room` é evento novo desta sessão, fora da
classificação, com causa provável na pressão de memória do footprint de 2.567 MB daquele
teste somada ao trabalho acumulado da aba, e não provada além da onda de jetsam e das
terminações registradas no log.

### Critério, item a item, depois da sessão

- **Aba Metal `done` com MPS realmente executado, sem crash novo: não fechou.** Os quatro
  testes de MPS executaram nesta imagem, com `mps.blur` e `mps.probe` passando e os dois
  SIGABRT conhecidos nomeados, o do `MPSMatrix` sem metallib e o do `TexelOffset`, mas a aba
  não fechou `done` por causa do respring por jetsam e crash continua havendo.
- **CoreImage e SpriteKit funcionando, com `libraryData`, `bitCodeOffset` e stitching de
  verdade: não fechou e não foi provado nesta sessão.** A aba GPU não rodou, nenhuma linha de
  `libraryData`, `bitCodeOffset` ou stitching apareceu e o `metal.spritekit` continuou preto.
- **SceneKit desenhando com pipeline válido: não fechou.** O pipeline foi feito e usado, sem
  `nil` e sem descarte, e o snapshot continuou branco.
- **Falhas restantes todas classificadas: não fechou.** As falhas conferem com a classificação,
  com o defeito sRGB/MSAA ainda bloqueante, os dois abortos do MPS nomeados e o respring por
  jetsam como evento novo fora da classificação.

Portanto o critério pré-Gate 4 não fechou nesta sessão e o Gate 4 continua fechado, também
pela condição do mantenedor de nenhum teste crashar. O próximo passo off-line, sem aparelho, é
tratar o metallib do `MPSMatrix` que o `metal.mps` procura, ligar o draw branco do SceneKit ao
alvo dele a partir do censo, separar a pressão de memória que derrubou o SpringBoard depois do
`metal.mem.room` e só então repetir a sessão com a aba GPU cedo na fila, para o
`bitCodeOffset` e o grafo de stitching serem provados antes de qualquer frente longa.

## Provado, só compila, não sabido (depois da sessão `glmetal11`)

- **Visto no aparelho:** a `glmetal11` subiu pela RAM com a aba Metal partindo de zero
  marcadores, três aberturas executaram a progressão até 130 dos 137 testes com 102 PASS,
  22 FAIL, 2 CRASHED de marcadores da sessão e 4 SKIP, o `makeAliasable` destravou o
  `mps.blur` e o `mps.probe` passou, os SIGABRT do `metal.mps` e do `mps.scale` ganharam causa
  nomeada na asserção do MPS, o pipeline do SceneKit foi feito e usado sem `nil` e o snapshot
  continuou branco, o `metal.perf` mediu 2,31 ms no controle com DVFS de 1.053 MHz e GPU a
  63 °C dentro do bracket, o defeito sRGB/MSAA persistiu sem mismatch que o explique e um
  respring por jetsam depois do `metal.mem.room` parou a sessão antes do `done` e antes da
  aba GPU.
- **Só compila:** nada novo nesta sessão; o conjunto das rodadas off-line continua provado só
  no computador até onde a sessão o exercitou, e o `bitCodeOffset` não foi exercitado.
- **Não sabido:** a aceitação do `bitCodeOffset` e o grafo real de stitching, por que o draw do
  SceneKit com pipeline válido volta branco, a causa do defeito sRGB/MSAA, se o
  `metal.gputime`, o `metal.consts.many` e o `metal.compute.skinning` passam nesta imagem, a
  repetição a frio do `metal.perf`, os números da aba GPU nesta imagem e qualquer número do
  caminho nativo.

## Rodada off-line pós-`glmetal11` (sem aparelho)

Rodada somente no computador, na ordem combinada, cada fatia documentada e commitada, sem
abrir o Gate 4, sem PR e sem merge. O aparelho não foi usado nesta rodada.

### Fatia 1: metallib do MPSMatrix e caminho Lanczos do `mps.scale`

A causa do SIGABRT do `metal.mps` está no código da imagem de sistema, não no frontend: em
`core/sysimage/select-system.py`, a lista `KEEP_METALLIB` carregava as bibliotecas do
`MPSCore` e do `MPSImage` e o comentário registrava que as outras bibliotecas do MPS, entre
elas a de matriz, somavam mais 47 MB e nada neste port as tinha pedido ainda. Na sessão
`glmetal11` o `metal.mps` pediu, e o MPS abortou na asserção de que o `default.metallib` do
`MPSMatrix` não estava no bundle dele. A fatia acrescenta
`MPSMatrix.framework/default.metallib` à lista, com o comentário atualizado, sem nenhum
material da Apple no repositório: o arquivo continua vindo da imagem de sistema na hora de
montá-la. Isso só compila e só seleciona; provar exige reconstruir o `system.apfs` com a
lista nova e colocá-lo no aparelho antes da próxima sessão, porque a imagem de boot sozinha
não carrega o `/System`, e esse passo entra na fila da sessão como pré-requisito nomeado,
com autorização própria, antes de qualquer boot.

No frontend, nas duas cópias, `newDefaultLibraryWithBundle:` deixou de ser silencioso: cada
pedido é censurado uma vez por bundle, com identificador, caminho e chamador, e a busca cobre
o recurso do bundle, a raiz do bundle, `Resources/` e o sub-framework de mesmo nome em
`Frameworks/`, sem ler nada fora do bundle dado e sem inventar biblioteca. Bundle sem o
arquivo na imagem de sistema é recusado pelo nome do bundle. Assim a próxima sessão separa
nunca pediu, pediu e achou e pediu e não havia, em vez de só ver a asserção do MPS.

O caminho Lanczos do `mps.scale` não tem recusa tratável no frontend sem fingir capacidade:
o pipeline `lanczosVerticalFullUpScale` é recusado pelo `TexelOffset` que o metal2vulkan
sobre PanVk não oferece, a recusa já sai censurada com função, chamador e motivo pelo censo
de pipeline de compute, e quem aborta é a asserção do MPS sobre o pipeline `nil`, fora do
nosso código. Um pipeline substituto que fingisse o kernel seria capacidade fingida e fica
descartado. O aborto continua crash conhecido nomeado, recurso do frontend atual que o
caminho nativo reimplementa, e não é declarado resolvido nesta fatia.

Verificação da fatia: `python3 core/tools/metal/frontend-conformance-check.py` passou,
incluindo as checagens novas do censo de biblioteca padrão nas duas cópias e das três
bibliotecas do MPS na lista de seleção, e `python3 core/tools/docs-check.py` passou antes do
commit. Visto no aparelho: nada novo. Só compila: a busca e o censo do frontend e a seleção
da biblioteca do `MPSMatrix`. Não sabido: se o MPS encontra a biblioteca com a imagem de
sistema reconstruída e se o `metal.mps` então passa ou cai noutro ponto.

### Fatia 2: draw branco do SceneKit ligado ao alvo

Na `glmetal11` o pipeline do SceneKit foi feito e usado, sem `nil` e sem descarte, e o
snapshot voltou branco, mas nada no log ligava esse pipeline a um draw, ao estado do encoder,
aos bindings ou ao alvo de 192x192 do passe censurado. Sem essa ligação, qualquer correção
seria chute entre nunca desenhou, desenhou com estado vazio, desenhou noutro alvo e desenhou
e o backend escreveu branco. A fatia é a instrumentação que separa esses casos na próxima
sessão, nas duas cópias do frontend: o encoder de render guarda o pipeline corrente, a
identidade do alvo do passe pelo `gpuResourceID` estável da textura, o estado como foi posto
(viewport, scissor, cull, winding, fill, depth-stencil e blend) e os últimos bindings de
buffer e textura com estágio, índice, identidade, formato, tamanho, amostras e usage. O
primeiro draw de cada pipeline em cada forma de passe sai censurado com primitiva, contagem,
instâncias, alvo, passe, estado, bindings e chamador, nos quatro caminhos de draw (direto,
indexado, indireto e indexado indireto), e o total de draws do encoder sai censurado no
`endEncoding`. Nenhuma família é chutada e nenhum comportamento de desenho muda.

Verificação da fatia: `python3 core/tools/metal/frontend-conformance-check.py` passou,
incluindo a checagem nova do censo de draw nas duas cópias, e
`python3 core/tools/docs-check.py` passou antes do commit. Visto no aparelho: nada novo. Só
compila: o censo de draw. Não sabido: por que o draw do SceneKit volta branco; a sessão com
esta imagem é quem separa os casos acima.

### Fatia 3: pressão de memória do `metal.mem.room` e o respring

O teste passou na `glmetal11` com footprint de 2.567 MB e a onda de jetsam veio depois,
derrubando System Check e SpringBoard antes do `done`. Os 32 buffers de 48 MB do próprio
teste são 1.536 MB desse total; o restante nunca foi separado do trabalho acumulado da aba,
e sem essa separação não há como dizer se o respring é do teste, do acumulado ou da soma.
A fatia não esconde footprint nem encolhe alocação nenhuma: nas duas cópias do frontend,
alocação de buffer de 16 MB ou mais sai censurada com tamanho, total vivo, pico, footprint
do processo e chamador, a liberação sai censurada com o total vivo depois dela, textura
grande sai censurada pelo descriptor, sem tamanho em bytes inventado, e uma fonte de pressão
de memória do sistema devolve as páginas já livres do alocador e loga nível, footprint,
quanto aliviou e os totais vivo e de pico. A separação do teste do acumulado é da fila da
sessão, na fatia seguinte: aba GPU cedo, prova pesada por último e abertura fresca para a
aba Metal, de modo que o `metal.mem.room` rode sem o trabalho das frentes anteriores somado
no mesmo processo, e o censo desta fatia mostre o que estava vivo quando a pressão chegou.

Verificação da fatia: `python3 core/tools/metal/frontend-conformance-check.py` passou,
incluindo a checagem nova do censo de alocações grandes e do alívio de pressão nas duas
cópias, e `python3 core/tools/docs-check.py` passou antes do commit. Visto no aparelho:
nada novo. Só compila: o censo e o alívio. Não sabido: se a aba fecha `done` sem derrubar o
SpringBoard com a fila nova; isso é prova da próxima sessão.

### Fatia 4: fila da próxima sessão, aba GPU cedo

A fila abaixo é a da próxima sessão única, quando o mantenedor disser que o aparelho está
livre. Ela inverte a ordem da `glmetal11`: a aba GPU roda primeiro e inteira, para
CoreImage, SpriteKit, `bitCodeOffset` e o grafo real de stitching terem prova antes de
qualquer teste pesado, e o trabalho acumulado da aba Metal não soma no mesmo processo antes
dessas provas. Cada passo tem objetivo, evidência esperada e critério de parar; falha de uma
frente para aquela frente, registra e não força reboot nem novo boot.

0. **Pré-requisito da imagem de sistema.** Objetivo: o `default.metallib` do `MPSMatrix`
   existir no `/System` antes do boot. Evidência esperada: `system.apfs` reconstruído com a
   lista de seleção da Fatia 1, tamanho e SHA-256 registrados, colocado no aparelho com
   autorização própria do mantenedor, porque a imagem de boot sozinha não carrega o
   `/System`. Parar se: a reconstrução não conferir ou a colocação não for autorizada; sem
   esse passo o `metal.mps` repete o SIGABRT conhecido e a sessão não prova a Fatia 1.
1. **Pré-voo.** Objetivo: imagem certa, slot certo, retorno garantido. Evidência esperada:
   tamanho e SHA-256 da imagem nova idênticos no desktop e na cópia do MacBook em arquivo
   novo, `restart_to=fastboot` dentro da cópia, aparelho em fastboot no slot esperado e
   nenhuma partição escrita, só `fastboot boot` pela RAM. Parar se: hash divergir, slot
   divergir ou o retorno não estiver na imagem.
2. **Boot e estado inicial.** Objetivo: subida estável e abas sem marcador. Evidência
   esperada: tela inicial desenhada, zero `hakios-guard`, zero `MESA: error: mmap`, job de
   limpeza imprimindo a remoção dos dois logs das abas e temperatura inicial registrada.
   Parar se: boot instável ou marcador antigo presente.
3. **Aba GPU primeiro, inteira.** Objetivo: CoreImage e SpriteKit funcionando ou caindo com
   causa nomeada, antes de qualquer teste pesado. Evidência esperada: aba fechando `done`,
   linhas `libraryData answered` e `bitCodeOffset answered` ou a recusa nomeada, grafo de
   stitching inteiro no log se o pedido acontecer, e os números da aba contra a base.
   Parar se: crash novo fora dos conhecidos; a frente para e o restante da fila só segue com
   decisão do mantenedor.
4. **Aba Metal, progressão de aberturas.** Objetivo: MPS executado de verdade e aba fechando
   `done` sem crash novo e sem respring. Evidência esperada: `metal.mps` encontrando a
   biblioteca do `MPSMatrix` pelo censo da Fatia 1, `mps.blur`, `mps.probe`,
   `mps.histogram` e `mps.convolution` passando, `mps.scale` no máximo na recusa nomeada do
   `TexelOffset` sem abort novo, censo de draw do SceneKit ligando pipeline, estado, bindings
   e alvo, censo de identidade do passe sRGB ligando resolve e amostragem, e censo de
   alocações grandes mostrando o vivo e o pico ao redor do `metal.mem.room`. Parar se:
   respring, onda de jetsam ou crash fora dos conhecidos; registra, não força reboot e o
   retorno é pelo mecanismo da imagem.
5. **`metal.perf` a frio e quente.** Objetivo: medida com clock e temperatura dentro do
   bracket, nas duas condições. Evidência esperada: linha de DVFS entre duas linhas de
   bracket no trecho do perf, com MHz e temperatura, na abertura quente da progressão e numa
   repetição depois de esfriar até a faixa da temperatura inicial registrada no passo 2.
   Parar se: o bracket não contiver DVFS; a medida não vale e repete só com o bracket
   completo, sem inferir clock depois.
6. **Fechamento e retorno.** Objetivo: números finais e aparelho livre. Evidência esperada:
   aba Metal `done` e aba GPU `done` com os números contra a base, falhas todas classificadas
   ou nomeadas fora da classificação, retorno ao fastboot pelo mecanismo da imagem, slot
   conferido igual ao do pré-voo e nenhuma partição escrita. Parar se: o retorno não
   acontecer no prazo do mecanismo; não forçar reboot sem decisão do mantenedor.

Verificação da fatia: `python3 core/tools/docs-check.py` passou antes do commit; é fatia de
documento e fila, sem código. Visto no aparelho: nada novo. Só compila: nada. Não sabido:
tudo o que a fila prova, até a sessão rodar.

### Fatia 5: defeito sRGB/MSAA, identidade ligando resolve e amostragem

A evidência acumulada estreitou o defeito sem fechá-lo: na `glmetal11` o magenta uniforme
aparece em todo destino `BGRA8Unorm_sRGB` 4x resolvido para uma amostra, desenhado ou só
carregado, inclusive no resolve da própria cena quando a cena é sRGB, enquanto destino sRGB
de uma amostra, resolve `BGRA8Unorm` 4x e resolve `RG11B10Float` 4x funcionam, e o pipeline
do passe sRGB casava com o passe em formato de cor e amostras. A tradução do passe, do
resolve, da textura, da view, do swizzle e do usage é fiel no frontend e na bridge, e nenhum
campo descartado fora do padrão foi nomeado na janela do teste, portanto corrigir pixel agora
seria chute entre backend, sincronização descartada e identidade não observada. A fatia é a
instrumentação decisiva, nas duas cópias: o censo de passe carrega, para anexo de cor e alvo
de resolve, identidade pelo `gpuResourceID`, usage, storage mode, level e slice, e para
profundidade e stencil a identidade também, de modo que a textura amostrada no passe sRGB,
que o censo de draw da Fatia 2 nomeia pelos bindings, seja comparável pelo id ao alvo do
resolve da cena. A verificação de mismatch passa a comparar também os formatos de
profundidade e stencil do pipeline com os do passe e deixa de disparar o falso positivo do
pipeline depth-only de sombra entrando em passe só de profundidade, que era o único mismatch
da sessão. Os tetos do censo de pipelines sobem de 128 criações e 256 objetos para 512 e
1.024, com a supressão nomeada uma vez quando o teto é atingido, porque na `glmetal11` os
tetos esgotaram antes do `metal.msaa.memory` e apagaram o pipeline do passe que erra.

Verificação da fatia: `python3 core/tools/metal/frontend-conformance-check.py` passou,
incluindo a checagem nova de identidade de passe, mismatch de profundidade e stencil e tetos
do censo nas duas cópias, e `python3 core/tools/docs-check.py` passou antes do commit. Visto
no aparelho: nada novo. Só compila: a instrumentação. Não sabido: a causa do magenta; a
sessão separa id amostrado igual ao resolvido, view com formato ou swizzle diferente, usage
sem leitura por shader e passes em command buffers separados.

### Fatia 6: imagem `glmetal12` pronta

As duas cópias do frontend compilaram no desktop com o theos, clang do SDK iPhoneOS 16.5,
alvo `arm64-apple-ios16.0`, ligando contra a `libmetal2vulkan.dylib` das peças do Gate 1: a
cópia `metal-wip`, que é a que sobe na imagem, com 964.016 bytes e SHA-256
`9ac5395cc0978bd1ced0d3ebc4327148ee728d1c492207ef6130d554ad0daca7`, e a cópia `core`, com
959.712 bytes e SHA-256 `92c8a8e86fc6f5e9cc9eeef1046874d91428f7045139958742c80d5f07956d23`,
só avisos de protocolo já conhecidos, nenhum erro. O ramdisk saiu da extração do
`glmetal-root8.apfs` pela receita comparável, trocando só o plug-in e acrescentando o job de
limpeza dos logs das abas: manifesto diferindo em exatamente três de 504 arquivos, reextração
idêntica, `glmetal-root12.apfs` com 22.863.872 bytes e SHA-256
`e152a0c716b1d014a762ab2c054b2cbcefc89591f860b220346e21da81a6e4f5`. A imagem
`xnu-troika-glmetal12.img` foi montada em arquivo novo no desktop, na pasta da rodada, com
boot de fábrica local, kernel fix7, `-s 1800` e os argumentos da `glmetal8`: 51.832.832
bytes, SHA-256 `bafd7bfd767cd4e0789c9141164b2ce27491abbc98b7dabc4d2fdf1b662e30ff` e
`restart_to=fastboot` confirmado dentro dela. A fila da sessão é a da Fatia 4, com o
pré-requisito da imagem de sistema reconstruída com a biblioteca do `MPSMatrix` antes do
boot. Visto no aparelho: nada ainda nesta rodada. Só compila: as cinco fatias e a imagem.
Não sabido: tudo o que a sessão prova, item a item do critério.

### Fatia 7: ponte da biblioteca do MPSMatrix na imagem de boot

O pré-requisito da Fatia 4 esbarrou numa trava da frente: o `system.apfs` mora gravado na
partição `system_b`, e escrever em partição nenhuma está fora dos limites, portanto a imagem
de sistema reconstruída não é caminho desta sessão. A ponte honesta é a imagem de boot
carregar aquele único arquivo, tirado do mesmo IPSW de onde a imagem de sistema é selecionada,
em `/redwood/lib/mpsmatrix/default.metallib`, com 3.247.552 bytes e cabeçalho `MTLB`
conferido no desktop, sem nenhum material da Apple no repositório, e o frontend responder com
ele somente a uma busca de `default.metallib` no bundle do `MPSMatrix` que volte vazia, tanto
em `URLForResource:withExtension:` quanto em `pathForResource:ofType:`, com log nomeando a
ponte. Qualquer outro bundle, nome ou extensão, e qualquer busca que o sistema responda
sozinho, passa intacta. A correção permanente continua sendo a seleção da Fatia 1 na próxima
imagem de sistema, escrita pela frente que tiver essa autorização. A imagem com a ponte é a
`glmetal13`, montada pela mesma receita com esse arquivo a mais no ramdisk, e a fila da
sessão é a da Fatia 4 sem o passo zero, porque o pré-requisito passa a viajar na imagem de
boot. Visto no aparelho: nada ainda. Só compila: a ponte. Não sabido: se o MPS procura a
biblioteca por um desses dois caminhos e se o `metal.mps` então passa.

A imagem `xnu-troika-glmetal13.img` ficou pronta no desktop, na pasta da rodada, em arquivo
novo: 53.155.840 bytes, SHA-256
`d4ec14be1ea4d5abfacdb0b3a15aaf268a44cc27bd32af1e5e728237dae4d394`,
`restart_to=fastboot` confirmado dentro dela, ramdisk `glmetal-root13.apfs` com 24.186.880
bytes e SHA-256 `ccc287355c145964acfcd171508056cfe5bffbaf36ff3b9fc0891503ad4795fe`,
diferindo do root8 em exatamente quatro de 505 arquivos (plug-in trocado, job de limpeza,
plist dele e a biblioteca do MPSMatrix), reextração idêntica nos dois arquivos novos. O
plug-in `metal-wip` compilado tem 964.656 bytes e SHA-256
`5c286596ff734d33799735d510875eb723c647fb323931d3ae633e298435a721`; a cópia `core`, só
compilada, 960.352 bytes e SHA-256
`364cc0006da04426b4f1d581980826052f68505ba389d596e1962e5741ee53fb`.

## Sessão `glmetal13` (2026-12-30/31, aparelho pela trava)

Sessão única com a fila da Fatia 4, imagem `glmetal13` pela RAM, slot `b` conferido antes e
depois, nenhuma partição escrita, trava liberada ao fim com o aparelho em fastboot. Log
filtrado em `logs/2026-12-30-pregate4-glmetal13-usb.log`, SHA-256
`b59a418df960867ee20ee162f3b01ed703666b6b842a88d8457e328b131186c9`.

A aba GPU rodou primeiro e fechou `done`: 68 PASS, 3 FAIL, 3 CRASHED e 10 SKIP em 84,
contra 67/4/3/10 da base. O `libraryData` e o `bitCodeOffset` foram respondidos e aceitos
pelo chamador do CoreImage, com a função `_ci_early_out` em offset 44.044 e comprimento
6.704 de uma biblioteca de 1.256.560 bytes, e o próximo seletor ausente apareceu nomeado:
`-[NBFunction bitCodeFileSize]`, que derrubou `coreimage.software`, `coreimage.default` e
`spritekit.texture`, os três CRASHED da aba, todos desta sessão. O grafo de stitching segue
não observado, porque a chamada morre antes de montar o descriptor, agora um seletor depois.

Na aba Metal, o `metal.mps` passou pela primeira vez: a ponte respondeu o
`default.metallib` do `MPSMatrix` pelo `/redwood`, com log nomeando a ponte, e o produto de
matriz 16x16 saiu certo, junto do blur. `mps.blur`, `mps.probe`, `mps.histogram` e
`mps.convolution` passaram; `mps.scale` segue no SIGABRT conhecido do `TexelOffset`. Os
distintos da aba somaram 102 PASS, 22 FAIL, 1 CRASHED e 4 SKIP, sem fechar `done`: o
respring por jetsam repetiu depois do `metal.mem.room` passar com footprint de 2.573 MB,
com o SpringBoard terminado e relançado e os testes restantes sem executar. O censo de
alocações grandes mostra o mecanismo: cada buffer de 48 MB do teste elevou o footprint em
64 MB, com o vivo censurado em 1.536 MB no pico, ou seja, um terço a mais por buffer além
do pedido, sistemático entre as sessões. O `metal.perf.control` passou com 2,32 ms;
`arrays` com 1.009 ms e `toon` com 173 ms seguem FAIL nos limiares do K40, fora do
critério. O SceneKit segue branco e o SpriteKit preto. O defeito sRGB/MSAA persiste, com
675.907 pixels errados na variante principal.

O censo de draw ligou o draw branco do SceneKit: pipeline `commonprofile` id 40, draw
indexado de 36 índices no alvo 192x192 de clear branco, estado com depth-stencil posto,
cull 2 e winding 0, sem viewport nem scissor postos, e um único binding, buffer de vértice
no índice 18, sem textura de fragmento. Nunca desenhou está desligado; restam draw eliminado
por cull/winding, vértices vindos de buffers não ligados no censo, depth rejeitando tudo ou
backend escrevendo o clear, e a próxima instrumentação precisa do resumo do descriptor com
writeMask, blending e rasterização e do estado de depth-stencil censurado na criação. No
passe sRGB, a identidade ligou anexo e resolve, com usage e storage nomeados, e o draw do
passe não ligou textura de fragmento no censo, o que mantém a amostragem como ponto a fechar
na leitura do log completo.

Critério depois da sessão: aba Metal `done` sem crash não fechou, pelo respring e pelo
SIGABRT do `mps.scale`; CoreImage e SpriteKit não fecharam, pelo `bitCodeFileSize`; SceneKit
não desenhou; falhas restantes seguem com o defeito sRGB/MSAA bloqueante e o respring fora
da classificação. Gate 4 continua fechado. Próxima iteração off-line: responder
`bitCodeFileSize` dos bytes carregados, respostas honestas de memória do device, resumo de
descriptor e depth-stencil no censo, imagem nova e sessão curta quando a trava liberar.

## Iteração pós-`glmetal13`: `bitCodeFileSize`, memória honesta e censo do descriptor

Só compila até a próxima sessão. O `bitCodeFileSize` responde o comprimento dos bytes
carregados, que é o tamanho do arquivo de onde a função veio, com censo da resposta e recusa
nomeada com `NSUIntegerMax` sem bytes, nas duas cópias, com a grafia `bitcodeFileSize` como
mesma resposta. As respostas de memória do device deixaram de mentir: o
`recommendedMaxWorkingSetSize` responde metade da memória física, nomeado no código, em vez
da memória inteira que dizia aos frameworks que podiam orçar o aparelho todo, e o
`currentAllocatedSize` responde o total vivo censurado das alocações grandes em vez de zero.
O resumo do pipeline ganhou writeMask, blending, rasterização e topologia, e a criação de
estado de depth-stencil passou a ser censurada com função de comparação e escrita, para o
draw branco do SceneKit fechar entre cull/winding, depth e descriptor na próxima sessão.
Conformidade verde nas duas cópias.

Imagem `glmetal14` pronta no desktop em
`~/Documentos/ios-sweet/metal-nativo-pregate4-rodada3-20261230/xnu-troika-glmetal14.img`,
53.159.936 bytes, SHA-256
`8bfcc563d4251c49f0b3b3e2a0776d14edf3410db26ae21e19d875fbc1bed624`, com
`restart_to=fastboot` confirmado dentro dela. O ramdisk `glmetal-root14.apfs` tem
24.190.976 bytes e SHA-256
`70bbf45907c8ac336f3bd7e68a6dee490ad698facbe2db3e2538bf904c5c104a`, diferindo da árvore da
`glmetal13` em exatamente um dos 505 arquivos, o plug-in, com reextração idêntica do plug-in
e da biblioteca do `MPSMatrix`. O plug-in da cópia `metal-wip` tem 964.784 bytes e SHA-256
`1e002c1003ec136cb83bbc4a98f673f7ad408bff7e2bb231b50340f969f3b174`; o da cópia `core` tem
960.480 bytes e SHA-256
`2635867ba33bdc858994fa655836528ef29ed0c5f2214fc4864c0c9e1eda5b8d`. Fila da sessão: aba GPU
primeiro para CoreImage e SpriteKit passarem do `bitCodeFileSize` e o grafo aparecer, aba
Metal com progressão de aberturas, e retorno ao fastboot com slot conferido e trava liberada
assim que a fila terminar ou travar, sem segurar o aparelho para análise.

## Sessão `glmetal14` (2026-12-31, aparelho pela trava)

Sessão única com a fila, imagem `glmetal14` pela RAM, slot `b` conferido antes e depois,
nenhuma partição escrita, trava liberada ao fim com o aparelho em fastboot. Log filtrado em
`logs/2026-12-31-pregate4-glmetal14-usb.log`, SHA-256
`68556c72fe050fb3476d151dfec265a2ce5ca08bee4e5856a0061b73d6d134f7`.

A aba GPU fechou `done` de novo em 68 PASS, 3 FAIL, 3 CRASHED e 10 SKIP em 84. O
`bitCodeFileSize` foi respondido com o tamanho inteiro da biblioteca, 1.256.560 bytes, e o
chamador caiu em SIGSEGV na instrução seguinte dentro do framework Metal, nos três testes
`coreimage.software`, `coreimage.default` e `spritekit.texture`, sempre com o mesmo pc logo
após a chamada. A leitura sustentada é que o tamanho pedido é o do arquivo de bitcode
embutido no offset respondido, não o da biblioteca inteira: offset 44.044 mais 1.256.560
passa do fim dos bytes, e a cópia do chamador lê fora. O grafo de stitching segue não
observado, agora um passo depois, e a correção é responder o comprimento do módulo.

Na aba Metal os distintos somaram 103 PASS, 22 FAIL, 1 CRASHED e 4 SKIP, sem `done`: o
`metal.mps` passou de novo, o `mps.scale` segue no SIGABRT conhecido, o
`metal.perf.control` passou com 2,30 ms e o respring por jetsam repetiu depois do
`metal.mem.room` passar com footprint de 2.574 MB, com o SpringBoard terminado e relançado.
As respostas honestas de memória não mudaram o teste, que aloca os 32 buffers fixos. O
SceneKit segue branco com o descriptor agora censurado inteiro: writeMask 15, blending
desligado, rasterização ligada, topologia 3, draw indexado de 36 índices com cull 2 e
winding 0 e um único buffer ligado no índice 18; os estados de depth-stencil do SceneKit
censurados foram compare 7 sem escrita e compare 6 com escrita, sem ligar qual estava posto
no draw. O defeito sRGB/MSAA persiste, com 677.955 pixels errados na variante principal.

Critério depois da sessão: segue não fechado, pelo SIGSEGV do CoreImage e SpriteKit, pelo
SIGABRT do `mps.scale`, pelo respring e pelo SceneKit branco. Gate 4 continua fechado.
Próxima iteração off-line: `bitCodeFileSize` como comprimento do módulo, identidade do
depth-stencil posto no censo de draw, imagem nova e sessão curta quando a trava liberar.

## Iteração pós-`glmetal14`: `bitCodeFileSize` é o módulo, não a biblioteca

Só compila até a próxima sessão. O `bitCodeFileSize` passou a responder o comprimento do
módulo embutido no `bitCodeOffset`, derivado do contêiner pela mesma leitura do
`bitCodeLength`, com censo de offset e comprimento e recusa nomeada sem módulo, nas duas
cópias. A evidência é o SIGSEGV da `glmetal14` na instrução seguinte à chamada com o
tamanho inteiro da biblioteca: offset mais tamanho passava do fim dos bytes carregados.
Conformidade verde nas duas cópias.

Imagem `glmetal15` pronta no desktop em
`~/Documentos/ios-sweet/metal-nativo-pregate4-rodada3-20261230/xnu-troika-glmetal15.img`,
53.159.936 bytes, SHA-256
`82337225acc68f506b75174de0142ae448965c1bb6c627b3f5c89c1988303c53`, com
`restart_to=fastboot` confirmado dentro dela. O ramdisk `glmetal-root15.apfs` tem
24.190.976 bytes e SHA-256
`1ffcd7ab99ab0ec2c80301d5b7ef4eb47fc5d21ade917e39b30c22f294d47cb4`, diferindo da árvore da
`glmetal14` em exatamente um dos 505 arquivos, o plug-in, com reextração idêntica. O plug-in
da cópia `metal-wip` tem 964.784 bytes e SHA-256
`daa40785ae8f1e09dcd85ef9fc56614f4155eec75e4065c69b3f044330dc5233`; o da cópia `core` tem
960.480 bytes e SHA-256
`c4a8df14065fbc7928407609470dc37afc804b5c4167a31db43905b32fa05238`. Fila da sessão: aba GPU
primeiro para o CoreImage passar do `bitCodeFileSize` e o grafo de stitching aparecer, aba
Metal com progressão de aberturas, retorno ao fastboot com slot conferido e trava liberada
assim que a fila terminar ou travar.

## Sessão `glmetal15` parcial e bloqueio de rota (2026-12-31)

A sessão começou com a trava da frente Metal às 00:30:36 -03, boot pela RAM e slot `b`
conferido, nenhuma partição escrita. A aba GPU fechou `done` em 68 PASS, 3 FAIL, 3 CRASHED e
10 SKIP em 84. O `bitCodeFileSize` respondeu o módulo de 6.704 bytes no offset 44.044 e o
chamador caiu no mesmo SIGSEGV dentro do framework Metal, com o mesmo pc logo após a chamada,
nos três testes do CoreImage e SpriteKit. A semântica não é só o tamanho: ou o offset não
aponta para onde o chamador espera o arquivo de bitcode, ou o `libraryData` esperado não é o
contêiner inteiro, e o grafo de stitching segue não observado. A aba Metal foi acionada em
seguida.

O retorno ao fastboot e a liberação da trava não foram executados por esta frente porque a
rota SSH da VM para o desktop passou a exigir checagem adicional do Tailscale SSH no meio da
sessão, e a tentativa direta ao MacBook pela tailnet foi recusada por falta de chave nesta
VM. O bloqueio foi relatado à sessão consolidadora com o link de autenticação. Até a rota
voltar, o estado conhecido é aparelho ligado na `glmetal15` com a trava da frente Metal, sem
log da sessão recuperado e sem prova do fechamento da aba Metal nesta imagem. Critério
pré-Gate 4 segue não fechado e Gate 4 continua fechado.

Pesquisa somente leitura posterior apontou a causa provável do SIGSEGV: o `libraryData` real
não devolve um `NSData`, e sim um ponteiro para um objeto C++ interno do Metal,
`MTLLibraryData *`, e responder com um `NSData` entrega ao chamador um objeto de outro tipo,
que ele dereferencia como estrutura interna logo depois de ler offset e tamanho. Isso explica
o mesmo pc nas duas respostas de `bitCodeFileSize` e desloca a correção: ou construir uma
estrutura compatível com o layout interno, o que exige o layout provado e não chutado, ou
recusar o `libraryData` por nome para o chamador cair no caminho de erro em vez de
dereferenciar tipo errado, registrando que stitching de verdade então depende de emular o
objeto interno ou de o caminho nativo do Gate 4 compor o grafo sem passar por esse objeto.
Não sabido até a próxima sessão: o layout interno e qual das duas saídas o chamador aceita.

## Iteração pós-pesquisa: `libraryData` recusado por nome, `bitcodeData` com a fatia

Só compila até a próxima sessão, que depende da rota SSH voltar. A pesquisa confirmou nos
cabeçalhos de runtime do iOS 16 que `libraryData` é `MTLLibraryData *`, objeto C++ interno
com vtable, que `bitCodeOffset` e `bitCodeFileSize` são inteiros de 64 bits com o tamanho
sendo o do módulo AIR embutido, e que `bitcodeData` é o seletor SPI que devolve `NSData *`
com a fatia já extraída. O frontend passou a recusar o `libraryData` com `NULL` nomeado no
censo, em vez de entregar um `NSData` que o chamador dereferencia como vtable, e o
`bitcodeData` passou a responder a fatia real do módulo dentro do contêiner, derivada do
offset e comprimento já lidos, com censo. Fica aberto se o offset respondido é absoluto no
arquivo ou relativo à seção de bitcode do contêiner, segundo defeito possível mascarado pelo
primeiro, e se o chamador aceita a recusa e cai em erro tratável ou dereferencia o `NULL`.
Conformidade verde nas duas cópias.

## Marco off-line: log da `glmetal15` pendente de desbloqueio e imagem `glmetal16` pronta

Este marco é só off-line, sem aparelho, sem trava, sem PR e sem merge. O log serial da
sessão `glmetal15` ficou registrado no MacBook com 2.597.563 bytes e SHA-256
`7967b248e44f38f79b55ad5ad7e90d18b035f9a9297493fca890a2b18c532f42`, captura das 00:30:37
às 01:00:45 de 2026-12-31, e o original não foi apagado nem alterado. Neste marco a cópia
para análise não pôde ser feita: a rota até o desktop respondeu, mas o MacBook recusou o
login remoto, primeiro como sistema bloqueado e depois com a chave do desktop não aceita,
e a rota pela tailnet não respondeu. Portanto os números da aba Metal acionada depois da
aba GPU, o respring, o SceneKit, o MPS e o `metal.perf` desta sessão continuam não
sabidos, e nenhum número novo da aba Metal é afirmado aqui. O que já estava visto no
aparelho e registrado acima continua valendo: a aba GPU fechou `done` em 68 PASS, 3 FAIL,
3 CRASHED e 10 SKIP em 84, o `bitCodeFileSize` respondeu o módulo de 6.704 bytes no offset
44.044 e o chamador caiu no mesmo SIGSEGV nos três testes de CoreImage e SpriteKit, sem o
grafo de stitching aparecer. O critério pré-Gate 4 segue não fechado e o Gate 4 continua
fechado, porque CoreImage e SpriteKit não funcionaram, e os demais itens dependem do log
pendente e da próxima sessão. A análise completa do log entra quando o MacBook for
desbloqueado e a cópia conferir o hash registrado, com seriais e identificadores filtrados
antes de qualquer trecho ir ao repositório.

A imagem `glmetal16` está pronta no desktop, na pasta da rodada, em arquivo novo
`xnu-troika-glmetal16.img`, pela mesma receita comparável das rodadas anteriores, com o
frontend do commit `25bcafe`, que recusa o `libraryData` com `NULL` nomeado e responde o
`bitcodeData` com a fatia real do módulo. As duas cópias compilaram no desktop com o
theos, SDK iPhoneOS 16.5 e alvo `arm64-apple-ios16.0`, ligando contra a
`libmetal2vulkan.dylib` das peças do Gate 1, com conformidade verde neste computador e no
desktop, 295 avisos em cada cópia, o mesmo número da `glmetal15`, e nenhum erro. O plug-in
da cópia `metal-wip`, que é a que sobe na imagem, tem 964.784 bytes e SHA-256
`710fea0dcc9d1fa2eca97d7bea2954723098e3839f6f07d43f3641227dd47671`; o da cópia `core`, só
compilada, tem 960.480 bytes e SHA-256
`92594b5cc07f04c2e824f42be279f6ae4ea531ec0080c5686fc985014d1a4ce4`, ambas Mach-O arm64
bundle, fora do git. O ramdisk `glmetal-root16.apfs` tem 24.190.976 bytes e SHA-256
`70fbf9f136d2e6f952a30a06ca0a3fe689df91e8a479c449a888c673f64f9cac`, diferindo da árvore da
`glmetal15` em exatamente um dos 505 arquivos, o plug-in, com reextração idêntica do
ramdisk remontado. A imagem tem 53.159.936 bytes e SHA-256
`d35d1485bbee2830690fc260d8fef19767ea6fcd3ca8dcb29a23eb1544c646ba`, com
`restart_to=fastboot` confirmado na montagem e dentro da própria imagem. Nada dela foi
visto no aparelho ainda: o que está provado é compilação, manifesto de um arquivo,
reextração idêntica e montagem. A imagem não foi copiada para o MacBook neste marco,
porque a cópia é do marco da sessão, com hash conferido dos dois lados, e o espaço livre
do MacBook não pôde ser conferido com o login recusado; nenhuma imagem foi removida do
MacBook neste marco, e a limpeza, se necessária para a cópia, mantém só a imagem atual e
a anterior imediata da frente Metal, removendo só imagens próprias já superadas com hash
registrado e registrando o espaço liberado.

Fila curta da próxima sessão, na ordem, só com `fastboot boot` pela RAM, nenhuma partição
escrita e nunca Android. Primeiro o pré-voo: copiar a `glmetal16` para o MacBook em
arquivo novo conferindo tamanho e SHA-256 dos dois lados, conferir espaço e limpar só o
necessário como acima, confirmar `restart_to=fastboot` dentro da cópia e slot `b` no
aparelho, parando se qualquer hash ou o slot divergir. Depois o boot com captura serial
desde antes de subir, tela inicial e temperatura inicial registradas. Em seguida a aba GPU
primeiro e inteira, para o CoreImage e o SpriteKit passarem da recusa nomeada do
`libraryData`, ou caírem com causa nomeada, e o grafo de stitching aparecer no log se o
pedido acontecer. Depois a aba Metal com progressão de aberturas, MPS, SceneKit e
`metal.perf` com clock e temperatura durante a medição, registrando respring ou crash sem
forçar reboot. Por fim o retorno ao fastboot pelo mecanismo da imagem, slot `b` conferido
de novo e liberação imediata da trava assim que a fila terminar ou travar, sem segurar o
aparelho para análise.

## Pré-voo da `glmetal16` e aparelho ausente no USB (2026-12-31, manhã)

Marco de pré-voo, sem boot, sem trava tomada e sem partição escrita. A rota voltou:
a VM alcança o desktop pelo proxy Tailscale na porta 3130 e o desktop alcança o
MacBook pela tailnet com a chave dele, depois de o endereço de rede local não
responder. A imagem `glmetal16` foi conferida no desktop e copiada para o MacBook
em arquivo novo, `~/troika-metal/xnu-troika-glmetal16.img`, com 53.159.936 bytes e
SHA-256 `d35d1485bbee2830690fc260d8fef19767ea6fcd3ca8dcb29a23eb1544c646ba`
idênticos dos dois lados e `restart_to=fastboot` confirmado dentro da cópia. O disco
do MacBook tinha 9,6 GiB livres antes da cópia e 9,5 GiB depois, sem nenhuma
remoção neste marco. A trava `/tmp/troika-device-lock` estava livre.

O aparelho não foi encontrado: nenhum dispositivo USB no MacBook, nenhum no
desktop e o `fastboot` do MacBook ficou aguardando aparelho. O MacBook tinha
reiniciado cerca de doze minutos antes da conferência e o `/tmp` estava limpo,
portanto o log serial da `glmetal15` registrado antes no MacBook não foi
localizado nesta retomada e os números da aba Metal daquela sessão seguem não
sabidos; nada foi apagado por esta frente. A sessão da `glmetal16` fica pronta
para começar assim que o aparelho for conectado ao MacBook e estiver em fastboot
no slot `b`, com a fila curta já elencada: aba GPU primeiro, aba Metal em
seguida, retorno ao fastboot, slot conferido e trava liberada ao terminar ou
travar. Critério pré-Gate 4 segue aberto e o Gate 4 continua fechado.

## Sessão `glmetal16` (2026-12-31, manhã, aparelho pela trava)

Sessão curta na ordem dada pelo mantenedor, Metal primeiro, depois modem e depois
watchdog, com a trava atômica adquirida antes do boot e liberada logo após o retorno
ao fastboot com slot `b` conferido, sem segurar o aparelho para análise. Só
`fastboot boot` pela RAM, nenhuma partição escrita e nunca Android. Log filtrado em
`logs/2026-12-31-pregate4-glmetal16-usb.log`, SHA-256
`f696b4affc1a8d41aefaa2b002b97af104ae2331616faab77ec3ba262cf3daa6`.

Visto no aparelho: boot estável com zero `hakios-guard` e zero `MESA: error: mmap`,
e as duas abas partindo de zero marcadores pelo job de limpeza. A aba GPU fechou
`done` em 68 PASS, 3 FAIL, 3 CRASHED e 10 SKIP em 84. Os três crashes são
`coreimage.software`, `coreimage.default` e `spritekit.texture`, todos em SIGSEGV no
mesmo pc `Metal+0x19c8c`, logo depois de `bitCodeFileSize` responder o módulo de
6.704 bytes no offset 44.044 e de o `libraryData` ser recusado com `NULL` nomeado.
Isso prova que o chamador dereferencia o `NULL` e não cai em erro tratável: a recusa
nomeada não destrava o CoreImage nem o SpriteKit, e o grafo de stitching segue não
observado. A saída seguinte é emular o objeto `MTLLibraryData` com layout provado
por leitura, não chutado, ou compor o grafo sem passar por esse objeto.

Na aba Metal os distintos somaram 103 PASS, 22 FAIL, 1 CRASHED e 4 SKIP, sem
`done`. O `metal.mps`, o `mps.histogram`, o `mps.blur` e o `mps.convolution`
passaram, e o `mps.scale` segue no SIGABRT conhecido. O `metal.perf.control` passou
com 2,29 ms, o `metal.perf.arrays` falhou com 1.009,41 ms e o `metal.perf.toon` com
172,75 ms, nos limiares do K40 já classificados. O `metal.spritekit` segue preto, o
`metal.scenekit` segue branco, o defeito sRGB/MSAA persiste com 672.579 pixels
errados e o `metal.ui.text` passou nesta abertura. O respring por jetsam repetiu
depois do `metal.mem.room` passar com footprint de 2.573 MB, com o SpringBoard
terminado pelo backboardd para respawn, e a aba não fechou.

Critério depois da sessão: segue não fechado, pelo SIGSEGV do CoreImage e do
SpriteKit com a recusa do `libraryData` dereferenciada, pelo SIGABRT do `mps.scale`,
pelo respring e pelo SceneKit branco. Gate 4 continua fechado. Próxima iteração
off-line, com o aparelho livre para o modem e o watchdog: layout provado do
`MTLLibraryData` e emulação dele nas duas cópias do frontend, imagem nova e sessão
curta quando a trava e a ordem permitirem.

## Iteração pós-`glmetal16`: objeto `MTLLibraryData` emulado e censo fechado

Só compila até a próxima sessão, com o aparelho na ordem do mantenedor, modem e
depois watchdog, sem boot por cima. A sessão da `glmetal16` provou que o
chamador dereferencia o `NULL` da recusa nomeada no mesmo pc em que dereferenciava
o `NSData`, portanto não há caminho de erro tratável e o objeto precisa existir.
O layout base emulado é o dos cabeçalhos de runtime do iOS 16, lido e não
chutado: ponteiro de vtable, hash de 32 bytes, refcount atômico e dois ponteiros
de objeto. A classe derivada que o chamador espera é maior e tem vtable grande,
com `setPosition`, `readBytes` e `getFileSize` nos offsets 0xb8, 0xc0 e 0xc8
segundo a engenharia reversa publicada do formato metallib, então o objeto é
super dimensionado e zerado além da base e cada um dos 64 slots da vtable é um
stub distinto que loga slot e argumentos uma vez e responde dos bytes reais
carregados: chamada com forma de leitura, buffer e tamanho dentro dos bytes,
copia da posição registrada e devolve o tamanho; chamada com forma de posição
registra a posição; qualquer outra devolve a base dos bytes. É emulação
diagnóstica nomeada como tal no log, sem fingir biblioteca costurada: a próxima
sessão nomeia quais slots o chamador do stitching realmente usa, e só esses
ganham semântica exata. O `bitCodeHash` passou a responder o SHA-256 do módulo
da função, o mesmo digest da tag HASH do contêiner, porque notas publicadas de
outro port registram o Core Image lendo esse hash sem checar nulo, e o
`externFunctionNames` responde lista vazia.

Os pontos cegos do censo que a análise da `glmetal16` nomeou foram fechados nas
duas cópias, sem mudar comportamento de desenho: o draw registra compare e
escrita do depth-stencil efetivamente posto, e não só dos estados criados; o
resumo do passe registra `clearDepth` e `clearStencil`; os bindings registram
`setBytes` e sampler com estágio, índice e comprimento; e o censo de alocações
grandes registra opções e modo de armazenamento, para separar os 16 MB por
buffer de 48 MB que o `metal.mem.room` custa além do pedido nas três sessões.
O `mps.scale` segue sem correção honesta no frontend: o pipeline Lanczos é
recusado por `TexelOffset` no metal2vulkan, quem aborta sobre o `nil` com erro
é a asserção do MPS, e pipeline substituto fingiria capacidade; é recurso
conhecido que só o caminho nativo resolve. O respring segue mitigável só na
fila, com o `metal.mem.room` por último em abertura fresca, porque a subida do
teste já dispara jetsam muito antes do pico.

Imagem `glmetal17` pronta no desktop em
`~/Documentos/ios-sweet/metal-nativo-pregate4-rodada3-20261230/xnu-troika-glmetal17.img`,
53.155.840 bytes, SHA-256
`906a8fbe5f814b3de43cc746c53b38cd1bd6b3b1c7035a99316399ee1f89b755`, com
`restart_to=fastboot` confirmado dentro dela e o mesmo conjunto de boot-args da
`glmetal16`. O ramdisk `glmetal-root17.apfs` tem 24.186.880 bytes e SHA-256
`be92f765472679b343d50b6adab8d33f5d1830f6eafc9c5fd9d9f2ad23890c57`, diferindo da
árvore da `glmetal16` em exatamente um dos 505 arquivos, o plug-in. As duas
cópias compilaram no desktop com o theos, SDK iPhoneOS 16.5 e alvo
`arm64-apple-ios16.0`, 295 avisos em cada, o mesmo número da `glmetal16`, e
conformidade verde neste computador e no desktop. O plug-in da cópia
`metal-wip`, que é a que sobe na imagem, tem 985.640 bytes e SHA-256
`f4541af7bec2705212f96fde43c38042d07d8592eefbfe4c5fa9855c708a2cc8`; o da cópia
`core`, só compilada, tem 965.128 bytes e SHA-256
`5a5b71a712af853bd05a240c76b1cec6d90623d7550b95e4675f346d53587c12`.

Fila curta da próxima sessão, só quando a trava e a ordem permitirem, com
`fastboot boot` pela RAM, nenhuma partição escrita e nunca Android: pré-voo com
cópia em arquivo novo e hash dos dois lados, espaço conferido e limpeza só de
imagens próprias superadas, `restart_to=fastboot` dentro da cópia e slot `b`;
aba GPU primeiro e inteira, para o CoreImage e o SpriteKit passarem do objeto
emulado, com os slots da vtable nomeados no log, ou caírem com causa nomeada, e
o grafo de stitching aparecer se o pedido acontecer; aba Metal em seguida, com
o `metal.mem.room` por último em abertura fresca depois de colhidos os demais
resultados, MPS, SceneKit com o censo fechado e `metal.perf` com clock e
temperatura durante a medição; retorno ao fastboot, slot `b` conferido e
liberação imediata da trava ao terminar ou travar, sem segurar o aparelho para
análise. Critério pré-Gate 4 segue aberto e o Gate 4 continua fechado.

## Rodada off-line paralela (2026-12-31, aparelho indisponível)

Quatro frentes off-line em paralelo, sem boot, sem trava e sem cópia para o
MacBook, integradas nesta rodada. Nada novo foi visto no aparelho; o critério
pré-Gate 4 segue aberto e o Gate 4 continua fechado.

**`MTLLibraryData`.** A leitura provou um defeito da emulação diagnóstica da
`glmetal17`: os três slots nomeados pela engenharia reversa pública do formato
metallib (23 `setPosition` em `0xb8`, 24 `readBytes` em `0xc0`, 25
`getFileSize` em `0xc8`, referência MIT conferida, nenhum código copiado) não
eram tratados pelo número do slot, e sim pela forma dos registradores, inclusive
registradores além da aridade, que são lixo do chamador. Com isso o
`getFileSize` devolvia a base dos bytes em vez do tamanho, o `setPosition`
podia não registrar a posição e um slot desconhecido com forma de leitura
provocava `memcpy` para destino arbitrário. Corrigido nas duas cópias do
frontend: os três slots têm semântica exata sobre os bytes reais carregados
(posição limitada ao comprimento, leitura limitada ao restante, tamanho igual
ao comprimento carregado), qualquer outro slot é logado e respondido zero, sem
classificação por forma, e toda chamada é logada com posição antes e depois e
valor devolvido, para uma sessão fechar a semântica em vez de só nomear o
primeiro uso. Não sabido: se o tamanho esperado é o da biblioteca inteira ou o
do módulo, se a posição é absoluta no contêiner e quais slots além do trio o
chamador do stitching usa; a próxima sessão distingue pelos argumentos logados
(posição zero e leitura de cabeçalho contra offset do módulo e leitura do
módulo).

**SceneKit branco.** São dois sintomas distintos. No snapshot
`metal.scenekit`, draw válido de 36 índices no alvo 192×192 de clear branco e
centro exatamente na cor de clear, sem recusa e sem mismatch, repetido nas
`glmetal11/13/14/16`. No `scenekit.default` de tela, cada quadro traz um
`setRenderPipelineState:nil` do segundo material sem pedido de criação visível,
e pela semântica atual de `refuse:` esse `nil` condena o command buffer
inteiro, que nunca é submetido; mesmo um draw principal perfeito não seria
apresentado. Hipóteses restantes do snapshot, ordenadas: uniforms ou constantes
do `commonprofile` não chegando ao shader (censo cego para `setBytes` e sampler
até a `glmetal17`, reflection sempre `nil`, constantes de função perdidas no
embrulho por `bitcodeData`), descriptor de vértice não casando com o buffer do
índice 18, depth GreaterEqual contra `clearDepth` 1,0, cull back com winding
clockwise, viewport ausente e leitura antes da conclusão. Nesta rodada o
`descriptorSummary` passou a imprimir no censo serial os atributos e layouts
do descriptor de vértice, as options e se a reflection foi pedida e respondida
`nil`, que é a linha que separa as duas primeiras hipóteses e antes só existia
no journal irrecuperável. A `glmetal17` já imprime depth-stencil posto,
`clearDepth` e `setBytes`, portanto a próxima sessão mata ou confirma a
hipótese de depth e parte da de uniforms sem código novo além deste.

**Respring e sRGB/MSAA.** O respring repetiu nas `glmetal11/13/14/16` após o
`metal.mem.room` passar com footprint de 2.567 a 2.574 MB num aparelho de
4 GB, com cada buffer de 48 MB elevando o footprint em 64 MB, ou seja 512 MB
de excesso nosso ainda sem dono, e a onda de jetsam começando cerca de
cinquenta segundos antes do pico. O contraexemplo da `glmetal10`, que
suportou o mesmo pico e fechou `done`, prova que a pressão do teste é
necessária mas não suficiente; a variável de estado do sistema segue não
separada. Mitigação honesta: fila com o teste por último em abertura fresca
protege a colheita sem fechar o critério, e auditar o excesso de 16 MB por
buffer é a única recuperação com potencial, com o censo de opções e
armazenamento da `glmetal17` como instrumento. O magenta sRGB/MSAA segue
estável entre 668.227 e 677.955 pixels, específico do destino
`BGRA8Unorm_sRGB` 4x resolvido, com as hipóteses de frontend desligadas uma a
uma e a causa provável na bridge ou no backend, cuja fonte completa não está
neste repositório; a parte K40 é só origem e vocabulário, e o defeito continua
bloqueante fora da classificação.

**Preparação do Gate 4, sem implementar.** Inventário do frontend AIR do repo:
17 arquivos em `core/tools/mesa/air/`, 16 com cabeçalho SPDX MIT dos Darwin on
redwood contributors e um sem cabeçalho, justamente `air_metal.h`, o contrato
sobre o qual a bridge seria escrita; `hakiosmetal_air.m` também não traz
cabeçalho, coberto por diretório pelo `LICENSE` da raiz, enquanto a cobertura
de `air_metal.h` é ambígua e não se presume MIT para ele antes de resolver o
cabeçalho com quem tem autoridade. A API `rwa_*` tem 31 funções com caminho
Panfrost declarado no código, mas não há alvo de host que compile o caminho
Panfrost hoje, o cache de pipelines em disco não existe, a dobra de grafo
multi-nó em NIR não existe e o teste sintético do stitcher, executado nesta
rodada com 16 de 16 verificações, cobre só a decisão de composição e recusa
sobre grafos sintéticos. A compilação com `GALLIUM_PANFROST` segue afirmação do
documento do Gate 3, não reverificada nesta máquina.

Verificação desta rodada neste computador: conformidade verde nas duas cópias
do frontend, incluindo os testes sintéticos de grafo e de contêiner. Imagem
nova não foi gerada com o aparelho indisponível; a compilação no desktop e a
imagem seguinte, com `restart_to=fastboot` e hash, entram no pré-voo da
próxima sessão, que roda a fila já elencada com a aba GPU primeiro.

## Sessão `glmetal18` (2026-12-31, fim da manhã, aparelho pela trava)

Sessão curta na ordem do mantenedor, Metal primeiro, depois modem e watchdog,
com a trava atômica adquirida às 11:27:55 -03 gravando frente, hora e imagem,
e liberada às 11:49 -03 logo após o retorno ao fastboot com slot `b`
conferido, sem segurar o aparelho para análise. Só `fastboot boot` pela RAM,
nenhuma partição escrita e nunca Android. A rota foi VM ao desktop pelo proxy
Tailscale na porta 3130 e desktop ao MacBook pelo Tailscale com a mesma chave,
sem IP de rede local. A imagem foi compilada no desktop a partir do commit
`b60cb4e`: as duas cópias do frontend compilaram com o theos, SDK iPhoneOS
16.5 e alvo `arm64-apple-ios16.0`, 295 avisos em cada e conformidade verde
neste computador; o plug-in da cópia `metal-wip` tem 985.640 bytes e SHA-256
`dace783e356b137de6294d1a32b1ff6f3b8bfc89b5422586930f755d91fdcb2f`, o da
cópia `core`, só compilada, 965.128 bytes e SHA-256
`16039b49473b90d34b000b319e049a56537513ef545cfc6c195ef76407dd0263`. O
ramdisk `glmetal-root18.apfs` tem 24.195.072 bytes e SHA-256
`38e8829496c2c3a8407c7982777ca2c1c5271b70f580c5d504696a01a0f3552b`,
diferindo da árvore da `glmetal17` em exatamente um dos 505 arquivos, o
plug-in, com reextração idêntica. A imagem `xnu-troika-glmetal18.img` tem
53.164.032 bytes e SHA-256
`ae7577d97b1c6fd148bea33d9c1b73ae2ab4ce1de1fb698ad92a33ce9fb93a96`, com
`restart_to=fastboot` confirmado dentro dela e na cópia do MacBook, com hash
idêntico dos dois lados e disco com 7,9 GiB livres depois da cópia, sem
nenhuma remoção. Log filtrado em `logs/2026-12-31-pregate4-glmetal18-usb.log`,
SHA-256 `e0fb9488e010e14649b15b86b06b71ef7927d31e2baa88d3302e11439e1c3dd7`.

Visto no aparelho: boot estável com zero `hakios-guard` e zero
`MESA: error: mmap`, tela inicial desenhada e o job de limpeza removendo o
log da aba Metal. A aba GPU rodou primeiro e fechou `done` em 69 PASS,
3 FAIL, 0 CRASHED, 2 HUNG e 10 SKIP em 84 testes em 95,7 s, contra
68/3/3/10 da `glmetal16`. O SIGSEGV do CoreImage e do SpriteKit não se
repetiu: `coreimage.software` falhou preto, `coreimage.default` e
`spritekit.texture` ficaram HUNG por 30,2 s e 26,3 s e falharam preto e
transparente, e `spritekit.view` falhou com 6 updates. O objeto
`MTLLibraryData` emulado foi aceito pelo chamador, mas os slots realmente
usados foram o 21 e o 22, vinte chamadas de cada, e não o trio 23/24/25 da
engenharia reversa publicada: o slot 21 recebeu deslocamento e tamanho
dentro dos 1.256.560 bytes da biblioteca e um ponteiro de destino, com forma
de leitura, e o slot 22 foi chamado em seguida com argumentos zerados; ambos
responderam zero pela regra atual de só dar semântica ao trio nomeado, o
grafo de stitching segue não observado e nenhuma linha de biblioteca
costurada apareceu. A hipótese de trabalho para a próxima iteração, a provar
off-line antes de codar, é que nesta versão do chamador o slot 21 é a leitura
e o 22 fecha ou confirma a leitura, com a numeração deslocada de dois em
relação à referência publicada.

Na aba Metal os distintos somaram 103 PASS, 22 FAIL, 1 CRASHED e 4 SKIP em
130 testes distintos, sem `done`. O `metal.mps` passou, o `mps.scale` segue
no SIGABRT conhecido e derrubou o aplicativo uma vez, o `metal.scenekit`
segue branco, o `metal.spritekit` falhou preto na abertura fresca, o
`metal.ui.text` passou, o defeito sRGB/MSAA persiste e o
`metal.perf.control` passou com 2,30 ms, com `metal.perf.arrays` em
1.009,41 ms com NaN e `metal.perf.toon` em 172,51 ms nos limiares já
classificados. O respring por jetsam repetiu nas duas aberturas depois do
`metal.mem.room`, com footprint de 2.574 MB na primeira e 2.573 MB na
abertura fresca, e o `metal.gputime` ficou marcado como o teste que derrubou
a abertura anterior. As falhas conferem com a classificação K40-only e de
recursos conhecidos, fora os bloqueantes já nomeados: CoreImage e SpriteKit
sem desenhar, SceneKit branco, sRGB/MSAA, SIGABRT do `mps.scale` e respring.

Critério depois da sessão: segue não fechado, porque CoreImage e SpriteKit
não funcionaram, a aba Metal não fechou `done`, houve crash e respring e o
SceneKit segue branco. Gate 4 continua fechado. Próxima iteração off-line,
com o aparelho livre para o modem e o watchdog: semântica provada dos slots
21 e 22 do `MTLLibraryData` nas duas cópias, sem classificação por forma de
registrador além do que os argumentos logados provam, imagem nova e sessão
curta quando a fila permitir.

## Iteração pós-`glmetal18`: slots 21 e 22 do `MTLLibraryData` e imagem `glmetal19`

Só compila até a próxima sessão, com o aparelho livre para o modem, o watchdog
e o restante da fila, sem trava tomada e sem boot por cima. A semântica do
slot 21 está provada pelos argumentos logados na `glmetal18`, vinte chamadas
no log bruto: em cada uma, o primeiro argumento é exatamente o
`bitCodeOffset` respondido logo antes para aquela função, o segundo é
exatamente o `bitCodeFileSize` e o terceiro é um ponteiro de destino. É a
leitura posicionada do módulo: o chamador pede os bytes do módulo da função
dentro dos 1.256.560 bytes da biblioteca carregada. Implementado nas duas
cópias do frontend copiando `bytes[a..a+b]` limitado ao comprimento carregado,
com a posição registrada em `a+b` e retorno igual aos bytes copiados, sem
classificação por forma de registrador. O slot 22 seguiu cada chamada do 21,
também vinte vezes, sempre com argumentos zerados: é uma chamada de
fechamento ou liberação sem estado que esta emulação precise mudar, porque os
bytes seguem retidos pela função, então é respondida zero e logada, com o nome
real ainda não provado. Os slots 23, 24 e 25 seguem com a semântica da
engenharia reversa publicada do formato metallib (`setPosition`, `readBytes`
e `getFileSize` em `0xb8`, `0xc0` e `0xc8`, YuAo/MetalLibraryArchive, MIT
conferido, nenhum código copiado). O log de cada chamada passou a nomear o
primeiro chamador externo, porque o retorno logado na `glmetal18` era só o
wrapper do próprio stub. Não sabido até a sessão: se o chamador aceita os
bytes do módulo e monta o grafo de stitching, se o retorno do slot 22 importa
e se CoreImage e SpriteKit passam a desenhar em vez de HUNG.

As duas cópias compilaram no desktop com o theos, SDK iPhoneOS 16.5, alvo
`arm64-apple-ios16.0` e `-O1`, 295 avisos em cada, os mesmos tamanhos da
`glmetal18` e conformidade verde neste computador, incluindo a presença dos
slots 21 e 22. O plug-in da cópia `metal-wip`, que é a que sobe na imagem,
tem 985.640 bytes e SHA-256
`f627dfd96c4a90dae117e25388d3e0457ef6b7061e54b4fa413a7e9f3f9d38ec`; o da
cópia `core`, só compilada, tem 965.128 bytes e SHA-256
`4a1b9bae6cd7db80e122b9886cfad7ca63bee4bd1797128a3bb0a34c50d34660`. O
ramdisk `glmetal-root19.apfs` tem 24.195.072 bytes e SHA-256
`4d61cd285abc99683d33d3c05368b1f575d42569a2c6aa7c724567bdfc539437`,
diferindo da árvore da `glmetal18` em exatamente um dos 505 arquivos, o
plug-in, com reextração idêntica. A imagem `xnu-troika-glmetal19.img` está no
desktop em
`~/Documentos/ios-sweet/metal-nativo-pregate4-rodada6-20261231/`, arquivo
novo, 53.164.032 bytes, SHA-256
`e5887965699fb1d72f6cf15d42fb3838ebad882cc5040d91fdb0eb9b769f73d3`, com
`restart_to=fastboot` confirmado dentro dela e o mesmo conjunto de boot-args
da `glmetal18`.

Fila curta da próxima sessão, só quando a fila, a trava e a liberação do
mantenedor permitirem, com `fastboot boot` pela RAM, nenhuma partição escrita
e nunca Android: pré-voo com cópia em arquivo novo e hash dos dois lados,
espaço conferido e limpeza só de imagens próprias superadas,
`restart_to=fastboot` dentro da cópia e slot `b`; aba GPU primeiro e
inteira, para o CoreImage e o SpriteKit receberem os bytes do módulo pelo
slot 21, com o grafo de stitching aparecendo se o pedido acontecer, ou caírem
com causa nomeada; aba Metal em seguida, com o `metal.mem.room` por último em
abertura fresca depois de colhidos os demais resultados, MPS, SceneKit e
`metal.perf` com clock e temperatura durante a medição; retorno ao fastboot,
slot `b` conferido e liberação imediata da trava ao terminar ou travar, sem
segurar o aparelho para análise. Critério pré-Gate 4 segue aberto e o Gate 4
continua fechado.

## Sessão `glmetal19` (2026-12-31, tarde, aparelho pela trava)

Sessão curta na fila orquestrada do mantenedor, Metal primeiro, sem teste que
dependa de interação dele, com a trava atômica adquirida às 16:17:54 -03
gravando frente, hora e imagem, e liberada às 16:27 -03 logo após o retorno
ao fastboot com slot `b` conferido, sem segurar o aparelho para análise. Só
`fastboot boot` pela RAM, nenhuma partição escrita e nunca Android. A rota
foi VM ao desktop pelo proxy Tailscale e desktop ao MacBook pelo Tailscale
com a mesma chave, sem IP de rede local. A imagem foi copiada ao MacBook em
arquivo novo com 53.164.032 bytes e SHA-256
`e5887965699fb1d72f6cf15d42fb3838ebad882cc5040d91fdb0eb9b769f73d3`
idênticos dos dois lados, `restart_to=fastboot` confirmado na linha de
boot-args da cópia e disco com 4,3 GiB livres; só a `glmetal16` superada foi
removida do MacBook, mantidas a `glmetal18` e a `glmetal19`. O aparelho
estava ligado no iOS de uma sessão anterior e foi devolvido ao fastboot pela
console USB antes do boot. Log filtrado em
`logs/2026-12-31-pregate4-glmetal19-usb.log`, SHA-256
`619966285d36a2467b039cb2aebeb5ea1f1cd3ae6dc293c3959e18fed8a89bc1`.

Visto no aparelho: boot estável com zero `hakios-guard` e zero
`MESA: error: mmap`, e a aba GPU partindo de zero marcadores. A aba GPU
rodou primeiro, mas não fechou `done` nesta sessão: 49 PASS e 7 SKIP até
parar no `coreimage.software`, sem FAIL até ali. O `libraryData` emulado foi
entregue para `_ci_early_out`, com `bitCodeOffset` 44.044 e
`bitCodeFileSize` 6.704 respondidos, mas nenhuma chamada de slot da vtable
apareceu no log, nenhum grafo de stitching apareceu e o aplicativo ficou
travado nesse teste por mais de cinco minutos, contra o FAIL preto rápido do
mesmo teste na `glmetal18`, onde os slots 21 e 22 foram chamados vinte vezes
cada. A aba Metal não iniciou, porque o aplicativo seguia travado, portanto
MPS, SceneKit, `metal.perf` e respring não têm número novo nesta sessão. A
sessão foi encerrada pelo `return` da console USB, com retorno ao fastboot,
slot `b` conferido e trava liberada para a próxima da fila.

Não sabido: se o travamento está na leitura posicionada do slot 21, no
retorno dela, ou no log do chamador externo acrescentado nesta iteração, que
é a outra mudança do stub além da semântica dos slots 21 e 22; o log não
separa as três hipóteses porque a linha de chamada do slot só é escrita
depois da cópia. A próxima iteração off-line, com o aparelho livre para o
restante da fila, é logar a chamada do slot antes de qualquer cópia e sem
caminhar a pilha no stub, para uma sessão curta nomear onde trava, mantendo
a semântica provada dos argumentos. Critério pré-Gate 4 segue não fechado,
porque CoreImage e SpriteKit não funcionaram e a aba Metal não rodou; Gate 4
continua fechado.

## Iteração pós-`glmetal19`: log de entrada do slot sem caminhar a pilha e imagem `glmetal20`

Só compila até a próxima sessão, com o aparelho livre para o modem, o watchdog
e o restante da fila, sem trava tomada e sem boot por cima. A revisão contra a
`glmetal18` separa o que mudou no stub: a semântica dos slots 21 e 22, com a
cópia posicionada do módulo e o retorno igual aos bytes copiados, e o log de
conclusão, que passou a caminhar a pilha atrás do primeiro chamador externo.
Na `glmetal19` nenhuma linha de slot apareceu e o `coreimage.software` ficou
travado por mais de cinco minutos depois do `libraryData` entregue, contra as
vinte chamadas de cada slot e o FAIL preto rápido da `glmetal18`, portanto o
log não separa travamento na cópia, no retorno ou no log do chamador externo,
nem o trecho entre a entrega do `libraryData` e a primeira chamada de slot.

Implementado nas duas cópias do frontend, mantendo a semântica provada dos
argumentos dos slots 21 e 22: cada chamada de slot loga uma linha `entered`
com slot, argumentos e posição antes de qualquer cópia, e uma linha `returned`
depois dela, com posição antes e depois e o valor devolvido. O stub não
caminha mais a pilha, porque o chamador externo saiu do log de conclusão do
slot. A leitura da próxima sessão é direta: `entered` sem `returned` nomeia a
cópia ou o log de conclusão, `entered` com `returned` nomeia o chamador depois
do retorno, e nenhuma linha `entered` nomeia o trecho entre a entrega do
`libraryData` e a primeira chamada de slot. A conformidade passou a exigir a
linha `entered` antes da cópia do slot 21 e a ausência de caminhada de pilha
no stub, nas duas cópias, e aprovou neste computador. Não sabido até a
sessão: onde o travamento da `glmetal19` mora, se o chamador aceita os bytes
do módulo e monta o grafo de stitching e se CoreImage e SpriteKit passam a
desenhar.

As duas cópias compilaram no desktop com o theos, SDK iPhoneOS 16.5, alvo
`arm64-apple-ios16.0` e `-O1`, 295 avisos em cada, os mesmos tamanhos da
`glmetal19`. O plug-in da cópia `metal-wip`, que é a que sobe na imagem, tem
985.640 bytes e SHA-256
`187045dcec79ff3844d1079104c5fc87594e75b9e68ed945c8185bc06dee0a5f`; o da
cópia `core`, só compilada, tem 965.128 bytes e SHA-256
`19d5e82e869510fa35e3c86a0f962dbbf2ba05b5134ac60fab1c545891cf9b4e`. O
ramdisk `glmetal-root20.apfs` tem 24.195.072 bytes e SHA-256
`d649baba5631bd28d96f687c2e9d6654460f0e933c45d294e59f62eaf7caec0b`,
diferindo da árvore da `glmetal19` em exatamente um dos 505 arquivos, o
plug-in, com reextração idêntica. A imagem `xnu-troika-glmetal20.img` está no
desktop em
`~/Documentos/ios-sweet/metal-nativo-pregate4-rodada7-20261231/`, arquivo
novo, 53.164.032 bytes, SHA-256
`2818fde37d21e013567ebe8694a6095e6ebe94fedf34ac0c46284b540e822a30`, com
`restart_to=fastboot` confirmado dentro dela e o mesmo conjunto de boot-args
da `glmetal19`.

Fila curta da próxima sessão, só quando a fila, a trava e a liberação do
mantenedor permitirem, sem teste que dependa de interação dele, com
`fastboot boot` pela RAM, nenhuma partição escrita e nunca Android: pré-voo
com cópia em arquivo novo e hash dos dois lados, espaço conferido e limpeza
só de imagens próprias superadas, `restart_to=fastboot` dentro da cópia e
slot `b`; aba GPU primeiro e inteira, para o `coreimage.software` nomear onde
trava pelas linhas `entered` e `returned` do slot, com o grafo de stitching
aparecendo se o pedido acontecer, ou cair com causa nomeada; aba Metal em
seguida, com o `metal.mem.room` por último em abertura fresca depois de
colhidos os demais resultados, MPS, SceneKit e `metal.perf` com clock e
temperatura durante a medição; retorno ao fastboot, slot `b` conferido e
liberação imediata da trava ao terminar ou travar, sem segurar o aparelho
para análise. Critério pré-Gate 4 segue aberto e o Gate 4 continua fechado.

## Sessão `glmetal20` (2026-12-31, noite, aparelho pela trava)

Sessão curta na fila orquestrada do mantenedor, Metal adiantado para depois
do estresse e antes de Bluetooth/Wi-Fi/AirDrop, áudio e sensores, sem teste
que dependa de interação dele. A trava atômica foi adquirida às 19:51:03 -03
gravando frente, hora e imagem, e liberada logo após o retorno ao fastboot
com slot `b` conferido, sem segurar o aparelho para análise. Só
`fastboot boot` pela RAM, nenhuma partição escrita e nunca Android. A rota
foi VM ao desktop pelo proxy Tailscale e desktop ao MacBook pelo Tailscale
com a mesma chave. A primeira cópia da imagem ao MacBook divergiu no
SHA-256 com o mesmo tamanho e foi descartada sem boot; a segunda cópia
conferiu 53.164.032 bytes e SHA-256
`2818fde37d21e013567ebe8694a6095e6ebe94fedf34ac0c46284b540e822a30`
idênticos dos dois lados, com `restart_to=fastboot` confirmado dentro da
cópia e disco com 3,3 GiB livres. Só a `glmetal18` superada foi removida do
MacBook, com hash conferido antes da remoção, mantidas a `glmetal19` e a
`glmetal20`. Log filtrado em `logs/2026-12-31-pregate4-glmetal20-usb.log`,
SHA-256 `b8a730b060a6d85bbca91400c27cf5cd2baeabb7234b186751cbbfb8a3fe9cd4`.

Visto no aparelho: boot estável com zero `hakios-guard` e zero
`MESA: error: mmap`. A aba GPU rodou primeiro, partindo de zero marcadores,
mas não fechou `done`: 76 testes distintos com resultado no log, 64 PASS,
1 FAIL, 1 HUNG e 10 SKIP, e a tela mostrando 77 de 84 com 2 crashed de
marcadores. O `coreimage.eagl` passou e o `coreimage.software` travou de
novo, agora com a hipótese separada pelas linhas novas: o `libraryData` foi
entregue para `_ci_early_out`, o slot 21 logou `entered` uma única vez com
`a` igual ao `bitCodeOffset` 44.044, `b` igual ao `bitCodeFileSize` 6.704 e
ponteiro de destino, e nenhuma linha `returned` apareceu em mais de dois
minutos. O travamento mora, portanto, entre a linha `entered` e a linha
`returned` do slot 21, na cópia posicionada ou no log de conclusão, e não
no trecho entre a entrega do `libraryData` e a primeira chamada de slot,
que era a hipótese que a `glmetal19` não separava. Nenhum grafo de
stitching apareceu. A interface do aplicativo ficou sem responder aos
toques depois do travamento, o seletor de aplicativos não abriu pelos
gestos da console e a aba Metal não iniciou nesta sessão, portanto MPS,
SceneKit, `metal.perf` e respring não têm número novo. A sessão foi
encerrada pelo `return` da console USB, com retorno ao fastboot, slot `b`
conferido e trava liberada para a próxima da fila.

Não sabido: se a cópia posicionada trava no destino entregue pelo chamador,
na origem retida pela função ou no log de conclusão do stub, porque a linha
`returned` é escrita depois da cópia e o log não separa os três pontos
dentro do stub. A próxima iteração off-line, com o aparelho livre para o
restante da fila, é separar esses pontos no stub sem mudar a semântica
provada dos argumentos, por exemplo logando antes e depois da cópia com
contadores distintos ou copiando em blocos logados, para uma sessão curta
nomear o ponto exato. Critério pré-Gate 4 segue não fechado, porque
CoreImage e SpriteKit não funcionaram, a aba GPU não fechou `done` e a aba
Metal não rodou; Gate 4 continua fechado.

## Iteração pós-`glmetal20`: estágios do slot 21 fora dos mutexes do censo e imagem `glmetal21`

Só compila até a próxima sessão, com o aparelho livre para o restante da
fila, sem trava tomada e sem boot por cima. A sessão da `glmetal20`
separou o travamento para dentro do slot 21, entre a linha `entered` e a
linha `returned`, mas esse trecho ainda guardava três pontos que o log não
separava: os bytes de origem, o destino entregue pelo chamador e o próprio
log de conclusão. O terceiro ponto é mais plausível do que parecia: o
`nbCensusLog` escreve por `NSLog` e depois toma os mutexes de problemas e
do journal, e a linha `entered` fica visível assim que o `NSLog` dela cai,
antes de qualquer um dos dois mutexes, portanto um bloqueio num deles
teria exatamente a mesma cara de uma cópia travada.

Implementado nas duas cópias do frontend, sem mudar a semântica provada
dos argumentos: o stub do `libraryData` loga só por `NSLog`, fora dos dois
mutexes, e o slot 21 separa os pontos com linhas de estágio distintas, na
ordem `entered`, uma passada somente de leitura sobre o intervalo de
origem (`source-ok`, com soma de conferência e primeiro e último byte), a
cópia em blocos logados de 512 bytes (`copy block i/N`), `copy-done` e só
então `returned`. A leitura da próxima sessão é direta: `entered` sem
`source-ok` nomeia a origem; `source-ok` sem o bloco 1 nomeia a escrita no
destino; blocos parando no meio nomeiam o intervalo do destino;
`copy-done` sem `returned` nomeia o caminho de retorno; e uma cópia que
agora completa nomeia os mutexes do censo que o stub não toma mais. O
intervalo limitado, a posição registrada e o valor devolvido são os
mesmos da `glmetal20`. A conformidade aprovou neste computador e a ordem
dos estágios e a ausência de `nbCensusLog` e de caminhada de pilha no stub
foram conferidas nas duas cópias, com o trecho do stub idêntico entre
elas. Não sabido até a sessão: qual dos três pontos trava, se o chamador
aceita os bytes do módulo e monta o grafo de stitching e se CoreImage e
SpriteKit passam a desenhar.

As duas cópias compilaram no desktop com o theos, SDK iPhoneOS 16.5, alvo
`arm64-apple-ios16.0` e `-O1`, 295 avisos em cada. O plug-in da cópia
`metal-wip`, que é a que sobe na imagem, tem 985.608 bytes e SHA-256
`de14c7ee769b681770f910523be7e57b83394a7fbbe6da1c0b6c0191b116e569`; o da
cópia `core`, só compilada, tem 965.096 bytes e SHA-256
`fda9632bce5a0025cca241bf7e18af04781e039b1c4aa06352e19b9ebfb19779`. O
ramdisk `glmetal-root21.apfs` tem 24.195.072 bytes e SHA-256
`489ac4b896b69fd49e19d1c52f38ca5ae093f8a6046ff4a50397e6499a148f2e`,
diferindo da árvore da `glmetal20` em exatamente um dos 505 arquivos, o
plug-in, com reextração idêntica. A imagem `xnu-troika-glmetal21.img`
está no desktop em
`~/Documentos/ios-sweet/metal-nativo-pregate4-rodada8-20261231/`, arquivo
novo, 53.164.032 bytes, SHA-256
`5b7d363e9359714ffc81a0674e637c4fb7e689ba53dfd36908d0d5818832e55e`, com
`restart_to=fastboot` confirmado dentro dela e o mesmo conjunto de
boot-args da `glmetal20`.

Fila curta da próxima sessão, só quando a fila, a trava e a liberação do
mantenedor permitirem, sem teste que dependa de interação dele, com
`fastboot boot` pela RAM, nenhuma partição escrita e nunca Android:
pré-voo com cópia em arquivo novo e hash dos dois lados, espaço conferido
e limpeza só de imagens próprias superadas, `restart_to=fastboot` dentro
da cópia e slot `b`; aba GPU primeiro e inteira, para o
`coreimage.software` nomear o ponto do travamento pelas linhas de estágio
do slot 21, com o grafo de stitching aparecendo se o pedido acontecer, ou
cair com causa nomeada; aba Metal em seguida, com o `metal.mem.room` por
último em abertura fresca depois de colhidos os demais resultados, MPS,
SceneKit e `metal.perf` com clock e temperatura durante a medição;
retorno ao fastboot, slot `b` conferido e liberação imediata da trava ao
terminar ou travar, sem segurar o aparelho para análise. Critério
pré-Gate 4 segue aberto e o Gate 4 continua fechado.

## Sessão `glmetal21` (2026-12-31, noite, aparelho pela trava)

Sessão curta na fila do mantenedor, Metal depois do modem e antes dos
demais, sem teste que dependa de interação dele. A trava atômica foi
adquirida às 22:19:14 -03 gravando frente, hora e imagem, e liberada às
22:36 -03 após retorno ao fastboot com slot `b` conferido e ausência da
trava conferida. Só `fastboot boot` pela RAM, nenhuma partição escrita e
nunca Android. Rota VM ao desktop pelo proxy Tailscale e desktop ao
MacBook pelo Tailscale com a mesma chave. A imagem foi copiada ao MacBook
com 53.164.032 bytes e SHA-256
`5b7d363e9359714ffc81a0674e637c4fb7e689ba53dfd36908d0d5818832e55e`
idênticos dos dois lados, `restart_to=fastboot` confirmado dentro da
cópia e disco com 2,6 GiB livres após a cópia, sem remoção nesta sessão.
Log filtrado em `logs/2026-12-31-pregate4-glmetal21-usb.log`, SHA-256
`4264bd7ec9a3fa7dcf91992378d2a517400a0d65bc516e30fdeb629bcd270cbe`.
Registro honesto de operação: uma captura serial de outra frente
(`fpcap.py`, rodando havia cerca de 1 h 21 min) dividia os bytes da
console USB e foi encerrada para a captura de tela funcionar; as
primeiras capturas falharam por isso e parte do log inicial pode ter
ficado dividida entre as duas leituras.

Visto no aparelho: boot estável com zero `hakios-guard` e zero
`MESA: error: mmap`. A aba GPU rodou primeiro e fechou `done` em
68 PASS, 3 FAIL, 3 CRASHED, 0 HUNG e 10 SKIP em 84 testes, com
progressão de um crash por abertura: `coreimage.software`,
`coreimage.default` e `spritekit.texture` caíram em SIGSEGV dentro do
slot 21, e `spritekit.view` falhou com 13 updates. Os estágios novos
nomearam o ponto exato nas três quedas, sempre igual: `libraryData`
entregue para `_ci_early_out`, slot 21 `entered` com `a` igual ao
`bitCodeOffset` 44.044 e `b` igual ao `bitCodeFileSize` 6.704,
`source-ok` com soma de conferência da origem, blocos 1 a 7 copiados
(3.584 de 6.704 bytes) e SIGSEGV no bloco 8, sem `copy-done` nem
`returned`. O destino entregue termina sempre a 3.840 bytes de uma
fronteira de página, portanto a escrita morre ao cruzar a página
seguinte ao destino: nem a origem nem os mutexes do censo são o
travamento da `glmetal19`/`glmetal20`, que era esta mesma escrita
morrendo sem linha de estágio. Nenhum grafo de stitching apareceu.

A aba Metal rodou em seguida e não fechou `done`: distintos somaram
102 PASS, 22 FAIL, 1 CRASHED e 4 SKIP em 129 testes. `metal.mps`,
`mps.histogram`, `mps.blur` e `mps.convolution` passaram e
`mps.scale` segue no SIGABRT conhecido. `metal.spritekit` segue preto,
`metal.scenekit` segue branco, `metal.perf.control` passou com
2,31 ms, `metal.perf.arrays` e `metal.perf.toon` falharam nos
limiares já classificados e o respring por jetsam repetiu após o
`metal.mem.room` com footprint de 2.573 MB, com o SpringBoard
terminado, sem os testes finais da aba.

Não sabido: por que o destino entregue pelo chamador só comporta
3.840 bytes até a fronteira de página se `b` pede 6.704, ou seja, se a
semântica do slot 21 não é cópia integral para `c`, se `c` aponta para
uma estrutura com espaço menor que o módulo, ou se o chamador espera
leitura parcial com retorno menor que `b` e repetição da chamada. A
próxima iteração off-line, com o aparelho livre para o restante da
fila, é rever a semântica provada dos argumentos contra esse limite de
página antes de copiar de novo, sem fingir capacidade. Critério
pré-Gate 4 segue não fechado, porque CoreImage e SpriteKit caíram em
SIGSEGV, a aba Metal não fechou `done` e houve respring; Gate 4
continua fechado.

## Iteração pós-`glmetal21`: slot 21 sem cópia para `c` e imagem `glmetal22`

Só compila até a próxima sessão, com o aparelho livre para o restante da
fila, sem trava tomada e sem boot por cima. A sessão da `glmetal21`
refutou a leitura de cópia integral do slot 21: `source-ok`, blocos 1 a 7
copiados (3.584 de 6.704 bytes) e SIGSEGV no bloco 8 nas três quedas,
porque o destino entregue termina 3.840 bytes antes de uma fronteira de
página, ou seja, `c` não é um buffer com espaço para os `b` bytes pedidos.
Nem a origem nem os mutexes do censo eram o travamento das
`glmetal19`/`glmetal20`; era esta mesma escrita morrendo sem linha de
estágio. A referência pública conferida (YuAo/MetalLibraryArchive, MIT,
nenhum código copiado) nomeia os slots 23, 24 e 25 em `0xb8`, `0xc0` e
`0xc8` como `setPosition`, `readBytes` e `getFileSize` do leitor de
arquivo, portanto os slots 21 e 22, em `0xa8` e `0xb0`, são virtuais
anteriores a esse trio e nenhum nome público os cobre.

O que a evidência sustenta agora é o par adquirir/liberar em volta dos
bytes do módulo: na `glmetal18` foram vinte pares 21/22, com retorno zero
tolerado todas as vezes e o chamador seguindo para a função seguinte, e o
slot 22 sempre com argumentos zerados, forma de liberação. A sonda desta
iteração não escreve nada em `c`: loga o deslocamento de `c` na página e
os primeiros oito qwords dele somente para leitura, como zero, inteiro
pequeno ou ponteiro com seu deslocamento de página, sem endereço no log,
e devolve ponteiro para os bytes reais carregados em `a`, limitado ao
comprimento carregado, com a posição registrada em `a+take` e recusa com
zero quando `a` passa do fim. Se o chamador analisar os bytes devolvidos e
o slot 22 os liberar, o grafo de stitching pode finalmente aparecer; se
ele esperava contagem ou leitura parcial para dentro de `c`, o log dos
qwords nomeia o que `c` realmente é e a sonda de leitura parcial é a
próxima. Nada é fingido: o ponteiro é para os bytes da própria função,
retidos por ela. Conformidade verde neste computador nas duas cópias, com
o trecho do stub idêntico entre elas. A alteração pré-existente em
`core/tools/metal/frontend-conformance-check.py` segue não tocada nem
incluída, como única modificação local fora deste commit.

As duas cópias compilaram no desktop com o theos, SDK iPhoneOS 16.5, alvo
`arm64-apple-ios16.0` e `-O1`, 295 avisos em cada. O plug-in da cópia
`metal-wip`, que é a que sobe na imagem, tem 985.640 bytes e SHA-256
`2494381f75437ff598d9aad66bdab73d93f9b38322a257163604868c890cdd96`; o da
cópia `core`, só compilada, tem 965.128 bytes e SHA-256
`9d05031b3b7a6b8479183bee6e20d1503b5c9f16f9a2cdd1eea0e68e47714fb2`. O
ramdisk `glmetal-root22.apfs` tem 24.195.072 bytes e SHA-256
`e667875b017de30ab3127971d43e12cf74c382696fca4f5b7d6df2325c6d5533`,
diferindo da árvore da `glmetal21` em exatamente um dos 505 arquivos, o
plug-in, com reextração idêntica. A imagem `xnu-troika-glmetal22.img`
está no desktop em
`~/Documentos/ios-sweet/metal-nativo-pregate4-rodada9-20261231/`, arquivo
novo, 53.164.032 bytes, SHA-256
`7f7c5357d573513e4169efaaa7222b076c8a12ba361875925127f8d4391f41aa`, com
`restart_to=fastboot` confirmado dentro dela e o mesmo conjunto de
boot-args da `glmetal21`.

Fila curta da próxima sessão, só quando a fila permitir, sem teste que
dependa de interação do mantenedor, com `fastboot boot` pela RAM, nenhuma
partição escrita e nunca Android: pré-voo com cópia em arquivo novo e
hash dos dois lados, espaço conferido e limpeza só de imagens próprias
superadas, `restart_to=fastboot` dentro da cópia e slot `b`; aba GPU
primeiro e inteira, para o `coreimage.software` nomear a semântica do
slot 21 pelo log dos qwords de `c` e pelo destino dos bytes devolvidos,
com o grafo de stitching aparecendo se o pedido acontecer, ou cair com
causa nomeada; aba Metal em seguida, com o `metal.mem.room` por último em
abertura fresca depois de colhidos os demais resultados, MPS, SceneKit e
`metal.perf` com clock e temperatura durante a medição; retorno ao
fastboot, slot `b` conferido e liberação imediata da trava ao terminar ou
travar, sem segurar o aparelho para análise. Não sabido até a sessão: se
o chamador aceita os bytes pelo ponteiro devolvido e monta o grafo, o que
`c` realmente é, e se CoreImage e SpriteKit passam a desenhar. Critério
pré-Gate 4 segue aberto e o Gate 4 continua fechado.

## Sessão `glmetal22` (2026-12-31, noite, aparelho pela trava)

Sessão curta com foco total do mantenedor nesta frente, sem teste que
dependa de interação dele. A trava atômica foi adquirida às 23:15:47 -03
gravando frente, hora e imagem, depois de o modem liberar, e liberada às
23:27:13 -03 após retorno ao fastboot com slot `b` conferido e ausência
da trava conferida. Só `fastboot boot` pela RAM, nenhuma partição escrita
e nunca Android. Rota VM ao desktop pelo proxy Tailscale e desktop ao
MacBook pelo Tailscale com a mesma chave. A imagem foi copiada ao MacBook
com 53.164.032 bytes e SHA-256
`7f7c5357d573513e4169efaaa7222b076c8a12ba361875925127f8d4391f41aa`
idênticos dos dois lados, `restart_to=fastboot` confirmado dentro da
cópia e disco com 1,9 GiB livres após a cópia; removidas só as imagens
próprias superadas `glmetal19` e `glmetal20`, com hash conferido antes,
mantidas `glmetal21` e `glmetal22`. Log filtrado em
`logs/2026-12-31-pregate4-glmetal22-usb.log`, SHA-256
`c5f0464421d69a3764763e60a6657bf12c484c41e2e85775a756fca30b30a605`.

Visto no aparelho: boot estável com zero `hakios-guard` e zero
`MESA: error: mmap`, e o job de boot removeu `gpucheck.log` e
`metalcheck.log`, com as duas abas partindo de zero marcadores. A aba GPU
rodou primeiro e inteira e fechou `done` em 69 PASS, 3 FAIL, 0 CRASHED,
2 HUNG e 10 SKIP em 84 testes. A sonda do slot 21 sem escrever em `c` e
devolvendo ponteiro para os bytes reais eliminou o SIGSEGV da
`glmetal21`: foram 20 pares de chamadas dos slots 21 e 22, com `c` sempre
a 256 bytes de deslocamento de página e forma de estrutura com
ponteiros, e nenhum grafo de stitching apareceu. CoreImage e SpriteKit
seguem sem desenhar: `coreimage.software` falhou preto,
`coreimage.default` ficou HUNG por 30,2 s e falhou preto,
`spritekit.texture` ficou HUNG por 26,2 s e falhou transparente e
`spritekit.view` falhou com 11 updates.

A aba Metal fechou `done` em 104 PASS, 23 FAIL, 2 CRASHED e 8 SKIP em
137 testes, com progressão por aberturas: `metal.mps`,
`mps.histogram`, `mps.blur` e `mps.convolution` passaram, `mps.scale`
segue no SIGABRT conhecido, `metal.scenekit` segue branco,
`metal.spritekit` ficou SKIP porque a aba GPU rodou primeiro no mesmo
processo, `metal.perf.control` passou com 2,32 ms com bracket térmico
durante a medição, `metal.perf.arrays` e `metal.perf.toon` falharam nos
limiares já classificados, o defeito sRGB/MSAA persistiu e o respring
por jetsam repetiu após o `metal.mem.room` com footprint de 2.572 MB,
que na abertura seguinte consta como marcador CRASHED antes do `done`.

Não sabido: por que o chamador aceita os bytes pelo ponteiro devolvido,
segue para as funções seguintes e mesmo assim não monta o grafo de
stitching nem desenha CoreImage e SpriteKit, ou seja, qual peça da
semântica dos slots 21 e 22 ou do caminho de desenho ainda falta. A
próxima iteração off-line é rever essa semântica contra o log dos qwords
de `c` e o HUNG de 30,2 s antes de copiar de novo, sem fingir
capacidade. Critério pré-Gate 4 segue não fechado, porque CoreImage e
SpriteKit não desenham, houve SIGABRT do `mps.scale` e respring, e o
SceneKit segue branco; Gate 4 continua fechado.

## Iteração pós-`glmetal22`: slot 21 preenche `c` q0/q1 e imagem `glmetal23`

Só compila até a próxima sessão, com o aparelho livre para o restante da
fila, sem trava tomada e sem boot por cima. A revisão dos qwords de `c`
na `glmetal22` nomeia a forma: nas 20 chamadas do slot 21, `c` esteve
sempre a 256 bytes de deslocamento de página, com `q0=q1=0` e
`q2`/`q3`/`q4` ponteiros constantes dentro de cada teste, e o ponteiro
devolvido no retorno não mudou nada, sem grafo de stitching, CoreImage
preto rápido no `coreimage.software` e HUNG de 30,2 s no
`coreimage.default` depois dos slots, não dentro deles. Como `c` é
gravável, a cópia da `glmetal21` escreveu 3.584 bytes nele antes da
fronteira de página, a leitura que cabe na evidência é estrutura de
saída a preencher com ponteiro e tamanho em `q0`/`q1`, com o retorno do
slot ignorado e o chamador seguindo com dados vazios nas
`glmetal18` e `glmetal22`.

A sonda desta iteração preenche exatamente `q0` e `q1`, só quando ambos
chegam zero, com ponteiro para os bytes reais carregados em `a` e o
tamanho limitado ao comprimento carregado, logando a forma antes e o
preenchimento, e mantém o retorno da `glmetal22` para mudar uma
variável só. Se o chamador analisar o módulo assim entregue, o grafo de
stitching pode finalmente aparecer e CoreImage e SpriteKit podem
desenhar; se `q0`/`q1` não forem ponteiro e tamanho, a queda ou o preto
inalterado nomeia isso. Nada é fingido: os bytes são os da própria
função, retidos por ela, e a recusa com `a` além do fim segue
devolvendo zero. Conformidade verde neste computador nas duas cópias,
com o trecho do stub idêntico entre elas. A alteração pré-existente em
`core/tools/metal/frontend-conformance-check.py` segue não tocada nem
incluída, como única modificação local fora deste commit.

As duas cópias compilaram no desktop com o theos, SDK iPhoneOS 16.5,
alvo `arm64-apple-ios16.0` e `-O1`, 295 avisos em cada. O plug-in da
cópia `metal-wip`, que é a que sobe na imagem, tem 985.640 bytes e
SHA-256
`571006fee4591a6c69667d575a02c785c94b4672fb8d173e8f16d404ab0fc2a8`; o
da cópia `core`, só compilada, tem 965.128 bytes e SHA-256
`69ca1189cd5c18c034a5e4edc1cb5f7f499fe32395ccf2de78dfe8b4d8e4c4a1`. O
ramdisk `glmetal-root23.apfs` tem 24.195.072 bytes e SHA-256
`0a59ddb70a4de321b0aed8b081d359c9a224a59375e2412f1bf72995283a4cc9`,
diferindo da árvore da `glmetal22` em exatamente um dos 505 arquivos, o
plug-in, com reextração idêntica. A imagem `xnu-troika-glmetal23.img`
está no desktop em
`~/Documentos/ios-sweet/metal-nativo-pregate4-rodada10-20261231/`,
arquivo novo, 53.164.032 bytes, SHA-256
`571083397f1d07b01c70466c5dfcfb62fbbb25a814ae3aed2f03fb960a0e9e8e`, com
`restart_to=fastboot` confirmado dentro dela e o mesmo conjunto de
boot-args da `glmetal22`.

Fila curta da próxima sessão, só quando a fila permitir, sem teste que
dependa de interação do mantenedor, com `fastboot boot` pela RAM,
nenhuma partição escrita e nunca Android: pré-voo com cópia em arquivo
novo e hash dos dois lados, espaço conferido e limpeza só de imagens
próprias superadas, `restart_to=fastboot` dentro da cópia e slot `b`;
aba GPU primeiro e inteira, para o `coreimage.software` nomear se o
preenchimento de `q0`/`q1` entrega o módulo, com o grafo de stitching
aparecendo se o pedido acontecer, CoreImage e SpriteKit desenhando ou
caindo com causa nomeada, e o HUNG do `coreimage.default` repetindo ou
não; aba Metal em seguida, com o `metal.mem.room` por último em
abertura fresca depois de colhidos os demais resultados, MPS, SceneKit
e `metal.perf` com clock e temperatura durante a medição; retorno ao
fastboot, slot `b` conferido e liberação imediata da trava ao terminar
ou travar, sem segurar o aparelho para análise. Não sabido até a
sessão: se `q0`/`q1` são ponteiro e tamanho, se o grafo aparece e se
CoreImage e SpriteKit desenham. Critério pré-Gate 4 segue aberto e o
Gate 4 continua fechado.

## Sessão `glmetal23` (2026-12-31, noite, aparelho pela trava)

Sessão curta sem teste que dependa de interação do mantenedor. A trava
atômica foi adquirida às 23:31:45 -03 gravando frente, hora e imagem, e
liberada ao fim da sessão após retorno ao fastboot com slot `b`
conferido e ausência da trava conferida. Só `fastboot boot` pela RAM,
nenhuma partição escrita e nunca Android. Rota VM ao desktop pelo proxy
Tailscale e desktop ao MacBook pelo Tailscale com a mesma chave. A
imagem foi copiada ao MacBook com 53.164.032 bytes e SHA-256
`571083397f1d07b01c70466c5dfcfb62fbbb25a814ae3aed2f03fb960a0e9e8e`
idênticos dos dois lados, `restart_to=fastboot` confirmado dentro da
cópia e disco com 1,7 GiB livres; removida só a imagem própria superada
`glmetal21`, com hash conferido antes, mantidas `glmetal22` e
`glmetal23`. Log filtrado em
`logs/2026-12-31-pregate4-glmetal23-usb.log`, SHA-256
`7480e1715313f4d9c9daa32977de3d3e507e1afb528046fe96d5d2b600c42281`.

Visto no aparelho: boot estável com zero `hakios-guard` e zero
`MESA: error: mmap`, e o job de boot removeu os logs das duas abas. A
aba GPU rodou primeiro e inteira e fechou `done` em 69 PASS, 3 FAIL, 0
CRASHED, 2 HUNG e 10 SKIP em 84 testes, os mesmos números da
`glmetal22`. O slot 21 preencheu `c` `q0`/`q1` nas 20 chamadas, com
ponteiro e tamanho dos módulos, sem queda e sem grafo de stitching
aparecer. CoreImage e SpriteKit seguem sem desenhar:
`coreimage.software` falhou preto, `coreimage.default` ficou HUNG por
30,1 s e falhou preto, `spritekit.texture` ficou HUNG por 26,2 s e
falhou transparente. Ou seja, preencher `q0`/`q1` não era a peça que
faltava, ou não sozinho: o chamador aceita o preenchimento e segue sem
montar o grafo.

A aba Metal fechou `done` em 104 PASS, 23 FAIL, 2 CRASHED e 8 SKIP em
137 testes, os mesmos números da `glmetal22`, com progressão por
aberturas: `metal.mps` passou, `mps.scale` segue no SIGABRT conhecido,
`metal.scenekit` segue branco, `metal.perf.control` passou com
2,30 ms numa abertura e o respring por jetsam repetiu após o
`metal.mem.room` com footprint de 2.573 MB, que na abertura seguinte
consta como marcador CRASHED antes do `done`.

Não sabido: qual peça da semântica dos slots 21 e 22 ou do caminho de
desenho ainda falta para o grafo aparecer, agora que retorno com
ponteiro, não escrever em `c` e preencher `q0`/`q1` foram todos
tolerados sem efeito visível. A próxima iteração off-line é rever o
par 21/22 contra essa tolerância total, incluindo a ordem
tamanho/ponteiro, um terceiro campo, ou o slot 22 como confirmação que
precisa responder algo, antes de copiar de novo, sem fingir
capacidade. Critério pré-Gate 4 segue não fechado, porque CoreImage e
SpriteKit não desenham, houve SIGABRT do `mps.scale` e respring, e o
SceneKit segue branco; Gate 4 continua fechado.

## Iteração pós-`glmetal23`: slot 22 confirma o span e imagem `glmetal24`

Só compila até a próxima sessão, sem trava tomada e sem boot por cima.
A revisão do par 21/22 contra a tolerância total achou a diferença que o
registro da sessão não nomeava: nas `glmetal18` e `glmetal22` o slot 22
sempre chegou com `a=b=c=0`, e na `glmetal23`, com `q0`/`q1`
preenchidos, ele chegou nas 20 chamadas com `a` e `b` ponteiros e `c`
igual ao tamanho do módulo. O chamador leu o preenchimento e montou a
chamada do slot 22 a partir dele; tolerância sem grafo não é ignorância
do span entregue. A leitura que cabe agora é o slot 22 como
confirmação, validação ou liberação do span, com o retorno `0` podendo
ser lido como falha e o módulo descartado antes de qualquer grafo, o
que também combina com o HUNG depois dos slots no `coreimage.default`:
nada trava dentro do par, o desenho é que não nasce. A ordem
tamanho/ponteiro e um terceiro campo ficam sem testar nesta rodada,
porque `q2`/`q3`/`q4` chegam como ponteiros constantes, não campos
vazios, e trocar a ordem entregaria um inteiro pequeno onde o chamador
agora prova ler ponteiro.

A sonda mantém o preenchimento de `q0`/`q1`, loga como os argumentos do
slot 22 se relacionam com o span entregue e com `q2`/`q3`/`q4`, só
relações e deslocamentos de página, sem endereços, e responde `1` só
quando o span devolvido confere com o entregue: confirmação nomeada de
bytes reais, sem fingir capacidade. Se o grafo aparecer, a peça era a
confirmação; se nada mudar com `confirming 1` no log, o retorno do slot
22 é ignorado e a falta está no caminho de desenho depois dos slots, que
a fila passa a capturar pelo censo inteiro de `native-metal:` na janela
do CoreImage, não só pelas linhas de `libraryData`. Conformidade verde
neste computador nas duas cópias, com o trecho do stub idêntico entre
elas. A alteração pré-existente em
`core/tools/metal/frontend-conformance-check.py` segue não tocada nem
incluída, como única modificação local fora deste commit.

As duas cópias compilaram no desktop com o theos, SDK iPhoneOS 16.5,
alvo `arm64-apple-ios16.0` e `-O1`, 295 avisos em cada. O plug-in da
cópia `metal-wip`, que é a que sobe na imagem, tem 985.640 bytes e
SHA-256
`e24038cb7431a702807b937da8c9c2e3251fb57dd41c53cf2cb63db984f1540e`; o
da cópia `core`, só compilada, tem 965.128 bytes e SHA-256
`3500d7197c02d8f379a67bd64c8aa03dec3db435e9ecc0d6584cc80eb95cd354`. O
ramdisk `glmetal-root24.apfs` tem 24.195.072 bytes e SHA-256
`a2c6a314862716d5f52ff106aca07e2c0bb16c6b1d763b76b6dce62c4cd4681c`,
diferindo da árvore da `glmetal23` em exatamente um dos 505 arquivos, o
plug-in, com reextração idêntica. A imagem `xnu-troika-glmetal24.img`
está no desktop em
`~/Documentos/ios-sweet/metal-nativo-pregate4-rodada11-20261231/`,
arquivo novo, 53.164.032 bytes, SHA-256
`5ff6027c25353736b1c9036d357c6041cccba2387581e326ca03e8f8fd2735aa`, com
`restart_to=fastboot` confirmado dentro dela e o mesmo conjunto de
boot-args da `glmetal23`.

Fila curta da próxima sessão, assim que a trava estiver livre, sem
teste que dependa de interação do mantenedor, com `fastboot boot` pela
RAM, nenhuma partição escrita e nunca Android: pré-voo com cópia em
arquivo novo e hash dos dois lados, espaço conferido e limpeza só de
imagens próprias superadas, `restart_to=fastboot` dentro da cópia e
slot `b`; aba GPU primeiro e inteira, com o censo inteiro de
`native-metal:` capturado na janela do CoreImage e do SpriteKit para
nomear o caminho de desenho depois dos slots, o grafo de stitching
aparecendo se o pedido acontecer e as relações do slot 22 no log; aba
Metal em seguida, com o `metal.mem.room` por último em abertura fresca
depois de colhidos os demais resultados, MPS, SceneKit e `metal.perf`
com clock e temperatura durante a medição; retorno ao fastboot, slot
`b` conferido e liberação imediata da trava ao terminar ou travar, sem
segurar o aparelho para análise. Não sabido até a sessão: se a
confirmação do slot 22 destrava o grafo e se CoreImage e SpriteKit
desenham. Critério pré-Gate 4 segue aberto e o Gate 4 continua fechado.

## Sessão `glmetal24` (2026-12-31, noite, aparelho pela trava)

Sessão curta sem teste que dependa de interação do mantenedor. A trava
atômica foi adquirida às 23:53:20 -03 gravando frente, hora e imagem, e
liberada ao fim da sessão após retorno ao fastboot com slot `b`
conferido e ausência da trava conferida. Só `fastboot boot` pela RAM,
nenhuma partição escrita e nunca Android. Rota VM ao desktop pelo proxy
Tailscale e desktop ao MacBook pelo Tailscale com a mesma chave. A
imagem foi copiada ao MacBook com 53.164.032 bytes e SHA-256
`5ff6027c25353736b1c9036d357c6041cccba2387581e326ca03e8f8fd2735aa`
idênticos dos dois lados, `restart_to=fastboot` confirmado dentro da
cópia e disco com 1,7 GiB livres; removida só a imagem própria superada
`glmetal22`, com hash conferido antes, mantidas `glmetal23` e
`glmetal24`. Log filtrado em
`logs/2026-12-31-pregate4-glmetal24-usb.log`, SHA-256
`e5149a80625b1529d4b089417efe2b1e0415bfa8488b75cd4b16f236f45431da`.

Visto no aparelho: boot estável com zero `hakios-guard` e zero
`MESA: error: mmap`, e o job de boot removeu os logs das duas abas. A
aba GPU rodou primeiro e inteira e fechou `done` em 69 PASS, 3 FAIL, 0
CRASHED, 2 HUNG e 10 SKIP em 84 testes, os mesmos números das
`glmetal22` e `glmetal23`. As relações do slot 22 fecharam a forma nas
20 chamadas, sempre igual: `b` é o ponteiro do span entregue, `c` é o
tamanho, `a` é outro ponteiro que não é `q2`, `q3` nem `q4`, e a
confirmação respondeu `1` nas 20. Mesmo assim nenhum grafo de stitching
apareceu e CoreImage e SpriteKit seguem sem desenhar:
`coreimage.software` falhou preto rápido, sem censo de pipeline nem de
draw da thread do CoreImage entre os slots e o resultado,
`coreimage.default` ficou HUNG por 30,2 s e falhou preto e
`spritekit.texture` ficou HUNG por 26,2 s e falhou transparente. Ou
seja, o retorno do slot 22 não era a peça que faltava, ou não sozinho:
o chamador recebe span e confirmação e mesmo assim não monta o grafo
nem desenha.

A aba Metal não fechou `done` nesta sessão: os distintos somaram 102
PASS, 24 FAIL, 2 CRASHED e 4 SKIP em 132 testes, com progressão por
aberturas e respring após o `metal.mem.room` com footprint de 2.571 MB,
`metal.mps` passando, `mps.scale` no SIGABRT conhecido,
`metal.scenekit` branco e `metal.perf.control` com 2,30 ms. A sessão
foi encerrada pelo fim da fila de reaberturas do roteiro, com retorno
ao fastboot e liberação imediata, sem segurar o aparelho para análise;
o `done` da aba Metal não é declarado sem ter sido visto.

Não sabido: o que `a` do slot 22 é, já que não é nenhum campo de `c`, e
qual peça depois dos slots falta para o grafo aparecer, agora que span
preenchido, span devolvido ao slot 22 e confirmação `1` foram todos
tolerados sem efeito visível. A próxima iteração off-line é rever `a`
como destino de cópia do span ou contexto do chamador e o caminho de
desenho depois dos slots, sem fingir capacidade. Critério pré-Gate 4
segue não fechado, porque CoreImage e SpriteKit não desenham, houve
SIGABRT do `mps.scale` e respring, a aba Metal não fechou `done` nesta
sessão e o SceneKit segue branco; Gate 4 continua fechado.

## Iteração pós-`glmetal24`: slot 22 copia o span para `a` e imagem `glmetal25`

Só compila até a próxima sessão, sem trava tomada e sem boot por cima.
A revisão de `a` do slot 22 contra as 20 chamadas da `glmetal24`
nomeia a forma: `b` é o span entregue, `c` é o tamanho e `a` é outro
ponteiro, que não é `q2`, `q3` nem `q4`, com deslocamento de página
sempre múltiplo de 512 (512, 1024, 2560, 3072 e 3584) e constante
dentro de cada teste depois da primeira chamada. Isso é forma de
buffer de destino reutilizado, não de estrutura de contexto pequena em
alinhamento arbitrário. Se o slot 22 é a cópia do span para `a`, o
`libraryData` materializando os bytes no buffer do chamador, responder
`1` sem copiar deixa o chamador analisando um destino vazio, o que
combina com o preto rápido sem censo de pipeline nem de draw depois
dos slots no `coreimage.software` e com o HUNG depois dos slots no
`coreimage.default` e no `spritekit.texture`: nada trava dentro do
par, o desenho é que não nasce.

A sonda loga a forma dos oito primeiros qwords de `a` só em leitura,
sem endereços, e copia `b` para `a` em blocos logados de 512 bytes,
só quando o span devolvido confere com o entregue, mantendo o retorno
`1` para mudar uma variável só. Queda nomeia a extensão de `a` bloco
a bloco; cópia completa com o grafo aparecendo nomeia a cópia; cópia
completa com o mesmo preto nomeia o caminho de desenho depois dos
slots, que a fila captura pelo censo inteiro de `native-metal:` na
janela do CoreImage e do SpriteKit. Nada é fingido: os bytes copiados
são os do próprio módulo da função, exatamente o span que o slot 21
entregou. Conformidade verde neste computador nas duas cópias, com o
trecho do stub idêntico entre elas. A alteração pré-existente em
`core/tools/metal/frontend-conformance-check.py` segue não tocada nem
incluída, como única modificação local fora deste commit.

As duas cópias compilaram no desktop com o theos, SDK iPhoneOS 16.5,
alvo `arm64-apple-ios16.0` e `-O1`, 295 avisos em cada. O plug-in da
cópia `metal-wip`, que é a que sobe na imagem, tem 985.688 bytes e
SHA-256
`cf62e6fc834713701a69e6d37cf434cbaa691f1751fec1a6474fa07a1f5f87d5`; o
da cópia `core`, só compilada, tem 965.176 bytes e SHA-256
`e6eed49c67b638dbe77152e1323b2db2b0f54756372956e93c24f842e647fcc9`. O
ramdisk `glmetal-root25.apfs` tem 24.195.072 bytes e SHA-256
`692718d4efc8ada417b2efa98b1ac5cc379e180d89f60e2982a86c380317f749`,
diferindo da árvore da `glmetal24` em exatamente um dos 505 arquivos,
o plug-in, com reextração idêntica. A imagem `xnu-troika-glmetal25.img`
está no desktop em
`~/Documentos/ios-sweet/metal-nativo-pregate4-rodada12-20270101/`,
arquivo novo, 53.164.032 bytes, SHA-256
`fd12137bae17dbf85803050f81b5c5533c20b30eda26e471e7cb407d5a516651`, com
`restart_to=fastboot` confirmado dentro dela e o mesmo conjunto de
boot-args da `glmetal24`.

Fila curta da próxima sessão, assim que a trava estiver livre, sem
teste que dependa de interação do mantenedor, com `fastboot boot` pela
RAM, nenhuma partição escrita e nunca Android: pré-voo com cópia em
arquivo novo e hash dos dois lados, espaço conferido e limpeza só de
imagens próprias superadas, `restart_to=fastboot` dentro da cópia e
slot `b`; aba GPU primeiro e inteira, com a forma de `a`, os blocos
da cópia e o censo inteiro de `native-metal:` capturados na janela do
CoreImage e do SpriteKit, o grafo de stitching aparecendo se o pedido
acontecer; aba Metal em seguida, com o `metal.mem.room` por último em
abertura fresca depois de colhidos os demais resultados, MPS, SceneKit
e `metal.perf` com clock e temperatura durante a medição; retorno ao
fastboot, slot `b` conferido e liberação imediata da trava ao terminar
ou travar, sem segurar o aparelho para análise. Não sabido até a
sessão: se `a` é destino de cópia do span, se o grafo aparece e se
CoreImage e SpriteKit desenham. Critério pré-Gate 4 segue aberto e o
Gate 4 continua fechado.

## Sessão `glmetal25` (2027-01-01, madrugada, aparelho pela trava)

Sessão curta sem teste que dependa de interação do mantenedor. A trava
atômica foi adquirida à 00:24:04 -03 gravando frente, hora e imagem, e
liberada ao fim da sessão após retorno ao fastboot com slot `b`
conferido e ausência da trava conferida. Só `fastboot boot` pela RAM,
nenhuma partição escrita e nunca Android. Rota VM ao desktop pelo proxy
Tailscale e desktop ao MacBook pelo Tailscale com a mesma chave. A
imagem foi copiada ao MacBook com 53.164.032 bytes e SHA-256
`fd12137bae17dbf85803050f81b5c5533c20b30eda26e471e7cb407d5a516651`
idênticos dos dois lados, `restart_to=fastboot` confirmado dentro da
cópia e disco com 1,7 GiB livres; removida só a imagem própria superada
`glmetal23`, com hash conferido antes, mantidas `glmetal24` e
`glmetal25`. Log filtrado em
`logs/2027-01-01-pregate4-glmetal25-usb.log`, SHA-256
`f047e03b575626db712e64f9000441c13356994fbc159ea09df3a511306fbf13`.

Visto no aparelho: boot estável com zero `hakios-guard` e zero
`MESA: error: mmap`, e o job de boot removeu os logs das duas abas. A
cópia do slot 22 completou nas 20 chamadas, sem queda: na primeira, os
oito qwords de `a` chegaram zero; nas seguintes, `a` já continha os
bytes do módulo anterior, ou seja, `a` é mesmo um buffer de destino
reutilizado que a cópia sobrescreve. A aba GPU rodou primeiro e
inteira e fechou `done` em 69 PASS, 5 FAIL, 0 CRASHED, 0 HUNG e 10
SKIP em 84 testes em 39,1 s, contra 69/3/0/2/10 em 96,1 s da
`glmetal24`: os dois HUNG viraram FAIL rápidos, sem espera de 30,2 s
nem de 26,2 s. CoreImage e SpriteKit seguem sem desenhar,
`coreimage.software` e `coreimage.default` pretos e
`spritekit.texture` transparente, e nenhum grafo de stitching
apareceu no censo. O caminho depois dos slots ganhou nome no log:
depois das oito funções, a criação de biblioteca é tentada e recusada
com `Metal library creation failed`, domínio `MTLLibraryErrorDomain`
código 3, `incompatible module, module was built for '_ci_early_out'
which is not compatible with the target (air64-apple-ios16.5.0)`, uma
vez em cada um dos três testes, junto do `Failed to load
'ci_filters_stitchable' Metal library`. Ou seja, com o destino
preenchido o chamador sai dos slots e tenta montar a biblioteca, e a
recusa mora no módulo entregue ou no alvo anunciado, não mais no par
21/22 sem efeito.

A aba Metal fechou `done` em 104 PASS, 23 FAIL, 2 CRASHED e 8 SKIP em
137 testes, os mesmos números das `glmetal22` e `glmetal23`, com
progressão por aberturas: `metal.mps` passou, `mps.scale` segue no
SIGABRT conhecido, `metal.scenekit` segue branco,
`metal.perf.control` passou com 2,30 ms e o respring por jetsam
repetiu após o `metal.mem.room` com footprint de 2.572 MB, que na
abertura seguinte consta como marcador CRASHED antes do `done`.

Não sabido: por que o módulo entregue é lido como construído para
`_ci_early_out` e incompatível com o alvo `air64-apple-ios16.5.0`, se
o span do slot 21 começa no ponto certo do módulo, se o destino `a`
esperava outra forma dos bytes, ou se o alvo anunciado pelo frontend
diverge do que a biblioteca espera. A próxima iteração off-line é
rever essa recusa contra o span entregue e o alvo, sem fingir
capacidade. Critério pré-Gate 4 segue não fechado, porque CoreImage e
SpriteKit não desenham, houve SIGABRT do `mps.scale` e respring, e o
SceneKit segue branco; Gate 4 continua fechado.

## Iteração pós-`glmetal25`: span interno do wrapper e imagem `glmetal26`

Só compila até a próxima sessão, sem trava tomada e sem boot por cima.
A revisão da recusa `incompatible module, module was built for
'_ci_early_out' which is not compatible with the target
(air64-apple-ios16.5.0)` contra o span entregue nomeia a forma: o span
começa com `0xde`, a magia do wrapper LLVM `0x0B17C0DE`, seguida do
offset e do tamanho do bitcode interno, como `core/tools/metallib.py`
lê cada módulo. Se o chamador ou o compilador espera o bitcode interno,
ler o wrapper como fluxo de bitcode nomeia o identificador do módulo
onde o alvo deveria estar, que é exatamente a recusa vista. As outras
suspeitas ficam separadas pelo log da sonda: início do span errado,
forma dos bytes e alvo anunciado pelo frontend.

A sonda entrega o span interno quando o cabeçalho do wrapper valida
dentro do módulo, mantendo cópia do slot 22, retorno e resto iguais
para mudar uma variável só, e loga offset e tamanho internos, os
primeiros bytes do span entregue e se ele carrega `air64` e onde.
Recusa repetida com `air64` presente no span interno nomeia o alvo
anunciado ou o caminho depois dos slots; grafo aparecendo nomeia a
forma do span. Nada é fingido: os bytes são os do próprio módulo,
desembrulhados pelo cabeçalho dele. Conformidade verde neste
computador nas duas cópias. A alteração pré-existente em
`core/tools/metal/frontend-conformance-check.py` segue não tocada nem
incluída, como única modificação local fora deste commit.

As duas cópias compilaram no desktop com o theos, SDK iPhoneOS 16.5,
alvo `arm64-apple-ios16.0` e `-O1`, 295 avisos em cada. O plug-in da
cópia `metal-wip`, que é a que sobe na imagem, tem 985.688 bytes e
SHA-256
`3560e078a5b8abfeeabbffce2234aabc24b0aff89bd582b8d1f5933e923498ff`; o
da cópia `core`, só compilada, tem 981.560 bytes e SHA-256
`bd8ed3c1a4746ab22952509f066ddb12efea20d22fdd6b60c745c499f5218c35`. O
ramdisk `glmetal-root26.apfs` tem 24.195.072 bytes e SHA-256
`a01ce1fbbe5084ddc8e37d57df4fa8590ed369c0241717d896fa9d8e51936741`,
diferindo da árvore da `glmetal25` em exatamente um dos 505 arquivos,
o plug-in, com reextração idêntica. A imagem `xnu-troika-glmetal26.img`
está no desktop em
`~/Documentos/ios-sweet/metal-nativo-pregate4-rodada13-20270101/`,
arquivo novo, 53.164.032 bytes, SHA-256
`5feeea8927bf72d21fec5c4000e579d5a02aed68aa5bf119275f84dc674dc0ac`, com
`restart_to=fastboot` confirmado dentro dela e o mesmo conjunto de
boot-args da `glmetal25`.

Fila curta da próxima sessão, assim que a trava estiver livre, sem
teste que dependa de interação do mantenedor, com `fastboot boot` pela
RAM, nenhuma partição escrita e nunca Android: pré-voo com cópia em
arquivo novo e hash dos dois lados, espaço conferido e limpeza só de
imagens próprias superadas, `restart_to=fastboot` dentro da cópia e
slot `b`; aba GPU primeiro e inteira, com wrapper, span interno,
`air64`, cópia do slot 22 e o censo inteiro de `native-metal:`
capturados na janela do CoreImage e do SpriteKit, o grafo de
stitching aparecendo se o pedido acontecer; aba Metal em seguida, com
o `metal.mem.room` por último em abertura fresca depois de colhidos os
demais resultados, MPS, SceneKit e `metal.perf` com clock e
temperatura durante a medição; retorno ao fastboot, slot `b` conferido
e liberação imediata da trava ao terminar ou travar, sem segurar o
aparelho para análise. Não sabido até a sessão: se a forma do span era
a recusa, se o grafo aparece e se CoreImage e SpriteKit desenham.
Critério pré-Gate 4 segue aberto e o Gate 4 continua fechado.

## Sessão `glmetal26` (2027-01-01, madrugada, aparelho pela trava)

Sessão curta sem teste que dependa de interação do mantenedor. A trava
atômica foi adquirida à 00:43:41 -03 gravando frente, hora e imagem, e
liberada ao fim da sessão após retorno ao fastboot com slot `b`
conferido e ausência da trava conferida. Só `fastboot boot` pela RAM,
nenhuma partição escrita e nunca Android. Rota VM ao desktop pelo proxy
Tailscale e desktop ao MacBook pelo Tailscale com a mesma chave. A
imagem foi copiada ao MacBook com 53.164.032 bytes e SHA-256
`5feeea8927bf72d21fec5c4000e579d5a02aed68aa5bf119275f84dc674dc0ac`
idênticos dos dois lados, `restart_to=fastboot` confirmado dentro da
cópia e disco com 1,9 GiB livres; removida só a imagem própria superada
`glmetal24`, com hash já registrado, mantidas `glmetal25` e
`glmetal26`. Log filtrado em
`logs/2027-01-01-pregate4-glmetal26-usb.log`, SHA-256
`f0df8044a76eda5bda0a81313428a7e6c56b221d39444429391e60b3011c53cc`.

Visto no aparelho: boot estável com zero `hakios-guard` e zero
`MESA: error: mmap`. O wrapper validou nas 20 chamadas do slot 21,
offset interno 20 em todas, span interno começando `42 43 c0 de` e
carregando `air64` perto do fim de cada módulo, e a cópia do slot 22
completou nas 20. Mesmo assim a recusa repetiu igual, uma vez em cada
um dos três testes: `incompatible module, module was built for
'_ci_early_out' which is not compatible with the target
(air64-apple-ios16.5.0)`. Ou seja, a forma do span, com ou sem wrapper,
não é a causa, ou não sozinha: o módulo interno carrega o alvo e o
compilador segue lendo o identificador da função onde o alvo deveria
estar. A aba GPU fechou `done` em 69 PASS, 5 FAIL, 0 CRASHED, 0 HUNG e
10 SKIP em 84 testes em 38,6 s, os mesmos números da `glmetal25`, com
CoreImage preto, SpriteKit transparente e nenhum grafo de stitching.

A aba Metal fechou `done` em 104 PASS, 23 FAIL, 2 CRASHED e 8 SKIP em
137 testes, os mesmos números das `glmetal22`, `glmetal23` e
`glmetal25`, com progressão por aberturas: `metal.mps` passou,
`mps.scale` segue no SIGABRT conhecido, `metal.scenekit` segue branco,
`metal.perf.control` passou com 2,31 ms e o respring por jetsam
repetiu após o `metal.mem.room` com footprint de 2.574 MB.

Não sabido: por que o compilador lê `_ci_early_out` como alvo se o span
interno carrega `air64`, se o alvo anunciado pelo frontend, família ou
perfil do device, diverge do que a biblioteca espera, ou se falta um
campo no objeto `libraryData` emulado, hash, nome ou outro slot, que o
caminho de criação consulta antes de montar o módulo. A próxima
iteração off-line é rever a recusa contra o alvo anunciado e os campos
do objeto, sem fingir capacidade. Critério pré-Gate 4 segue não
fechado, porque CoreImage e SpriteKit não desenham, houve SIGABRT do
`mps.scale` e respring, e o SceneKit segue branco; Gate 4 continua
fechado.

## Iteração pós-`glmetal26`: alvo anunciado no objeto e imagem `glmetal27`

Só compila até a próxima sessão. A recusa nomeia `_ci_early_out`, a
primeira função, onde o triple do módulo deveria estar, e o span
interno carrega `air64` perto do fim, provado na `glmetal26`. O campo
de objeto depois dos bytes no objeto `MTLLibraryData` emulado carregava
o nome da função; se o chamador lê esse campo onde o alvo do módulo
pertence, o erro é exatamente o visto. A sonda muda uma variável só:
esse campo passa a anunciar `air64-apple-ios16.5.0`, o alvo verdadeiro
do módulo carregado, mantendo span interno, cópia do slot 22 e resto
iguais. Recusa mudando ou sumindo nomeia o campo; recusa igual mata
essa leitura e aponta para os campos seguintes do objeto ou para o
caminho depois dos slots. Conformidade verde neste computador nas duas
cópias e a alteração pré-existente em
`core/tools/metal/frontend-conformance-check.py` segue fora.

As duas cópias compilaram no desktop com o theos, SDK iPhoneOS 16.5,
alvo `arm64-apple-ios16.0` e `-O1`, 295 avisos em cada. O plug-in da
cópia `metal-wip` tem 985.688 bytes e SHA-256
`b6f2a2547fe31cacf0511f64f5630927ae3faea852791b98e512de8731ec7e79`; o
da cópia `core`, só compilada, tem 981.560 bytes e SHA-256
`a1df72e606477bcd11b471de2cbcf6fb85a0b8b88f0b55ef0a7f52e3efc37d68`. O
ramdisk `glmetal-root27.apfs` tem 24.195.072 bytes e SHA-256
`0d3a7dffa961b852f9b73da78e75a741a3b520518f62f4ad2eab2622b8d6ae3f`,
diferindo da árvore da `glmetal26` em exatamente um dos 505 arquivos,
o plug-in, com reextração idêntica. A imagem `xnu-troika-glmetal27.img`
está no desktop em
`~/Documentos/ios-sweet/metal-nativo-pregate4-rodada14-20270101/`,
arquivo novo, 53.164.032 bytes, SHA-256
`fd9376c5751131f12fa7c7d83b0e7b794eefca25957a49189bf7757e4dcf6d7e`, com
`restart_to=fastboot` confirmado dentro dela. Fila curta igual à da
`glmetal26`: trava, pré-voo com hash dos dois lados e limpeza só de
imagem própria superada, aba GPU inteira primeiro, aba Metal com
`metal.mem.room` por último em abertura fresca, retorno ao fastboot
slot `b` e liberação imediata. Critério pré-Gate 4 aberto e Gate 4
fechado.

## Sessão `glmetal27` (2027-01-01, madrugada, aparelho pela trava)

Sessão curta sem teste que dependa de interação do mantenedor. A trava
atômica foi adquirida à 01:06:43 -03 gravando frente, hora e imagem, e
liberada ao fim após retorno ao fastboot com slot `b` conferido. Só
`fastboot boot` pela RAM, nenhuma partição escrita e nunca Android. A
imagem foi copiada ao MacBook com 53.164.032 bytes e SHA-256
`fd9376c5751131f12fa7c7d83b0e7b794eefca25957a49189bf7757e4dcf6d7e`
idênticos dos dois lados, `restart_to=fastboot` confirmado dentro da
cópia e disco com 1,9 GiB livres; removida só a imagem própria superada
`glmetal25`, com hash já registrado, mantidas `glmetal26` e
`glmetal27`. Log filtrado em
`logs/2027-01-01-pregate4-glmetal27-usb.log`.

Visto no aparelho: a recusa `incompatible module` sumiu, zero
ocorrências, e o CoreImage desenhou pela primeira vez nesta frente:
`coreimage.software` PASS e `coreimage.default` PASS, inversão de
vermelho em ciano nos dois caminhos. O campo do objeto
`MTLLibraryData` emulado depois dos bytes era mesmo lido onde o alvo do
módulo pertence, e anunciar o alvo verdadeiro destravou a criação da
biblioteca. A aba GPU fechou `done` em 71 PASS, 3 FAIL, 0 CRASHED,
0 HUNG e 10 SKIP em 84 testes em 39,1 s, contra 69/5/0/0/10 da
`glmetal26`. As três falhas são `es1.fbo.d24s8` e os dois testes do
SpriteKit: `spritekit.view` com 12 chamadas de atualização em 1,1 s e
`spritekit.texture` transparente. Ou seja, CoreImage fechou e o
SpriteKit segue sem desenhar, agora sem a recusa de módulo no caminho,
portanto a causa dele é outra e nomeável na próxima iteração.

A aba Metal fechou `done` em 103 PASS, 23 FAIL, 3 CRASHED e 8 SKIP em
137 testes, com progressão por aberturas: `metal.mps` passou,
`mps.scale` segue no SIGABRT conhecido, `metal.scenekit` segue branco
e o respring por jetsam repetiu após o `metal.mem.room`. Critério
pré-Gate 4 segue não fechado, porque o SpriteKit não desenha, houve
SIGABRT do `mps.scale` e respring, e o SceneKit segue branco; Gate 4
continua fechado. Próxima iteração off-line: nomear a causa do
SpriteKit no log desta sessão antes de nova imagem.

## Iteração pós-`glmetal27`: sonda dos bindings do Jet e imagem `glmetal28`

Só compila até a próxima sessão. O log da `glmetal27` separa o
SpriteKit do CoreImage: o pipeline `FastSingle` é válido e usado, o
draw indexado sai com viewport e scissor postos, mas os bindings do
draw estão vazios, sem buffer, textura, sampler ou bytes ligados no
encoder, e o descriptor do pipeline não carrega atributos de vértice,
portanto o shader espera os dados por buffers diretos que nunca
chegam. O censo de bindings não é o defeito: draws de outros
frameworks no mesmo log carregam bindings nomeados, e o do Jet é o
único vazio. Também não há no log pedido de argument encoder, recusa
de seletor nem alocação nomeada do Jet além do buffer de índices e
dos alvos do passe. Ou seja, o Jet entrega os bindings por um caminho
que este frontend não vê, ou não entrega porque condicionou a entrega
a algo que respondemos diferente, e a sonda desta iteração nomeia o
caminho sem fingir capacidade.

A sonda, nas duas cópias do frontend, censura com chamador, de forma
limitada: as primeiras chamadas de cada tipo de binding por estágio,
buffer, textura, sampler, bytes e offset; `useResource` e
`useResources` de render e compute e `useHeap`/`useHeaps`, que antes
eram silenciosos; cada seletor `set*`, `use*` ou `draw*` que um
chamador pergunta ao encoder e não recebe, uma vez por seletor, que é
a forma de uma entrega condicionada a SPI ausente; e uma linha por
sítio de alocação de buffer e textura, para separar nunca alocou de
alocou e não ligou. Os seletores públicos de binding que o encoder
não respondia passam a responder encaminhando para a mesma chamada da
bridge da forma singular: texturas e samplers no plural nos dois
estágios, sampler com clamp de LOD nos dois estágios e buffers de
vértice com `attributeStrides`. Pedidos de argument encoder por
argumentos e de indirect command buffer, antes `nil` silencioso,
passam a ser recusados com censo e chamador. Nada muda de resultado:
bindings seguem para a bridge como antes, `useResource`/`useHeap`
seguem sem efeito porque os recursos são retidos pelo command buffer,
e seletor ausente segue respondendo `NO`. Conformidade verde neste
computador nas duas cópias, e a alteração pré-existente em
`core/tools/metal/frontend-conformance-check.py` segue fora.

As duas cópias compilaram no desktop com o theos, SDK iPhoneOS 16.5,
alvo `arm64-apple-ios16.0` e `-O1`, 289 avisos em cada, seis a menos
que na `glmetal27` porque os seletores novos fecharam avisos de
protocolo. O plug-in da cópia `metal-wip` tem 1.035.432 bytes e
SHA-256
`8301f48474d2fca54c9dae923dda57631d35b905ea6702ba31da47129d110147`; o
da cópia `core`, só compilada, tem 1.014.920 bytes e SHA-256
`b25a061af818910a4e3c074ba1eaa6304adb60fa202879f4f3096ce0231b3adc`. O
ramdisk `glmetal-root28.apfs` tem 24.203.264 bytes e SHA-256
`c1ed438f5d7d41143df78f6cb8d62c97316d6d420c18172204d74b5c2ba4cc6e`,
diferindo da árvore da `glmetal27` em exatamente um dos 505 arquivos,
o plug-in, com reextração idêntica. A imagem `xnu-troika-glmetal28.img`
está no desktop em
`~/Documentos/ios-sweet/metal-nativo-pregate4-rodada15-20270101/`,
arquivo novo, 53.172.224 bytes, SHA-256
`c7ea320e3943df860296880755f5e6c712cd2f335422caf052dd59c4a3046210`, com
`restart_to=fastboot` confirmado dentro dela. Fila curta igual à da
`glmetal27`: trava, pré-voo com hash dos dois lados e limpeza só de
imagem própria superada, aba GPU inteira primeiro com o censo
`binding probe` capturado na janela do SpriteKit, aba Metal com
`metal.mem.room` por último em abertura fresca, retorno ao fastboot
slot `b` e liberação imediata. Não sabido até a sessão: por onde o
Jet entrega os bindings, ou se ele nem aloca o que deveria ligar.
Critério pré-Gate 4 aberto e Gate 4 fechado.

## Sessão `glmetal28` (2027-01-01, madrugada, aparelho pela trava)

Sessão curta sem teste que dependa de interação do mantenedor. A trava
atômica foi adquirida à 01:30:15 -03 gravando frente, hora e imagem, e
liberada ao fim após retorno ao fastboot com slot `b` conferido e
ausência da trava conferida. Só `fastboot boot` pela RAM, nenhuma
partição escrita e nunca Android. A imagem foi copiada ao MacBook com
53.172.224 bytes e SHA-256
`c7ea320e3943df860296880755f5e6c712cd2f335422caf052dd59c4a3046210`
idênticos dos dois lados, `restart_to=fastboot` confirmado dentro da
cópia e disco com 1,8 GiB livres; removida só a imagem própria
superada `glmetal26`, com hash conferido antes, mantidas `glmetal27`
e `glmetal28`. Log filtrado em
`logs/2027-01-01-pregate4-glmetal28-usb.log`, SHA-256
`156057703a630132d3af9cc002160b9ee4e57d32208d530e8a3b6598e53dcc70`.

Visto no aparelho: boot estável com zero `hakios-guard` e zero
`MESA: error: mmap`. A aba GPU fechou `done` em 71 PASS, 3 FAIL,
0 CRASHED, 0 HUNG e 10 SKIP em 84 testes em 38,4 s, os mesmos números
da `glmetal27`, com `coreimage.software` e `coreimage.default` PASS e
as três falhas `es1.fbo.d24s8`, `spritekit.view` com 12 updates em
1,0 s e `spritekit.texture` transparente. A sonda nomeou o caminho do
Jet por eliminação provada: ele aloca, com sítios nomeados no censo,
uma textura pequena, um buffer de 120 bytes e a textura do alvo, mas
não faz nenhuma chamada de binding no encoder, nenhuma pergunta por
seletor ausente, nenhum `useResource`/`useHeap` e nenhum pedido de
argument encoder ou indirect command buffer, em nenhuma abertura. Ou
seja, a entrega dos bindings não passa por seletor do encoder que
este frontend veja, nem foi condicionada a um SPI que faltava, porque
os seletores públicos novos também não foram chamados pelo Jet. Os
draws `FastSingle` seguem com pipeline válido e bindings vazios.

A aba Metal não fechou `done` nesta sessão pelo roteiro de
reaberturas, que gastou as aberturas depois do respring; os resultados
distintos são 103 PASS, 23 FAIL, 3 CRASHED e 4 SKIP em 133 testes,
com `metal.mps`, `mps.histogram`, `mps.blur` e `mps.convolution`
passando, `mps.scale` no SIGABRT conhecido, `metal.scenekit` branco,
`metal.spritekit` falhando, `metal.perf.control` com 2,32 ms na
abertura quente e 8,01 ms nas frias seguintes, e respring por jetsam
após o `metal.mem.room` com footprint de 2.573 MB. Critério pré-Gate 4
segue não fechado, porque o SpriteKit não desenha, houve SIGABRT do
`mps.scale` e respring, e o SceneKit segue branco; Gate 4 continua
fechado. Próxima iteração off-line: rever como o Jet entrega bindings
fora dos seletores do encoder, a começar pelo conteúdo e pelo uso do
buffer de 120 bytes que ele aloca e pelo que o shader `FastSingle`
espera receber, sem fingir capacidade.

## Iteração pós-`glmetal28`: uso do buffer de 120 bytes, reflexão do `FastSingle` e imagem `glmetal29`

Só compila até a próxima sessão. A revisão do log da `glmetal28`
separa duas coisas que o censo anterior misturava. Primeiro, o censo de
alocação era uma vez por sítio: o buffer de 120 bytes alocado em
`Jet+ff2c` pode ser o `indexBuffer` dos draws, mas o mesmo sítio pode
ter alocado outros buffers depois sem linha nova, portanto a identidade
do buffer de 120 bytes com o buffer de índices não está provada.
Segundo, o pipeline `FastSingle` é criado com `options=3`, pedindo
reflexão, e este frontend responde `nil`; `vertexAttributes` e
`stageInputAttributes` da função respondem vazios. Ou seja, o Jet pede
a descrição dos argumentos que deveria ligar e recebe nenhuma, o que é
consistente com ele não alocar nem ligar buffer, textura ou sampler de
dados, e ainda assim desenhar com o pipeline válido e os índices.

A sonda, nas duas cópias do frontend, sem fingir capacidade: toda
alocação pequena e toda alocação do Jet ganha linha com o id estável do
objeto, tamanho, options e chamador, para o `indexBuffer` do draw ser
amarrado a exatamente uma alocação; `contents`, `didModifyRange:` e
`gpuAddress` de buffer pequeno do Jet são censurados com id e chamador,
nomeando o uso do buffer de 120 bytes; `replaceRegion` da textura do
Jet é censurado com formato e região; o draw indexado sem bindings
loga o conteúdo `uint16` do buffer de índices, com tamanho, options,
sítio de alocação, não zeros e máximo; perguntas de
`vertexAttributes`, `stageInputAttributes` e
`functionConstantsDictionary` do `FastSingle` são censuradas com o
chamador; e a criação do pipeline `FastSingle` loga options, reflexão
pedida e respondida `nil`, tamanho do módulo carregado e as strings de
metadados imprimíveis do próprio módulo que nomeiam argumentos, tipos e
recursos, sem inventar índices que só a reflexão verdadeira daria.
Nada muda de resultado: bindings seguem para a bridge como antes e a
reflexão segue `nil`, agora nomeada no caminho do Jet. Conformidade
verde neste computador nas duas cópias, e a alteração pré-existente em
`core/tools/metal/frontend-conformance-check.py` segue fora.

As duas cópias compilaram no desktop com o theos, SDK iPhoneOS 16.5,
alvo `arm64-apple-ios16.0` e `-O1`, 289 avisos em cada. O plug-in da
cópia `metal-wip` tem 1.036.624 bytes e SHA-256
`45d8a7fdfbaf1505a9e3f354f2b99886ef4236e6ffdfa71d509132344c716e20`; o
da cópia `core`, só compilada, tem 1.032.496 bytes e SHA-256
`cece6eb1b4dc074bda551b6f80917ae686e318789e4cf89f1b25e91f99207f19`. O
ramdisk `glmetal-root29.apfs` tem 24.207.360 bytes e SHA-256
`f5d6e3c4edb3364c1d89c395392d2f8fa4b6243c3f99204bf4024fc4e6ea2b8e`,
diferindo da árvore da `glmetal28` em exatamente um dos 505 arquivos,
o plug-in, com reextração idêntica. A imagem `xnu-troika-glmetal29.img`
está no desktop em
`~/Documentos/ios-sweet/metal-nativo-pregate4-rodada16-20270101/`,
arquivo novo, 53.176.320 bytes, SHA-256
`48a5097070fb30c377ae1ab7cc648e1994099264d7384ba61be2433463d7a92a`, com
`restart_to=fastboot` confirmado dentro dela. Fila curta igual à da
`glmetal28`: trava, pré-voo com hash dos dois lados e limpeza só de
imagem própria superada, aba GPU inteira primeiro com o censo
`jet probe` capturado na janela do SpriteKit, aba Metal com o
`metal.mem.room` por último em abertura fresca, retorno ao fastboot
slot `b` e liberação imediata. Não sabido até a sessão: se o buffer de
120 bytes é o de índices, o que ele contém, e quais argumentos o
módulo do `FastSingle` declara. Critério pré-Gate 4 aberto e Gate 4
fechado.

## Sessão `glmetal29` (2027-01-01, madrugada, aparelho pela trava)

Sessão curta sem teste que dependa de interação do mantenedor. A trava
atômica foi adquirida à 01:55:16 -03 gravando frente, hora e imagem, e
liberada ao fim após retorno ao fastboot com slot `b` conferido e
ausência da trava conferida às 02:08 -03. Só `fastboot boot` pela RAM,
nenhuma partição escrita e nunca Android. A imagem foi copiada ao
MacBook com 53.176.320 bytes e SHA-256
`48a5097070fb30c377ae1ab7cc648e1994099264d7384ba61be2433463d7a92a`
idênticos dos dois lados, `restart_to=fastboot` confirmado dentro da
cópia e disco com 1,9 GiB livres depois da limpeza; removida só a
imagem própria superada `glmetal27`, com hash conferido antes, mantidas
`glmetal28` e `glmetal29`. Log filtrado em
`logs/2027-01-01-pregate4-glmetal29-usb.log`, SHA-256
`5f76ae5e6e5fd20e03ea5fcbc8fa444c3c33ca819e15ca0853c9605627be6ec2`.

Visto no aparelho: boot estável com zero `hakios-guard` e zero
`MESA: error: mmap`. A aba GPU fechou `done` em 70 PASS, 4 FAIL,
0 CRASHED, 0 HUNG e 10 SKIP em 84 testes em 39,4 s, com
`coreimage.software` e `coreimage.default` PASS e as falhas
`es1.fbo.d24s8`, `scenekit.default`, `spritekit.view` com 6 updates em
1,2 s e `spritekit.texture` transparente. A sonda resolveu a identidade
do buffer de 120 bytes: ele é o `indexBuffer` dos draws `FastSingle`,
com palavras `uint16` de quads `0,1,2, 2,3,0` até o vértice 39, 58 não
zeros e máximo 39, e `contents` dele é acessado pelo Jet e pelo
SpriteKit. O Jet também aloca e acessa via `contents` buffers de dados
de 640, 320 e 160 bytes pelo SpriteKit, e faz `replaceRegion` da
textura pequena e da textura de texto, mas nenhum desses buffers ou
texturas aparece ligado no draw, que segue com bindings vazios. Ou
seja, os dados existem e são preenchidos; a entrega ao encoder é que
não acontece. No mesmo caminho, o Jet cria o pipeline `FastSingle` com
`options=3` pedindo reflexão, recebe `nil`, pergunta
`vertexAttributes`, `stageInputAttributes` e
`functionConstantsDictionary` da função de vértice e recebe vazios; as
strings de metadados interessantes do módulo carregado não apareceram
no filtro da sonda. Isso mantém a hipótese de trabalho de que, sem a
descrição dos argumentos, o Jet não sabe o que ligar, mas não a prova:
os buffers de dados são alocados e preenchidos mesmo assim.

A aba Metal fechou `done` em 104 PASS, 23 FAIL, 2 CRASHED e 8 SKIP em
137 testes, com `metal.mps`, `mps.histogram`, `mps.blur` e
`mps.convolution` passando, `mps.scale` no SIGABRT conhecido,
`metal.scenekit` branco, `metal.spritekit` falhando,
`metal.perf.control` com 2,31 ms na abertura quente e 8,01 ms na fria
seguinte, e respring por jetsam após o `metal.mem.room` com footprint
de 2.573 MB, que é o segundo marcador CRASHED. Critério pré-Gate 4
segue não fechado, porque o SpriteKit não desenha, houve SIGABRT do
`mps.scale` e respring, e o SceneKit segue branco; Gate 4 continua
fechado. Próxima iteração off-line: implementar reflexão honesta do
pipeline e dos atributos da função a partir dos metadados AIR reais do
módulo carregado, sem inventar índices, ou nomear por que ela não pode
ser derivada neste caminho, e só então medir se o Jet passa a ligar os
buffers de 640, 320 e 160 bytes e a textura que ele já aloca.

## Rodada off-line pós-`glmetal29`: reflexão dos metadados AIR e imagem `glmetal30`

Sem aparelho, sem trava e sem abrir o Gate 4. A reflexão que o Jet
pediu na `glmetal29` e recebeu `nil`/vazia agora é derivada dos
metadados AIR reais do módulo que cada função já carrega, sem inventar
índice nenhum. O extrator novo, `core/tools/metal/bridge/NBAirReflection.h`,
lê o nó de entrada (`air.vertex`/`air.fragment`/`air.kernel`/`air.visible`)
com o leitor AIR MIT do próprio repo (`core/tools/mesa/air/air_bitcode.c`,
`air_module.c` e `air_layout.c`, Darwin on redwood contributors, nenhum
código copiado de fora) e devolve como dados planos: argumentos
`air.buffer`/`air.indirect_buffer`/`air.texture`/`air.sampler` com o
índice de `air.location_index` (o slot `[[buffer(n)]]`/`[[texture(n)]]`/
`[[sampler(n)]]`), acesso dos keys `air.read`/`air.write`/`air.sample`,
nome e tipo de `air.arg_name`/`air.arg_type_name`, tamanho e alinhamento
de `air.arg_type_size`/`air.arg_type_align_size` quando presentes e do
layout do módulo quando não, tipo de textura e do texel do nome do tipo
(`texture2d<float, sample>` e parentes); atributos
`air.vertex_input`/`air.fragment_input`/`air.stage_in` com o índice
`[[attribute(n)]]`, tipo e `air.arg_unused`; e constantes de
`!air.function_constants` com nome, tipo, índice e o `i1` final como
`required`. Campo que o metadado não carrega fica no valor que diz isso
(nome vazio, `MTLDataTypeNone`, tamanho zero) e é nomeado em nota;
módulo que não parseia ou sem o entry point pedido é recusado com o
motivo. Para o leitor linkar no plug-in sem árvore do Mesa, entrou um
shim mínimo em `core/tools/metal/bridge/air-compat/` (`util/macros.h`,
`util/u_math.h`, `util/ralloc.h` e `ralloc.c` com a semântica de árvore
que o leitor usa, escrita dos sítios de chamada). As receitas que
compilam o frontend (`core/userland/build.sh` no `METAL=vk`,
`core/tools/metal/test-ramdisk.sh`, `core/tools/metal/metalvk-plugin-test.sh`
e `metal-wip/build-scripts/build-native-metal-frontend.py`) passaram a
compilar os três `.c` do leitor e o `ralloc.c` como objetos C próprios,
porque o `clang++` lê `.c` como C++ e `-std=c++17` recusa entrada C na
mesma invocação.

Nas duas cópias do frontend, `vertexAttributes`,
`stageInputAttributes` e `functionConstantsDictionary` respondem dessa
extração, com cache por função e linha de censo nomeando argumentos,
atributos, constantes e notas uma vez por função, ou a recusa com o
motivo. A criação de pipeline render e compute preenche a reflexão
quando o chamador passa o ponteiro, inclusive nos handlers assíncronos
com reflexão, que antes entregavam `nil`; o resumo do pipeline passou a
dizer `reflectionrequested-answered` ou `reflectionrequested-refused`.
Os objetos entregues são subclasses dinâmicas das classes reais do
Metal (`MTLArgument`, `MTLVertexAttribute`, `MTLAttribute`,
`MTLFunctionConstant`, `MTLRenderPipelineReflection`,
`MTLComputePipelineReflection`) com os getters deste frontend copiados,
valores em dicionário associado e protocolos `MTLBinding` e parentes
declarados, para `isKindOfClass:` e `conformsToProtocol:` verem a
classe real. Limite nomeado: `bufferStructType` e `bufferPointerType`
ainda respondem `nil`, porque os membros da struct não são derivados
nesta rodada; argumento buffer de struct aparece no censo com
`(structType-nil)`. Argument encoder segue recusado por nome, tier 0.

Teste de host novo, `core/tools/metal/air-reflection-test.cpp`, sobre
dois módulos montados com `llvm-as` dos fixtures do repo
(`core/tools/air/argbuf_direct.ll` e o novo
`core/tools/air/reflection_vertex.ll`): o fragmento devolve buffer 0
`params` com tamanho e alinhamento 4, samplers 0 e 1 e texturas 0 e 1
2D float, todos nomeados; o vértice devolve atributos 0 `position`
float4 ativo, 1 `texcoord` float2 não usado e 3 `color` float4 ativo,
buffer 2 `mvp` float4x4 de 64 bytes com alinhamento 16 e a constante
`mode` uint índice 0 requerida; nome de entry point que o módulo não
carrega é recusado. Todos os checks passaram neste computador.
Conformidade do frontend verde nas duas cópias e `docs-check` aprovado
em 59 páginas e 149 links; a alteração pré-existente em
`core/tools/metal/frontend-conformance-check.py` segue fora.

Só compila nesta rodada: as duas cópias compilaram no desktop com o
theos, SDK iPhoneOS 16.5, alvo `arm64-apple-ios16.0` e `-O1`, 289
avisos em cada. O plug-in da cópia `metal-wip` tem 1.183.192 bytes e
SHA-256 `376f080719532d923c51fb0ba111c60225b7d28e33ad7e7a2927db36ad956c6f`;
o da cópia `core`, só compilada, tem 1.162.496 bytes e SHA-256
`154327b8956258523091acfecdf61eed7dae10e650fe9521bb8b2ceb18f9266e`. O
ramdisk `glmetal-root30.apfs` tem 24.248.320 bytes e SHA-256
`131f2d4e662ada7e60cc695f0246e69503c26fc61f148769e6a9553da2fba1fe`,
diferindo da árvore da `glmetal29` em exatamente um dos 505 arquivos,
o plug-in, com reextração idêntica. A imagem `xnu-troika-glmetal30.img`
está no desktop em
`~/Documentos/ios-sweet/metal-nativo-pregate4-rodada17-20270101/`,
arquivo novo, 53.217.280 bytes, SHA-256
`ab3dc0fb75e37d05541bae8be7eaaddfa96efbf791625a12f57fce8c02a2a130`, com
`restart_to=fastboot` confirmado no log de montagem e dentro dela.
Fila curta igual à das anteriores: trava, pré-voo com hash dos dois
lados e limpeza só de imagem própria superada mantendo atual e
anterior imediata, aba GPU inteira primeiro separando reflexão
entregue, reflexão lida pelo Jet, bindings ligados e desenho do
SpriteKit, aba Metal com o `metal.mem.room` por último em abertura
fresca, retorno ao fastboot slot `b` e liberação imediata. Não sabido
até a sessão: quais argumentos os módulos `FastSingle` declaram, se o
Jet lê a reflexão entregue e passa a ligar os buffers de 640, 320 e
160 bytes e a textura, e se o SpriteKit desenha. Critério pré-Gate 4
aberto e Gate 4 fechado.

## Sessão `glmetal30` (2027-01-01, madrugada, aparelho pela trava)

Sessão curta sem teste que dependa de interação do mantenedor. A trava
atômica foi adquirida às 02:26:01 -03 gravando frente, hora e imagem, e
liberada ao fim após retorno ao fastboot com slot `b` conferido e
ausência da trava conferida. Só `fastboot boot` pela RAM, nenhuma
partição escrita e nunca Android. A imagem foi copiada ao MacBook com
53.217.280 bytes e SHA-256
`ab3dc0fb75e37d05541bae8be7eaaddfa96efbf791625a12f57fce8c02a2a130`
idênticos dos dois lados, `restart_to=fastboot` confirmado dentro da
cópia e disco com 2,1 GiB livres depois da cópia; removida só a imagem
própria superada `glmetal28`, com hash conferido antes, mantidas
`glmetal29` e `glmetal30`. Log filtrado em
`logs/2027-01-01-pregate4-glmetal30-usb.log`, SHA-256
`def12f561a51ead2b52c8fd7bb69d957c09b9286cb2a9d0ea15fb6d2357aca98`.

Visto no aparelho: boot estável com zero `hakios-guard` e zero
`MESA: error: mmap`. A reflexão foi entregue e nomeada no log: o
`FastSingle_VertexFunc` declara `buffer0:a_color:uchar4`,
`buffer1:a_position:float4` e `buffer2:a_tex_coord:float2`, que casam
exatamente com os buffers de 160, 640 e 320 bytes que o Jet aloca e
preenche, e o `FastSingle_FragFunc` declara `texture0:u_texture` e
`sampler0:u_texture_sampler`; o pipeline foi criado com
`reflectionrequested-answered`. Mesmo assim o Jet não ligou nada: os
draws `FastSingle` seguem com bindings vazios, `spritekit.texture`
segue transparente e `spritekit.view` falhou com 13 updates em 1,1 s.
Ou seja, a hipótese de que faltava só a reflexão está refutada como
suficiente; a peça que falta está entre a reflexão entregue e a
decisão de ligar, e ainda não tem nome provado. A reflexão dos kernels
do MPS também foi respondida dos metadados reais, com os buffers de
struct nomeados `(structType-nil)`; a do pipeline `commonprofile` do
SceneKit seguiu recusada e sem linha de motivo no log, o que é defeito
do censo a corrigir na próxima rodada.

A aba GPU fechou `done` em 71 PASS, 3 FAIL, 0 CRASHED, 0 HUNG e
10 SKIP em 84 testes em 38,2 s, com `coreimage.software` e
`coreimage.default` PASS, `scenekit.default` PASS com 32 updates em
1,0 s e as falhas `es1.fbo.d24s8`, `spritekit.view` e
`spritekit.texture`. A aba Metal fechou `done` em 103 PASS, 23 FAIL,
3 CRASHED e 8 SKIP em 137 testes em 70,4 s, com `metal.mps`,
`mps.histogram`, `mps.blur`, `mps.convolution` e `mps.probe`
passando, `mps.scale` no SIGABRT conhecido, `metal.scenekit` branco,
`metal.spritekit` falhando, `metal.perf.control` com 2,31 ms na
abertura quente e 8,01 ms na fria seguinte, e respring por jetsam após
o `metal.mem.room` com footprint de 2.572 MB. Critério pré-Gate 4
segue não fechado, porque o SpriteKit não desenha, houve SIGABRT do
`mps.scale` e respring, e o SceneKit segue branco; Gate 4 continua
fechado. Próxima iteração off-line: nomear o que o Jet confere entre
receber a reflexão e ligar os buffers, começando pelos campos dos
objetos de argumento entregues, pelas queries de capacidade do device
na janela do SpriteKit e por qualquer caminho de binding fora dos
seletores já censurados, e corrigir o censo para nomear o motivo de
toda reflexão recusada.

## Rodada off-line pós-`glmetal30`: sonda do que o Jet confere (2027-01-01)

Sem aparelho, sem trava e sem boot nesta rodada. Revisão do log da
`glmetal30`: o pipeline `FastSingle` foi criado com
`options3 reflectionrequested-answered`, a reflexão do vértice nomeou
os três buffers e a do fragmento a textura e o sampler, o Jet em
seguida perguntou `vertexAttributes`, `stageInputAttributes` e
`functionConstantsDictionary` da função de vértice, recebeu as
respostas vazias de sempre e usou o pipeline no encoder com bindings
vazios. Nenhuma query de device com chamador Jet ou SpriteKit aparece
na janela do SpriteKit desse log, mas isso pode ser cache de primeira
pergunta ou método direto fora do censo. A reflexão recusada do
`commonprofile` do SceneKit não tem linha de motivo: função
estrangeira era tratada em silêncio pela montagem da reflexão.

Sonda implementada nas duas cópias do frontend, sem mudar nenhuma
resposta e sem fingir capacidade; argument buffers seguem tier 0 e
recusados por nome, agora nomeando o chamador:

- Leitura dos campos dos objetos de argumento, atributo, constante e
  reflexão é logada uma vez por campo, detalhe e chamador quando a
  função contém `FastSingle`, incluindo `bufferStructType` e
  `bufferPointerType`, que seguem `nil` nomeados no censo.
- `respondsToSelector:` desses objetos e do device nomeia, na janela
  do Jet, seletor respondido só pela classe base real do Metal, que
  responderia com campo zerado em silêncio, e seletor não respondido.
- Qualquer objeto do frontend nomeia uma vez por classe, seletor e
  chamador a pergunta por seletor que ele não responde, sem o filtro
  antigo de prefixo do encoder.
- Queries de capacidade do device são nomeadas com chamador Jet ou
  SpriteKit na janela de atividade dele, inclusive as respostas
  instaladas e cacheadas, e as queries diretas de identidade e
  limites.
- A linha de reflexão respondida passou a nomear, por argumento,
  acesso, tamanho, alinhamento, `dataType`, `textureType` e
  `arrayLength`.
- Toda reflexão recusada nomeia estágio, função, motivo e chamador
  uma vez, inclusive função estrangeira sem módulo carregado lido
  neste frontend e recusa de um estágio quando o outro responde.

Conformidade verde nas duas cópias e `docs-check` aprovado com
59 páginas e 149 links. A alteração pré-existente em
`frontend-conformance-check.py` segue não tocada e fora deste commit.

Só compila nesta rodada: as duas cópias compilaram no desktop com
theos, SDK iPhoneOS 16.5, alvo `arm64-apple-ios16.0` e `-O1`, com
289 avisos em cada. O plug-in `metal-wip` ficou com 1.152.824 bytes
e SHA-256
`a7407480574476fd69d2818131080c0c3bd889c955683c8bb14199fc54c5b742`;
a cópia `core`, só compilada, com 1.132.112 bytes e SHA-256
`fe813f31eed5853321a6d6b77085b5cee61fb4945a3cb0518daca673667b990c`.
O ramdisk `glmetal-root31.apfs` ficou com 24.248.320 bytes e SHA-256
`4cde9070cf7d38892d16a4c81065af0941ebb542e8e8e1a6e9f1814d0ca39d6b`,
diferindo da árvore da `glmetal30` em exatamente um dos 505 arquivos,
o plug-in, com reextração idêntica. A imagem
`xnu-troika-glmetal31.img` ficou pronta no desktop em
`~/Documentos/ios-sweet/metal-nativo-pregate4-rodada18-20270101/`,
arquivo novo, com 53.217.280 bytes e SHA-256
`a0855e1db9870a3a71a4cce8c73e929216b3de82a82cfa46ae49d2be66dfa151`,
com `restart_to=fastboot` confirmado no log de montagem e dentro
dela.

Fila curta da próxima sessão: pré-voo com hash dos dois lados e slot
`b`, aba GPU primeiro e inteira separando leitura de campos de
argumento, queries do Jet, seletores faltantes ou só da base,
bindings ligados e desenho do SpriteKit, aba Metal com o
`metal.mem.room` por último em abertura fresca, retorno ao fastboot
slot `b` e liberação imediata. Não sabido até a sessão: o que o Jet
confere entre a reflexão entregue e a decisão de ligar. Critério
pré-Gate 4 aberto e Gate 4 fechado.

## Sessão `glmetal31` (2027-01-01, madrugada, aparelho pela trava)

Sessão curta sem teste que dependa de interação do mantenedor. A trava
atômica foi adquirida às 02:55:20 -03 gravando frente, hora e imagem,
e liberada ao fim após retorno ao fastboot com slot `b` conferido e
ausência da trava conferida. Só `fastboot boot` pela RAM, nenhuma
partição escrita e nunca Android. A imagem foi copiada ao MacBook com
53.217.280 bytes e SHA-256
`a0855e1db9870a3a71a4cce8c73e929216b3de82a82cfa46ae49d2be66dfa151`
idênticos dos dois lados, `restart_to=fastboot` confirmado dentro da
cópia e disco com 1,8 GiB livres depois da cópia; removida só a imagem
própria superada `glmetal29`, com hash conferido antes, mantidas
`glmetal30` e `glmetal31`, disco com 2,1 GiB livres depois da remoção.
Log filtrado em `logs/2027-01-01-pregate4-glmetal31-usb.log`, SHA-256
`124f6e81aca751acd97f366b7d42a84dba2cdad8c575b1ea4304604636dbd710`.

Visto no aparelho: boot estável com zero `hakios-guard` e zero
`MESA: error: mmap`. A sonda nomeou o que o Jet confere entre a
reflexão e ligar: ele lê `vertexArguments` e `fragmentArguments` e,
de cada argumento, só `index` e `name`, nas duas aberturas, sem ler
tipo, acesso, tamanho, alinhamento nem `bufferStructType`. Nenhuma
query de capacidade com chamador Jet ou SpriteKit apareceu na janela,
nenhum seletor faltante foi perguntado pelo Jet, nenhum seletor
respondido só pela classe base foi nomeado e nenhuma pergunta por
argument encoder ou indirect veio dele; os 115 seletores faltantes do
log são todos sondagem de capacidade do próprio SystemCheck. A recusa
de reflexão do `commonprofile` passou a ser nomeada: função
estrangeira de classe `_MTLFunctionInternal`, sem módulo carregado
lido neste frontend, chamador SceneKit, nos dois estágios.

Nesta sessão o Jet ligou os bindings nos draws `FastSingle`: buffers
de 160, 640 e 320 bytes nos índices 0, 1 e 2, textura e sampler no
fragmento, e `spritekit.texture` passou com magenta desenhado, pela
primeira vez nesta frente. A sonda não muda nenhuma resposta, então a
causa da mudança não está provada; o atraso de log da sonda pode ter
mudado o timing, e isso fica como hipótese a separar, não como
correção declarada. `spritekit.view` seguiu falhando por fluidez, com
9 updates em 1,0 s, e `metal.spritekit` em abertura fresca seguiu
preto mesmo com bindings ligados no draw, então SpriteKit desenhando
ainda não está fechado em todas as cenas.

A aba GPU fechou `done` em 71 PASS, 3 FAIL, 0 CRASHED, 0 HUNG e
10 SKIP em 84 testes em 38,8 s, com `coreimage.software` e
`coreimage.default` PASS, `spritekit.texture` PASS e as falhas
`es1.fbo.d24s8`, `spritekit.view` e `scenekit.default`, esta com
27 updates em 1,0 s. A aba Metal não fechou `done` nesta sessão:
distintos 102 PASS, 22 FAIL, 1 CRASHED e 4 SKIP em 129 testes, com
`metal.mps` passando, `mps.scale` no SIGABRT conhecido,
`metal.scenekit` branco, `metal.spritekit` preto,
`metal.perf.control` com 2,30 ms e o `metal.mem.room` derrubando a
abertura antes do `done`, com retorno ao fastboot antes da reabertura
do roteiro. Critério pré-Gate 4 segue não fechado, porque houve
SIGABRT do `mps.scale` e queda no `metal.mem.room`, o SceneKit segue
branco e o SpriteKit ainda falha em cena fresca e em fluidez; Gate 4
continua fechado. Próxima iteração off-line: separar se o desenho do
SpriteKit depende do timing da sonda, removendo o log de leitura sem
mudar respostas, e nomear por que a cena fresca segue preta com
bindings ligados.

## Gate aprovado e integração 8 núcleos, teto 2314 e pool (2027-01-01)

Decisão do mantenedor às 03:11 -03: a branch do Metal passa a rodar com
os 8 núcleos já provados e teto de 2314/1950 MHz, sem voltar a comparar
e sem 2600 MHz. Às 03:13 -03 ele mandou a correção do pool entrar junto:
bloco menor ou alocação exata para buffer grande. Às 03:16 -03 aprovou o
gate proposto e mandou seguir até terminar o Metal nativo, com o aparelho
à disposição durante a noite e sem depender dele: fechar o pré-Gate 4
conforme os itens, depois o Gate 4 nas fatias do desenho validado, com
substituição completa do caminho com tradução e sem fallback selecionável,
e o Gate 5 com prova no aparelho contra o critério final.

Integrado nesta branch por cherry-pick das frentes provadas, sem PR:
watchdog alimentado só por progresso (`wdt=progress60`, `cpus=8
bootcpu=0`, job `com.hakios.wdt`), governador térmico com nível seguro
aos 80 °C e clocks do boot aos 83 °C, teto `troika_cpu_big=2314
troika_cpu_lit=1950` com `troika_cpu=4` e `tmu_stop=85`, a configuração
que completou os perfis moderado e máximo de 20 minutos no estresse sem
parada por temperatura. Conflito nomeado e menor correção: o
`mkimage.sh` desta branch forçava `wdt=0` na frente dos argumentos, o que
anularia o `wdt=progress60`; ficou a versão da frente do watchdog, que
mantém o `wdt=` dado e continua recusando `restart_to` diferente de
fastboot. O `docs/troika/WATCHDOG.md` veio junto pelo mesmo motivo.

Pool: patch novo `core/tools/metal/m2v/0003-pool-block-size.patch`, sob a
licença do metal2vulkan, GPL-2.0-or-later ou LGPL-3.0-or-later, com a
biblioteca continuando separada e substituível. Bloco do pool de 64 MiB
para 16 MiB e alocação dedicada exata acima de um quarto de bloco,
4 MiB, em `memory.rs` e em `placed()` do `buffer.rs`. O alvo é o excesso
medido do `metal.mem.room`: 32 buffers de 48 MB elevando o footprint em
64 MB cada, 512 MB além do pedido, com respring por jetsam em seguida.

Só compila até a sessão: a imagem seguinte junta kernel e loader da
configuração provada, o ramdisk da `glmetal31` mais `bin/wdttick` e o job
do watchdog, a biblioteca com o patch do pool e os argumentos
`wdt=progress60 cpus=8 bootcpu=0 troika_cpu_big=2314 troika_cpu_lit=1950`
com `restart_to=fastboot`, sem `troika_cpu_sleep`. Não sabido até rodar:
footprint por buffer com o pool novo, se o `metal.mem.room` fecha sem
respring, e os números das abas com 8 núcleos e teto de 2314 MHz.

### Sessão glmetal32 (2027-01-01): pool corrigido, sem respring, aba Metal fecha

Imagem `xnu-troika-glmetal32.img`, 52.998.144 bytes, SHA-256
`0e464dc9bae01b07250edbdbeb32385f8ca67a4452d951d40dabe5faf6d01cf0`,
`restart_to=fastboot` confirmado, kernel e loader compilados da branch
integrada, ramdisk com `wdttick` e `com.hakios.wdt`, biblioteca com o patch
do pool (bloco de 16 MiB, alocação exata acima de 4 MiB). Boot-args com
`wdt=progress60 cpus=8 bootcpu=0 troika_cpu_big=2314 troika_cpu_lit=1950
troika_cpu=4 tmu_stop=85`, sem 2600. Cópia ao MacBook com tamanho e hash
idênticos; removida só a `glmetal30` superada (hash conferido), mantidas
`glmetal31` e `glmetal32`; disco de 1,2 para 1,3 GiB livres. Trava
adquirida às 03:35:20 -03, só `fastboot boot` pela RAM, slot `b` conferido
antes e depois, nenhuma partição escrita, trava liberada e ausência
conferida. Log filtrado
`logs/2027-01-01-pregate4-glmetal32-usb.log`, SHA-256
`d876f1f193d3d95b26fe8049db8e0d32f0b899117ce69836ced05b754a73ec63`.

Visto no aparelho: os 8 núcleos subiram, o watchdog por progresso alimentou
o cluster 0 e o governador anunciou teto de 2314/1950 MHz descendo a partir
de 75 °C. A aba GPU fechou `done` com 70 pass, 4 fail, 0 crashed, 0 hung e
10 skipped em 84 testes (38,3 s): CoreImage desenhando nos dois contextos,
`spritekit.texture` de volta a FAIL com textura transparente e
`spritekit.view` com 5 updates em 1,2 s, o que reforça a hipótese de timing
da sonda para o desenho da glmetal31, ainda sem causa provada; SceneKit com
28 updates. A aba Metal fechou `done` com 106 pass, 22 fail, 1 crashed e
8 skipped em 137 testes (79,8 s), o único crashed sendo o SIGABRT nomeado
do `mps.scale` (Lanczos), não bloqueante até o Gate 5 pelo gate aprovado.
O `metal.mem.room` passou com footprint de 1.943 MB contra 2.572 MB antes,
sem respring e sem onda de jetsam: a correção do pool eliminou o excesso de
cerca de 512 MB, e o footprint por buffer de 48 MB ficou em cerca de
48,4 MB. O `metal.perf.control` mediu GPU de 2,81 ms por quadro com
temperatura registrada nos brackets, base com 8 núcleos e teto de
2314 MHz; `metal.perf.arrays` seguiu com NaN e `metal.perf.toon` acima do
limite do K40. O SceneKit seguiu branco na aba Metal.

Contra o gate aprovado: nenhum crash que não dependa do nativo, cumprido,
só o Lanczos nomeado; respring, nenhum; CoreImage mantido desenhando,
cumprido; SpriteKit e SceneKit desenhando, aberto, é o bloqueio restante do
pré-Gate 4; falhas restantes classificadas, incluindo sRGB/MSAA, cumprido
pela classificação vigente; base medida com 8 núcleos e 2314 MHz, cumprido
nesta sessão. O pré-Gate 4 segue aberto só por SpriteKit e SceneKit
desenhando; o Gate 4 segue fechado até isso fechar.

## Rodada off-line pós-`glmetal32`: reflexão da função estrangeira, nil sem veneno e sonda de valores do Jet (2027-01-01)

Sem aparelho, sem trava, sem PR e sem merge. Comparação dos logs filtrados da `glmetal31` e da
`glmetal32` nas janelas do SpriteKit e do SceneKit, e correção menor nas duas cópias do frontend
onde a causa é nomeável no código e no log.

Visto nos logs: o `spritekit.texture` das duas sessões é idêntico até o draw. Nas duas, o Jet lê
`vertexArguments`/`fragmentArguments` e de cada argumento só `index` e `name`, liga textura e
sampler no fragmento e os buffers de 640, 320 e 160 bytes nos índices 1, 2 e 0, preenche os três
via `contents` antes do draw de 96x96 e desenha 6 índices com as mesmas palavras de índice. A
hipótese de timing da sonda para os bindings está refutada como explicação da diferença entre as
sessões: os bindings ligaram nas duas, e o que muda é o pixel lido depois, magenta na `glmetal31`
e transparente na `glmetal32`, com o `metal.spritekit` em abertura fresca preto nas duas e o
`spritekit.view` com 9 updates em 1,0 s e 5 em 1,2 s. O frontend é o mesmo nas duas imagens; mudam
kernel com 8 núcleos e teto de 2314 MHz, watchdog e a biblioteca com o patch do pool. Nenhum
seletor recusado do Jet ou do SpriteKit aparece nas janelas, e nenhum `didModifyRange` é chamado.

Visto nos logs, SceneKit: o pipeline não é `nil`. O `commonprofile_vert`/`commonprofile_frag`
chega como `_MTLFunctionInternal`, o pipeline válido é feito e usado, e o draw liga só o buffer
do índice 18, o do vertex descriptor, sem nenhum uniforme. A reflexão pedida com `options=3` foi
recusada nas duas sessões com o motivo função estrangeira sem módulo carregado, embora o pipeline
tenha sido feito embrulhando o `bitcodeData` dessas mesmas funções em `nbFunctionFrom`: a reflexão
era lida das funções cruas do descriptor, que não são `NBFunction`, e recusada antes de olhar os
bytes. É o mesmo desenho que o Jet provou na `glmetal30`/`glmetal31`: sem reflexão, o framework
não sabe os índices dos argumentos e não liga os uniformes, e a cena sai branca sobre o clear
branco do snapshot. Além disso, no `scenekit.default` cada quadro põe o pipeline válido, desenha,
põe `nil` e desenha de novo; o `setRenderPipelineState:` recusava o command buffer inteiro nesse
`nil`, e um buffer com `encodeFailure` nunca é submetido em `submitNow`, portanto os draws
válidos do mesmo buffer também nunca executavam.

Correção implementada nas duas cópias do frontend, sem fingir capacidade: a reflexão de render e
de compute embrulha a função estrangeira pelo mesmo `nbFunctionFrom` que faz o pipeline, e extrai
dos bytes reais do `bitcodeData` dela, com recusa nomeada se não houver bytes; o pipeline
`nil`/estrangeiro posto no encoder não recusa mais o command buffer, só marca o encoder sem
pipeline válido e os draws feitos nesse estado são pulados e nomeados uma vez, até um pipeline
válido ser posto, com o diagnóstico de chamadores e o journal de nils mantidos. Para o SpriteKit,
cuja causa não é nomeável ainda, entrou só sonda: nos primeiros draws `FastSingle`, o log nomeia
os valores dos buffers de vértice ligados no momento do draw, primeiros floats e contagem de não
zeros por índice, com o tempo desde a abertura do device e o alvo, para a próxima sessão separar
posições/cores zeradas escritas pelo Jet de draw que não pousou ou de leitura antes da conclusão.

Hipóteses ordenadas para o SpriteKit, nenhuma provada: primeiro, os valores escritos via
`contents` não são os que o draw lê, por visibilidade do buffer pooled ou por escrita depois do
bind, o que a sonda de valores separa se os floats no draw forem os da cena e o pixel seguir
transparente; segundo, o draw não conclui antes da leitura do `textureFromNode:` pelo CoreImage,
corrida que a mudança de núcleos, teto e pool entre as imagens pode ter invertido; terceiro, os
valores já chegam zerados ou degenerados do Jet em algumas aberturas, o que a sonda mostra
direto. Conformidade do frontend verde nas duas cópias e `docs-check` aprovado; a alteração
pré-existente em `frontend-conformance-check.py` segue fora. Só compila até a sessão: não sabido
se o SceneKit passa a ligar os uniformes com a reflexão respondida, se o `nil` do segundo draw
some ou só deixa de envenenar o buffer, e qual hipótese do SpriteKit a sonda confirma. Critério
pré-Gate 4 segue aberto por SpriteKit e SceneKit desenhando, e o Gate 4 segue fechado.

### Sessão glmetal33 (2027-01-01): reflexão do SceneKit respondida, branco persiste

Imagem `xnu-troika-glmetal33.img`, SHA-256
`ebd0c3803bfdb6daf974f96c5f2bd28554f79af8242ed5aa44b23b350e4a565d`,
`restart_to=fastboot`, frontend do commit `1bb10d9` (reflexão da função
estrangeira, pipeline `nil` sem envenenar o command buffer, sonda de valores
do Jet), resto igual à glmetal32. Trava às 04:04:29 -03, só `fastboot boot`
pela RAM, slot `b` antes e depois, nenhuma partição escrita, trava liberada
e conferida ausente; removida só a `glmetal31` superada. Log filtrado
`logs/2027-01-01-pregate4-glmetal33-usb.log`, SHA-256
`61555697c031bfed58d4ff60e3bfdfa95a7117b9d85ddddfdce3ce8511547cf3`.

Visto: aba GPU `done` 70/4/0/0/10, aba Metal `done` 106/22/1/8 com só o
SIGABRT nomeado do `mps.scale`, `metal.mem.room` PASS sem respring. A
reflexão do `commonprofile` foi respondida dos bytes reais, com
`scn_frame`, `scn_node` e `scn_commonprofile`, e mesmo assim o SceneKit
seguiu branco e o `scenekit.default` caiu para 5 updates em 1,0 s. O
SpriteKit seguiu transparente; a sonda de valores mostrou no draw
`FastSingle` o buffer de cor do índice 0 com valores degenerados
(`-1.71e+38` e `nan`, 8 não zeros em 160 bytes) enquanto posição e
coordenada de textura chegam plausíveis. Pré-Gate 4 segue aberto só por
SpriteKit e SceneKit desenhando; Gate 4 fechado.

## Rodada off-line pós-`glmetal33`: degenerado era a sonda, uniforme de vértice do SceneKit segue sem ligar (2027-01-01)

Sem aparelho, sem trava, sem PR e sem merge. Análise do log inteiro da
`glmetal33` nas janelas do SpriteKit e do SceneKit, e correção menor nas
duas cópias do frontend onde a causa é nomeável no código e no log.

Visto no log, SpriteKit: o buffer do índice 0 não está degenerado. A
reflexão do `FastSingle_VertexFunc` nomeia `buffer0:a_color:uchar4`
(dataType 52, tamanho 4), e 160 bytes são 40 vértices de `uchar4`; a
sonda lia esse buffer como `float`, e laranja (255,165,0,255) lido como
float é exatamente `-1.71e+38`, enquanto magenta e branco são `nan`. Os
8 não zeros são os 8 vértices usados de 40 (dois quads: o quadrado
laranja e o texto do FPS em branco, na view; no processo fresco do
`metal.spritekit`, 4 não zeros são o quad magenta), e posição e
coordenada de textura têm a mesma contagem de usados. Quem escreve o
índice 0 é o SpriteKit via `contents` (`SpriteKit+b10e4` na abertura,
`SpriteKit+b1a90` por quadro), antes do encoder; o Jet só liga os
índices 1, 0 e 2 (`Jet+efd0`) e desenha (`Jet+f47c`), e os `contents`
entre a linha do draw e a da sonda são a própria sonda lendo. No
processo fresco, valores, bindings e draw de 6 índices estão corretos
para o alvo 64x64 de clear preto, e o pixel segue preto: a causa do
transparente/preto está a jusante do frontend (conversão do `uchar4`,
textura ou blend, nenhum nomeável neste log), não nos valores. A sonda
tinha ainda um segundo defeito: o teto global de 8 draws foi gasto pela
view (formato 80) antes do `spritekit.texture` (formato 70, 96x96), e o
draw que falha nunca foi sondado na aba GPU.

Visto no log, SceneKit: a reflexão respondida não ligou os uniformes de
vértice. O vértice declara `buffer0:scn_frame` (unused),
`buffer1:scn_node` (ativo, 64 bytes) e `buffer2:scn_commonprofile`
(unused), mas todo draw `commonprofile` liga só o fragmento índice 0
(arena de 262144 bytes, `SceneKit+10be70`) e o vértice índice 18 do
vertex descriptor; nenhum índice 0, 1 ou 2 de vértice, nenhum `bytes`.
O draw válido executa (census com contagem 900 na view, 36 no snapshot
192x192, sem recusa do command buffer) e o branco é o clear: sem
`scn_node`, a matriz do nó não chega ao vértice. O `nil` persiste todo
quadro na view (o total do encoder fecha com pipeline id 0 nos quatro
quadros), mas não envenena mais o buffer: o segundo draw é pulado e o
válido pousa, e no snapshot nem `nil` aparece. Por que o SceneKit não
liga o vértice não é nomeável ainda: a sonda de leitura de reflexão só
observava `FastSingle`, então se ele lê `vertexArguments` era invisível;
e `bufferStructType` responde `nil` para os structs, mas o fragmento
`scn_commonprofile`, também struct com `nil`, foi ligado, o que enfraquece
essa hipótese sozinha. Ligar a arena no índice 1 por conta própria seria
inventar offset e conteúdo, e não foi feito.

Correção implementada nas duas cópias do frontend, só sonda honesta: o
índice 0 do `FastSingle` é decodificado como `uchar4` (primeiros 8 quads
e contagem de quads não zeros), o teto da sonda passou a ser por formato
de cor, para o draw do `spritekit.texture` ser sondado, e a sonda de
leitura de reflexão passou a observar também `commonprofile`, para a
próxima sessão nomear se o SceneKit lê `vertexArguments` e quais campos.
Conformidade do frontend verde nas duas cópias e `docs-check` aprovado; a
alteração pré-existente em `frontend-conformance-check.py` segue fora.
Só compila até a sessão: não sabido se o SceneKit lê a reflexão de
vértice e o que o faz não ligar, nem qual etapa a jusante apaga o quad
do SpriteKit com valores e bindings corretos. Critério pré-Gate 4 segue
aberto por SpriteKit e SceneKit desenhando, e o Gate 4 segue fechado.

### Sessão glmetal34 (2027-01-01): SpriteKit desenha, SceneKit lê reflexão e não liga vértice

Imagem `xnu-troika-glmetal34.img`, SHA-256
`fdbcd22aaed317a9b4a77133f931a592c7352a44af7388852eb1fa4aaa51a047`,
`restart_to=fastboot`, frontend do commit `b3571d0` (sonda decodificando
`uchar4`, teto por formato, observação da reflexão do `commonprofile`).
Trava às 04:19:19 -03, só `fastboot boot` pela RAM, slot `b` antes e
depois, nenhuma partição escrita, trava liberada e conferida ausente;
removida só a `glmetal32` superada. Log filtrado
`logs/2027-01-01-pregate4-glmetal34-usb.log`, SHA-256
`6305ae5fb395afddc4ce0586c1030aeb89372a6fdea3020dab49f17ec845154b`.

Visto: aba GPU `done` 71/3/0/0/10 com `spritekit.texture` PASS magenta de
novo, intermitente entre sessões com o mesmo frontend, e `spritekit.view`
com 5 updates. Aba Metal `done` 106/22/1/8, só o SIGABRT nomeado do
`mps.scale`, `metal.mem.room` PASS sem respring. O SceneKit lê a reflexão
de vértice e de fragmento do `commonprofile`, incluindo `scn_node` ativo no
índice 1, e mesmo assim seguiu branco com 4 updates no `scenekit.default`.
Pré-Gate 4 segue aberto por SceneKit desenhando e SpriteKit estável;
Gate 4 fechado.

## Rodada off-line pós-`glmetal34`: o vértice pede `bufferStructType`, o fragmento não (2027-01-01)

Sem aparelho, sem trava, sem PR e sem merge. Análise do log da `glmetal34`
nas duas criações do pipeline `commonprofile` (a view do
`scenekit.default` e o snapshot do `metal.scenekit`, sequências idênticas)
e correção menor nas duas cópias do frontend onde a causa é nomeável.

Visto no log: depois de ler a reflexão, o SceneKit faz duas passadas. Na
primeira, por argumento ativo, ele lê `isActive`, `type` e `name` muitas
vezes seguidas de callers consecutivos, o desenho de comparar o nome
contra uma lista de uniformes conhecidos, e aí os dois estágios divergem.
Para o `scn_node` do vértice, ativo no índice 1, ele lê ainda
`bufferDataType` (1, struct) e `bufferStructType`, recebe `nil`, lê o nome
mais uma vez e o `index`, e segue. Para o `scn_commonprofile` do
fragmento, ativo no índice 0, ele nunca lê `bufferDataType` nem
`bufferStructType`: depois dos nomes lê só `index` e `type`. Na segunda
passada os dois estágios são simétricos, `isActive`/`type`/`index` por
argumento, registrando `scn_node` no índice 1 do vértice. No draw, só o
fragmento é relido por nome e ligado no estágio 2 índice 0, junto do
índice 18 do vertex descriptor no estágio 1; nenhum uniforme de vértice é
ligado em nenhum quadro, nas duas criações. Nenhuma query de capacidade
do device aparece entre a reflexão e o draw, as três da janela
(`maxViewportCount`, `supportsVertexAmplificationCount:`,
`supportsMemorylessRenderTargets`) são anteriores ao pipeline, e
`bufferAlignment`, `bufferDataSize`, `access`, `arrayLength` e
`textureType` nunca são lidos pelo SceneKit. Ou seja, das respostas do
frontend, `isActive`, `type`, `index` e `dataType` chegam corretos e são
usados nos dois estágios, e a única resposta divergente entre o argumento
que liga e o que não liga é o `bufferStructType` `nil`, que só o caminho
do vértice consulta. A hipótese anterior de que o fragmento também struct
com `nil` enfraquecia essa causa cai: o fragmento nunca pergunta. O que
se encaixa é o SceneKit montar os uniformes do nó por membro da struct,
nome e offset, e sem a tabela de membros não ter o que registrar para o
vértice, enquanto o bloco do fragmento ele liga inteiro pela arena.

Correção implementada nas duas cópias do frontend, sem inventar membro:
o extrator compartilhado (`bridge/NBAirReflection.h`) passou a ler o
`air.struct_type_info` do nó do buffer, a tabela que o próprio módulo
carrega, com offset, tamanho, contagem de elementos, nome do tipo e nome
do membro, struct aninhada pelo nó que precede o membro e
`argumentIndex` do descritor `air.indirect_argument`, no formato que
`tools/air/kinput.py` e o `air_to_nir.c` já leem da saída da Apple; nó
que não parseia é recusado inteiro e nomeado nas notas, e struct sem
`air.struct_type_info` segue com membros desconhecidos, nomeado. O
frontend responde `bufferStructType` com um `MTLStructType` real cujos
`MTLStructMember` trazem `name`, `dataType`, `offset`, `structType` e
`arrayType` aninhados e `argumentIndex`, todos da tabela, e a linha de
census da reflexão passou a nomear os membros com offset em vez de
`(structType-nil)` quando a tabela existe. A sonda de leitura passou a
observar também `structType.members` e os getters do membro, para a
próxima sessão nomear se o SceneKit lê os membros e quais. Fixture novo
`tools/air/reflection_struct.ll` e checks no `air-reflection-test.cpp`
cobrem a tabela com membro aninhado e array; neste host o teste compila e
o fixture monta, mas não roda, porque o `llvm-as` daqui é o 23 e o leitor
AIR recusa o bitcode dele por nome, como o cabeçalho do teste já avisa, e
o parser foi provado aqui só com nós de metadados sintéticos. Conformidade
do frontend verde nas duas cópias e `docs-check` aprovado; a alteração
pré-existente em `frontend-conformance-check.py` segue fora.

Só compila até a sessão: não sabido se o módulo do `commonprofile` carrega
`air.struct_type_info` para o `scn_node` (o census da próxima sessão nomeia
os membros ou mantém o `(structType-nil)` com a nota), nem se, com a
tabela respondida, o SceneKit passa a ligar o índice 1 do vértice e a cena
desenha. O `spritekit.texture` PASS da `glmetal34` segue intermitente sem
causa nomeada. Critério pré-Gate 4 segue aberto por SceneKit desenhando e
SpriteKit estável, e o Gate 4 segue fechado.

### Sessão glmetal35 (2027-01-01): SceneKit desenha magenta

Imagem `xnu-troika-glmetal35.img`, SHA-256
`7de8bd7de0f0c24e281638452125ddf5d65657df42bd8c8449dbe4f57aa864e8`,
`restart_to=fastboot`, frontend do commit `e48b4e1` (`bufferStructType`
real da tabela `air.struct_type_info`). Trava às 04:34:48 -03, só
`fastboot boot` pela RAM, slot `b` antes e depois, nenhuma partição
escrita, trava liberada e conferida ausente; removida só a `glmetal33`
superada. Log filtrado `logs/2027-01-01-pregate4-glmetal35-usb.log`.

Visto: a reflexão do `commonprofile` nomeou os membros reais das structs,
incluindo `modelViewProjectionTransform@0:float4x4` do `scn_node`, e o
`metal.scenekit` passou desenhando a caixa magenta pelo device. A aba Metal
fechou `done` com 107 pass, 21 fail, 1 crashed e 8 skipped, só o SIGABRT
nomeado do `mps.scale`, e o `metal.mem.room` passou sem respring. A aba GPU
fechou 70/4/0/0/10 com `spritekit.texture` de volta a FAIL transparente,
intermitente, e `scenekit.default` com 4 updates. Contra o gate aprovado,
resta o SpriteKit desenhando de forma estável; o SceneKit desenha. Pré-Gate
4 aberto só pelo SpriteKit; Gate 4 fechado.

## Rodada off-line pós-`glmetal35`: espera de recurso não via buffer comprometido sem submeter (2027-01-01)

Sem aparelho, sem trava, sem PR e sem merge. Comparação das janelas do
`spritekit.texture` dos logs `glmetal31` a `glmetal35`, do
`spritekit.view` anterior até o resultado, normalizando timestamps, ids e
endereços, e correção menor nas duas cópias do frontend onde a causa é
nomeável no código.

Visto nos logs: as cinco janelas são idênticas no que o censo nomeia.
Alvo formato 70, 96x96, uso 23, armazenamento 0 (compartilhado), carga 2
(clear transparente), loja 1, profundidade e stencil formato 260; pipeline
`FastSingle` com `writeMask15 blend1` (os fatores de blend não são
nomeados no log); textura de fragmento formato 70 2x2 uso 23 e sampler
ligados no índice 0, buffers de 640, 320 e 160 bytes de opções 0 nos
índices 1, 0 e 2, preenchidos via `contents` antes do draw de 6 índices,
nenhum `didModifyRange` na janela. Depois do draw só aparece o
carregamento das bibliotecas do CoreImage noutra thread, a criação do
pipeline de computação `ciKernelMain`, a alocação do buffer de leitura de
128 bytes e os bindings do CoreImage; nenhuma linha de commit, conclusão
ou leitura fecha a ordem entre o draw e a leitura, porque o censo não
nomeia essas chamadas. O tempo do draw ao binding do CoreImage não separa
PASS de FAIL: 122 e 132 ms nas sessões que passaram (`glmetal31` e
`glmetal34`) contra 138, 115 e 127 ms nas que falharam, e do draw ao
resultado 139 e 168 ms contra 189, 144 e 161 ms. Leitura cedo demais em
escala de milissegundos está refutada; o que resta é ordem de submissão
entre filas ou trabalho retido atrás de outro buffer. No processo fresco
o `metal.spritekit` segue preto nas cinco sessões, com o resultado cerca
de 5 ms depois do censo do draw sobre clear preto opaco.

Visto no código: o `submitNow` não é síncrono; ele submete ao runtime e a
conclusão chega por callback, o `presentDrawable:` já espera o handler de
conclusão e o `waitUntilCompleted` espera a fence e os handlers. O defeito
nomeável está na espera por recurso: o comentário promete um retrato dos
buffers já comprometidos, mas o conjunto em voo só recebia o buffer na
submissão. Um buffer comprometido atrás de um predecessor enfileirado e
ainda não comprometido na mesma fila, o desenho que o `metal.enqueue`
prova existir, era invisível ao `waitUntilComplete`, que podia voltar
antes de esse trabalho sequer submeter, e uma leitura noutra fila
ultrapassava o draw que preenche a textura, lendo o clear. Além disso o
`getBytes` lia a textura e o `replaceRegion` escrevia nela sem esperar
trabalho comprometido contra ela. O `didModifyRange:` segue sem operação:
os buffers da janela são de armazenamento compartilhado e o buffer
gerenciado é descarregado inteiro na submissão pelo runtime, então não há
flush faltando nomeável aí. O `contents` não passou a esperar, de
propósito: ele é o caminho quente de escrita dos frameworks e esperar nele
serializaria quadros e arriscaria travar quem o chama de um handler de
agendamento.

Correção implementada nas duas cópias do frontend, sem fingir capacidade:
o buffer entra no conjunto em voo no commit, não só na submissão, e sai na
conclusão real como antes; o `getBytes` e o `replaceRegion` esperam o
trabalho comprometido que usa a textura antes do acesso da CPU; o
`waitUntilComplete` e o `getBytes` nomeiam uma vez por chamador quem
sincroniza, para a próxima sessão separar leitura que esperou aqui de
leitura sincronizada pelo próprio framework. Conformidade do frontend
verde nas duas cópias e `docs-check` aprovado com 59 páginas e 149 links;
a alteração pré-existente em `frontend-conformance-check.py` segue não
tocada e fora deste commit.

Só compila nesta rodada, e nem isso neste host, que não tem o SDK: a
conformidade estática é a prova daqui. Não sabido até a sessão: se o
SpriteKit ou o CoreImage chamam `waitUntilComplete` ou `getBytes` neste
caminho, o que o censo novo nomeia; se a espera fecha o
`spritekit.texture` intermitente e o `metal.spritekit` preto; e se algum
chamador compromete o predecessor só depois da leitura, caso em que a
espera nova trava onde antes lia o clear, o que a sessão mostra como
trava nomeada em vez de pixel errado. Critério pré-Gate 4 segue aberto só
pelo SpriteKit desenhando de forma estável; Gate 4 fechado.

### Sessão glmetal36 (2027-01-01): espera no getBytes, SpriteKit segue transparente

Imagem `xnu-troika-glmetal36.img`, SHA-256
`28e6c4f386f2370b94195cc495c949df20638f3284ed8e82a00f580b17abf6ec`,
`restart_to=fastboot`, frontend dos commits `f59d4c5` e `1572cb1` (espera
de recurso vendo buffer comprometido sem submeter, `getBytes` esperando o
draw). Trava às 05:01:31 -03, só `fastboot boot` pela RAM, slot `b` antes e
depois, nenhuma partição escrita, trava liberada e conferida ausente;
removida só a `glmetal34` superada.

Visto: aba GPU 70/4/0/0/10, `spritekit.texture` FAIL transparente mesmo com
o `getBytes` do Jet nomeado e esperando, o que refuta leitura cedo demais
como causa suficiente. Aba Metal `done` 107/21/1/8, só o SIGABRT nomeado do
`mps.scale`, `metal.scenekit` PASS magenta de novo e `metal.mem.room` PASS
sem respring. Pré-Gate 4 aberto só pelo SpriteKit estável; Gate 4 fechado.

## Rodada off-line pós-`glmetal36`: janela do `FastSingle` idêntica, blend e depth sem nome (2027-01-01)

Sem aparelho, sem trava, sem PR e sem merge. Comparação da janela completa
do `spritekit.texture` dos logs `glmetal31` e `glmetal34` (PASS) contra o
`glmetal36` (FAIL transparente), do `spritekit.view` anterior até o
resultado, normalizando timestamps, ids e endereços.

Visto nos logs: a janela da `glmetal36` é idêntica à da `glmetal34` em
tudo o que o censo nomeia, exceto a linha nova do `getBytes` esperando e o
resultado. O draw `FastSingle` é um só, num passe só, sem outro encoder ou
passe nomeado no mesmo command buffer: alvo recém-alocado nas três sessões
(sem reuso de pool no frontend), formato 70, 96x96, uso 23, armazenamento
0, carga 2 com clear transparente, loja 1; profundidade e stencil formato
260, carga 2, loja 0, `clearDepth0.000` e `clearStencil0`; viewport
`0,96 96x-96 z=1.000..0.000` e scissor `0,0 96x96`; pipeline com
`writeMask15 blend1`; textura de fragmento formato 70 2x2 uso 23, preenchida
por `replaceRegion` 2x2 antes dos draws da view e reutilizada, com sampler
ligado no índice 0; buffers de 160, 640 e 320 bytes com o `uchar4` magenta
`255,0,255,255` nos quatro vértices, posições e coordenadas iguais, draw
indexado de 6. Depois do draw só o carregamento do CoreImage e a leitura.

O que o log não nomeia é justamente a jusante: os fatores e operações de
blend (só `blend1`), o estado de depth/stencil do encoder (o `state -`
mostra que `setDepthStencilState` nunca foi chamado neste encoder, sem
nomear o default que o runtime aplica), o descritor do sampler, o conteúdo
em bytes da textura 2x2 e a ordem de `endEncoding`/commit. Com
`clearDepth0.000`, viewport z de 1 a 0 e posição z 0.5, a profundidade do
fragmento é 0.5: um default `Less` a descartaria e um `Greater`/`Always` a
deixaria passar, e o mesmo vale para um blend que zere o sprite se o alfa
do `uchar4` traduzido não for 1. Como o estado nomeado é o mesmo nas
sessões que passaram, nenhuma dessas hipóteses basta sozinha; o que resta
é estado a jusante que vaza ou varia entre sessões sem aparecer no censo.

Sonda implementada nas duas cópias do frontend, sem mudar comportamento: o
resumo do pipeline nomeia os fatores e operações crus de blend do color0
(`blend1 rgb<src>/<dst> op<op> alpha<src>/<dst> op<op>`), e o census do
draw nomeia `depthStencil=unset(default)` quando o encoder nunca recebeu
estado, o resumo do estado quando recebeu, e o `blend=` do pipeline em uso,
ao lado do viewport e do scissor que já estavam no `state`.
Conformidade do frontend verde nas duas cópias e `docs-check` aprovado; a
alteração pré-existente em `frontend-conformance-check.py` segue não
tocada e fora deste commit.

Só compila nesta rodada, e nem isso neste host, que não tem o SDK: a
conformidade estática é a prova daqui. Não sabido até a sessão: quais são
os fatores de blend do `FastSingle`, se o depth fica `unset(default)` no
draw que falha, e se algum dos dois separa PASS de FAIL ou se a causa segue
a jusante na tradução do `uchar4`/blend do metal2vulkan. Critério pré-Gate
4 segue aberto só pelo SpriteKit desenhando de forma estável; Gate 4
fechado.

### Sessão glmetal37 (2027-01-01): censo nomeia blend e depthStencil, SpriteKit transparente

Imagem `xnu-troika-glmetal37.img`, SHA-256
`d5f3bf661ce1a910d60f9685d1ae1cb1e875b19a6b67d1e139ebc18602a85fb9`,
`restart_to=fastboot`, frontend do commit `f181a4d`. Trava às 05:15:45 -03,
só `fastboot boot` pela RAM, slot `b` antes e depois, nenhuma partição
escrita, trava liberada e conferida ausente; removida só a `glmetal35`
superada.

Visto: aba GPU 70/4/0/0/10, `spritekit.texture` FAIL transparente; aba
Metal `done` 107/21/1/8, só o SIGABRT nomeado do `mps.scale`,
`metal.scenekit` PASS magenta e `metal.mem.room` PASS sem respring. O censo
novo nomeia fatores de blend e `depthStencil` por draw para a análise
separar estado a jusante. Pré-Gate 4 aberto só pelo SpriteKit estável;
Gate 4 fechado.

## Rodada off-line pós-`glmetal37`: blend e depth default refutados no `spritekit.texture` (2027-01-01)

Sem aparelho, sem trava, sem PR e sem merge. Janela do `spritekit.texture`
do log da `glmetal37`: um draw `FastSingle` indexado de 6, alvo formato 70
96x96 com clear transparente, profundidade/stencil formato 260 com
`clearDepth0.000`, viewport `0,96 96x-96 z=1.000..0.000`, posição z 0.5
(profundidade de fragmento 0.5), `depthStencil=unset(default)` e
`blend=blend1 rgb1/5 op0 alpha1/5 op0`, com o `uchar4` magenta
`255,0,255,255` nos quatro vértices; resultado transparente. O Jet chegou a
criar um estado `compare7 write0` antes da view, mas nunca o pôs neste
encoder, nem no da view.

Visto no código: blend `1/5` é `One`/`OneMinusSourceAlpha` com operação
`Add` (premultiplicado), em RGB e em alfa; com fonte magenta opaca o
resultado é magenta qualquer que seja o destino, e mesmo com alfa de fonte
zerado o RGB da fonte entraria inteiro, então o blend nomeado não zera o
sprite. O default também não descarta: o descritor default do Metal é
`depthCompareFunction` `Always` (7) sem escrita de profundidade, não
`Less`, e o runtime pinado do metal2vulkan trata encoder sem estado como
esse descritor (`EncoderState::vk_depth_stencil` com `None` vira
`DepthStencilDescriptor::default()`, compare `Always`, teste de
profundidade desligado no Vulkan); a bridge só repassa
`setDepthStencilState` quando o app chama, e o patch WIP não muda esse
default. Com `clearDepth0.000` e fragmento em 0.5, só um `Less` descartaria,
e nenhum dos dois lados o aplica. As duas hipóteses determinísticas caem,
o que combina com o PASS intermitente de sessões anteriores com a mesma
janela nomeada: a causa segue a jusante, em estado que vaza ou varia sem
aparecer no censo (variante de pipeline, estado dinâmico do Vulkan ou a
tradução do `uchar4`/textura), e não há correção de comportamento nomeável
no frontend nesta rodada; fixar um estado `Always` explícito seria
semanticamente o mesmo default que o runtime já aplica.

Mudança mínima nas duas cópias do frontend, só de nomeação: o censo passa a
dizer `depthStencil=unset(default-compare7-write0)` quando o encoder nunca
recebeu estado, para o próximo log nomear o default verificado em vez de
só `default`. Conformidade do frontend e `docs-check` rodados nesta
rodada; a alteração pré-existente em `frontend-conformance-check.py` segue
não tocada e fora deste commit.

Só compila nesta rodada, e nem isso neste host, que não tem o SDK: a
conformidade estática é a prova daqui. Não sabido até a sessão: qual estado
a jusante separa o PASS do FAIL transparente. Critério pré-Gate 4 segue
aberto só pelo SpriteKit desenhando de forma estável; Gate 4 fechado.

### Sessão glmetal38 (2027-01-01): aba Metal primeiro, SpriteKit fresco preto e textura magenta depois

Imagem `xnu-troika-glmetal38.img`, SHA-256
`a869d9f63066e50072ca3321614a51b1e42943992e87cb396d0842511c392322`,
`restart_to=fastboot`, frontend do commit `87740ff`, sessão com a aba Metal
primeiro. Trava às 05:32:07 -03, só `fastboot boot` pela RAM, slot `b` antes
e depois, nenhuma partição escrita, trava liberada e conferida ausente;
removida só a `glmetal36` superada.

Visto: `metal.spritekit` em abertura fresca FAIL preto nas duas aberturas,
`metal.scenekit` PASS magenta, aba Metal `done` 106/22/1/8 só com o SIGABRT
nomeado do `mps.scale`; depois, na aba GPU, `spritekit.texture` PASS
magenta e aba GPU 70/4/0/0/10. O desenho do SpriteKit depende de estado
acumulado no processo, não nomeado. Pré-Gate 4 aberto só pelo SpriteKit
estável; Gate 4 fechado.

## Rodada off-line pós-`glmetal38`: primeiro draw não é placeholder, leitura do alvo pode não esperar o attachment (2027-01-01)

Sem aparelho, sem trava, sem PR e sem merge. Comparação, no mesmo log da
`glmetal38`, das duas janelas frescas do `metal.spritekit` (processos 188 e
231, FAIL preto) contra a janela do `spritekit.texture` (processo 231, PASS
magenta), e leitura da criação de pipeline síncrona e assíncrona nas duas
cópias do frontend.

Visto nos logs, o que é igual: as mesmas funções `FastSingle_VertexFunc` e
`FastSingle_FragFunc` do mesmo metallib de 84964 bytes, `options3` com
reflexão pedida e respondida, `writeMask15`, blend premultiplicado
`blend1 rgb1/5 op0 alpha1/5 op0`, `depthStencil=unset(default-compare7-write0)`,
a mesma textura de fragmento 2x2 formato 70 uso 23 com sampler no índice 0
(no processo 231 é literalmente o mesmo objeto id84, alocado antes do draw
fresco que falhou e reutilizado na view e no PASS), os mesmos buffers de
160, 640 e 320 bytes ligados nos índices 1, 0 e 2 nessa ordem, o mesmo
buffer de índices de 120 bytes com as mesmas palavras, draw indexado de 6,
e a mesma ordem de janela: passe criado, pipeline criado, primeiro uso no
encoder, bindings, draw, `getBytes` do alvo. Os valores diferem só como o
teste manda: fresco com `uchar4` magenta em 4 vértices, posições de -0,5 a
0,5 com z 0,5 e coordenadas de 0 a 1; PASS com o mesmo magenta, posições de
-1 a 1 com z 0,5 e as mesmas coordenadas.

Visto nos logs, o que difere: o alvo fresco é formato 80, 64x64, uso 5,
clear preto opaco e sem attachment de profundidade, com pipeline
`color0=80 depth=0 stencil=0` id39 nas duas aberturas; o PASS é formato 70,
96x96, uso 23, clear transparente e profundidade/stencil formato 260 com
`clearDepth0.000`, com pipeline novo id292 `color0=70 depth=260 stencil=260`.
O encoder fresco nunca recebeu viewport nem scissor (só
`cull=0 winding=0 fill=0`); o do PASS recebeu viewport `0,96 96x-96
z=1.000..0.000` e scissor `0,0 96x96`, como o da view. Viewport default
sozinho não explica: draws anteriores do mesmo processo com estado
`default` sobre alvo formato 80 64x64 uso 5 passaram (`metal.vertex`,
`metal.texture`). O tempo também difere: no fresco, do censo do draw ao
`getBytes` do alvo são 5 e 4 ms e ao resultado 7 e 6 ms; no PASS são 11 ms
até o `getBytes` do Jet e 236 ms até o resultado, com o CoreImage no meio.
Entre o fresco e o PASS do processo 231 houve ainda a view com 6 draws do
pipeline id291 (`color0=80 depth=260`), sem leitura de pixel que prove que
ela desenhou: o PASS é o primeiro draw `FastSingle` verificado do processo,
e o pipeline dele também era recém-criado, com o primeiro uso 2 ms depois
do objeto e o draw 7 ms depois.

A hipótese do placeholder assíncrono cai no código e no log. O Jet chamou a
forma síncrona com opções e reflexão (`Jet+da04`, `options3`): não há
nenhuma linha `async ... pipeline` no log inteiro, o objeto id39 nasceu com
handle real e reflexão respondida 13 a 18 ms antes do draw, e o censo do
draw nomeia esse pipeline. Na cópia `core` as formas assíncronas fazem o
pipeline na thread chamadora e chamam o handler antes de voltar; na cópia
`metal-wip` elas vão para o worker serial `compileAsync` e o handler é
assíncrono, mas nenhuma das duas devolve placeholder, e nenhuma foi a forma
usada aqui. Library, funções e sampler do Jet são criados em silêncio nas
duas cópias (sem linha de censo), então o log não nomeia quando nasceram;
nomeia que as funções já estavam no descritor antes do passe e que a textura
id84 foi alocada e preenchida por `replaceRegion` antes do draw fresco. O
cache de shader em disco também não separa: o segundo processo repetiu o
descritor idêntico do id39 e seguiu preto, e o pipeline novo do PASS
desenhou no primeiro draw. O que o código do próprio frontend nomeia é que
o `VkPipeline` do runtime é feito no draw, não na criação do estado, e a
mensagem de making do runtime admite espera pela vez numa fila: o primeiro
draw de um pipeline novo pode demorar a pousar sem que o objeto seja falso.

O defeito nomeável está na espera de leitura. O `getBytes` e o
`replaceRegion` esperam via `waitForResource`, mas essa espera só consultava
`used_resources` do runtime, e se essa referência inclui os attachments de
um passe de render, que nunca são ligados como entrada de shader, não está
nomeado em nenhum lugar desta árvore. Se não inclui, o `getBytes` do alvo
fresco pulou a espera e leu o clear preto enquanto o primeiro draw, com o
making do `VkPipeline` no caminho, ainda pousava, o que também relê a
refutação da `glmetal36`: o `getBytes` do Jet foi nomeado, mas esperar de
fato ele só esperava se o runtime referenciasse o attachment. Não há linha
`waitUntilComplete` no log, então nenhuma outra sincronização nomeada cobre
a leitura.

Correção implementada nas duas cópias do frontend: o `waitForResource`
também espera quando o buffer comprometido é dono do recurso no conjunto
`resourceOwners`, que o próprio frontend já preenche com attachments,
resolve textures e owners ligados, nos dois sentidos de view, e o censo
nomeia uma vez o primeiro caso em que o runtime diz não referenciar e o
conjunto de owners diz que sim, que é o buraco em si se ele existir. A
limpeza dos owners no `finish` passou a ser sob o mesmo lock da cópia que a
espera faz. Se o runtime já referenciava attachments, o comportamento não
muda e a linha nova nunca aparece, o que refuta o buraco na próxima sessão.
Conformidade do frontend verde nas duas cópias e `docs-check` rodados nesta
rodada; a alteração pré-existente em `frontend-conformance-check.py` segue
não tocada e fora deste commit.

Só compila nesta rodada, e nem isso neste host, que não tem o SDK: a
conformidade estática é a prova daqui. Não sabido até a sessão: se
`used_resources` referencia attachments, se a espera nova fecha o
`metal.spritekit` fresco preto e o `spritekit.texture` intermitente, e se
algum chamador lê o alvo de um buffer ainda não comprometido, caso em que a
espera segue sem ver o trabalho e o censo novo não aparece, e se algum
chamador lê de dentro de um handler do próprio buffer, caso em que a espera
nova trava onde antes lia o clear, o que a sessão mostra como trava nomeada
em vez de pixel errado. Critério
pré-Gate 4 segue aberto só pelo SpriteKit desenhando de forma estável;
Gate 4 fechado.

### Sessão glmetal39 (2027-01-01): espera de attachment, fresco segue preto

Imagem `xnu-troika-glmetal39.img`, SHA-256
`a8ad7f8886025ad8023d3f70f6d617ff3a7c8d7ff1f1bd6a664f8df0be328b8e`,
`restart_to=fastboot`, frontend do commit `83b155d`, aba Metal primeiro.
Trava às 05:49:18 -03, só `fastboot boot` pela RAM, slot `b` antes e
depois, nenhuma partição escrita, trava liberada e conferida ausente;
removida só a `glmetal37` superada.

Visto: `metal.spritekit` fresco FAIL preto nas duas aberturas mesmo com a
espera de recurso vendo attachment do passe, `metal.scenekit` PASS, aba
Metal `done` 107/21/1/8 só com o SIGABRT nomeado; depois `spritekit.texture`
PASS magenta e aba GPU 70/4/0/0/10. Pré-Gate 4 aberto só pelo SpriteKit
estável; Gate 4 fechado.

## Rodada off-line pós-`glmetal39`: formato 80 e viewport default refutados, triple raster default é o separador (2027-01-01)

Sem aparelho, sem trava, sem PR e sem merge. Comparação dos draws formato
80 do log da `glmetal39` que passam contra o fresco preto, e leitura da
tradução de formato e do viewport default no frontend, na bridge e no
patch do runtime.

Visto no log, formato 80 não separa: no mesmo processo do fresco, alvo
formato 80 64x64 uso 5, `load2 store1`, sem depth e sem viewport posto
passou em `metal.vertex` (todo pixel certo), `metal.vbuffer` (2016 pixels
dentro interpolados e 2016 fora no clear, contagem exata do mapeamento
NDC para o alvo inteiro), `metal.texture`, `metal.blend` e
`metal.scissor`, todos com estado `default` no censo. O `metal.scenekit`
PASS também desenhou sem viewport posto, em formato 81. No código, o
formato 80 é `MTLPixelFormatBGRA8Unorm` (81 é o `_sRGB`, tabela em
`core/tools/mesa/air/air_metal.c`), e frontend e bridge repassam o valor
cru do descritor da textura e do pipeline, que casam em 80 sem linha de
mismatch; mesmo uma tradução trocada entre BGRA/RGBA ou Unorm/sRGB não
enegrece este caso, porque magenta (255,0,255) e preto são pontos fixos
da troca de canais e da curva sRGB. Store também não separa: `store1` é
o mesmo dos draws formato 80 que passam e são lidos de volta certos.

Visto no log, viewport default sozinho também não separa: os draws acima
provam que encoder sem `setViewport` mapeia para o alvo inteiro neste
runtime, e o frontend e a bridge só chamam `set_viewport` quando o app
chama. O que o censo não nomeava é o `renderTargetWidth/Height` do passe
fresco, entrada que o runtime pode usar para derivar o default; isso
segue não sabido e passa a ser nomeado (abaixo).

O separador nomeável que sobra é o triple raster. Contando o triple final
de cada draw censurado do log inteiro, os únicos dois draws com
`cull=0 winding=0 fill=0` são os dois frescos pretos; todo outro draw com
raster termina em `winding=1` (inclusive `cull=0 winding=1` desenhando no
`metal.stencil.ref` PASS), e o `spritekit.texture` PASS e a view nunca
chamam setter de raster, desenhando o mesmo quad anti-horário (pela ordem
das coordenadas de textura e das duas primeiras posições nomeadas), que é
back face sob o winding default clockwise e que `cull none` tem de
desenhar mesmo assim, sobre o default intocado do runtime. Ou seja: o
fresco é o único caminho que manda explicitamente ao runtime o triple que
já é o default do Metal, e se a tradução desse triple explícito no
runtime tratar `cull none` com winding clockwise como descarte de back
face, o quad some inteiro e sobra o clear preto opaco, exatamente o
visto. Qual setter o Jet chamou não aparece no censo e não muda o triple
enviado, porque o frontend completa os não postos com os defaults.

Correção e sonda nas duas cópias do frontend: setter de raster que só
repete os defaults (0,0,0) num encoder que ainda não enviou raster nenhum
não é repassado ao runtime, que fica no seu default intocado, o mesmo
estado semântico e o mesmo caminho do PASS; o censo nomeia a omissão uma
vez e o estado do draw passa a dizer `cull=0 winding=0
fill=0(default-not-sent)`. Depois de qualquer triple não default enviado,
voltar a 0,0,0 segue repassado como antes. Junto, só nomeação: o censo do
draw diz `viewport=unset` quando nenhum viewport foi posto, e o censo do
passe passa a nomear `rt=<largura>x<altura> array<n> samples<n>` do
descritor, para a próxima sessão fechar também a entrada do viewport
default. Se o fresco virar magenta, a causa era o caminho do triple
default explícito no runtime; se seguir preto com a linha da omissão no
log, essa hipótese cai e o que resta está a jusante dela.

Conformidade do frontend e `docs-check` rodados nesta rodada; a
alteração pré-existente em `frontend-conformance-check.py` segue não
tocada e fora deste commit.

Só compila nesta rodada, e nem isso neste host, que não tem o SDK: a
conformidade estática é a prova daqui. Não sabido até a sessão: se o
runtime descarta back face no triple default explícito, qual
`renderTargetWidth/Height` o passe fresco carrega, e se algum chamador
depende de o setter default chegar ao runtime por efeito colateral fora
da semântica do Metal. Critério pré-Gate 4 segue aberto só pelo SpriteKit
desenhando de forma estável; Gate 4 fechado.

### Sessão glmetal40 (2027-01-01): triple raster omitido, fresco segue preto, rt=0x0

Imagem `xnu-troika-glmetal40.img`, SHA-256
`44cfe1ae3e09999976994a49a7825ac8318baad94e380ac10f924e0f4c1c4390`,
`restart_to=fastboot`, frontend do commit `8b3bdee`, aba Metal primeiro.
Trava às 06:10:37 -03, só `fastboot boot` pela RAM, slot `b` antes e
depois, nenhuma partição escrita, trava liberada e conferida ausente;
removida só a `glmetal38` superada.

Visto: o draw fresco saiu com `cull=0 winding=0 fill=0(default-not-sent)`,
`viewport=unset` e `rt=0x0 array0 samples0`, e o `metal.spritekit` seguiu
preto nas duas aberturas, refutando o triple raster explícito. Aba Metal
`done` 107/21/1/8 só com o SIGABRT nomeado, `metal.scenekit` PASS; depois
`spritekit.texture` PASS e aba GPU 70/4/0/0/10. Pré-Gate 4 aberto só pelo
SpriteKit estável; Gate 4 fechado.

## Rodada off-line pós-`glmetal40`: `rt=0x0` derivado do attachment (2027-01-01)

Sem aparelho, sem trava, sem PR e sem merge. Leitura do log da `glmetal40`
e do caminho do `renderTargetWidth/Height` no frontend, na bridge e no
runtime.

Visto no log: o fresco preto saiu com `rt=0x0 array0 samples0`,
`viewport=unset`, alvo formato 80 64x64 sem depth, e o
`spritekit.texture` PASS desenhou com viewport explícito
(`0,96 96x-96`) também com `rt=0x0`. Mas `rt=0x0` sozinho não separa:
todos os 463 draws censurados do log carregam `rt=0x0`, 382 deles sem
viewport posto, inclusive os draws próprios de estado `default` sem
viewport que passam (formato 80 64x64) e os do RenderBox. Ou seja, ou o
runtime já deriva o viewport default do attachment nesses caminhos, ou
o que enegrece o fresco é uma interação do `rt=0` com outra coisa do
passe dele; a hipótese do viewport default 0x0 fica enfraquecida como
separador único, sem cair como correção.

No código: o frontend repassava `d.renderTargetWidth/Height` crus para
`pass.width/height` nas duas cópias, e a bridge repassava crus para
`pass.render_target_width/height` do runtime (crate externa
`metal2vulkan-runtime`, fora deste repo; nenhum patch em
`core/tools/metal/m2v/` toca viewport ou render target). Frontend e
bridge só chamam `set_viewport` quando o app chama `setViewport:`, então
o viewport default é inteiramente do runtime, derivado do que ele
recebe: attachment e `rt`.

Correção honesta, pela semântica do Metal: o default do descritor é 0 e
0 significa o tamanho dos attachments do passe, não um alvo 0x0. Nas
duas cópias do frontend e na bridge, cada dimensão zero é derivada do
primeiro attachment (cor, senão depth, senão stencil) no nível de mip
dele, com mínimo 1; dimensão posta pelo chamador vai como posta. O censo
do passe passa a nomear `rt=<cru>-><efetivo>`, para a próxima sessão
provar o que foi enviado (o fresco deve sair `rt=0x0->64x64`). Se o
fresco virar magenta, o runtime derivava o viewport default do `rt` e
não do attachment neste caminho; se seguir preto com `rt=0x0->64x64` no
log, a hipótese cai e o que resta está a jusante do tamanho do alvo.

Conformidade do frontend e `docs-check` rodados nesta rodada; a
alteração pré-existente em `frontend-conformance-check.py` segue não
tocada e fora deste commit.

Só compila nesta rodada, e nem isso neste host, que não tem o SDK nem
rustfmt: a conformidade estática é a prova daqui. Não sabido até a
sessão: se o runtime usa o `rt` para o viewport default em algum
caminho, e por que os draws próprios `default` sem viewport e com
`rt=0x0` desenham e o fresco não. Critério pré-Gate 4 segue aberto só
pelo SpriteKit desenhando de forma estável; Gate 4 fechado.

### Sessão glmetal41 (2027-01-01): `rt` derivado, fresco segue preto, panic no `metal.mem.room`

Imagem `xnu-troika-glmetal41.img`, 53.010.432 bytes, SHA-256
`45fe9cb4df58c109ad1fa75d236f650684679eca878f0031eab04b728687ad63`,
`restart_to=fastboot` confirmado dentro da imagem, frontend e bridge do
commit `c86da96` (derivação do `rt=0` nas duas cópias do frontend e na
bridge). A receita foi a das imagens anteriores, descoberta nos registros
do desktop: worktree da branch, conformidade aprovada, bridge recompilada
pela receita da rodada19 (patches AdrenoMetal e `m2v/*.patch`, pool de
16 MiB, `aarch64-apple-ios`), frontend compilado nas duas cópias com 289
avisos cada e nenhum erro (a cópia `metal-wip`, que entra na imagem, com
1.205.904 bytes e SHA-256
`9bf5d1454ec9eb6e19f0b86cddd6cac104878b67c599f50d1af3093424b93d6a`; a
cópia `core` com 1.201.576 bytes e SHA-256
`90aca58b8e8a9a322addce8de75bc9ef3d91de921af1c68ed7927c9592ff334c`; a
bridge recompilada com 22.934.128 bytes e SHA-256
`3b3b889941720455533400dc3f2955930406d12a90c1bce4d47b622238cf4adf`),
ramdisk novo a partir da árvore da `glmetal40` com diferença de exatamente
dois arquivos, o plug-in e a `libmetal2vulkan.dylib`, reextração idêntica,
kernel e loader recompilados e `mkimage.sh` com `-s 1800`, 8 núcleos e
teto 2314/1950. O ramdisk `glmetal-root41.apfs` tem 25.055.232 bytes e
SHA-256 `f606a36ec2033fd4aadf63d2939b313ca259e745ce59160acdabbf5f338985aa`.
A imagem foi copiada para o Mac como arquivo novo, com o mesmo SHA-256 dos
dois lados; removida só a `glmetal39` superada, mantidas a `glmetal40` e a
`glmetal41`. Trava atômica às 08:37:19 -03 gravando frente, hora e imagem,
só `fastboot boot` pela RAM, slot `b` conferido antes, nenhuma partição
escrita e nenhum Android iniciado. Log filtrado
`logs/2027-01-01-pregate4-glmetal41-usb.log`, sem serial, UUID nem
endereço.

Visto: o censo do passe fresco saiu `rt=0x0->64x64`, provando a derivação
enviada ao runtime, e mesmo assim o `metal.spritekit` seguiu FAIL preto
nas duas aberturas frescas, o que refuta o viewport default 0x0 como causa
do fresco preto. O `metal.scenekit` passou magenta nas duas aberturas e o
`mps.scale` caiu com o SIGABRT nomeado na primeira, marcado e pulado na
segunda, como antes. A segunda abertura não fechou: morreu dentro do
`metal.mem.room`, depois da linha de footprint inicial e antes do
resultado, com panic do kernel `ram_banks: unmanaged physical address 0x0`,
e o aparelho retornou sozinho ao fastboot, slot `b`. Não houve `done` da
aba Metal nem aba GPU nesta sessão, portanto `spritekit.texture`,
CoreImage e os números fechados das abas não foram medidos na `glmetal41`;
a sessão automática ficou esperando timeouts com o aparelho já em
fastboot, foi encerrada manualmente e a trava foi liberada e conferida
ausente, com o slot `b` reconfirmado. O panic é crash novo fora do SIGABRT
nomeado e bloqueia o gate por si: nas sessões `glmetal39` e `glmetal40` o
`metal.mem.room` passou sem respring e a aba fechou `done` 107/21/1/8.

Não sabido: se o panic do `metal.mem.room` vem da derivação do `rt` na
bridge recompilada, da derivação no frontend, de outra diferença da
bridge recompilada ou de instabilidade de memória que as sessões
anteriores não dispararam; a `glmetal41` mudou frontend e bridge juntos,
então ela não separa os dois. Também não sabido o estado do
`spritekit.texture` nesta imagem, porque a aba GPU não rodou.

Próximo passo nomeado, em duas frentes separadas. Primeiro isolar a
regressão do `metal.mem.room` com imagem só do frontend novo sobre a
bridge antiga da `glmetal40`: se o `mem.room` voltar a passar e a aba
fechar `done`, a derivação na bridge é a suspeita e ela sai ou é corrigida
antes de qualquer nova hipótese de SpriteKit; se o panic repetir, a
suspeita passa ao frontend ou à instabilidade de memória. Depois, com o
gate de novo fechável, a hipótese seguinte para o fresco preto é
coerência/layout do alvo e da textura do passe fresco (formato 80 64x64
uso 5, sem depth, leitura imediata), comparando o que o passe que desenha
na aba GPU tem de sincronização e layout que o fresco não tem. Critério
pré-Gate 4 segue aberto pelo SpriteKit estável e, nesta sessão, também
pelo panic novo no `metal.mem.room`; Gate 4 fechado.

### Sessão glmetal42 (2027-01-01): frontend novo sobre bridge antiga, `mem.room` passa e aba fecha `done`

Imagem `xnu-troika-glmetal42.img`, 53.010.432 bytes, SHA-256
`97013109724c73b04af890178f1c16e1671ee6f08d2021c74379d2f5ebabe0df`,
`restart_to=fastboot` confirmado dentro da imagem. Isolamento da regressão
da `glmetal41`: só o frontend novo do commit `c86da96` (plug-in
`metal-wip` de 1.205.904 bytes, SHA-256
`9bf5d1454ec9eb6e19f0b86cddd6cac104878b67c599f50d1af3093424b93d6a`, o
mesmo binário da `glmetal41`) sobre a bridge antiga da `glmetal40`
(`libmetal2vulkan.dylib` de 22.917.280 bytes, SHA-256
`4fe143db8b277e6b846cea4b5612db61d3a5b9a1ea62dd3368a88ca6aac42140`),
sem recompilar a bridge. Ramdisk `glmetal-root42.apfs` de 25.055.232
bytes, SHA-256
`7ace567f399354a63e496e6049f35540be93be420c7f65b17fe2a7e64e6a94f2`,
montado da árvore da `glmetal40` com diferença de exatamente um arquivo
em 507, o plug-in; contra a árvore da `glmetal41` a diferença é também
exatamente um arquivo, a bridge. Reextração do ramdisk idêntica, kernel e
loader os mesmos da `glmetal41` (kernel SHA-256
`990dd7c293bc88f6fb37b80fc435e79ec7c6dece2a7da0d83337187d6c55578b`,
loader SHA-256
`12b4b00bc656497252b8e6f3cbe94548e3abc17407d99410b96eef8c6b7e3af3`),
`mkimage.sh` com `-s 1800`, 8 núcleos e teto 2314/1950. Imagem copiada
para o Mac como arquivo novo, com o mesmo SHA-256 dos dois lados;
removida só a `glmetal40` superada, mantidas a `glmetal41` e a
`glmetal42`. Trava atômica às 08:53:41 -03 gravando frente, hora e
imagem, só `fastboot boot` pela RAM, slot `b` conferido antes e depois,
nenhuma partição escrita e nenhum Android iniciado; sessão automática
adaptada da `glmetal41` com aba Metal primeiro e depois a GPU, sem
depender do mantenedor, e com vigia de fastboot nas esperas para não
segurar o aparelho em timeout se ele já tiver voltado ao fastboot.
Retorno ao fastboot, slot `b` reconfirmado, trava liberada e conferida
ausente. Log filtrado `logs/2027-01-01-pregate4-glmetal42-usb.log`, sem
serial, UUID nem endereço.

Visto: nas duas aberturas frescas o censo do passe do SpriteKit saiu
`rt=0x0->64x64` (derivação no frontend enviada ao runtime) e mesmo assim
o `metal.spritekit` seguiu FAIL preto nas duas, com o `metal.scenekit`
PASS magenta nas duas e o `mps.scale` caindo com o SIGABRT nomeado na
primeira abertura, marcado e pulado na segunda. Na segunda abertura o
`metal.mem.room` passou, sem panic e sem respring: footprint de 395 MB
para 1.937 MB com os 32 buffers de 48 MB e a textura de profundidade 4x
segurados, 2,18 s no total e buffer mais lento de 105 ms. A aba Metal
fechou `done` 106/22/1/8 em 137 testes (72,4 s); a diferença para os
107/21/1/8 das `glmetal39`/`glmetal40` é um único teste,
`metal.perf.control` FAIL com 3,14 ms contra o gate de 3 ms, que também
falhou na `glmetal41` com 3,13 ms e passou na `glmetal40` com 2,29 ms,
variação de clock/temperatura não isolada nesta sessão e sem relação
nomeada com o panic. Depois, a aba GPU fechou `done` 70/4/0/0/10 em 84
testes (40,4 s), com `spritekit.texture` PASS magenta e CoreImage
desenhando, os mesmos números das `glmetal39`/`glmetal40`.

Interpretação do isolamento: com o frontend novo e a bridge antiga o
`mem.room` passa e as duas abas fecham `done`, então a suspeita do panic
`ram_banks: unmanaged physical address 0x0` da `glmetal41` passa a ser a
bridge recompilada daquela imagem, a derivação do `rt` nela ou outra
diferença da recompilação; a derivação no frontend, sozinha, não
reproduziu o panic nesta sessão. É suspeita, não prova: foi uma sessão,
e instabilidade de memória que só aparece de vez em quando não fica
excluída por ela. O critério pré-Gate 4 não fecha: o SpriteKit fresco
segue preto nas duas aberturas, então falta o SpriteKit desenhando de
forma estável, e o `metal.perf.control` acima do gate fica registrado
como falha a classificar se repetir com clock e temperatura nomeados.

Só compila nesta rodada: nada novo foi compilado para a `glmetal42`; o
frontend é o binário já compilado da `glmetal41` e a bridge é o binário
antigo da `glmetal40`, e a conformidade estática da rodada anterior segue
sendo a prova fora do aparelho. Não sabido: qual mudança dentro da
bridge recompilada da `glmetal41` disparou o panic, se a derivação do
`rt` na bridge é necessária para algum chamador (o frontend já deriva
antes de chamar), e por que o fresco segue preto com `rt` derivado,
triple raster default omitido, viewport default refutado e espera de
attachment no lugar.

Próximo passo nomeado, em duas frentes separadas. Primeiro, a derivação
do `rt` na bridge sai ou é corrigida e provada fora do aparelho antes de
qualquer imagem nova com bridge recompilada, porque a `glmetal42` prova
que frontend novo sobre bridge antiga fecha as abas sem panic. Depois, a
hipótese seguinte para o fresco preto é coerência/layout do alvo e da
textura do passe fresco (formato 80 64x64 uso 5, sem depth, leitura
imediata), comparando o que o passe que desenha na aba GPU tem de
sincronização e layout que o fresco não tem. Critério pré-Gate 4 segue
aberto pelo SpriteKit estável; o panic novo da `glmetal41` fica isolado
na bridge recompilada e não bloqueia mais por si nesta configuração;
Gate 4 fechado.

## Rodada off-line pós-`glmetal42`: coerência dos buffers escritos via `contents`, derivação do `rt` sai da bridge (2027-01-01)

Sem aparelho, sem trava, sem PR e sem merge nesta rodada. Comparação, no
log da `glmetal42`, do fresco preto contra o `spritekit.texture` PASS e
contra os draws próprios que passam, e leitura do frontend, da bridge e
dos patches `m2v/` no caminho de storage, usage, flush e leitura.

Visto no log, o que não separa: o alvo fresco formato 80 64x64 uso 5
storage 0, sem depth, `load2 store1`, viewport unset e leitura imediata
por `getBytes` cerca de 2 ms depois do censo do draw é o mesmo desenho de
draws próprios que passam no mesmo processo (`metal.vertex`,
`metal.texture` e outros sobre o mesmo alvo, com textura amostrada,
estado `default` e sem viewport), então formato, uso 5, ausência de
depth, layout do alvo e viewport default seguem refutados como separador
único, como já estavam. O PASS da aba GPU difere em alvo formato 70
96x96 uso 23 com depth/stencil 260, viewport explícito virado e scissor,
posições de -1 a 1 e `getBytes` do Jet cerca de 23 ms depois do draw,
com a view e os seus draws no meio; a textura amostrada é o mesmo objeto
2x2 formato 70 uso 23 preenchido por `replaceRegion` antes do fresco e
reutilizado no PASS, e os buffers de 160, 640 e 320 bytes e o de índices
de 120 são novos nos dois casos, preenchidos via `contents`, sem nenhum
`didModifyRange` no log inteiro fora a lista da `metal.api`.

Visto no código: o frontend só limpa cache de CPU para superfícies
importadas (`flushSurfaces`, antes do submit e depois da conclusão);
buffer escrito via `contents` não recebe flush nenhum no frontend, e o
`didModifyRange:` é sem operação. Os patches `m2v/` flusham e invalidam
no runtime só quando o tipo de memória host-visible não é coerente; se o
driver anuncia coerência que o caminho real não tem para estes buffers
pequenos escritos na hora, ninguém limpa a escrita antes de a GPU ler, e
ela lê os zeros da alocação: índices, posições ou cor zerados deixam só
o clear preto opaco, exatamente o fresco. Os draws próprios que passam
entregam bytes na criação ou constantes inline, não buffers escritos via
`contents`, e o PASS lê depois de trabalho intermediário que pode ter
limpado as linhas de cache pelo caminho. A textura amostrada uso 23 na
primeira utilização depois do `replaceRegion` segue como hipótese
seguinte, nomeada e não mexida nesta rodada: uma variável por vez.

Sonda implementada nas duas cópias do frontend, sem fingir capacidade:
antes de submeter, os buffers ligados ao command buffer com até
256 KiB e storage não privado têm o `contents` limpo com o mesmo
`sys_dcache_flush` do caminho de superfícies, e o censo nomeia uma vez
quantos buffers e bytes foram limpos. O teto de 256 KiB é limite da
sonda, para não limpar buffers da escala do `metal.mem.room` a cada
submit, e não afirma que buffer maior escrito via `contents` seja
coerente; se o fresco virar magenta, o próximo passo é alargar ou
rastrear os intervalos escritos, e se seguir preto com a linha do flush
no log, a coerência dos buffers cai e resta a primeira utilização da
textura amostrada uso 23 ou o layout do alvo neste caminho.

Bridge: a derivação do `rt` nela saiu. O frontend já deriva a dimensão
zero do attachment antes de chamar, como a `glmetal42` provou com
`rt=0x0->64x64` sobre a bridge antiga sem panic, e a derivação duplicada
na bridge é a suspeita isolada do panic da `glmetal41`; a bridge volta a
repassar o tamanho como o chamador pôs, com o motivo registrado no
código. A imagem da próxima sessão segue com frontend novo sobre a
bridge antiga da `glmetal40`, uma variável contra a `glmetal42`; a
bridge recompilada sem a derivação só entra em imagem depois de provada
fora do aparelho, e essa prova não é esta rodada de código.

Conformidade do frontend verde nas duas cópias neste host; a alteração
pré-existente em `frontend-conformance-check.py` segue não tocada e fora
deste commit. Só compila nesta rodada, e nem isso neste host, que não
tem o SDK: a conformidade estática é a prova daqui. Não sabido até a
sessão: se a memória host destes buffers é de fato não coerente com a
GPU neste caminho, se o flush fecha o fresco preto nas duas aberturas e
se o custo dele aparece no `metal.perf.control`. Critério pré-Gate 4
segue aberto só pelo SpriteKit desenhando de forma estável; Gate 4
fechado.

### Tentativa da glmetal43, 2027-01-01: bloqueada sem boot

Luis autorizou testar a `glmetal43` pronta. Pré-voo fechou: imagem de
52.961.280 bytes, SHA-256 `2f4e4f19…`, `restart_to=fastboot` na linha de
boot-args, copiada ao MacBook em arquivo novo com tamanho e hash
idênticos dos dois lados, aparelho em fastboot no slot `b`, trava livre e
2,3 GiB livres no MacBook; só a `glmetal41` superada foi removida, com
hash conferido antes, mantidas `glmetal42` e `glmetal43`. A trava foi
adquirida às 09:24:45 -03 gravando frente, hora e imagem. O roteiro de
sessão não encontrou o aparelho em fastboot, não emitiu boot nenhum e
não gerou log serial; conferências seguintes mostraram o aparelho
ausente do USB do MacBook, sem fastboot e sem porta serial. A trava foi
liberada com essa evidência, nenhuma partição foi escrita e nada foi
visto no aparelho nesta tentativa. A `glmetal43` segue só compilada e
não provada; o critério pré-Gate 4 segue aberto só pelo SpriteKit
estável e o Gate 4 segue fechado. Retomar exige o aparelho presente no
USB do MacBook em fastboot no slot `b`.

## Conferência off-line de 2027-01-01 (sem aparelho): dois testes de SpriteKit, e o aparelho em uso

Sem trava, sem boot, sem partição escrita.

Conferido no fonte do System Check e em todos os logs desta frente, versionados
e brutos: `metal.spritekit` e `spritekit.texture` são testes diferentes. O
primeiro, da aba Metal, usa `SKRenderer` num alvo BGRA8 64x64 próprio e lê com
`getBytes`; o segundo, da aba GPU, usa `SKView textureFromNode:` e lê o
`CGImage` de uma textura 32x32. **Não há nenhuma linha
`metal.spritekit PASS` em nenhum log.** As passagens magenta das `glmetal31`,
`glmetal34` e `glmetal38` a `glmetal42` são do `spritekit.texture`; nas
`glmetal31` e `glmetal34` o `metal.spritekit` saiu SKIP (aba GPU antes) e FAIL
preto (processo fresco). Logo, o desenho pelo `SKRenderer` ainda não foi visto
nenhuma vez neste aparelho, e o PASS da aba GPU não é o "quadro bom" do mesmo
caminho: a comparação do censo é entre dois caminhos distintos do SpriteKit.

Imagem da próxima sessão, sem mudança: `xnu-troika-glmetal43.img`, 52.961.280
bytes, SHA-256
`2f4e4f1963f899de1bf1c54cca4c351bd74f5531e85c6fd631e29003473b2c43`,
reconferido no MacBook.

Aparelho: ausente do USB do MacBook nesta conferência, com outra frente
(FairPlay) usando-o sem criar `/tmp/troika-device-lock`. A trava só protege
quem a cria, e as regras comuns de sessão (`sessoes/README.md`) não a citam.
Nenhum boot foi emitido por esta frente.

### Sessão glmetal43 (2027-01-01): flush não resolve o fresco preto

Imagem `xnu-troika-glmetal43.img`, 52.961.280 bytes, SHA-256
`2f4e4f1963f899de1bf1c54cca4c351bd74f5531e85c6fd631e29003473b2c43`, código do commit `9540845`
(frontend novo sobre a bridge antiga), 8 núcleos e teto 2314/1950. Trava às 09:56:50 -03, só
`fastboot boot` pela RAM, slot `b` antes e depois, nenhuma partição escrita, nenhum Android,
retorno à fastboot por `return`, trava liberada. Log filtrado
`logs/2027-01-01-pregate4-glmetal43-usb.log`, SHA-256
`50f13172e5d57546e627c98ad8bc8a94aa8a95fd766486525b8cd3b618414162`, só com as linhas dos testes,
do censo `native-metal`, de clock e temperatura, sem identificadores.

Visto: `metal.spritekit` FAIL preto nas duas aberturas frescas; `metal.scenekit` PASS magenta nas
duas; aba Metal `done` 107/21/1/8 em 137 (72,8 s), único crash o SIGABRT do `mps.scale`; aba GPU
`done` 70/4/0/0/10 em 84 (6,0 s), `spritekit.texture` PASS e os três `coreimage.*` PASS;
`metal.mem.room` PASS em 2,15 s, sem respring nem panic; `metal.perf.control` PASS com 2,31 ms,
`arrays` 1009,37 ms e `toon` 172,89 ms, iguais aos da `glmetal42`. A lista de FAIL é a da
`glmetal42` sem o `perf.control`.

Flush: pelo código, todo buffer ligado por vértice, fragmento e índice, de até 256 KiB e não
privado, entra em `resourceOwners` e é limpo antes do submit, e o `metal.spritekit` seguiu preto.
**Coerência dos buffers de CPU fica refutada como causa suficiente.** Limite da prova: a linha do
censo sai uma vez por processo, então o log não mostra a limpeza no command buffer do SpriteKit
especificamente. Não há custo visível no `metal.perf`; a sonda não é correção e sai quando o
censo seguinte for montado.

Critério pré-Gate 4 segue aberto só pelo `metal.spritekit`. Próximo passo: censo do primeiro
quadro fresco, sem correção.

### Censo off-line do quadro fresco (log da glmetal43) e rota de compilação parada

Lido no log, sem aparelho. O draw fresco do `metal.spritekit` chega completo: clear preto alfa 1,
alvo formato 80 64x64 uso 5, `load2 store1`, sem depth nem stencil, `rt=0x0->64x64`, viewport não
posto, pipeline `FastSingle` com blend 1/5, textura 2x2 formato 70 uso 23 preenchida por
`replaceRegion`, cor `255,0,255,255` nos quatro vértices usados, posições de -0,5 a 0,5, seis índices
válidos e nenhuma constante de função. **Não medido: os bytes da textura 2x2 amostrada.** Se ela for
lida como zero, o blend sobre o preto dá exatamente o quadro visto; é hipótese, não prova.

O pixel lido é `0,0,0,255`, e não zeros: o clear com alfa 1 foi armazenado e lido pelo `getBytes`.
Isso já responde boa parte do primeiro toggle previsto (clear magenta), que fica para depois do
toggle de textura sólida.

A comparação com o quadro que desenha não se faz só com este log: o censo é uma linha por processo
e o trecho da aba GPU não traz os draws do `spritekit.texture`.

Bloqueio de rota: o desktop pelo Tailscale pede uma verificação interativa do Tailscale SSH antes de
abrir a sessão, e o endereço da rede local não respondeu. Nenhuma imagem nova foi compilada. Aparelho
em fastboot, trava livre.
