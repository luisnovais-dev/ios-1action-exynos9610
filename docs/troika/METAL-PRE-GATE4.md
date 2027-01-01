# Metal: estado pré-Gate 4 consolidado (2027-01-01)

Consolidação curada da frente `investigacao/metal-nativo` até a
`glmetal42`, última imagem provada no aparelho. A branch de investigação
guarda o registro completo, sessão a sessão, e os logs seriais filtrados;
aqui ficam só o estado, os marcos e o que falta. Nenhum log bruto entra
nesta consolidação.

## Visto no aparelho

- CoreImage desenhando desde a `glmetal27`, após o objeto
  `MTLLibraryData` emulado anunciar o alvo `air64-apple-ios16.5.0`.
  `coreimage.software` e `coreimage.default` passam.
- SceneKit desenhando magenta desde a `glmetal35`, com
  `bufferStructType` real da tabela `air.struct_type_info`.
  `metal.scenekit` passa com pipeline válido.
- Pool corrigido na `glmetal32`: bloco de 16 MiB e alocação exata acima
  de 4 MiB (`core/tools/metal/m2v/0003-pool-block-size.patch`).
  `metal.mem.room` passa com footprint de 1.943 MB contra 2.572 MB,
  sem respring nem jetsam; o excesso de cerca de 512 MB foi eliminado.
- Base medida com 8 núcleos e teto de 2314/1950 MHz, configuração
  decidida e provada na frente de CPU/watchdog, que se
  consolida separada; esta fatia não traz kernel nem watchdog.
- `glmetal42` (frontend novo sobre a bridge antiga da `glmetal40`,
  imagem `97013109`, `restart_to=fastboot`): aba Metal `done` com
  106 PASS, 22 FAIL, 1 crash e 8 pulados em 137 testes, único crash o
  SIGABRT nomeado do `mps.scale` (Lanczos recusado na tradução);
  `metal.mem.room` PASS com footprint de 1.937 MB, sem panic nem
  respring; SceneKit PASS; `metal.perf.control` 3,14 ms nessa sessão.
  Aba GPU `done` com 70 PASS, 4 FAIL, 0 crash e 10 pulados em 84,
  CoreImage desenhando e `spritekit.texture` PASS magenta.
  SpriteKit fresco falhou preto duas vezes na aba Metal antes de passar
  na aba GPU.
- `glmetal41` (frontend novo e bridge recompilada com derivação do
  alvo zerado na bridge) provou `rt=0x0->64x64`, seguiu com SpriteKit
  fresco preto e morreu na segunda abertura no `metal.mem.room` com
  panic novo do kernel, sem fechar as abas. O isolamento da
  `glmetal42` aponta a suspeita para a bridge recompilada, sem prova:
  foi uma sessão só e panic pode ser intermitente. Por isso a derivação
  do alvo na bridge não entra nesta consolidação; a do frontend, provada
  nas duas imagens, entra.

## Só compila

- Reflexão honesta a partir dos metadados AIR reais
  (`bridge/NBAirReflection.h`), com teste de host e fixtures.
- Stitching implementado para o subconjunto provadamente equivalente e
  recusado pelo motivo exato fora dele (`bridge/NBStitchGraph.h`), com
  teste sintético de host. O grafo real do CoreImage nunca foi entregue
  ao nosso método; ele desenha pelo caminho interno.
- Conformidade do frontend verde nas duas cópias
  (`core/tools/metal/frontend-conformance-check.py`). A modificação
  local pré-existente nesse arquivo ficou fora desta consolidação.
- `glmetal43` tratava coerência: flush dos buffers ligados antes do
  submit e derivação do alvo fora da bridge (commit `9540845` na branch
  de investigação). A imagem foi montada (52.961.280 bytes, SHA-256
  `2f4e4f19…`, `restart_to=fastboot`) e copiada ao MacBook com hash
  idêntico, mas a tentativa de sessão em 2027-01-01 não emitiu boot: o
  aparelho estava ausente do USB do MacBook. Nada dela foi visto no
  aparelho, então o flush não entra nesta consolidação.

## Não sabido

