# Sensores: fila da primeira sessão no aparelho

Roteiro da frente de sensores e impressão digital, preparado off-line em 2026-12-31. **Nada aqui rodou no aparelho
ainda.** O driver, os chips e o desenho estão em [SENSORES.md](SENSORES.md); o desenho da digital, com o limite de
não haver Touch ID sem SEP, está em [IMPRESSAO-DIGITAL.md](IMPRESSAO-DIGITAL.md) e não entra nesta fila, porque o
leitor ainda não foi identificado no aparelho.

Posição na fila do aparelho, segundo a sessão consolidadora em 2026-12-31: depois de Metal, do reteste do áudio e de
Bluetooth/Wi-Fi/AirDrop. Um boot por vez pela RAM (`fastboot boot`, nada é gravado), `restart_to=fastboot` em todas
as imagens, hash e log de cada boot registrados, e a fila para na primeira falha: estágio que falhar não passa ao
seguinte. Nenhum teste desta fila depende de interação do mantenedor; orientação dos eixos e limiares ficam para uma
sessão com ele, porque dependem de deitar e virar o aparelho.

## Remontar as imagens (antes da sessão, no computador)

Kernel desta branch compilado (`make troika_defconfig && LC_ALL=C make kernel`, mais `make loader-open` e
`make hello`), imagens com `hello` como PID 1, teto de 120 s, `restart_to=fastboot` e `usb_gadget=5` em todas.
São imagens privadas (boot de fábrica do aparelho): não publicar nem commitar. Registrar o SHA-256 de cada uma ao
montar, nesta página ou no log da sessão.

    cd core
    devices/troika/mkimage.sh -b /caminho/boot_stock.img -o xnu-troika-sensores-tsens1.img \
        restart_to=fastboot usb_gadget=5 tsens=1
    devices/troika/mkimage.sh -b /caminho/boot_stock.img -o xnu-troika-sensores-tsens2.img \
        restart_to=fastboot usb_gadget=5 tsens=2
    devices/troika/mkimage.sh -b /caminho/boot_stock.img -o xnu-troika-sensores-tsens3.img \
        restart_to=fastboot usb_gadget=5 tsens=3

Conferir nos boot-args impressos pelo `mkimage.sh` que `restart_to=fastboot` está lá antes de qualquer
`fastboot boot`: sem ele, o reinício tenta o slot `b` e o aparelho entra em bootloop ([AGENTS.md](../../AGENTS.md)).

Imagens montadas em 2026-12-31 a partir desta branch (`4a3c0f8`; o commit seguinte é só documentação), kernel,
loader e `hello` compilados na mesma máquina do boot de fábrica, `restart_to=fastboot` conferido nos boot-args
impressos de cada uma, copiadas para a máquina do aparelho com SHA-256 idêntico dos dois lados. Cada uma tem
27.963.392 bytes e retorno em 120 s.

| Imagem | SHA-256 |
|---|---|
| `xnu-troika-sensores-tsens1.img` | `f41474d7b7846d688165c41f1d568c9321fb0871017bbfaa5ffa0619d30e7b34` |
| `xnu-troika-sensores-tsens2.img` | `e156c66430c3b709b1ac35afaeef3abc188f710d6d687a16e1bb4c98537cea85` |
| `xnu-troika-sensores-tsens3.img` | `78a01430db46f756fc9cf2cb837df6c8228fede074d3f824c13498bed661d381` |

O `tsens=3` com o iOS, para o System Check deixar de esperar dados, é a imagem completa com `tsens=3` nos boot-args,
montada pelo procedimento de [IMAGEM-COMPLETA.md](IMAGEM-COMPLETA.md); ela só entra depois que o `tsens=3` com
`hello` provar os chips, porque sem chip respondendo não há o que o iOS publicar.

## Ordem: um boot por vez, do menor risco para o maior

Antes de cada boot: conferir que é a vez desta frente na fila e que ninguém mais está com o aparelho, capturar o log
desde antes do `fastboot boot` e registrar o hash da imagem. Volta em todos: pelo teto de 120 s, que devolve ao
fastboot sozinho pelo `restart_to=fastboot`, ou pelo retorno manual assim que o marco aparecer.

### 1. `tsens=1`: só leitura, nada escrito

- Objetivo: o estado do CHUB, o modo das USI, os oito pinos e os gates de clock são os que o desenho espera, sem
  ligar barramento nenhum.
- Sucesso: as linhas `tsens: 1: the hub: ...` e uma `tsens: 1: tsens-...` por barramento, com o hub em reset
  (bit 15 da opção limpo) e o `hello` no log.
- Falha: ausência das linhas (driver não subiu), hub fora do reset sem explicação, ou panic. Registrar o log e parar
  a fila: sem o hub em reset, os barramentos podem estar com o firmware dele.

### 2. `tsens=2`: identidades, nada escrito nos chips

- Objetivo: fechar o mapa chip-barramento lendo só o registrador de identidade de cada chip nos quatro barramentos.
- Sucesso: uma linha `tsens: 2: <barramento> address .. register .. = ..` por resposta, e o resumo final
  `tsens: 2: LSM6DSM: <barramento>` (e o mesmo para MMC5603NJ, TMD3702 e BH1726) com barramento nomeado para os
  chips presentes. Chip ausente no resumo é resultado, não falha da fila, desde que os outros respondam: ele é
  registrado como não encontrado neste aparelho.
- Falha: nenhum chip responde em barramento nenhum, ou o kernel trava. Isso derruba a inferência de que os sensores
  estão nesses quatro barramentos ([SENSORES.md](SENSORES.md)): parar a fila, registrar o log inteiro e voltar ao
  desenho, sem tentar o `tsens=3`.

### 3. `tsens=3` com `hello`: chips configurados e amostras publicadas

- Objetivo: os chips encontrados são configurados e as amostras saem em `/dev/hakios-sensors`, com a linha de
  resumo a cada 5 s.
- Sucesso: linhas `tsens: accel raw ...` repetidas, com o módulo da gravidade perto de 4098 contagens (1 g a
  ±8 g; a conversão está provada na bancada, [SENSORES.md](SENSORES.md)), luz e proximidade estáveis com o aparelho
  parado, e os erros de barramento sem crescer.
- Falha: gravidade longe de 4098 em módulo (escala ou chip errado), resumo que para de sair, ou panic. Registrar e
  parar; o `tsens=3` com o iOS não roda.

### 4. `tsens=3` com o iOS: o System Check deixa de esperar

- Objetivo: o lado do iOS publica os sensores como serviços HID e os consumidores leem.
- Sucesso: acelerômetro, giroscópio, magnetômetro, luz e proximidade com dados no System Check, e as linhas
  `hakios: sensors: the first sample of type ...` no log. Barômetro e pedômetro continuam sem dados, e isso é o
  esperado: não há chip de pressão neste aparelho ([SENSORES.md](SENSORES.md)).
- Falha: System Check esperando com as amostras chegando no kernel (o defeito é do lado do iOS), ou sem amostras
  (o defeito é do driver). O log separa os dois casos.

## Depois desta fila, com o mantenedor

Orientação dos eixos do acelerômetro e da bússola (deitar e virar o aparelho em cada eixo, ajustando `tsens_accel=`
e `tsens_mag=`), limiar de proximidade (`tsens_near=`), escala da luz em lux de verdade e se a tela gira e apaga no
ouvido. Nada disso se mede sem mão e olho no aparelho, então nada disso está nesta fila.
