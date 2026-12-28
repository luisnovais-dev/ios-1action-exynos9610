# Roteiro do troika (2026-12-28)

Ordem pedida pelo mantenedor. O que já funciona está em [ESTADO.md](ESTADO.md).

Objetivo (decisão do mantenedor, 2026-12-28): **aparelho utilizável, com fluidez**. O XNU vai morar em
`boot_b`; iniciar pela RAM continua sendo o caminho de teste.

## Em andamento

GPU (clock variável), 4 GB de RAM, `/var` persistente, imagens no macOS, brilho, cabo e carga, Wi-Fi e Bluetooth,
áudio/microfone/vibração/lanterna, sleep/wake e energia, sensores e câmeras, FairPlay/App Store
([investigação](FAIRPLAY-APPSTORE.md)) e tela sem desenho esticado: o painel do troika é 1080x2520 e o do
iPhone de referência, 1125x2436, proporções diferentes. Proposta do mantenedor (2026-12-28, a testar):
desenhar 1080x2338 alinhado à base inferior, deixando as 182 linhas restantes como faixa preta no topo, na
linha do furo da câmera, o que também tira o relógio de trás do furo. Pontos a confirmar quando for a vez,
sem prioridade agora: o mapeamento do toque usa o mesmo retângulo, com o deslocamento de 182 linhas no
eixo vertical; a faixa preta é limpa de verdade nos buffers do flip, sem resto de quadro anterior nem do
log; e o que acontece ao girar para paisagem, quando o alinhamento à base vira alinhamento lateral e a
faixa pode ficar do lado errado em relação à câmera.

## Depois

1. Modem: rede celular, chamadas, SMS, dados e o GPS do modem.
2. Espaço real do aparelho mostrado pelo iOS; depois, espaço por aplicativo (depende do `/var` persistente).
3. Por último: digital (ET320) e NFC.

## Itens vistos nos ports de referência que entram na lista

| Item | Onde há referência |
|---|---|
| Bloqueio automático (também aberto no A50) | README do port do A50 |
| Desligar e reiniciar pelo iOS | port do A50 |
| Relógio (RTC) mantido entre boots | [DRIVERS.md](DRIVERS.md) |
| Áudio por Bluetooth, toques de chamada (AAC) | port do A50, onde estão abertos |
| Metal nos aplicativos | port do A50, aberto |
| Brilho automático, proximidade na chamada, levantar para acordar | [ios-hyper](https://github.com/melvincarroz/ios-hyper) |
| 8 núcleos, widgets em branco, furo da câmera sobre o relógio | [ESTADO.md](ESTADO.md), [WIDGETS.md](WIDGETS.md) |
| Tela sem desenho esticado, apesar da proporção diferente da do iPhone | decisão do mantenedor, 2026-12-28 |

O 8º núcleo não está descartado: hoje o padrão é 7 núcleos, com o núcleo 0 no loader vigiando travamentos.
Usar os 8 pede uma vigia que não ocupe um núcleo só para isso (proposta do mantenedor, 2026-12-28): o
watchdog de hardware do cluster, alimentado pelo kernel só enquanto houver progresso, em vez do loader
residente. Falta conferir o bit do PMU no 9610, hoje herdado do 9810 e desligado com `wdt=0`, e provar que
o reset dele cai no fastboot sem trocar de slot.

## Escopo: FairPlay, login, App Store e iCloud

FairPlay, login, App Store e iCloud **estão no escopo** (decisão do mantenedor, 2026-12-28). A investigação,
a partir do [ios-hyper](https://github.com/melvincarroz/ios-hyper) e de outros ports, está em
[FAIRPLAY-APPSTORE.md](FAIRPLAY-APPSTORE.md).

Fora do escopo é o método, não o objetivo: contornar o FairPlay ou apresentar o aparelho aos servidores da
Apple como um equipamento Apple com chaves ou identidade copiadas de outro equipamento.

## Referências avaliadas para Metal e outros itens (2026-12-28)

Levantamento por leitura; nada disto foi compilado nem testado no troika.

### Metal nos aplicativos

- [`metal-wip/`](../../metal-wip/README.md), já neste fork, é o ponto de partida: Metal sobre Vulkan (PanVk) na Mali.
  O próprio README relata 104 verificações aprovadas num build de desenvolvimento e o que falta: manutenção de cache
  em bloco (163 ms para 12 MiB linha a linha), travadas em widgets e desfoques e a última compilação do kernel de
  teste falhando.
- Um trabalho local de Metal para Adreno (Turnip) existe fora deste repositório. O driver Vulkan não serve para a
  Mali; os patches do tradutor `metal2vulkan` podem servir, por não dependerem da GPU (não conferido: eles conflitam
  entre si na montagem atual e usam outra revisão base).

### Port do Galaxy S7 (`wardevsa/ios-a5xelte`, branch `herolte`)

Não tem Metal, sensores, câmera traseira, modem nem deep sleep. Tem, e pode orientar: junção de bancos de RAM
(patches 0326–0329), GPU esperada com o kernel dormindo (0333–0334), escala pelo display (0335–0338), clock menor com
a tela apagada e limite térmico (0330–0331), vibração no kernel (0339, 0341), alto-falante, Bluetooth e câmera
frontal. Não vi arquivo de licença: conferir antes de copiar código.

## Pausa em 2026-12-28: onde retomar

Trabalho ainda fora da `main`, todo enviado ao remoto (juntar e compilar antes de usar):

| Branch | Commits fora da `main` | Último |
|---|---|---|
| `claude/epic-franklin-5b5602` | 14 | wip(troika): despertar do sono por alarme, incompleto; nao compilado nem testado |
| `claude/frosty-lamport-aa05a5` | 19 | feat(troika): teto padrão do troika_cpu=4 em 2314/1950; resultados do governador no aparelho |
| `claude/metal` | 7 | wip(metal): o ramdisk de teste leva o plug-in de Metal sobre Vulkan e roda o metal_test (metal=1) |
| `claude/nice-blackwell-a20c6f` | 2 | docs(troika): decisão de não recuperar as reservas do modem e da imagem de boot |
| `claude/nifty-nightingale-ae5bda` | 2 | docs(troika): /private/var persistente em userdata, visto no aparelho |
| `claude/recursing-mestorf-7a5e19` | 1 | troika: imagens do iOS geradas do IPSW no macOS |
| `claude/troika-brilho-ios` | 2 | docs(troika): faixa vista no log do brilho |
| `claude/upbeat-heyrovsky-2db89f` | 3 | docs(troika): registra como pendentes o sensor de profundidade, a imagem das câmeras e o iOS |
| `claude/wifi-bt` | 1 | docs(troika): varredura Wi-Fi passiva (scsc=5) passou no aparelho |
| `claude/wizardly-mendeleev-d4885b` | 3 | feat(troika): lanterna pelo barramento da bateria, documentação dos periféricos e catálogo de boot-args |

Fila do aparelho: carregamento (interrompido), Metal, Bluetooth (`scsc=7`/`8`); com o mantenedor presente, sleep/wake e
a troca do cabo. Não iniciar Android: `userdata` é o `/var`.

Nota de registro: o controle de clock da CPU por temperatura, com o teto descendo em degraus até esfriar
(`troika_cpu=4`), foi testado no aparelho e está registrado no `docs/troika/CPU.md` do branch
`claude/frosty-lamport-aa05a5`, ainda fora da `main`. Na `main`, e também no `ENERGIA.md` e no
`TEMPERATURA.md` desse branch, ainda se lê que nada reduz o clock da CPU por temperatura: corrigir ao juntar.