- Por que o SpriteKit fresco falha preto ou transparente e passa depois
  de outra aba ou abertura: desenho depende de estado acumulado ainda
  não nomeado. Hipóteses principais, por evidência e pesquisa: coerência,
  layout ou residência do alvo e da textura amostrada; cache ou chave de
  variante de pipeline; depth/stencil e load/store do passe. Reflexão
  faltando e leitura cedo demais foram refutadas como causa única.
- Se a suspeita do panic da `glmetal41` na bridge recompilada se confirma.
- Fluidez do caminho nativo: não implementado, não medido.

## O que falta exatamente para o pré-Gate 4 fechar

Gate aprovado em 2027-01-01, item a item:

1. Nenhum crash que não dependa do nativo, aba Metal e aba GPU fechando
   `done`, respring bloqueando: cumprido na `glmetal42`.
2. Crash dependente do nativo nomeado e não bloqueante: só o SIGABRT do
   `mps.scale`, cumprido; ele entra no critério do Gate 5.
3. CoreImage desenhando: cumprido desde a `glmetal27` e mantido.
4. SpriteKit desenhando de forma estável: **aberto, é o único item que
   falta.** Passou magenta nas `glmetal31` e `glmetal34` e na aba GPU
   das `glmetal38` a `glmetal42`, falhou transparente nas `glmetal35`
   a `glmetal37` e fresco preto nas `glmetal38` a `glmetal42`.
5. SceneKit desenhando com pipeline válido: cumprido desde a
   `glmetal35`.
6. Falhas restantes todas classificadas: cumprido, incluindo causa
   nomeada do defeito sRGB/MSAA como recurso da tradução que o nativo
   reimplementa.
7. Base medida com 8 núcleos e teto de 2314 MHz, clock e temperatura
   durante a medição: cumprido.

## Próximos passos: Gate 4 e Gate 5

Com o item 4 fechado, documentado e commitado, abre o Gate 4 nas seis
fatias do [METAL-GATE3.md](METAL-GATE3.md), com as decisões validadas em 2027-01-01: encaixe B (bridge nova atrás da ABI `nmb_*`
sobre o frontend AIR do repo e o Panfrost Gallium da Mali-G72),
`backboardd` fora do Metal como follow-up, substituição completa do
caminho com tradução sem fallback selecionável, bytes e grafo antes do
stitcher, frontend AIR do repo como base. Fatias: `libraryData` e censo,
bridge mínima de compute, render mínimo com present e cache de
pipelines, stitcher com testes de grafo sintético, superfícies restantes
por evidência e imagens prontas com hash e fila elencada. O desenho
nativo nasce sem bloco de pool de 64 MiB para buffer grande.

O Gate 5 é a prova no aparelho, nas mesmas cenas da base medida, até o
critério final: aba Metal fechando `done` no caminho nativo, CoreImage e
SpriteKit funcionando, SceneKit desenhando com pipeline válido,
`mps.scale` sem abortar no nativo e fluidez medida melhor que a base,
com clock e temperatura durante a medição. Testes só do fork K40 seguem
excluídos do critério, com justificativa no
[METAL-GATE1.md](METAL-GATE1.md).

## Marcos

| Imagem | Marco | Números |
|---|---|---|
| `glmetal9` | Gate 2, aba Metal fecha `done` pela primeira vez | Metal 98/23/8/8, GPU 67/4/3/10 |
| `glmetal27` | CoreImage desenha | GPU 71/3/0/10 |
| `glmetal31` | SpriteKit desenha magenta pela primeira vez | GPU 71/3/0/10 |
| `glmetal32` | Pool corrigido, sem respring, 8 núcleos e teto 2314 | Metal 106/22/1/8 |
| `glmetal35` | SceneKit desenha magenta | Metal 107/21/1/8 |
| `glmetal42` | Base provada desta consolidação | Metal 106/22/1/8, GPU 70/4/0/10 |
| `glmetal43` | Flush de buffers, só compilada, sem boot | não provada |

Logs filtrados e hashes de cada sessão estão na branch
`investigacao/metal-nativo`, fora desta consolidação por tamanho.
