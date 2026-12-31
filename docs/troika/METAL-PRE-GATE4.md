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

## Fatia 2: stitching

Não iniciada nesta fatia. Ela compõe o grafo de verdade, em vez de recusá-lo, e depende do grafo
real observado na sessão com o `libraryData` respondido e o log completo desta fatia, porque sem
grafo observado o stitcher seria desenho sobre hipótese. O desenho de referência é o do
[METAL-GATE3.md](METAL-GATE3.md), com a dobra do grafo no frontend AIR, e esta seção registra o
que for provado no computador, o que só compila e o que só a sessão prova, quando a fatia fechar.

## Fatia 3: MPS isolado e na aba

Não iniciada nesta fatia. Ela executa o `mps.probe` e o `mps.scale` isolados, nomeia a query
anterior ao crash com o log de respostas do device, e depois executa o MPS dentro da aba Metal
até o `done`, sem crash novo, porque marcador antigo não é execução. Esta seção registra o
resultado quando a fatia fechar.

## Fatia 4: pipeline `nil` do SceneKit

Não iniciada nesta fatia. Ela separa as hipóteses do pipeline `nil` com os chamadores já nomeados
e o journal `pipelines.log` recuperado na sessão, e só mexe em família ou perfil com essa
evidência, porque afirmar uma família sem as linhas da tabela pode trocar `nil` por crash. O
fecho é o SceneKit desenhando com pipeline válido e snapshot com o meio magenta, registrado
nesta seção quando a fatia fechar.

## Fatia 5: imagem, fila e sessão única

Não iniciada nesta fatia. Ela deixa a imagem pronta com hash e `restart_to=fastboot` registrados
e a fila da sessão única elencada, na ordem da direção, com o `metal.perf` medido só com clock e
temperatura durante a medição e com a recuperação dos dois logs, a captura serial e o journal
`pipelines.log`. O aparelho só entra quando o mantenedor liberar, e esta seção registra o que a
sessão provou, separado do que só compilava.

## Provado, só compila, não sabido

- **Visto no aparelho:** nada novo nesta fatia; a base continua sendo a sessão da `glmetal9`
  registrada no [METAL-GATE2.md](METAL-GATE2.md).
- **Provado no computador:** o `libraryData` responde os bytes reais guardados nos sete sítios
  de criação, com recusa nomeada quando não há bytes, o log do grafo cobre descriptor, archives,
  funções, grafos, atributos, nós, argumentos e dependências com linha de fim, e o teste de
  conformidade estendido aprova as duas cópias neste computador e no desktop. A classificação
  acima cobre todos os FAIL, CRASHED e SKIP da base, com as bloqueantes nomeadas.
- **Só compila:** as duas cópias do frontend compilam no desktop com o SDK 16.5, com os hashes e
  tamanhos registrados acima; nenhuma imagem final foi gerada nesta fatia e nada disso rodou no
  aparelho.
- **Não sabido:** se o chamador do `libraryData` aceita `NSData`, qual é o grafo real de
  stitching do CoreImage e do SpriteKit, qual é a query anterior ao crash do MPS, qual é a causa
  do pipeline `nil` do SceneKit, qual é a causa do defeito sRGB/MSAA e do `metal.ui.text`
  intermitente, se os quatro marcadores antigos passam nesta imagem e qualquer número do caminho
  nativo. Tudo isso é prova da sessão única, quando o mantenedor liberar o aparelho.
