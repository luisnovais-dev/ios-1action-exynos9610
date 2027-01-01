# Metal nativo, Gate 3 (off-line): desenho do caminho nativo para a Mali-G72 MP3

Desenho fechado em 2026-12-30, sem implementação, sem aparelho, para o mantenedor validar antes
do Gate 4. Base: [METAL-GATE1.md](METAL-GATE1.md) (frente atual fechada off-line, testes
K40-only excluídos), [METAL-GATE2.md](METAL-GATE2.md) (base medida na `glmetal9`: aba Metal
fechando `done` 98/23/8/8 em 137, aba GPU 67/4/3/10 em 84, crash de `libraryData` no
CoreImage/SpriteKit, pipeline `nil` do SceneKit, `metal.perf` a frio com GPU a 47,0 °C) e
[METAL.md](METAL.md)/[GPU-RESULTADOS.md](GPU-RESULTADOS.md) (custo atual: GPU cerca de 13 ms
por quadro a 1053 MHz, thread de desenho cerca de 31 ms de CPU por quadro, 20 a 24 quadros por
segundo). Objetivo: Metal direto sobre Panfrost, AIR para NIR para Mali, removendo a tradução
metal2vulkan para Vulkan/PanVk. Critério de entregue, sem mudança: aba Metal fechando `done` no
caminho nativo, CoreImage e SpriteKit funcionando, SceneKit desenhando com pipeline válido e
fluidez medida melhor que a base, nas mesmas cenas.

## Desenho em uma frase

Manter o frontend `NB*` atual, que já cobre a superfície medida no aparelho, e trocar só o
backend atrás da ABI `nmb_*` existente: uma bridge nova implementa os handles sobre o frontend
AIR que já existe neste repositório (`core/tools/mesa/air/`, MIT) compilando para o Panfrost
Gallium da Mali-G72, com o caminho metal2vulkan/PanVk mantido como fallback selecionável e o
`backboardd` continuando em OpenGL ES (`metal=2`) até o nativo provar desenho e present.

## O que já existe neste repositório (inventário, não claim)

O Gate 3 não parte do zero, e essa é a descoberta que mais muda o desenho:

- **Frontend atual** em duas cópias sincronizadas (`metal-wip/frontend/`, a que rodou na
  `glmetal8`/`glmetal9`, e `core/userland/src/metalvk/`), 2.493 linhas no
  `NativeBridgeMetalFrontend.mm`, 20 classes `NB*` declarando os protocolos Metal desde o
  Gate 1, recusas logadas e diagnósticos dos Gates 1 e 2. A ABI C da bridge é `nmb_*` em
  `core/tools/metal/bridge/NativeMetalObjects.h`; quem a implementa hoje é
  `NativeMetalObjects.rs` sobre o runtime do metal2vulkan (biblioteca separada
  `libmetal2vulkan.dylib`, exigência da licença GPL-2.0-or-later ou LGPL-3.0-or-later dele).
