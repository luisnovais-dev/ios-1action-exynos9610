# Roteiro do troika (2026-12-28)

Ordem pedida pelo mantenedor. O que já funciona está em [ESTADO.md](ESTADO.md).

## Em andamento

GPU (clock variável), 4 GB de RAM, `/var` persistente, imagens no macOS, brilho, cabo e carga, Wi-Fi e Bluetooth,
áudio/microfone/vibração/lanterna, sleep/wake e energia, sensores e câmeras.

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

## Fora do escopo

Contornar o FairPlay ou apresentar o aparelho aos servidores da Apple como um equipamento Apple (login, App Store,
iCloud) com chaves ou identidade copiadas de outro.
