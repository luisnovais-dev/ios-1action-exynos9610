# System Check no aparelho (2026-12-28)

[ios-system-check](https://github.com/xiongnemo/ios-system-check) 1.11, escrito para o port do Redmi K40, rodado no
troika com a imagem do `boot_b` (iOS 16.5, `SystemCheck.app` em `/Applications`). Os testes foram acionados pela USB; o
Metal e o vídeo também pelo mantenedor. Linhas do console: [log](logs/2026-12-28-systemcheck-usb.log). Os sensores só
aparecem na tela do app e foram lidos por captura, sem log.

## GPU e Metal

| Aba | Passaram | Falharam | Travaram | Pulados |
|---|---|---|---|---|
| GPU | 4 | 74 | 5 | 1 |
| Metal | 3 | 2 | 0 | 132 |

**O app não consegue criar contexto OpenGL ES** (`initWithAPI:` devolve `nil` para ES 1, 2 e 3), e quase todas as falhas
da GPU vêm daí. A aba Metal registra que a biblioteca de GL do port **não está no processo** do app. A hipótese, não
testada, é que ela só é injetada em processos do sistema escolhidos pelo `build.sh`, e não em aplicativos. Isso não diz
que a GPU não funciona: a interface do iOS é desenhada por ela.

**Não há dispositivo Metal** (`MTLCreateSystemDefaultDevice` devolve `nil`): nenhum `IOAcceleratorES` nomeia um plug-in.
O trabalho de Metal ([METAL.md](METAL.md)) não está ligado nesta imagem.

Passaram na GPU: `displaylink.0`, `displaylink.120`, `displaylink.60`, `displaylink.range120`.
Travaram (`SIGSEGV`): `coreimage.default`, `coreimage.software`, `scenekit.gles2.snapshot`, `spritekit.texture`, `spritekit.view`.

## Vídeo

`AVPlayer` tocou o vídeo de teste de 640×360 em repetição, com o tempo avançando e `readyForDisplay 1`. **Passou.**

## Sensores e entradas

| Item | O que o app mostrou |
|---|---|
| Tela | 1125×2436 (perfil do iPhone X), máximo e medido 55 quadros/s |
| Toque | disponível, até 5 dedos |
| Bateria | nível e "charging"; estado térmico `nominal`; modo de pouca energia desligado |
| Proximidade | diz "available", mas não há driver ligado: 0 mudanças |
| Brilho da tela | 100 % |
| Luz ambiente | indisponível |
| Acelerômetro, giroscópio, magnetômetro, barômetro, pedômetro | esperando dados; nenhum valor |
| Localização | serviços desligados, permissão negada |
| Microfone | aparece como disponível, mas lê −120 dBFS (silêncio digital) |
| Câmeras | nenhuma encontrada |
| Bluetooth | não suportado |
| Botões de volume | 0 mudanças; nenhum botão foi apertado durante o teste |
| Orientação | retrato, 0 mudanças |
| Vibração (haptics) | **não vibra** (testado pelo mantenedor) |

## O que não foi rodado

GPS, Motion, Effects, Pixels, Scene, Flutter e IR. Pixels, Scene e Effects dependem de Metal.

## Próximos passos sugeridos

1. Dar aos aplicativos a biblioteca de OpenGL ES do port, e rodar a aba GPU de novo.
2. Ligar o Metal ([METAL.md](METAL.md)) e rodar Metal, Pixels e Scene.
3. Sensores, áudio e vibração: imagens prontas ainda não testadas ([ROTEIRO.md](ROTEIRO.md)).
