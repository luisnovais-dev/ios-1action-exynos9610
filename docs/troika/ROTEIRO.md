# Roteiro do troika (2026-12-28)

Ordem pedida pelo mantenedor. O que já funciona está em [ESTADO.md](ESTADO.md).

## Em andamento

GPU (clock variável), 4 GB de RAM, `/var` persistente, imagens no macOS, brilho, cabo e carga, Wi-Fi e Bluetooth,
áudio/microfone/vibração/lanterna, sleep/wake e energia, sensores e câmeras.

## Depois

**Pendência de segurança, adiada em 2026-12-28:** ler e vigiar a temperatura da bateria ([CARGA.md](CARGA.md#pendência-temperatura-da-bateria-adiada)).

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
| Sensor de profundidade (S5K5E9): precisa dos LDOs 41 e 44 do PMIC | [CAMERAS.md](CAMERAS.md) |
| Imagem das câmeras (quadro, ISP em software) e integração com o iOS | [CAMERAS.md](CAMERAS.md) |
| 8 núcleos, widgets em branco, furo da câmera sobre o relógio | [ESTADO.md](ESTADO.md), [WIDGETS.md](WIDGETS.md) |

## Fora do escopo

Contornar o FairPlay ou apresentar o aparelho aos servidores da Apple como um equipamento Apple (login, App Store,
iCloud) com chaves ou identidade copiadas de outro.

## Referências avaliadas para Metal e outros itens (2026-12-28)

Levantamento por leitura; nada disto foi compilado nem testado no troika.

### Metal nos aplicativos

Estado, o que compila e o que falta: [METAL.md](METAL.md).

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
