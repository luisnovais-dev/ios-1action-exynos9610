# Metal nativo, Gate 2: base medida no aparelho (glmetal9)

Sessão única no aparelho em 2026-12-30, seguindo a fila do [METAL-GATE1.md](METAL-GATE1.md),
com a imagem `xnu-troika-glmetal9.img` por `fastboot boot` pela RAM, slot `b`, kernel fix7,
`metal=2 applog=1`. Nenhuma partição foi escrita. Log filtrado:
[2026-12-30-gate2-glmetal9-usb.log](logs/2026-12-30-gate2-glmetal9-usb.log) (SHA-256
`3122f18c…`); log bruto fora do git, 68.515 linhas, SHA-256 `b3dd1680…`. A captura serial teve
buracos: o leitor da porta USB morreu duas vezes e foi reiniciado em loop; resultados entre
execuções foram deduplicados no log filtrado.

## Pré-voo e boot

- Imagem copiada do desktop para a máquina do aparelho em arquivo novo, tamanho e SHA-256
  idênticos dos dois lados: 51.771.392 bytes,
  `0534c30e9cde9c368d77f374846beb49b20411c6cb025586327f6dd687a9f14e`.
  `restart_to=fastboot` confirmado dentro da imagem e `current-slot` igual a `b` antes do boot.
- Boot estável: tela inicial desenhada (captura pela USB), 0 `hakios-guard`,
  0 `MESA: error: mmap`. Temperatura inicial: GPU 47,0 °C na linha de DVFS do boot e CPU
  46–47 °C; aparelho frio em relação à faixa de 69–71 °C da rodada da `glmetal8`.

## Aba Metal e `metal.perf`

- A aba Metal **fechou `done`**: `done 98 pass, 23 fail, 8 crashed, 8 skipped (137 tests,
  76.7 s)`, repetido numa execução seguinte com os mesmos números. Na `glmetal8` ela não fechou
  em cinco execuções (119 distintos: 93/18/4/4). Os 8 CRASHED são marcados de aberturas
  anteriores (`metal.mps`, `mps.blur`, `mps.scale`, `mps.probe`, `metal.gputime`,
  `metal.engine.screen`, `metal.consts.many`, `metal.compute.skinning`), não crashes novos
  desta imagem; `mps.histogram` e `mps.convolution` PASS e `metal.mem.room` PASS (2,59 s).
- `metal.perf` a frio, primeira execução que o alcançou: `control` **FAIL 8,01 ms** (gate de
  3 ms, limiar do K40 fora do critério), `arrays` FAIL 1.009,49 ms com NaN, `toon` FAIL
  172,79 ms. Repetiu 8,00 e 7,99 ms nas execuções seguintes. Contra a base quente da
  `glmetal8` (2,34 / 920,49 / 42,97 ms a 1053 MHz e 69–71 °C), o control ficou 3,4x mais lento:
  a razão é compatível com a GPU em clock baixo no aparelho frio (o governador sobe com carga e
  temperatura; a linha de DVFS do trecho registra 683 MHz a 57 °C), não com regressão do
  frontend, mas o clock exato durante o `perf` não foi isolado. Não é número comparável de
  fluidez; fica registrado como medida a frio com essa ressalva.
- FAIL gerais iguais aos da base (PVRTC, ClipDistance, FramebufferFetch, StageStoresAndAtomics,
  UnknownIntrinsic, A1BGR5Unorm, indiretos, restart, occlusion, `metal.spritekit` preto,
  `metal.scenekit` branco) e os K40-only excluídos no Gate 1. `metal.ui.text` falhou numa
  execução e o total do `done` (23 FAIL) é o da execução fechada.

## CoreImage, SpriteKit e SceneKit (aba GPU)

A aba GPU fechou `done 67 pass, 4 fail, 3 crashed, 0 hung, 10 skipped (84 tests)` em quatro
execuções, contra 69/5/0/10 numa execução da `glmetal8`.

