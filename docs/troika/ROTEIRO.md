# Roteiro do troika (2026-12-28)

Ordem pedida pelo mantenedor. O que já funciona está em [ESTADO.md](ESTADO.md).

## Em andamento

GPU (clock variável), 4 GB de RAM, `/var` persistente, imagens no macOS, brilho, cabo e carga, Wi-Fi e Bluetooth,
áudio/microfone/vibração/lanterna, sleep/wake e energia, sensores e câmeras.

## Depois

**Temperatura da bateria:** leitura do termistor (ADC do SoC, canal 1), aviso aos 45 °C e parada aos 60 °C
implementados no branch `claude/carga-s2mu106`; o teste no aparelho aguarda autorização ([CARGA.md](CARGA.md#temperatura-da-bateria)).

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

## Próximo turno (em outro dispositivo)

Há um roteiro e um prompt por tópico em [sessoes/](sessoes/README.md).

Os branches `claude/*` foram juntados à `main` em 2026-12-28. Ficam fora, por decisão do mantenedor,
`investigacao/fairplay-appstore` e `investigacao/watchdog-hardware`.

Falta testar: instalar um IPA pelo IPA Installer; os testes do System Check; sono com núcleos desligados (`syssleep=1`, acordar por power e por alarme) e consumo; Bluetooth no iOS;
áudio, vibração e lanterna; sensores e câmeras; Metal; a imagem completa em uso longo;