- **Frontend AIR já no repo**, MIT arquivo a arquivo (cabeçalho SPDX "Darwin on redwood
  contributors"): `core/tools/mesa/air/` com leitor de bitcode AIR próprio sem linkar LLVM
  (`air_bitcode.c`, `air_module.c`, `air_metallib.c`), tradutor AIR para NIR (`air_to_nir.c`,
  4.097 linhas, já com tratamento dos wrappers que as funções costuradas do CoreImage tomam),
  e o contrato `air_metal.h` (1.314 linhas, "AIR entra, pipeline sai") implementado em
  `air_metal.c` (7.095 linhas), que já compila com `GALLIUM_PANFROST` e inclui os headers do
  Panfrost. `core/tools/mk-mesa.sh` copia isso para `src/compiler/air` e, com `AIR=1`, produz
  `libhakiosair.dylib`. É o mesmo desenho do Note8 (`HakiosMetal.bundle` com `libhakiosair`).
- **Device nativo já escrito**: `core/userland/src/hakiosmetal_air.m` (6.343 linhas) declara o
  device como subclasse de `_MTLDevice`, abre o serviço de GPU do kernel e carrega o
  `libhakiosair.dylib` por `dlopen`. Segundo o próprio cabeçalho, faltam nele heaps, blit
  encoders, eventos, resolve multisample e metade do viewport; e por leitura de código ele
  **não** responde `libraryData` nem compõe stitching, ou seja, trocar o bundle por ele
  reproduziria a falha do CoreImage do Gate 2. Ele já documenta, medido, o papel do
  `featureProfile` nas famílias que `supportsFamily:` responde e a escada do MPS de Apple8
  (1008) até Apple2 (1002) — evidência direta para a query do MPS vista no Gate 2
  (`supportsFamily` 1008/1006/1005 respondendo zero).
- **Kernel e transporte prontos**: o serviço IOKit `HakiosMali`
  (`core/drivers/gpu/hakios.mali.cpp`) fala a interface DRM panfrost do Linux e já serve o
  Panfrost Gallium do OpenGL ES e o PanVk; o transporte de usuário é
  `core/tools/mesa/hakios-drm/hakios.drm.c`. Limites atuais declarados: sem espaço de
  endereços por programa, sem interrupções e sem buffers compartilhados entre programas.
  Nenhuma mudança de kernel é pré-requisito para começar.
- **Carregamento e fallback prontos**: `metal=` no kernel anuncia o plug-in
  `HakiosMetal.bundle`; `hakios_metal_shown.c` decide quem vê o device (`metal=1` só
  `metal_test`, `metal=2` todos menos `backboardd`, `metal=3` todos); backend que não abre
  devolve `nil` e o Metal entende que não há plug-in, preservando o OpenGL ES. Esse
  comportamento é o fallback mais importante a preservar.

## Os dois encaixes possíveis, e a recomendação

**Encaixe A, trocar o bundle pelo device nativo** (`hakiosmetal_air.m` +
`libhakiosair.dylib` com Panfrost). Reaproveita um device já escrito, mas troca a superfície
inteira de uma vez: perde conformidade, recusas logadas e diagnósticos dos Gates 1 e 2, e
herda as faltas declaradas dele (heaps, blit, eventos, resolve, `libraryData`, stitching).
Cada regressão viraria investigação nova sem a instrumentação que acabou de fechar a base.

**Encaixe B, bridge nova atrás da ABI `nmb_*` (recomendado).** O frontend `NB*` fica; uma
bridge nova implementa os handles `nmb_*` sobre os `rwa_*` de `air_metal.h`, e
`HakiosMetalVK.mm` passa a abrir o caminho nativo em vez do ICD Vulkan, por seleção explícita
(boot-arg ou arquivo ao lado do bundle, no padrão do `HakiosMetal.icd`/`HakiosMetal.clients`
que já existe). Preserva comportamento provado e diagnósticos, mantém o metal2vulkan como
fallback na mesma imagem e permite comparar os dois backends trocando um arquivo do ramdisk,
como na `glmetal9`. O custo é traduzir objetos que hoje o runtime do metal2vulkan resolve —
binary archives, heaps, eventos, encoder paralelo, cache de pipelines — para um backend
Gallium que não os tem prontos; cada um vira emulação nomeada ou recusa honesta logada, nunca
silêncio. O `hakiosmetal_air.m` entra como referência de leitura e fonte de peças (perfil de
famílias, present, IOSurface), não como substituto.

Alternativa faseada dentro do B: começar pelo compute e pelo render simples atrás de
`metal=1` (só `metal_test`), provar submissão, fence e pixels, e só então abrir para os
aplicativos com `metal=2`. É a ordem das fatias do Gate 4 abaixo; não há fase em que o
`backboardd` veja o device antes da prova do Gate 5.

## Caminho AIR para NIR para Panfrost na Mali-G72 MP3

1. O aplicativo entrega metallib/AIR ao frontend `NB*`, como hoje; a biblioteca e a função
   nascem na bridge nova guardando os bytes AIR e o nome, sem compilar ainda.
2. Na criação do pipeline, a bridge chama o frontend AIR do repo: leitor de bitcode próprio,
   AIR para NIR (`air_to_nir.c`), pré/pós-processamento do Panfrost e compilador Bifrost do
   Mesa gerando o binário da G72, com cache de pipeline em disco chaveado por hash do AIR mais
   estado (a referência do iphont registra custo de primeiro boot de 77 a 103 pipelines e
   cerca de 40 s no UniXNU, resolvido com cache; aqui o número é claim de referência, a medir).
3. Recursos e comandos vão pelo Panfrost Gallium sobre o `HakiosMali`, o mesmo caminho que já
   desenha o OpenGL ES dos aplicativos hoje: buffers e texturas em memória compartilhada,
   jobs submetidos pela interface DRM panfrost, fences pelos números de job que o serviço já
   expõe. Sem Vulkan, sem PanVk, sem anunciar Vulkan 1.2 que o Mesa não declara para a v6.
4. Present segue o desenho atual (`presentDrawable:afterMinimumDuration:`, IOSurface), com o
   servidor de janelas em GLES compondo, como no Note8.

O que muda em relação às referências: a G71 do Note8 é Bifrost como a G72, mas MP20 contra
MP3 — desenho transfere, desempenho não. A G77 do S20 e a G710 do Pixel 7a são Valhall, com
ISA e, na G710, firmware CSF que a G72 não tem; do qkuz transfere o frontend AIR (que é o
mesmo código já presente neste repo, MIT) e a ideia do patch de spill no alocador Bifrost,
não a submissão manual de command streams nem os descritores Valhall. Da Adreno transfere o
método de medição e o problema do QuartzCore sem `default.metallib` com escolha de variante
de uber shader por label, que é do iOS 16.5 e não da GPU — relevante só se um dia o
`backboardd` for para Metal (`metal=3`), fora do critério atual. Para a Mali-G72 exata, o
catálogo UniXNU registra Panfrost sobre HakiosMali no Exynos 9810 com **Metal não testado**:
não há prova pública de Metal submetendo, completando fence e produzindo pixels numa G72, e
este desenho não a pressupõe.

## Stitcher e `libraryData`: pré-requisito, não polimento

Evidência do Gate 2: com a conformidade declarada, CoreImage e SpriteKit morrem em
`-[NBFunction libraryData]: unrecognized selector` depois de falhar ao carregar
`ci_stdlib`/`ci_filters`/`ci_filters_stitchable`, antes de montar o descriptor costurado. O
grafo real continua não observado. Desenho, nesta ordem:

1. **`libraryData` honesto primeiro**, ainda no caminho atual: responder os bytes AIR da
   função (que a bridge guarda) sem fingir biblioteca costurada, e o censo do que mais o
   framework pedir a seguir, logando cada seletor novo. Isso destrava a observação do grafo
   na próxima sessão e vale para os dois backends.
2. **Stitcher no frontend AIR**: o grafo (`MTLStitchedLibraryDescriptor` com funções, nós,
   argumentos e dependências) é dobrado num único entry point NIR que chama os nós em ordem,
   reusando o link/inline do tradutor. É onde o `air_to_nir.c` do repo já trata os wrappers
   das funções costuradas do CoreImage, e onde o `air_stitch.c` do qkuz ajuda só como parser
   de descrição para teste — a dobra em si não está nele. A alternativa de sintetizar bitcode
   AIR na bridge continua mais frágil e fica descartada salvo prova em contrário.
3. Sem grafo observado, nenhum nome de nó é dado como fato; os nomes citados em documentos
   anteriores seguem hipótese.

## Superfícies que CoreImage, SpriteKit, SceneKit e MPS exigem

- **CoreImage/SpriteKit**: `libraryData`, stitching composto, bibliotecas do sistema
  carregando (`ci_stdlib` e afins) e pixels conferidos contra o caminho GL, que hoje passa
  sem Metal e é a referência. SpriteKit soma ritmo (`spritekit.view`, 11 updates em 1,0 s na
  base) além de pixels.
- **SceneKit**: pipeline válido em vez de `nil` com chamadores do próprio SceneKit, snapshot
  com o meio magenta e journal `pipelines.log` recuperado para separar H1 (variante herdada
  ou gate de família), H2 (assíncrono fora da janela) e H3 (archive estrangeiro). O desenho
  não mexe em família sem essa evidência; afirmar Apple4 sem as linhas da tabela pode trocar
  `nil` por crash, como registrado no Gate 1.
- **MPS**: `mps.histogram` e `mps.convolution` já passam; scale/blur/probe caíam no mesmo
  `pc` e não reproduziram no Gate 2 porque estavam marcados. As queries anteriores à janela
  são `supportsFamily` 1008/1006/1005 iguais a zero. O desenho trata família como promessa
  medida: perfil mínimo que responda a escada do MPS sem prometer recurso que o backend não
  tem, decidido com o log de queries e o journal, nunca inventando `gpuCoreCount`.
- **Gerais que continuam no critério** (não K40): PVRTC, ClipDistance, FramebufferFetch,
  StageStoresAndAtomics, intrínsecos AIR desconhecidos, `A1BGR5Unorm`, indiretos, restart,
  occlusion e o NaN de `metal.perf.arrays`. Cada um é classificado no Gate 4 como suportado
  pelo Panfrost/Bifrost, emulado, ou recusado por nome com justificativa; nenhum some do
  denominador sem registro.

## Referências: aproveitamento, agradecimento e licença

Leitura completa das seis em 2026-12-30. Nenhum código foi copiado neste gate. Claim de
referência não é fato provado aqui.

- **Note8, Exynos 8895, Mali-G71** (https://hackios.appaiproxy.com/device/note8): desenho
  `HakiosMetal.bundle` + `libhakiosair`, AIR para NIR para Panfrost, Metal nos aplicativos em
  iOS 16.5 com `backboardd` em GLES, rolagem a 56 quadros por segundo e 9 µs de driver
  citados sem método detalhado. É a prova Bifrost mais próxima e o estado intermediário
  adotado neste desenho. Página sem licença declarada; repo `olivia-hye/scion-greatlte`
  NOASSERTION, XNU em APSL 2.0 e resto por cabeçalho de arquivo — nada copiado sem ler o
  cabeçalho. Obrigado a @olivia-hye, Scion-Project e HakiOS.
- **S20, Exynos 990, Mali-G77** (https://hackios.appaiproxy.com/device/s20): mesmo desenho em
  Valhall, rotulado pela própria página como claim de repo/post, sem fluidez medida. Confirma
  o padrão, não serve de medida nem de código para Bifrost. Licença NOASSERTION com APSL 2.0
  no XNU. Obrigado a Jesvi-iOS, HakiOS, Mu-Silicium e Mesa.
- **HakiOS, Metal na Adreno** (https://hackios-web.vercel.app/en/docs/reference/metal):
  comparação medida no POCO X5 Pro, nativo 100 a 104 quadros por segundo contra 50 a 57 com
  metal2vulkan, com roteiro, condições e limites declarados; desenho de variantes de uber
  shader por label e o problema do `default.metallib` ausente. Aproveita-se o método e o
  alerta de variante errada virando branco/cinza; backend e números não transferem. Licença
  declarada só a do metal2vulkan, GPL-2.0-or-later ou LGPL-3.0-or-later, link estático
  marcado a verificar para distribuição. Obrigado a HakiOS/oosexgang, UniXNU e steelbrain.
- **UniXNU NativeMetal e catálogo** (https://hackios.appaiproxy.com/docs/gpu-drivers): Metal
  nativo sem metal2vulkan/Vulkan/Turnip na Adreno e o mapa por modelo, incluindo Mali-G72 no
  S9 com Panfrost provado e Metal não testado. Aproveita-se o critério de prova: imagem
  conhecida por submissão, fence completada e pixels corretos na própria GPU, com fps só com
  cena, resolução e método. Página sem licença própria; NativeMetal citado como MIT na
  pesquisa do iphont. Obrigado a UniXNU, Scion-Project e HakiOS.
- **Pixel 7a, Mali-G710, qkuz/hackios-lynx-27.2** (https://github.com/qkuz/hackios-lynx-27.2,
  commit `dc2d051` conferido fora do repo): frontend AIR de 21.307 linhas sobre o corpus do
  iOS 16.5, compilador Panfrost/Bifrost do Mesa 26.2.6 sem Gallium nem Vulkan, submissão
  manual via panthor/CSF. Licença conferida arquivo a arquivo: os 15 arquivos de
  `metal/air-mesa26/` (incluindo `air_stitch.c`, que é parser de descrição de grafo para
  teste, não o stitcher) são MIT por cabeçalho SPDX dos Darwin on redwood contributors — o
  mesmo frontend já presente neste repo em `core/tools/mesa/air/`; `metal/mali/` é MIT pelo
  `LICENSE` da raiz sem cabeçalho no arquivo; `drivers/` e `patches/` são APSL 2.0;
  `metal/mk-pan-ios.sh`, o patch de spill e `userland/metal-mali.sh` estão fora da enumeração
  da raiz e sem cabeçalho, cobertura ambígua — reescrever os nossos e reaplicar a ideia do
  spill a partir da descrição, não copiar presumindo MIT. README afirma GPU funcionando sem
  log, teste ou captura no repo, com inconsistências internas de nome de GPU; é claim.
  Obrigado a qkuz, ArThirtyFour, Darwin on redwood contributors, HakiOS e Mesa/Panfrost.
- **Pesquisa iphont** (https://git.haxi0.com/haxi0/iphont/raw/branch/main/docs/research/metal-native.md):
  caminhos existentes, custo de manter Gallium contra migrar para Vulkan com metal2vulkan,
  critério de custo total até o servidor de janelas em Metal e mapa de licenças (NativeMetal
  MIT, NullMoth PolyForm Noncommercial só como desenho, metal2vulkan LGPL-3.0-or-later).
  Aproveita-se o critério e os achados de porte (seletor de perfil do iOS 16.5, cache de
  pipelines). O documento não declara a licença do próprio iphont. Obrigado a haxi0/iphont e
  UniXNU.

O que precisa ser escrito do zero neste desenho: a bridge `nmb_*` sobre `air_metal.h`, a
dobra do grafo de stitching no NIR, `libraryData` e o censo seguinte, a emulação ou recusa
nomeada de binary archives/heaps/eventos/encoder paralelo sobre Gallium, os scripts de build
do backend nativo e a seleção de backend no bundle. O que se reaproveita sem cópia nova: o
frontend AIR MIT já no repo, o Panfrost Gallium e o `HakiosMali` já provados no aparelho pelo
OpenGL ES, e o frontend `NB*` com seus diagnósticos.

## Estimativa de ganho, com premissas

Sem promessa. Premissas explícitas: a GPU leva cerca de 13 ms por quadro a 1053 MHz e a
thread de desenho cerca de 31 ms de CPU no caminho atual, com 20 a 24 quadros por segundo; o
caminho nativo remove a tradução por desenho do metal2vulkan e a camada Vulkan/PanVk, mas não
remove o custo do frontend `NB*`, do Gallium nem do governador térmico (teto de 949 MHz a
75 °C já exercitado). Se a fração removível for metade a dois terços dos 31 ms, a thread cai
para cerca de 10 a 16 ms e o limite passa a ser a GPU e o present, com fluidez plausível na
faixa de 35 a 45 quadros por segundo nas mesmas cenas — estimativa a partir das premissas,
não medição. A comparação da Adreno (cerca de 2x) e os 56 quadros do Note8 MP20 não são
transferíveis para a MP3 e não entram na estimativa. O Gate 5 mede nas mesmas cenas da base,
com temperatura e clock registrados, e é ele que decide.

## Riscos e não provados

- Nenhuma prova pública de Metal em Mali-G72; a primeira submissão nativa pode falhar em
  descritores, tiling ou fence, e o desenho assume iteração com o fallback intacto.
- O frontend AIR do repo nasceu para outro backend e outro aparelho; cobertura de
  intrínsecos AIR do iOS 16.5 na Bifrost é claim até compilar o corpus e rodar no aparelho.
- Gallium é modelo de estado ligado com sincronização implícita; command buffers, eventos e
  heaps do Metal viram emulação, e cada emulação é um lugar para divergir em silêncio —
  recusar por nome é preferível a fingir.
- Stitching sem grafo observado é desenho sobre hipótese; `libraryData` pode revelar outra
  superfície antes do descriptor, como já aconteceu uma vez.
- Família/perfil errado troca `nil` por crash ou promete recurso ausente; MPS e SceneKit
  dependem dessa decisão e ela só se fecha com log e journal.
- Cache de pipelines frio pode custar dezenas de segundos no primeiro boot (claim do
  UniXNU via iphont); sem cache em disco o critério de fluidez não se sustenta.
- Licença: frontend AIR MIT com aviso preservado; scripts e patch de spill do qkuz sem
  cobertura clara não são copiados; metal2vulkan continua biblioteca separada enquanto for
  fallback; nada de material da Apple ou do fabricante no repo.

## Fatias do Gate 4 (off-line, cada uma compilável e testável no computador)

1. `libraryData` honesto e censo de seletores no frontend atual, nas duas cópias, com a
   verificação estática estendida. Testável no computador; destrava a observação do grafo.
2. Bridge `nmb_*` mínima sobre `air_metal.h`: device, buffer, biblioteca, função, pipeline
   de compute e dispatch, atrás de seleção de backend desligada por padrão. Compila com o
   theos no desktop e com teste de host do tradutor AIR sobre corpus sintético.
3. Render mínimo: pipeline de render, encoder, draw, textura e present para IOSurface,
   com imagem conhecida conferida por checksum no computador onde der e recusas nomeadas
   para o resto. Cache de pipelines em disco entra aqui.
4. Stitcher: dobra do grafo no NIR com testes de grafo sintético no computador, incluindo o
   parser de descrição como ferramenta de teste; grafo real só depois da observação.
5. Superfícies restantes por evidência: heaps, eventos, blit, binary archives e encoder
   paralelo como emulação ou recusa nomeada; perfil de famílias decidido com o log do MPS e
   o journal do SceneKit recuperados; classificação dos FAIL gerais restantes.
6. Imagens prontas: ramdisk trocando só o backend selecionado, hash e `restart_to=fastboot`
   registrados, fila do Gate 5 elencada. Sem ocupar o aparelho.

## Fila do Gate 5 (sessão única, mesmas cenas da base)

Pré-voo de hash, slot e `restart_to=fastboot`; boot com temperatura inicial; imagem conhecida
por submissão, fence e pixels no caminho nativo; `metal.perf` a frio e depois quente com
clock registrado; CoreImage e SpriteKit com pixels contra o GL; SceneKit desenhando com
pipeline válido e snapshot; MPS isolado; aba Metal até o `done` contra 98/23/8/8 e aba GPU
contra 67/4/3/10, K40-only excluídos; fluidez nas mesmas cenas da base de 20 a 24 quadros
por segundo com temperatura; retorno ao fastboot sem panic e logs filtrados com hash. Um
teste por vez, parando na primeira falha de cada frente.

## Decisões para o mantenedor validar

1. **Encaixe B (bridge nova atrás da ABI `nmb_*`, frontend `NB*` mantido) contra encaixe A
   (trocar o bundle pelo device nativo já escrito).** B preserva superfície e diagnósticos
   provados e mantém fallback na mesma imagem; A reaproveita um device pronto mas troca tudo
   de uma vez e herda as faltas dele. Recomendação: B, com o `hakiosmetal_air.m` como
   referência e fonte de peças. Responder B autoriza o Gate 4 nas fatias acima; responder A
   autoriza redesenhar as fatias em torno do device nativo antes de codar.
2. **`backboardd` fora do Metal até depois do Gate 5 (`metal=2`), contra mirar `metal=3`
   já no Gate 4.** Fora mantém o critério atual e o estado intermediário do Note8; dentro
   exige resolver o `default.metallib` do QuartzCore e variantes por label antes de provar
   aplicativo. Recomendação: fora. Autoriza desenhar present só para aplicativo; a outra
   resposta acrescenta a frente do servidor de janelas ao Gate 4.
3. **Fallback metal2vulkan/PanVk mantido selecionável na mesma imagem, contra remover ao
   ligar o nativo.** Manter custa tamanho de ramdisk e a biblioteca separada da licença dele,
   mas permite comparar backends trocando um arquivo e voltar sem nova imagem. Recomendação:
   manter até o Gate 5 fechar. Remover só depois, em decisão própria.
4. **`libraryData` e observação do grafo antes do stitcher, contra escrever o stitcher
   direto sobre hipótese.** Antes custa uma sessão curta a mais no aparelho dentro da fila do
   Gate 5 ou antes dela; direto arrisca compor o grafo errado. Recomendação: antes, como
   fatia 1 do Gate 4. Autoriza a fatia 1 mesmo antes das demais.
5. **Frontend AIR do repo como base, contra importar a cópia mais nova do qkuz.** O do repo
   já compila com Panfrost e é MIT arquivo a arquivo; o do qkuz pode estar mais novo, mas
   vem com ambiguidade de cobertura nos scripts e claim sem evidência. Recomendação: base do
   repo, trazendo do qkuz só o que a leitura arquivo a arquivo justificar, com aviso MIT
   preservado. Autoriza comparar os dois frontends na fatia 2 e registrar a diferença.

## Decisões validadas pelo mantenedor (2027-01-01)

Em 2027-01-01 às 02:23 -03 o mantenedor validou as cinco decisões
acima, com dois ajustes sobre a recomendação:

1. Encaixe B: concordou. Bridge nova atrás da ABI `nmb_*`, frontend
   `NB*` mantido.
2. `backboardd` fora do Metal por enquanto: concordou, anotado como
   follow-up para depois do caminho nativo provado nos aplicativos.
3. Caminho com tradução substituído completamente: sem manter o
   fallback metal2vulkan/PanVk selecionável na mesma imagem. Diverge da
   recomendação de manter até o Gate 5 fechar; a comparação entre
   backends, se necessária, é entre imagens, não por seleção dentro da
   mesma.
4. Bytes e grafo antes do stitcher: combinado, como recomendado.
5. Frontend AIR do repo como base: combinado, como recomendado.

A validação não abre o Gate 4 sozinha: ele segue fechado até o
critério pré-Gate 4 fechar no aparelho, documentado e commitado, como
registrado em `METAL-PRE-GATE4.md`.

## Provado, claim de referência e não sabido

- **Provado no aparelho:** a base dos Gates 1 e 2 acima, o OpenGL ES pelo Panfrost Gallium
  desenhando nos aplicativos, o PanVk achando a GPU e o custo atual de CPU por quadro.
- **Provado no computador:** o frontend AIR MIT e o device nativo existem neste repo e
  compilam com `GALLIUM_PANFROST`; as licenças citadas foram conferidas arquivo a arquivo
  onde indicado.
- **Claim de referência:** 56 quadros do Note8, desenho do S20, comparação da Adreno, GPU do
  Pixel 7a funcionando, números do iphont e do UniXNU. Nenhum é medição deste projeto.
- **Não sabido:** Metal funcionando em qualquer Mali-G72, o grafo real de stitching, a query
  que precede o crash do MPS, a separação H1/H2/H3 do SceneKit, cobertura de intrínsecos AIR
  na Bifrost e qualquer fluidez do caminho nativo. O Gate 4 só abre depois da validação
  destas decisões pelo mantenedor.