- **CoreImage/SpriteKit: a conformidade avançou a falha, que virou crash nomeado.**
  `coreimage.software`, `coreimage.default` e `spritekit.texture` caíram com
  `NSInvalidArgumentException: -[NBFunction libraryData]: unrecognized selector`, depois das
  linhas `Failed to load 'ci_stdlib'/'ci_filters'/'ci_filters_stitchable' Metal library`.
  Na `glmetal8` os três eram FAIL preto/`0,0,0,0` sem crash, porque a validação da Apple
  rejeitava o `NBFunction` antes. Agora o framework aceita a função e pede `libraryData`, que o
  frontend não responde; o log de grafo do stitching não apareceu, porque a chamada morre antes
  de montar o descriptor costurado. Próxima peça, antes do stitcher: responder `libraryData`
  (e o que mais o censo pedir) sem fingir biblioteca costurada.
- `spritekit.view` FAIL com 11 updates em 1,0 s, como na base (14 em 1,1 s).
- **SceneKit:** `scenekit.default` (Metal) FAIL com 25 updates em 1,0 s (na base PASS com
  31 updates/s; o limiar é do teste, a variação é de ritmo), `metal.scenekit` continua branco e
  o pipeline continua `nil`: o log traz os chamadores
  (`foreign render pipeline callers: SceneKit+10ae08 SceneKit+255304 …`) e recusas
  `foreign render pipeline: nil 0x0`. O journal `pipelines.log` do cache não foi recuperado
  nesta sessão. H1/H2/H3 do Gate 1 seguem sem separação completa; o fato novo é que os
  chamadores são todos do SceneKit.
- `scenekit.gles2` FAIL com 16 updates em 1,0 s (PASS na base) e `scenekit.gles2.snapshot` PASS
  com a caixa magenta; `es1.fbo.d24s8` FAIL como na base. As duas quedas de ritmo são da mesma
  sessão fria de clock baixo do `metal.perf`.

## MPS isolado

Não foi possível executar `mps.probe`/`mps.scale` isolados: os marcadores individuais persistem
entre aberturas e o botão de reexecução só aparece após um `done` na mesma abertura; quando a
execução fechou, o app já tinha voltado à tela inicial. O que a sessão provou: `mps.histogram`
e `mps.convolution` PASS, e as queries imediatamente anteriores à janela do MPS são
`supportsFamily:(1008/1006/1005) = 0`, `minimumLinearTextureAlignmentForPixelFormat:(10/80) =
16` e `supportsTextureWriteRoundingMode:(2) = 1`. Os crashes de `mps.blur`/`scale`/`probe` e
`metal.mps` não se reproduziram nesta imagem porque os testes estavam marcados; a hipótese do
Gate 1 segue sem prova nem refutação.

## Fecho

O retorno ao fastboot foi pelo `loader_return_after=1800` da imagem (panic deliberado de
`ram_banks` do mecanismo de retorno, sem panic de kernel de outra origem), com o aparelho de
volta ao fastboot e slot `b` conferidos. Houve um reinício de serviços do userspace no meio da
sessão, após a segunda execução da aba Metal, sem volta ao fastboot e sem causa confirmada.

## Provado, só compila, não sabido

- **Visto no aparelho:** boot estável a frio, aba Metal fechando `done` 98/23/8/8 duas vezes,
  aba GPU 67/4/3/10, `metal.perf` a frio com os números acima, crash nomeado de `libraryData`
  no CoreImage/SpriteKit e pipeline `nil` do SceneKit com chamadores do próprio SceneKit.
- **Só compila:** nada novo neste gate.
- **Não sabido:** o grafo real de stitching do CoreImage (a chamada morre em `libraryData`
  antes), a query que precede o crash do MPS, o clock exato da GPU durante o `metal.perf` a
  frio, a causa do reinício de serviços do userspace e qualquer número do caminho nativo,
  que é trabalho dos gates seguintes. O Gate 3 desenha a adaptação do HakiosMetal para a
  Mali-G72 MP3 e, antes dele ou nele, a resposta de `libraryData` é a peça que destrava a
  observação do grafo.
