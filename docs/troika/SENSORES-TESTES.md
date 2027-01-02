# Sensores: fila da primeira sessão no aparelho

Roteiro da frente de sensores e impressão digital, preparado off-line em 2026-12-31. **A primeira sessão rodou em
2027-01-01 e parou no estágio 2, sem nenhum chip respondendo; a segunda, no mesmo dia e nos barramentos
corrigidos, achou bússola e proximidade e luz respondendo e publicando amostras. Os resultados estão no fim
desta página.** O driver, os
chips e o desenho estão em [SENSORES.md](SENSORES.md); o desenho da digital, com o limite de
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

## Resultado da primeira sessão (2027-01-01)

Pré-voo conferido antes da trava: as três imagens com 27.963.392 bytes e SHA-256 iguais aos da tabela acima,
aparelho em fastboot no slot `b` e trava livre. Trava adquirida às 18:55:54 -03 e liberada às 19:01:11 -03, com a
ausência conferida depois e o aparelho em fastboot no slot `b`. Nenhuma partição foi escrita e nenhum passo dependeu
de interação do mantenedor. Logs brutos guardados fora do repositório público; aqui vão só as linhas e os números.

1. `tsens=1`, boot às 18:56:06 -03, retorno ao fastboot às 18:57:42 -03, log de 39.217 bytes. Sucesso pelo critério
   acima: hub em reset (opção `00000000`, bit 15 limpo), uma linha por barramento (`tsens-usi03` e `tsens-usi04` em
   modo USI 0, `tsens-i2c03` e `tsens-i2c04` em modo 4, pinos `gpm12` a `gpm19` com CON 0 e PUD 1, gates `200000`,
   Q-channel `3f0002`) e o `hello` no log.
2. `tsens=2`, boot às 18:58:40 -03, retorno ao fastboot às 19:00:16 -03, log de 21.699 bytes. Falha pelo critério
   acima: nenhuma linha de identidade e o resumo com os quatro chips `not found` (LSM6DSM, MMC5603NJ, TMD3702 e
   BH1726). O kernel não travou e o `hello` subiu.
3. `tsens=3` com `hello` não rodou, porque a fila para na primeira falha. O `tsens=3` com o iOS também não, e a
   imagem completa com `tsens=3` segue como passo futuro, só depois de os chips responderem.

O que falta para fechar sensores e mandar para a main: descobrir por que nenhum chip respondeu (alimentação,
barramento, pinos, relógio ou etapa de ligação que falta), fechar o mapa chip-barramento num novo `tsens=2`, provar
amostras no `tsens=3` com `hello` (gravidade perto de 4098 contagens em módulo, luz e proximidade estáveis, erros de
barramento sem crescer), provar o `tsens=3` com o iOS no System Check e, com o mantenedor, orientação dos eixos,
limiar de proximidade, escala de luz e rotação da tela. A frente de tela sem esticar fica depois dos sensores,
porque o portrait vai depender do giroscópio.

## Segunda fila (preparada off-line em 2027-01-01 e rodada no mesmo dia)

A leitura do device tree da placa depois da primeira sessão corrigiu os barramentos: os pinos nomeados
`SENSOR` e `LT_SENSOR` são `gpm4` a `gpm7`, barramentos `0x11D20000` e `0x11D30000`, nunca sondados, e o
TMD3702 pode estar no endereço `0x49` da variante VC, e não em `0x39`. O driver passou a procurar em
`tsens-usi01`, `tsens-i2c01`, `tsens-usi03` e `tsens-i2c03` (controle), com três tentativas por endereço e o
erro de cada uma no log, nível dos pinos antes e depois de pôr a função e resumo de erros por barramento. O
`tsens=1` passou a ler também mux, divisor, o terceiro gate e os pinos vizinhos do CMGP, e `tsens_ldo=1` lê
os registradores de controle dos LDOs do S2MPU09 via ACPM, sem escrever em registrador do PMIC. As hipóteses
separadas estão em [SENSORES.md](SENSORES.md). Um boot por vez pela RAM, `restart_to=fastboot` em todas,
parada na primeira falha, nenhum passo dependendo do mantenedor.

1. `tsens=1 tsens_ldo=1`, só leitura. Sucesso: hub em reset, linhas dos quatro barramentos com modo, pinos,
   gates, mux e divisor, pinos `gpm2` a `gpm11` e `gpm20` para comparação e os controles de LDO1 a LDO44.
   Isso prova o estado que o bootloader deixou nos barramentos certos e quais LDOs já vêm ligados; DAT em 1
   em `gpm4` a `gpm7` sustenta pull-up e alimentação de barramento, DAT em 0 sustenta o contrário. Falha:
   hub fora do reset sem explicação, linha faltando ou panic; parar a fila.
2. `tsens=2`, identidades nos barramentos corrigidos, nada escrito nos chips. Sucesso: linha de identidade
   por chip presente e resumo com barramento nomeado; chip ausente com os outros respondendo é resultado,
   em especial o LSM6DSM, que pode estar em SPI para o hub. Falha: nenhum chip responde em barramento
   nenhum, agora com o erro de cada tentativa no log separando NAK de timeout; parar, não rodar o `tsens=3`
   e voltar ao desenho com a assinatura de erro e os LDOs lidos no estágio anterior. Nenhuma escrita em
   regulador ou pinmux além da função e do pull dos pinos dos barramentos entra nesta fila: ligar trilho só
   com nome, tensão e ordem vindos de fonte do fabricante, o que ainda não há.
3. `tsens=3` com `hello`, só se o estágio anterior achar chip: mesmo critério da primeira fila, gravidade
   perto de 4098 contagens em módulo, luz e proximidade estáveis e erros de barramento sem crescer.
4. `tsens=3` com o iOS, só depois do anterior, pelo procedimento de [IMAGEM-COMPLETA.md](IMAGEM-COMPLETA.md):
   System Check com dados, barômetro e pedômetro sem dados por desenho.

Imagens dos três primeiros estágios montadas no desktop em 2027-01-01 a partir desta branch, cada uma com
27.963.392 bytes, `restart_to=fastboot` conferido na linha de boot-args do `mkimage.sh` e retorno em 120 s:

| Imagem | SHA-256 |
|---|---|
| `xnu-troika-sensores-tsens1-ldo.img` (`tsens=1 tsens_ldo=1`) | `55ef9c7a3e5207fd7d239258d75dcc9d366f1594cef5d8c54c9fca08fbcc89cb` |
| `xnu-troika-sensores-tsens2b.img` (`tsens=2`) | `de6c46c24043af21c50a8d0a08ada627c241f1e4cad5f0594355fc61d7e592ed` |
| `xnu-troika-sensores-tsens3b.img` (`tsens=3`) | `75fb1f005c555e76818f9e83c0481e1f83cf1ce4c6037e3e5a5493b7519deabc` |

A cópia à máquina do aparelho ficou bloqueada na rodada off-line, com o SSH recusando as chaves, e foi concluída
em 2027-01-01 quando o acesso voltou: as três imagens foram copiadas para uma pasta própria da frente, com
27.963.392 bytes e SHA-256 idêntico dos dois lados nas três, sem apagar imagem de outra frente.

## Resultado da segunda sessão (2027-01-01)

Pré-voo conferido antes da trava: imagens com tamanho e SHA-256 iguais aos da tabela acima, aparelho em
fastboot no slot `b` e trava livre. Trava adquirida às 20:10:06 -03 e liberada às 20:16:47 -03, com a ausência
conferida depois e o aparelho em fastboot no slot `b`. Nenhuma partição foi escrita e nenhum passo dependeu de
interação do mantenedor. Logs brutos guardados fora do repositório público; aqui vão só as linhas e os números.

1. `tsens=1 tsens_ldo=1`, boot às 20:10:16 -03, retorno ao fastboot às 20:11:57 -03, log de 35.116 bytes.
   Sucesso pelo critério acima, com uma ressalva: hub em reset (opção `00000000`), `tsens-usi01` em modo USI 0
   com `gpm4`/`gpm5` DAT 1, `tsens-i2c01` em modo 4 com `gpm6`/`gpm7` DAT 1, gates `200000`, mux 1, divisor 1
   e Q-channel `3f0002` nos quatro barramentos, e os pinos vizinhos lidos. Os controles de LDO1 a LDO44 do
   S2MPU09 voltaram todos com erro 6 via ACPM, então esse estágio não respondeu quais LDOs já vêm ligados.
2. `tsens=2`, boot às 20:12:30 -03, retorno ao fastboot às 20:14:11 -03, log de 27.131 bytes. Sucesso pelo
   critério acima: `MMC5603NJ: tsens-usi01` (endereço `0x30`, `0x39 = 0x10`) e `TMD3702: tsens-i2c01`
   (endereço `0x49`, `0x92 = 0x10`). `LSM6DSM: not found` e `BH1726: not found`, com erro 400 nas tentativas
   dos barramentos com pull-up e erro 1 em `tsens-usi03`. Chip ausente com os outros respondendo é resultado:
   o LSM6DSM pode estar em SPI para o hub.
3. `tsens=3` com `hello`, boot às 20:14:38 -03, retorno ao fastboot às 20:16:19 -03, log de 41.962 bytes.
   Amostras a cada 5 s com bússola estável (em torno de -3280, -14780, -14200), luz estável em torno de 1383
   contagens cruas, proximidade entre 87 e 107 com o aparelho parado, fila sem perda e erros de barramento
   parados em 18, 12, 12 e 12, sem crescer. Acelerômetro zerado, porque o LSM6DSM não foi encontrado, então
   gravidade perto de 4098 contagens segue sem prova. O `tsens=3` com o iOS não rodou nesta sessão, sem imagem
   completa montada e hasheada antes.

O que falta para fechar sensores e mandar para a main: o caminho do LSM6DSM de acelerômetro e giroscópio,
possivelmente em SPI para o hub, e o do BH1726 de luz; o `tsens=3` com o iOS no System Check; e, com o
mantenedor, orientação dos eixos, limiar de proximidade, escala de luz e rotação da tela. A frente de tela sem
esticar fica depois dos sensores, porque o portrait vai depender do giroscópio.

## Terceira fila (preparada off-line em 2027-01-01, depois da segunda sessão)

As hipóteses dos dois chips que faltam estão separadas em [SENSORES.md](SENSORES.md): o LSM6DSM provavelmente
em SPI de 4 fios para o bloco SHUB (pinos `gph0-0` a `gph0-3`), o BH1726 com endereço e protocolo certos e
silêncio explicado por barramento nunca sondado ou pelo VCC de pelo menos 2,3 V, e o erro 6 dos LDOs era
boot-arg faltando, porque sem `troika_pm=2` o ACPM nasce passivo e devolve `ENXIO` sem enviar pedido nenhum.
Um boot por vez pela RAM, `restart_to=fastboot` em todas, parada na primeira falha, nenhum passo dependendo do
mantenedor.

1. `tsens=3` com o iOS, imagem completa da receita corrente com `tsens=3` nos boot-args. Sucesso: o System
   Check com bússola, luz e proximidade com dados, e as linhas `hakios: sensors: the first sample of type ...`
   no log; acelerômetro, giroscópio, barômetro e pedômetro seguem esperando, e isso é o esperado enquanto o
   LSM6DSM não responder e sem chip de pressão neste aparelho. Falha: System Check esperando bússola, luz e
   proximidade com as amostras chegando no kernel (defeito do lado do iOS), ou sem amostras (defeito do
   driver); o log separa os dois casos. Isso prova a publicação no iOS dos três sensores já vistos no `hello`.
2. `tsens=4 tsens_ldo=1 troika_pm=2`, só leitura e identidades, nada escrito nos chips. Sucesso, por parte:
   os controles de LDO do S2MPU09 voltando com valores e não com erro, o que prova quais trilhos o bootloader
   deixou ligados; a identidade do BH1726 (`0x92 = 0x72`) em `tsens-i2c02` ou `tsens-i2c04`, o que fecha o
   barramento dele; e o `WHO_AM_I` do LSM6DSM por SPI com o segundo byte `0x6a` repetido, o que prova o chip
   alcançável direto do AP sem subir o CHUB e abre o caminho do acelerômetro e do giroscópio. Falha, por
   parte: LDO com erro de novo (o caminho ACPM segue fechado e o dump sai da fila), BH1726 com NACK nos dois
   barramentos (fecham endereço e barramento, resta alimentação, e a luz do TMD3702 assume com o motivo
   registrado) e SPI com o segundo byte sempre `0x00` ou `0xff` (MISO mudo: alimentação, pinos não dirigíveis
   com o hub em reset ou bit de 3 fios; não prova ausência, e o próximo passo é a variante I2C nos mesmos
   pinos ou o controlador USI do SHUB). Hub fora do reset sem explicação ou panic para a fila.

Depois desta fila, com o mantenedor: orientação dos eixos da bússola e, se o LSM6DSM responder, do
acelerômetro (deitar e virar o aparelho em cada eixo, ajustando `tsens_accel=` e `tsens_mag=`), limiar de
proximidade (`tsens_near=`), escala da luz em lux de verdade e se a tela gira e apaga no ouvido, que decide o
portrait sem esticar. Nada disso se mede sem mão e olho no aparelho.

Imagens montadas no desktop em 2027-01-01 a partir desta branch, `restart_to=fastboot` conferido na linha de
boot-args do `mkimage.sh` de cada uma. A do iOS é a receita da imagem completa corrente (ramdisk da bt20, que
traz o lado do iOS dos sensores) com `tsens=3` acrescentado, retorno em 1800 s; a do `tsens=4` é imagem
`hello`, retorno em 120 s.

| Imagem | Tamanho | SHA-256 |
|---|---|---|
| `xnu-troika-sensores-tsens3-ios.img` (`tsens=3`, iOS) | 52.150.272 bytes | `a976b07e2e1d7e4176fdc582257e822df79880583640c7d1e4947dea614c67c6` |
| `xnu-troika-sensores-tsens4.img` (`tsens=4 tsens_ldo=1 troika_pm=2`) | 27.963.392 bytes | `9b5ffdb9e7db23a3f471de87057e8ccdd0e3e221d71bc33c3f09784965d044de` |

As duas foram copiadas para a máquina do aparelho em 2027-01-01, para uma pasta própria da frente, com tamanho e SHA-256 idênticos dos dois lados e sem apagar imagem de outra frente. Nenhuma trava foi adquirida e nada bootou nesta rodada off-line.

## Terceira sessão (2027-01-01, noite): a fila parou no `tsens=3` com o iOS

Pré-voo: branch conferida no remoto, imagens com tamanho e SHA-256 conferindo com a tabela acima, 8,6 GiB
livres na máquina do aparelho, aparelho em fastboot com `current-slot: b` e trava ausente. Trava adquirida às
20:40:11 -03 e liberada às 20:41:56 -03, depois do retorno ao fastboot com slot `b` conferido e com a ausência
da trava registrada. Nenhuma partição foi escrita e nenhum passo dependeu do mantenedor.

1. `tsens=3` com o iOS, boot pela RAM às 20:40:40 -03, retorno ao fastboot às 20:40:50 -03, log bruto de
   81.373 bytes preservado fora do repositório. O driver leu o hub em reset (opção `00000000`, bit 15 limpo) e
   as identidades dos dois chips já conhecidos, MMC5603NJ em `tsens-usi01` endereço `0x30` com `0x39 = 0x10` e
   TMD3702 em `tsens-i2c01` endereço `0x49` com `0x92 = 0x10`, e o `/dev/hakios-sensors` existia no ramdisk.
   O iOS caiu antes de publicar amostra nenhuma: panic do `initproc` com `failed to query hardware target: 22`,
   sem linha de primeira amostra e sem System Check para ler. Pelo critério documentado, a fila parou aqui e o
   `tsens=4` não rodou nesta sessão. O log separa o defeito do driver de sensores, que identificou os chips,
   do defeito da imagem completa, que não sustentou o `initproc`; a causa do `hardware target` segue não sabida
   e é da receita da imagem, não dos sensores.

Visto no aparelho nesta sessão: as identidades da bússola e do TMD3702 de novo, nos mesmos barramentos, e o
panic do `initproc` na imagem completa com `tsens=3`. Só compila: o estágio `tsens=4` inteiro e a publicação no
iOS como serviços HID. Não sabido: a causa do `failed to query hardware target: 22`, o LSM6DSM por SPI, o
barramento e o trilho do BH1726, os LDOs que o bootloader deixa ligados, eixos, limiar, escala de luz e
rotação.

O que falta: corrigir ou remontar a imagem completa até o `initproc` sustentar e repetir o `tsens=3` com o iOS
no System Check; rodar o `tsens=4 tsens_ldo=1 troika_pm=2`, que segue pronto e hasheado; e, com o mantenedor,
orientação dos eixos, limiar de proximidade, escala de luz e rotação da tela.

## Quarta sessão (2027-01-01, noite): `tsens=4` primeiro e o iOS com a identidade real

A causa do panic da terceira sessão foi separada off-line: a imagem completa tinha sido montada com
`make loader-open`, cuja identidade placeholder sobrescreveu o `identity.h` real copiado antes, e o
`initproc` não achou o `hw.target`. A correção foi de montagem, sem código: restaurar o `identity.h` real
(8.274 bytes, primeira linha sem placeholder antes e depois), rodar `make loader` e remontar só o
`tsens=3` com o iOS com os mesmos boot-args da bt20 mais `tsens=3`, `restart_to=fastboot` conferido, nome
novo sem sobrescrever a imagem que panica.

| Imagem | Tamanho | SHA-256 |
|---|---|---|
| `xnu-troika-sensores-tsens3-ios2.img` (`tsens=3`, iOS, `make loader`) | 52.156.416 bytes | `46c1773108887ff805f0fb7e3a55c796d1377a7dfab098665e8d139b2f5e4073` |

Copiada para a máquina do aparelho na mesma pasta da frente, com tamanho e SHA-256 idênticos dos dois lados,
8,5 GiB livres antes e depois, sem apagar imagem de outra frente nem a que panica.

1. `tsens=4 tsens_ldo=1 troika_pm=2`, boot pela RAM às 20:45:20 -03, retorno ao fastboot às 20:46:57 -03,
   trava das 20:45:19 às 20:46:57 -03 com ausência conferida, log bruto de 20.875 bytes fora do
   repositório. Por parte: os controles de LDO do S2MPU09 voltaram com valores e erro 0, incluindo
   `LDO_CTRL1 = 15`, `LDO_CTRL2 = 01` e `EXT_EN = 00`, provando o caminho ACPM com `troika_pm=2`; o BH1726
   deu erro 400 (NACK) nos endereços `0x29` e `0x39` em `tsens-i2c02` e em `tsens-i2c04`, fechando
   endereço e barramento e deixando alimentação ou chip não populado, com a luz do TMD3702 assumindo; e o
   `WHO_AM_I` do LSM6DSM por bit-bang SPI modo 3 em `gph0` voltou `00 00` nas três tentativas, MISO mudo,
   com os pinos lidos como encontrados (`gph0` CON 0, PUD `00001111`; `gph1` CON 0, PUD `00000111`) e
   restaurados ao final. Silêncio não prova ausência: aponta alimentação, pinos não dirigíveis com o hub em
   reset ou bit de 3 fios, e o próximo passo registrado é a variante I2C nos mesmos pinos ou o controlador
   USI do SHUB em `0x110C0000`.
2. `tsens=3` com o iOS remontado, boot pela RAM às 20:48:42 -03, captura até 20:57:44 -03, retorno manual
   pelo comando `return` da serial e fastboot no slot `b` às 20:58:17 -03, trava das 20:48:40 às
   20:58:17 -03 com ausência conferida, log bruto de 187.786 bytes fora do repositório. O loader apresentou
   `hardware target: d22ap`, sem panic, e o lado do iOS publicou as primeiras amostras: tipo 3 (bússola)
   `-4589 -16991 -14439`, tipo 6 (proximidade) `1 105`, com `proximity near`, e tipo 5 (luz) `402`. Isso
   prova a publicação no iOS dos três sensores já vistos no `hello` e confirma a causa da identidade
   placeholder. O System Check em si não foi lido, porque exige olho na tela; falta o mantenedor olhar
   bússola, luz e proximidade com dados e acelerômetro, giroscópio, barômetro e pedômetro esperando.

Visto no aparelho: LDOs com valores, NACK do BH1726 nos dois barramentos novos, MISO mudo do LSM6DSM e as
primeiras amostras de bússola, proximidade e luz publicadas no iOS. Só compila: acelerômetro e giroscópio,
que dependem do LSM6DSM responder. Não sabido: alimentação e pinos do LSM6DSM, trilho ou população do
BH1726, eixos, limiar de proximidade, escala de luz e rotação.

O que falta: o caminho do LSM6DSM pela variante I2C nos pinos `gph0` ou pelo controlador USI do SHUB, e se
ele responder ligá-lo no `tsens=3` com gravidade perto de 4098 contagens e giroscópio; o olho do mantenedor
no System Check; e, com o mantenedor, orientação dos eixos, limiar de proximidade, escala de luz e
rotação da tela.

## Quinta fila (preparada off-line em 2027-01-01, depois da quarta sessão)

As hipóteses do silêncio do LSM6DSM estão separadas em [SENSORES.md](SENSORES.md): alimentação sem LDO
nomeável, pinos `gph0` provavelmente dirigíveis pelo AP com só a CPU do CHUB em reset, variante I2C com
CS alto fechada no datasheet, bit de 3 fios legível sem escrita e controlador USI do SHUB levantado mas
bloqueado até pinos e chip responderem. O estágio novo é só leitura e identidade, atrás de boot-arg
próprio, sem depender do mantenedor e sem escrita em chip, regulador ou pinmux além de função e pull
dos pinos `gph0`, restaurados ao final.

| Imagem | Tamanho | SHA-256 |
|---|---|---|
| `xnu-troika-sensores-tsens5.img` (`tsens=5`, `hello`, `restart_to=fastboot` conferido nos boot-args) | 27.963.392 bytes | `133d8d0002fe501e8b303b51e22a76279b4a07df9763a90f35e70549ef4657cd` |

Montada no desktop a partir do commit do estágio, com a bancada de 570 conferências sem falha na mesma
geração, e copiada para a máquina do aparelho em pasta própria da frente, com tamanho e SHA-256
idênticos dos dois lados e 8,7 GiB livres antes e depois, sem apagar imagem de outra frente. Sem trava
e sem boot nesta rodada: a imagem espera a vez da fila.

1. `tsens=5`, boot pela RAM, um boot curto. Sucesso e falha por parte: o estado herdado de `gph0` e
   `gph1` impresso; CLK, MOSI e CS_N dirigidos em dois padrões com o DAT lido de volta seguindo o
   padrão prova os pinos dirigíveis pelo AP com o hub em reset, e DAT não seguindo prova o contrário e
   para a fila ali, porque sem pino não há variante que separe o resto; o MISO seguindo pull-up,
   pull-down e nenhum pull prova que nada do lado do chip o dirige naquele estado, e MISO segurando
   nível próprio contra o pull prova o chip dirigindo; na variante I2C com CS alto, ACK em `0x6a` ou
   `0x6b` com `WHO_AM_I = 0x6a` prova chip alimentado e pinos certos e fecha o caminho por I2C, com
   `CTRL3_C` e `CTRL4_C` crus dizendo o bit de 3 fios e o `I2C_disable` sem escrita nenhuma; NACK nos
   dois endereços com pinos dirigíveis aponta alimentação, `I2C_disable` gravado ou mapeamento errado,
   sem provar ausência, e o próximo passo passa a ser o controlador USI desenhado ou subir o CHUB, com
   decisão registrada antes. Hub fora do reset sem explicação ou panic para a fila.
2. Passo do mantenedor, sem boot novo de sensores: olhar o System Check com a imagem
   `xnu-troika-sensores-tsens3-ios2.img` já na máquina do aparelho, bússola, luz e proximidade com dados
   e acelerômetro, giroscópio, barômetro e pedômetro esperando. Isso prova a tela do lado do iOS, que
   as amostras publicadas ainda não provam.
3. Se o LSM6DSM responder no item 1, a sessão seguinte liga ele no `tsens=3` pelo transporte que
   respondeu, com gravidade perto de 4098 contagens em módulo e giroscópio publicando no `hello` e
   depois no iOS. Só com o giroscópio respondendo entra a sessão com o mantenedor de eixos da bússola e
   do acelerômetro, limiar de proximidade, escala de luz e rotação da tela, que também decide o
   portrait sem esticar.

A impressão digital segue fora desta fila: a etapa 1b somente leitura, listar nomes e tamanhos dos
trustlets e confirmar o overlay do leitor, ainda está por fazer e não entra num boot de sensores.

## Quinta sessão (2027-01-01, noite): `tsens=5` no aparelho

Pré-voo com a máquina do aparelho com 7,7 GiB livres, imagem
`xnu-troika-sensores-tsens5.img` com 27.963.392 bytes e SHA-256
`133d8d0002fe501e8b303b51e22a76279b4a07df9763a90f35e70549ef4657cd` conferindo com a tabela da quinta
fila, trava ausente e aparelho em fastboot no slot `b`. Trava adquirida às 21:10:51 -03, boot só pela
RAM às 21:10:51 -03, retorno ao fastboot conferido às 21:12:28 -03 no slot `b`, trava liberada às
21:12:30 -03 com a ausência conferida, log bruto de 55.646 bytes fora do repositório, nenhuma partição
escrita e nenhum passo dependendo do mantenedor. O `hello` subiu no log e o panic do `initproc` ao sair
é o caminho de retorno do loader, depois do estágio fechar.

Por parte do critério:

1. Estado herdado: hub com configuração `00000001`, status `00010000`, opção `00000000` e bit 15 limpo,
   ou seja, CPU do CHUB em reset como nas sessões anteriores; `gph0` como encontrado com CON
   `00000000`, DAT 2 e PUD `00001111`, e `gph1` com CON `00000000`, DAT 5 e PUD `00000111`, os mesmos
   pulls do `tsens=4`.
2. Pinos dirigíveis: DAT dirigido 9 leu de volta 9 e DAT dirigido 2 leu de volta 2, com o MISO em 0 nos
   dois padrões. Isso prova que o AP dirige CLK, MOSI e CS_N em `gph0` com a CPU do CHUB em reset, e
   refuta a hipótese de bloco SHUB não liberado para os pinos neste estado de boot.
3. MISO contra o pull: com CS alto, o MISO/SA0 leu 0 com pull-up, 0 com pull-down e 0 sem pull. Ele não
   seguiu o pull: algo do lado do chip segura a linha em nível baixo contra o pull-up do SoC, o que é
   compatível com o chip dirigindo baixo e também com chip sem alimentação segurando a linha; sozinho,
   não prova alimentação.
4. Variante I2C: endereço `0x6a` com ACKs `0 0 0` e valor `00`, endereço `0x6b` com ACKs `0 0 0` e valor
   `00`, sem `WHO_AM_I = 0x6a` e sem leitura de `CTRL3_C` ou `CTRL4_C`, porque nada deu ACK. Com os pinos
   provados dirigíveis, o NACK nos dois endereços aponta alimentação, `I2C_disable` gravado ou mapeamento
   errado, sem provar ausência do chip. Função, pull e DAT de `gph0` foram restaurados ao final, com a
   leitura de volta CON `00000000` e PUD `00001111`.

Visto no aparelho nesta sessão: pinos `gph0` dirigíveis pelo AP com o hub em reset, MISO segurando 0
contra os três pulls e NACK da variante I2C nos dois endereços. Só compila: acelerômetro e giroscópio,
que seguem dependendo do LSM6DSM responder, e o controlador USI do SHUB desenhado e bloqueado. Não
sabido: qual LDO alimenta o LSM6DSM, se o MISO baixo é o chip dirigindo ou chip sem alimentação
segurando a linha, se `I2C_disable` está gravado, eixos, limiar de proximidade, escala de luz e rotação.

O que falta: separar alimentação de `I2C_disable` e de mapeamento antes de qualquer escrita, com o
controlador USI do SHUB e subir o CHUB como caminhos desenhados que exigem decisão registrada antes; o
olho do mantenedor no System Check com a imagem `tsens3-ios2`; e, com o mantenedor, orientação dos
eixos, limiar de proximidade, escala de luz e rotação da tela. A impressão digital segue fora, com a
etapa 1b somente leitura ainda por fazer.

## Sexta fila (preparada off-line em 2027-01-01, depois do `tsens=5`)

As hipóteses que sobram estão separadas em [SENSORES.md](SENSORES.md): `I2C_disable` gravado explica
só o NACK do I2C e nunca o MISO mudo, porque com ele gravado o SPI continua respondendo; o que
explica os dois silêncios com um fato só é alimentação, mapeamento trocado ou SIM de 3 fios gravado
junto com `I2C_disable`. O estágio novo é só leitura e identidade, atrás de boot-arg próprio, sem
depender do mantenedor e sem escrita em chip, regulador, gate ou pinmux além de função e pull dos
pinos `gph0` e `gph1`, restaurados ao final.

| Imagem | Tamanho | SHA-256 |
|---|---|---|
| `xnu-troika-sensores-tsens6.img` (`tsens=6`, `hello`, `restart_to=fastboot` conferido nos boot-args) | 27.963.392 bytes | `af9f16820aa88c8e32fcbeaab12427b950923584fca01a9d03f4fa751b24ebef` |

Montada no desktop a partir do commit do estágio, com a bancada de 570 conferências sem falha na
mesma geração, e copiada para a máquina do aparelho em pasta própria da frente, com tamanho e
SHA-256 idênticos dos dois lados, 7,7 GiB livres antes e 7,6 GiB depois, sem apagar imagem de outra
frente. Sem trava e sem boot nesta rodada: a imagem espera a vez da fila.

1. `tsens=6`, boot pela RAM, um boot curto. Sucesso e falha por parte: a matriz de linhas, cada
   linha de `gph0` e `gph1` como entrada contra pull-up, pull-down e nenhum pull, com linha
   seguindo o pull provando que nada do lado do chip a dirige, INT1 e INT2 segurando nível provando
   saída do chip alimentada, e todas as linhas presas em 0 contra pull-up apontando trilho morto;
   no SPI modos 3 e 0, `WHO_AM_I = 0x6a` no MISO fecha o caminho de 4 fios, `0x6a` no MOSI prova o
   SIM de 3 fios gravado e fecha o caminho por 3 fios, `ff` numa linha é alta impedância sob o
   pull-up e `00` é linha presa em baixo; no I2C, o nível de repouso de SCL e SDA impresso antes do
   start separa barramento que nunca sobe de chip que não responde, e ACK com `0x6a` na variante
   com SCL e SDA trocados prova mapeamento trocado. Nenhuma resposta em linha nenhuma, com as
   linhas seguindo o pull, aponta alimentação do núcleo ou mapeamento além da troca testada, sem
   provar ausência, e o passo seguinte passa a ser o controlador USI do SHUB ou subir o CHUB, com
   decisão registrada antes de qualquer escrita em registrador, regulador ou gate. Hub fora do
   reset sem explicação ou panic para a fila.
2. Passo do mantenedor, sem boot novo de sensores: olhar o System Check com a imagem
   `xnu-troika-sensores-tsens3-ios2.img` já na máquina do aparelho, bússola, luz e proximidade com
   dados e acelerômetro, giroscópio, barômetro e pedômetro esperando.
3. Se o LSM6DSM responder no item 1, a sessão seguinte liga ele no `tsens=3` pelo transporte que
   respondeu, com gravidade perto de 4098 contagens em módulo e giroscópio publicando no `hello` e
   depois no iOS. Só com o giroscópio respondendo entra a sessão com o mantenedor de eixos da
   bússola e do acelerômetro, limiar de proximidade, escala de luz e rotação da tela, que também
   decide o portrait sem esticar.

A impressão digital segue fora desta fila: a etapa 1b somente leitura ainda está por fazer e não
entra num boot de sensores.

## Sexta sessão (2027-01-01, noite): `tsens=6` no aparelho

Sessão autorizada pelo mantenedor, um boot só pela RAM, nenhum passo dependendo dele e nenhuma
partição escrita. Pré-voo na máquina do aparelho: 7,4 GiB livres, trava ausente, aparelho em fastboot
`current-slot: b` e a imagem `xnu-troika-sensores-tsens6.img` com 27.963.392 bytes e SHA-256
`af9f16820aa88c8e32fcbeaab12427b950923584fca01a9d03f4fa751b24ebef`, conferindo com a tabela da sexta
fila. Trava adquirida atomicamente às 21:22:09 -03 com frente, hora e fila gravadas, boot pela RAM
às 21:22:09 -03, retorno ao fastboot no slot `b` conferido às 21:23:47 -03, trava liberada às
21:23:50 -03 com a ausência conferida e espaço ao fim de 7,3 GiB. Log bruto de 61.195 bytes
preservado fora do repositório. O `hello` subiu e o panic do `initproc` ao sair é o caminho de
retorno do loader, depois do estágio fechar, não uma falha do estágio.

Por parte do critério: o estado como encontrado repetiu o do `tsens=5`, `gph0` CON `00000000`, DAT 2
e PUD `00001111`, `gph1` CON `00000000`, DAT 5 e PUD `00000111`, com o hub nos mesmos valores das
sessões anteriores. Na matriz de linhas, pull-up leu `gph0` DAT 3 e `gph1` DAT 7, pull-down leu
`gph0` DAT 2 e `gph1` DAT 5 e sem pull leu `gph0` DAT 3 e `gph1` DAT 7: CLK e INT2 seguem o pull,
MOSI, INT1 e o terceiro pino de `gph1` seguram 1 contra o pull-down e MISO e CS_N seguram 0 contra o
pull-up. Não é trilho morto segurando todas as linhas em 0; `Vdd_IO` ou o trilho dos pull-ups vivo
segue sustentado, sem provar `Vdd` do núcleo. No SPI, modos 3 e 0 voltaram MISO `00` e MOSI `ff`,
alta impedância sob o pull-up, sem `0x6a` em linha nenhuma: SIM de 3 fios gravado com o chip
alimentado está refutado como explicação, porque a resposta viria pelo MOSI. No I2C, o repouso
liberado leu SCL e SDA em 1 e SA0 em 0 nas orientações normal e trocada, e os endereços `0x6a` e
`0x6b` deram ACKs `0 0 0` e valor `00` nas duas, sem `WHO_AM_I = 0x6a`: a troca SCL e SDA não fecha
o mapeamento e o NACK não é barramento que nunca sobe. Função, pull e DAT de `gph0` e `gph1` foram
restaurados ao final, com leitura de volta CON `00000000` e PUD `00001111` e `00000111`. Nada foi
escrito no chip, em regulador, em gate ou em pinmux além de função e pull.

Visto no aparelho: matriz de linhas como acima, SPI sem resposta no MISO nem no MOSI e I2C em NACK
nos dois endereços e nas duas orientações, somando ao que já estava visto de bússola, proximidade e
luz publicando no `hello` e no iOS e BH1726 em NACK. Só compila: acelerômetro e giroscópio, que
dependem do LSM6DSM responder, a ligação dele no `tsens=3` pelo transporte que responder e o
controlador USI do SHUB desenhado e bloqueado. Não sabido: se falta `Vdd` do núcleo com `Vdd_IO`
vivo, se o mapeamento difere além da troca testada, se o chip está presente e íntegro, qual LDO
alimenta cada trilho, eixos, limiar de proximidade, escala de luz e rotação da tela.

Próximo passo, decisão do mantenedor: desenhar o controlador USI do SHUB em `0x110C0000` até fechar
domínio alimentado e liberado, clocks e gates com QCH e HWACG e a escolha do CS, ou desenhar a
subida do CHUB com memória reservada, carga do firmware sem copiar proprietário para o repositório e
mailbox, sempre com a decisão registrada antes de qualquer escrita em registrador, regulador ou
gate. Repetir boot igual não separa nada. Seguem o olho do mantenedor no System Check com a imagem
`xnu-troika-sensores-tsens3-ios2.img` e, só com o giroscópio respondendo, a sessão de eixos, limiar
de proximidade, escala de luz e rotação da tela. A impressão digital segue fora, com a etapa 1b
somente leitura ainda por fazer.

## Sétima fila (desenho da subida do CHUB, 2027-01-01, noite)

Depois do `tsens=6` sem resposta em linha nenhuma, o mantenedor decidiu desenhar a subida do CHUB em
estágios, começando só de leitura, em vez do controlador USI do SHUB. O desenho completo, com
inventário, comparação com o caminho direto e com o USI e o que não fecha, está em
[SENSORES.md](SENSORES.md). Esta fila é desenho: nenhuma imagem nova foi montada nesta rodada,
porque desenho não boota, nenhuma escrita em registrador, regulador ou gate foi implementada e
nenhum estágio abaixo está autorizado por estar escrito aqui. Escrita só entra com decisão
registrada do mantenedor sobre o estágio desenhado.

1. Estágio 0, inventário somente leitura no vendor do próprio aparelho, sem boot de sensores:
   nomes e tamanhos de `/vendor/firmware/` confirmando `bl.unchecked.bin` e as variantes
   `os.checked_N.bin` nesta unidade, lista de sensores do Android com handles e wakeup e o mapa de
   offsets da SRAM a partir do bootargs do bootloader do hub, sem copiar binário proprietário para
   o repositório, só nomes, tamanhos, hashes e números. Sucesso é os dois binários presentes com
   tamanhos compatíveis com a listagem pública e o mapa derivável. Falha é binário ausente ou mapa
   ilegível, e a frente para e volta à decisão entre o USI desenhado e bloqueado e registrar
   acelerômetro e giroscópio sem dados como decisão de escopo, sem afirmar ausência do chip.
   Depende de acesso ao vendor, que é decisão do mantenedor. Nenhuma escrita.
2. Estágio 1, leitura de estado do hub num boot curto pela RAM, sem liberar a CPU e sem gerar
   evento de mailbox: configuração, status e opção do reset, com o bit 15 limpo como nas sessões
   `tsens`, e versão e status do mailbox e primeiros bytes da SRAM somente se a leitura for segura
   com o domínio como encontrado. Sucesso é valores coerentes com o mapa do estágio 0. Falha é
   leitura travando, valor impossível ou bit 15 já liberado sem explicação, e a fila para ali.
   Reversão é o retorno ao fastboot. Não depende do mantenedor durante o boot. Nenhuma escrita; se
   alguma leitura exigir ligar clock ou gate antes, ela sai deste estágio e vira escrita a decidir.
   A imagem deste estágio, se ele fechar com segurança, fica especificada aqui sem ser montada:
   `hello` com boot-arg próprio do estágio, `restart_to=fastboot` conferido, tamanho e SHA-256
   registrados antes de qualquer boot.
3. Estágio 2, carga do firmware na SRAM sem liberar a CPU, somente com decisão registrada do
   mantenedor sobre este estágio: binários lidos do vendor do próprio aparelho com tamanho e
   SHA-256 conferidos, SRAM zerada, bootloader na base e OS no offset do bootargs, leitura de
   volta conferida e parada antes do registrador de opção. Sucesso é leitura de volta idêntica.
   Falha é SRAM não escrevível, leitura divergente ou tamanho fora da região do mapa, sem liberar
   CPU. Reversão é reiniciar, com o hub ainda em reset. Nenhum binário proprietário entra no
   repositório nem em imagem publicada.
4. Estágio 3, liberação da CPU na ordem do driver, somente com decisão registrada do mantenedor
   sobre a ordem inteira: antes, o caminho direto de bússola, proximidade e luz para, porque dono
   único por chip é a regra; depois modo de boot e taxa de clock no bootargs, dump de registradores
   ligado, QCH ajustado, bit 15 do registrador de opção, espera do bit 0 da configuração com
   timeout, QCH reajustado e prova de vida pelo evento de alive do mailbox com timeout, incluindo
   baixar a variante que o firmware pedir no caminho multi-OS se a decisão cobrir. Sucesso é alive
   dentro das tentativas. Falha é timeout, watchdog do hub ou panic, sem repetir liberação atrás de
   resultado melhor; o caminho direto só volta depois de desligamento ordenado provado ou de
   reinício que devolva o hub ao reset.
5. Estágio 4, mailbox e primeira mensagem somente leitura, somente com decisão registrada:
   versão, estado e lista de sensores que o firmware anuncia, sem ligar sensor, sem calibração e
   sem escrita em chip. Sucesso é lista coerente com os chips nomeados pelo log do Android. Falha é
   sem resposta, formato divergente ou lista vazia, e o desenho volta ao inventário em vez de
   chutar comando.
6. Estágio 5, leitura dos sensores do hub um por vez, somente com decisão registrada: primeiro
   acelerômetro e giroscópio com taxa baixa e latência zero, gravidade perto de 1 g em módulo e
   giroscópio parado perto de zero, depois bússola, proximidade e luz pelo hub comparados com os
   valores que o caminho direto já provou. Falha para naquele sensor sem desligar os que já
   provaram. Eixos não se provam aqui, porque dependem do mantenedor deitar e virar o aparelho.
7. Estágio 6, publicação no `hello` e no iOS: lotes expandidos em registros individuais de
   `/dev/hakios-sensors` com timestamp preservado, unidades convertidas para o contrato do
   `inject.c`, matriz de eixos medida com o mantenedor e contagem de referências no AP. Sucesso é
   os cinco sensores publicando e o System Check com acelerômetro e giroscópio com dados, lido pelo
   olho do mantenedor, sem quebrar bússola, proximidade e luz. Falha com regressão nos três já
   provados reverte para o caminho direto neles, mantendo o hub só para o LSM6DSM somente se a
   coexistência parcial for provada.

Passo do mantenedor, sem boot novo de sensores, segue valendo em qualquer ponto da fila: olhar o
System Check com a imagem `xnu-troika-sensores-tsens3-ios2.img` já na máquina do aparelho, bússola,
luz e proximidade com dados e acelerômetro, giroscópio, barômetro e pedômetro esperando. Só com o
giroscópio respondendo entra a sessão com o mantenedor de eixos da bússola e do acelerômetro, limiar
de proximidade, escala de luz e rotação da tela, que também decide o portrait sem esticar. A
impressão digital segue fora desta fila, com a etapa 1b somente leitura ainda por fazer e sem
misturar com o CHUB de sensores.

## Oitava fila (sequência somente leitura executada, 2027-01-01, noite)

Autorizada pelo mantenedor como sequência só de leitura, parando na primeira divergência. Estágio 0
e etapa 1b da digital na mesma passada pelo vendor, pelo TWRP temporário bootado só pela RAM com
`vendor_a` e `vendor_b` montados somente leitura, trava adquirida às 22:55:35 -03 e liberada às
22:56:49 -03 com o aparelho em fastboot no slot `b`: firmware do hub presente nos dois slots com
`bl.unchecked.bin` de 1016 bytes e as nove variantes `os.checked_0.bin` a `os.checked_8.bin` entre
113340 e 151308 bytes, hashes conferidos, bootargs em SRAM+256 com magia `Nanohub OS` e offsets
plausíveis sem papel fechado por palavra, HAL declarando `sensors.rp.so` e `sensors.chub.so` e
nomes de sensores e virtuais lidos da biblioteca do hub, sem handles nem wakeup. Sem divergência
que parasse a sequência; a divergência de nome `LSM6DS3-C` na HAL contra `LSM6DSM` no log do hub
ficou registrada em [SENSORES.md](SENSORES.md).

Estágio 1 implementado atrás de `tchub=1`, somente leitura dos registradores de reset do PMU e das
palavras QCH do CMU, mailbox e SRAM fora com motivo registrado, bancada de conversões com 570
conferências sem falha nesta máquina e na geração. Imagem `xnu-troika-sensores-tchub1.img`, `hello`
com `restart_to=fastboot` e `tchub=1`, retorno em 120 s, 27.963.392 bytes, SHA-256
`fc0cc55b8fdadd0e402f5006e15849c19065473c068670053ffd8a2084bd3e4a`, tamanho e hash idênticos na
máquina do aparelho, espaço de 6,2 GiB livres antes e depois. Boot só pela RAM com trava adquirida
às 22:58:29 -03, retorno ao fastboot no slot `b` conferido às 23:00:14 -03, trava liberada com
ausência conferida, nenhuma partição escrita e log bruto de 33.874 bytes fora do repositório. As
duas leituras foram idênticas: configuração `00000001`, status `00010000`, opção `00000000` com o
bit 15 limpo e QCH e QCH do CM4 ambos `003f0002`. Sucesso pelo critério da sétima fila.

Próximo passo, decisão do mantenedor: estágio 2, carga do firmware na SRAM sem liberar a CPU,
escrita que exige decisão registrada dele sobre o estágio desenhado. Nenhum estágio de escrita está
autorizado por esta fila. Seguem o olho do mantenedor no System Check e, só com o giroscópio
respondendo, a sessão de eixos, limiar, luz e rotação que decide o portrait sem esticar.

## Nona fila (estágio 2 do CHUB liberado, 2027-01-01, noite)

O mantenedor liberou o estágio 2 às 23:07 -03, nas palavras dele: carga na SRAM sem liberar.
Isso autoriza exatamente a escrita desenhada: firmware do vendor do próprio aparelho na SRAM,
leitura de volta conferida e parada antes do registrador de opção. Não autoriza liberar a CPU,
gerar evento de mailbox, ajustar QCH, escrever modo de boot ou clock do hub, parar o caminho
direto dos sensores já provados, PR ou merge.

O mapa da SRAM fechou off-line contra a estrutura do driver do fabricante
(`drivers/staging/nanohub/chub_ipc.h`, só fatos, sem cópia de código) e as palavras do bootargs
lidas no estágio 0: a palavra `0002e6b0` é 190128 em decimal, a versão de IPC que o driver
exige, e os pares seguintes são bl `0..0x800`, code `0x800..0x2a800`, ipc `0x2a800..0x2ec00`,
ram `0x2ec00..0x40000`, shared `0x40000..0x40000` e dump `0..0x40000`. O OS vai portanto para
SRAM+`0x800`, região de 172032 bytes que comporta os 113340 bytes do `os.checked_0.bin`, e o
bootloader de 1016 bytes cabe na região bl de 2048 bytes com o bootargs em SRAM+256.

Implementado atrás de `tchub=2`, separado do `tchub=1`: estado herdado lido antes e recusa se o
bit 15 estiver liberado; firmware embutido só na imagem de teste por cabeçalho gerado na máquina
de geração a partir do vendor do próprio aparelho, fora do repositório e ignorado pelo git, sem
o qual o estágio recusa e nada escreve; tamanhos e SHA-256 conferidos no kernel antes de qualquer
escrita na SRAM, com o hash do bootloader contra o registrado no estágio 0; mapa do bootargs
conferido campo a campo; SRAM de 256 KiB zerada, bootloader na base, OS em `0x800`, leitura de
volta da SRAM inteira comparada palavra a palavra com as imagens e zero no restante, sem repetir
a carga; estado relido ao final. Modo de boot, clock do hub, QCH, dump de registradores, mailbox
e registrador de opção não são tocados, porque são o estágio 3. Bancada de conversões com 570
conferências sem falha e kernel compilando sem o cabeçalho de firmware, no caminho de recusa.

A sessão no aparelho não rodou nesta rodada: desde a liberação o aparelho esteve com outra
frente, trava `fairplay-125`, depois `fairplay-125b` e `fairplay-126` na máquina do aparelho,
com uma passagem breve pelo fastboot no slot `b` ainda sob a trava dela. Nenhum boot desta
frente foi feito, nenhuma trava de outra frente foi removida e nenhuma partição foi escrita. A
extração somente leitura do firmware dos dois slots do vendor, a geração da imagem
`xnu-troika-sensores-tchub2.img` com `restart_to=fastboot` e `tchub=2`, tamanho e SHA-256
registrados e cópia conferida, e o boot curto pela RAM com pré-voo e trava ficam para a vez do
aparelho, parando na primeira divergência. Sucesso segue sendo leitura de volta idêntica, CPU
ainda em reset e opção intocada; falha é divergência nomeada por offset, SRAM que não responde
ou estado que muda, sem repetir a carga atrás de resultado melhor.

## Décima fila (tudo autorizado, estágio 2 pronto e aparelho fora do USB, 2027-01-02, manhã)

O mantenedor autorizou tudo às 10:26 -03, com o aparelho disponível e otimização do uso dele,
incluindo estágios 3 a 6 condicionados ao sucesso do anterior e a etapa 2 da digital somente
leitura, sem escrever em partição, sem PR, sem merge e sem cadastrar ou desbloquear com dedo.
A trava `fairplay-126` da véspera às 23:42:39 -03 seguia presente sem processo de sessão ativo
e com o aparelho em fastboot no slot `b`; com a declaração do mantenedor ela foi tratada como
resíduo e substituída às 10:29:48 -03 pela trava da extração. TWRP temporário só pela RAM,
`vendor_a` e `vendor_b` montados somente leitura, `bl.unchecked.bin` de 1016 bytes e
`os.checked_0.bin` de 113340 bytes extraídos dos dois slots com hashes idênticos slot a slot e
o do bootloader igual ao estágio 0, aparelho de volta ao fastboot no slot `b` e trava liberada
com ausência conferida às 10:30:54 -03.

Geração no desktop pelo script pronto, com uma correção: o cabeçalho de firmware ia só para
`core/drivers/input/`, mas o fonte compilado é a cópia em `xnu-src/bsd/dev/`, e a primeira
imagem saiu sem firmware embutido, conferido pelas strings do kernel antes de qualquer boot.
Script corrigido para pôr o cabeçalho nos dois lugares e tocar a cópia compilada. Imagem
`xnu-troika-sensores-tchub2.img`, `hello` com `restart_to=fastboot` e `tchub=2`, retorno em
120 s, 28.078.080 bytes, SHA-256
`92e6169b11e4cb8d37a2a8a1f4738e160296169cedd87edddeb68fa341a67c22`, bancada com 570
conferências sem falha, copiada à máquina do aparelho com tamanho e hash idênticos.

O boot do estágio 2 não rodou: na conferência seguinte o aparelho tinha saído do USB, sem
fastboot, sem ADB e sem serial, e seguiu ausente às 10:35 -03. Nenhuma partição foi escrita,
nada foi escrito na SRAM e nenhuma trava ficou adquirida. Próximo passo é o mantenedor
reconectar o aparelho em fastboot no slot `b`; então pré-voo, trava, boot curto da imagem
acima sem regenerar, leitura de volta da SRAM inteira e estado relido, parando na primeira
divergência. Sucesso segue leitura de volta idêntica, CPU em reset e opção intocada.

Estágios 3 e 4 fecharam em valores na pesquisa off-line registrada em
[SENSORES.md](SENSORES.md), exceto registradores da DLL do APM e taxa em Hz de `chub_bus` no
estado herdado; estágios 5 e 6 seguem bloqueados no payload do HAL do vendor, que o kernel só
transporta opaco. Nenhum deles foi implementado ou bootado nesta rodada.

## Décima primeira fila (estágio 2 bootado e aprovado, 2027-01-02, manhã)

O mantenedor reconectou o aparelho e disse "conectado" às 10:37 -03. Pré-voo sem regenerar:
imagem `xnu-troika-sensores-tchub2.img` na máquina do aparelho com 28.078.080 bytes e SHA-256
`92e6169b11e4cb8d37a2a8a1f4738e160296169cedd87edddeb68fa341a67c22` conferidos, aparelho em
fastboot no slot `b`, trava ausente, 6,2 GiB livres. Trava adquirida atomicamente, boot só pela
RAM às 10:38:32 -03, captura serial em log bruto de 57.717 bytes fora do repositório, retorno ao
fastboot no slot `b` conferido e trava liberada com ausência conferida, log encerrado às
10:40:07 -03. Nenhuma partição foi escrita.

Resultado visto no aparelho, aprovado pelo critério: estado antes configuração `00000001`,
status `00010000`, opção `00000000` com o bit 15 em reset, QCH e QCH do CM4 `003f0002`;
tamanhos e SHA-256 do firmware conferindo com o estágio 0 (bootloader 1016 bytes, OS 113340
bytes); bootargs com `ipc_version` 190128 e mapa bl `0..800`, code `800..2a800`, ipc
`2a800..2ec00`, ram `2ec00..40000`, shared vazia e dump `0..40000`; SRAM zerada, bootloader na
base e OS em `800`, registrador de opção não tocado; leitura de volta idêntica nos 256 KiB
inteiros da SRAM; estado depois idêntico ao de antes, CPU não liberada, nenhum evento de
mailbox, modo de boot, clock do hub e QCH intocados. A SRAM responde à escrita do AP com o
domínio como encontrado. Seguem os estágios 3 e 4 com os valores fechados registrados em
[SENSORES.md](SENSORES.md), sem inventar DLL do APM nem taxa de `chub_bus`.

## Décima segunda fila (estágios 3 e 4 implementados off-line, imagens prontas, sem boot, 2027-01-02, manhã)

Na autorização do mantenedor das 10:26 -03 e com o estágio 2 visto no aparelho, os estágios 3 e 4 foram
implementados off-line e as imagens montadas, sem bootar, sem pegar trava e sem tocar no aparelho. Os
offsets que faltavam e os dois bloqueios, registradores da DLL do APM e taxa de `chub_bus` no campo
`chubclk`, fecharam na fonte do fabricante só como fatos, com o raciocínio em [SENSORES.md](SENSORES.md):
bootargs com `chubclk` em +68 e `bootmode`/`runtimelog` em +72, mailbox com geração, limpeza, status,
versão e `ISSR0` a `ISSR3` nos offsets nomeados, BAAW em quatro palavras com os valores da placa, DLL com
`n_dco`, controle, trava e os dois muxes na ordem do CAL, e `chubclk` computado dos registradores como
encontrados, 359989248 Hz no ramo da DLL sem divisor, em vez de um número assumido.

Implementado atrás de `tchub=3`: estado lido antes e depois, recusa com a CPU já fora do reset, firmware
conferido antes de qualquer escrita, caminho direto parado nesta imagem mesmo se `tsens` vier junto, DLL,
clocks do probe na ordem da placa só com gates folha, BAAW, carga igual à do estágio 2 com leitura de volta
inteira, mapa de IPC na SRAM, `ISSR0 = 1`, `chubclk`, `bootmode = 0x7733`, `runtimelog = 2`, dump, QCH do
CM4, bit 15 uma única vez, espera do bit 0 da configuração, QCH reajustado e alive. O `bootmode` embutido
1 faz o primeiro OS pedir a variante multi-OS em `ISSR1`/`ISSR2`; só o `os.checked_0` está embutido, então
pedido da variante 0 é baixado de novo com o pronto 99 e o alive fecha, e pedido de outra variante é
nomeado e para o estágio sem segunda liberação. Implementado atrás de `tchub=4`, só depois do alive:
versão do mailbox, `SensorMap` e os pacotes de versões (`0x1000`) e de apps (`0x1002`) pelo transporte IPC
em SRAM, sem ligar sensor, sem razão de leitura ou escrita de sensor e sem calibração. Bancada com 586
conferências sem falha nesta máquina e na geração, incluindo CRC e pacote host-hub e a taxa do barramento.

Imagens geradas no desktop pelo caminho existente, firmware embutido só na imagem e cabeçalho apagado
depois: `xnu-troika-sensores-tchub3.img`, `hello` com `restart_to=fastboot` e `tchub=3`, retorno em 120 s,
28.110.848 bytes, SHA-256 `cc0f76efec3d296259c0cb98dd3ff9e90a7521fa6c805acf5ec5602b3fb63435`, e
`xnu-troika-sensores-tchub4.img`, idem com `tchub=4`, 28.110.848 bytes, SHA-256
`89305b1f99285f6dea329d0514f5f57ee4cafbacbf42b20aa4602dd19b29d815`. Copiadas à máquina do aparelho em
pasta própria com tamanho e hash idênticos dos dois lados e 6,1 GiB livres depois, sem apagar imagem de
outra frente. Nenhuma partição foi escrita, nenhum boot foi feito e nenhuma trava foi pega.

A sessão, na vez do aparelho, é um boot pela RAM de cada imagem com pré-voo, trava e log bruto fora do
repositório, parando na primeira divergência. Sucesso do `tchub=3` é configuração bit 0, QCH reajustado,
multi-OS atendido ou ausente, alive respondido e estado depois com a CPU fora do reset; variante pedida não
embutida fecha o número a extrair do vendor somente leitura e embutir na imagem seguinte, antes de repetir
o estágio e só então rodar o 4. Sucesso do `tchub=4` é o do 3 mais versão, `SensorMap` coerente e versões e
apps respondendo, sem sensor ligado. Timeout, watchdog ou panic param a fila sem repetir liberação, e o
caminho direto só volta depois de reinício que devolva o hub ao reset ou de desligamento ordenado provado.

## Décima terceira fila (estágio 3 bootado, variante 1 pedida e embutida, imagens novas sem boot, 2027-01-02, manhã)

O boot do `tchub=3` rodou visto no aparelho, um boot só pela RAM com a imagem da fila anterior: trava às
10:49:29 -03, boot às 10:49:30 -03, retorno ao fastboot no slot `b` às 10:51:12 -03, trava liberada às
10:51:14 -03, log bruto de 62.723 bytes fora do repositório e nenhuma partição escrita. Resultado, na
ordem: DLL do APM habilitada e travada com `n_dco` `00001574`; clocks ligados na ordem do probe;
`chubclk` computado em 359989248 Hz como encontrado; janela BAAW lida de volta; carga na SRAM com leitura
de volta idêntica nos 256 KiB; mapa de IPC inicializado; `ISSR0` com `os_load` 1; `bootmode` 7733 e
`runtimelog` 2 lidos de volta; dump de registradores ligado; QCH do CM4 de `003f0002` para `003f0004`;
bit 15 da opção uma única vez, com a opção em `00008000`; configuração `00000001` após 1 s, com o bit 0
subido; QCH reajustado por `003f0006` de volta a `003f0002`; e o pedido multi-OS da variante 1, com
`ISSR1` `00000001` e `ISSR2` `00000000`. Como só o `os.checked_0` estava embutido, o estágio nomeou a
variante e parou ali, sem segunda liberação e sem prova de vida, que pelo critério da fila anterior é
resultado nomeado e não sucesso do estágio. Estado depois: configuração `00000001`, status `00000001`,
opção `00000000` com o bit 15 em reset, `INTSR0` `40000000` e `ISSR` 0, 1, 0 e 0. O `tchub=4` não rodou,
porque a fila para na primeira divergência e ele só fala com um hub que provou vida.

A variante 1 foi extraída somente leitura dos dois slots do vendor pelo TWRP temporário bootado só pela
RAM: `os.checked_1.bin` e `os.checked_1.b.bin` com 144476 bytes cada e SHA-256
`1e9e96ca1dfd90d6551b1b58c64e0fd743e2b351aeadd2ce72053f5db4c401ac` idêntico slot a slot, copiados para
fora do repositório ao lado dos demais binários, no desktop e na máquina do aparelho. Aparelho livre em
fastboot no slot `b`, com a trava liberada às 10:55:38 -03.

Os estágios 3 e 4 foram atualizados off-line para embutir também a variante 1, sem bootar e sem pegar
trava: cabeçalho gerado fora do repositório com o bootloader, o `os.checked_0` e o `os.checked_1`;
tamanhos e SHA-256 dos três conferidos no kernel contra os valores registrados antes de qualquer escrita;
144476 bytes conferidos dentro da região code `0x800..0x2a800`, de 172032 bytes; pedido da variante 0 ou
da 1 atendido baixando a variante pedida por cima na região code, com `ISSR0 = 1`, pronto `ISSR1 = 99`
com `ISSR2 = 0` e prova de vida pelo alive até onze envios, na ordem e nos valores já fechados do driver
do fabricante; e pedido de variante diferente de 0 e 1 nomeado, parando sem segunda liberação. Bancada
com 595 conferências sem falha nesta máquina e na geração, incluindo as variantes embutidas e o encaixe
na região code. Na regeneração no desktop pelo caminho existente, a primeira tentativa parou nas strings
antes de imagem alguma sair, porque tocar a cópia compilada na árvore do kernel impedia a sincronização
do fonte novo; corrigido o script para tocar o fonte em `drivers/`, as strings do kernel conferiram o
caminho novo. Firmware só na imagem, cabeçalho gerado apagado depois e nenhum identificador no
repositório. Imagens `hello` com `restart_to=fastboot` conferido nos boot-args impressos de cada uma e
retorno em 120 s, em pasta própria nova no desktop e na máquina do aparelho, sem apagar nem sobrescrever
as imagens anteriores nem imagem de outra frente, com tamanho e SHA-256 idênticos dos dois lados e
6,1 GiB livres na máquina do aparelho depois da cópia. Nenhum boot foi feito e nenhuma trava foi pega
nesta rodada de regeneração.

| Imagem | Tamanho | SHA-256 |
|---|---|---|
| `xnu-troika-sensores-tchub3.img` (`tchub=3`) | 28.241.920 bytes | `2d92b637a72008a0de9ad00df0e8bc4ee162635e8705f0f76727238661dffdeb` |
| `xnu-troika-sensores-tchub4.img` (`tchub=4`) | 28.241.920 bytes | `a6fe51b97f7a1008a763192293022f505f8105c9c1604be455b95a28c5dd5b0e` |

A sessão seguinte, na vez do aparelho, é um boot pela RAM de cada imagem com pré-voo de tamanho e hash na
máquina dele, trava e log bruto fora do repositório, parando na primeira divergência e com retorno ao
fastboot no slot `b` conferido. Sucesso do `tchub=3` é repetir a sequência já vista até o pedido multi-OS
e fechar o que faltou: variante 1 baixada por cima na região code com 144476 bytes, `ISSR0 = 1`, pronto
`ISSR1 = 99` com `ISSR2 = 0`, alive respondido dentro dos onze envios, linha de conclusão do estágio e
estado depois coerente com a CPU fora do reset, sem segunda liberação. Pedido de variante diferente de 0
e 1 fecha o número a extrair somente leitura e embutir, antes de repetir o estágio. Sucesso do
`tchub=4`, só depois do `tchub=3` fechar, é o do estágio 3 mais o registrador de versão do mailbox, o
`SensorMap` coerente com os chips nomeados pelo log do Android e as consultas de versões e de apps
respondendo aos pacotes host-hub, sem sensor ligado. Timeout de configuração ou de alive, watchdog ou
panic param a fila sem repetir liberação, e o caminho direto só volta depois de reinício que devolva o
hub ao reset ou de desligamento ordenado provado.

## Sessões dos estágios 3 e 4 e da digital etapa 2 (2027-01-02)

Boots pela RAM com trava por sessão, retorno ao fastboot no slot `b` e ausência da trava conferidos em
todos, nenhuma partição escrita, logs brutos fora do repositório. `tchub=3` 10:49:29 a 10:51:12 -03,
log de 62.723 bytes: sequência inteira vista e pedido da variante 1 não embutida, parada nomeada.
Extração somente leitura da variante 1 dos dois slots, idêntica, 144476 bytes. Três boots diagnósticos
recusados sem escrever por hash transcrito deslocado de um nibble no código; hashes passaram a vir do
cabeçalho gerado. Boot com variantes 0 e 1 pediu a variante 2; as nove variantes foram extraídas
somente leitura, idênticas slot a slot, e embutidas todas. `tchub=3` final 11:19:45 a 11:21:27 -03, log
de 63.179 bytes, imagem de 29.243.392 bytes SHA-256
`8b9c5454095cc124a47f9e6122287d39354f18d1b8cbbd401247ecafefeb374d`: variante 2 baixada, pronto 99,
alive no primeiro envio, estágio fechado. `tchub=4` panickou uma vez por endereço truncado para 32 bits
e uma vez mostrou o byte `ff` antes do sync das respostas, enquadramento provado pelo CRC; boot final
11:27:35 a 11:29:18 -03, log de 81.390 bytes, imagem de 29.243.392 bytes SHA-256
`9b45c6e8488b17c175e7455a748717e394ef5c81bd91594dda75715622f1cc10`: versão do mailbox 2, `SensorMap`
índice 8 com oito tipos, versões com hardware `9610`, 17 apps, nenhum sensor ligado, estágio fechado.
Digital etapa 2 em boot próprio `tkinibi=2` 11:30:40 a 11:32:17 -03, log de 57.353 bytes, imagem de
29.243.392 bytes SHA-256 `ceb4e297f0fc35799f44899b4bfa3b2acdc5f7a4c9cd755f51b61ddc0093b618`: fastcall
`MC_FC_INFO` respondida nos ids 0, 1, 16, 17 e 18, sem trustlet, sem alimentar o leitor e sem dado de
dedo. Estágios 5 e 6 seguem bloqueados no payload do HAL; a lista do estágio 4 não o fechou.

## Décima quarta fila (estágios 5 e 6, 2027-01-02, tarde)

Payload fechado por fonte e observação, sem formato inventado, e imagens `tchub=5` e `tchub=6` geradas
no desktop com as nove variantes embutidas só na imagem e cabeçalho apagado depois, copiadas à máquina
do aparelho com tamanho e SHA-256 idênticos dos dois lados antes de cada boot. Boots só pela RAM, trava
por sessão, log bruto fora do repositório, nenhuma partição escrita e retorno ao fastboot no slot `b`
com ausência da trava conferidos em cada sessão encerrada.

Estágio 5 na forma final, boot das 13:06:57 -03 com imagem de 29.243.392 bytes e SHA-256
`ae0d3687f769140189b2a8323c2ec63aa32e1806373b443ccf24ad48b1390b91`: variante 1 pedida, bússola com 59
amostras e proximidade com 5 cm, acelerômetro, giroscópio e luz sem amostra e
`Gyroscope not ready - skipping!` no log do firmware. Um boot diagnóstico com a mesma imagem às
13:10:51 -03 repetiu variante 1 e o mesmo resumo, e a fila parou de repetir esse boot. Estágio 6 na
mesma forma, boot das 13:13:48 -03, publicou zero amostras em 120 s. Com WAKEUP antes de ligar, ordem
dos provados primeiro e flush por ciclo, imagens de 29.259.776 bytes, o estágio 5 das 13:19:28 -03
repetiu variante 1 e o mesmo resumo, e o estágio 6 das 13:22:15 -03 seguiu com zero amostras.

Depois de boot temporário do TWRP só pela RAM, sem montar nem escrever, retorno ao fastboot no slot
`b` e trava liberada às 13:24:55 -03, o estágio 5 das 13:25:24 -03 pediu a variante 2 e fechou pelo
critério com os cinco sensores amostrando no mesmo boot: acelerômetro 219 amostras em contagens cruas
int16 com primeiro trio -67, -102 e 4190, giroscópio 176 amostras perto de zero parado, bússola 65,
luz 369 lux e proximidade 5 cm, retorno às 13:27:31 -03. Parser corrigido para contagem crua e
estágio 6 incremental, um sensor por vez com coleta e flush entre eles, bancada com 620 conferências
sem falha. Depois do mesmo reinício pelo TWRP, o estágio 6 das 13:30:42 -03 com imagem de 29.259.776
bytes e SHA-256 `84f4dcbb4af38c888547f2e3b69ca18c7b521c3989bb208415f8b6f82bffa8c7` pediu a variante 2,
publicou em `/dev/hakios-sensors` com amostras crescendo a cada sensor ligado e 2613 amostras no
último ciclo lido, retorno ao fastboot no slot `b` às 13:32:24 -03 e trava liberada às 13:32:26 -03.

Imagem final do iOS com `tchub=6`, receita completa, loader com identidade real e retorno em 1800 s:
`xnu-troika-sensores-tchub6-ios.img`, 53.452.800 bytes, SHA-256
`9a04c6bbbec05954d1b2a77093a0ef6ef65e63fe5957943f3222ff71cb101c72`, copiada à máquina do aparelho com
hash idêntico, junto da mesma imagem com retorno em 300 s para verificação, 53.452.800 bytes e SHA-256
`ef308919e01a81f8ae181672a09d2cfc4c006e77015befb26adfb332504ad95d`.

Verificação no iOS bootada só pela RAM às 14:00:38 -03, trava das 14:00:37 -03, slot `b` e hash
conferidos antes: variante 1 pedida e só proximidade amostrou, com primeira amostra de 5000
milli-unidades e 1 amostra no total, retorno ao fastboot no slot `b` às 14:05:49 -03 e trava liberada
às 14:05:51 -03. Depois de boot temporário do TWRP só pela RAM, sem montar nem escrever, retorno ao
fastboot no slot `b` e trava liberada às 14:06:32 -03, a mesma imagem de verificação bootou às
14:07:08 -03, pediu a variante 2 e publicou os cinco no iOS: bússola com 22 amostras após ligar e
primeira amostra no iOS -3858, -15304 e -15538, proximidade com 38 e primeira 5000, luz com 65 e
primeira 1776, giroscópio com 155 e primeira 46043, 22551 e -24431, acelerômetro com 263 e primeira
-302, -72 e 4290 em escala 8, módulo perto de 1 g. O último ciclo lido antes do retorno tinha 9572
amostras, retorno ao fastboot no slot `b` às 14:12:27 -03, trava liberada às 14:12:29 -03 com
ausência conferida e log bruto de 2.387.086 bytes fora do repositório. System Check por último e só
com o olho do mantenedor: bússola, luz, proximidade, acelerômetro e giroscópio com dados esperados,
barômetro e pedômetro esperando por desenho, e na sequência eixos, limiar de proximidade, escala de
luz, rotação e apagar no ouvido. Nenhum resultado de tela foi inventado.

## Sessão final do SystemCheck (2027-01-02, tarde)

Imagem final `xnu-troika-sensores-tchub6-ios.img`, 53.452.800 bytes, SHA-256
`9a04c6bbbec05954d1b2a77093a0ef6ef65e63fe5957943f3222ff71cb101c72`, conferida antes do boot.
Trava adquirida às 14:17:43 -03, boot só pela RAM às 14:17:44 -03, variante 2 pedida direto, sem
reinício temporário pelo TWRP e sem nenhuma partição escrita. Primeiras amostras no iOS:
proximidade 5000, bússola -3811, -14449 e -15418, luz 1057, giroscópio 43224, 21612 e -21612 e
acelerômetro -235, 145 e 4253 em escala 8. Último contador lido às 14:47:37 -03 com 70.310
amostras em 3.256 lotes. Retorno automático ao fastboot no slot `b` às 14:47:55 -03, trava
liberada às 14:47:57 -03 com ausência conferida e log bruto de 5.901.501 bytes fora do
repositório.

Relato do mantenedor, separado do log: ambient light, Proximity, magnetometer, acelerômetro e
gyroscope apresentaram valores no `SystemCheck`; barômetro e pedômetro ficaram em waiting for
data; mão em cima da tela sem mudança vista nos valores, mas com 8 changes; interface girando com
demora de cerca de 10 s, dos dois lados e voltando ao retrato ao endireitar; números do
acelerômetro mudando ao mudar a posição; ambient light mudando de tempos em tempos; tampar o topo
não mudando o ambient light, sem duração nem posição exata presumidas; e brilho automático não
reparado, registrado como não observado.

Log, separado do relato: último near da sequência da mão no contexto das 14:24:27 -03, fator de
backlight zero, blanked e painel dormindo às 14:24:28 -03; far no contexto das 14:32:30 -03,
fator um, painel acordado e blanked não às 14:32:31 -03, cerca de 8 minutos depois, mesmo com
nada em cima e topo livre relatados antes da volta. Pares near/far posteriores nos contextos das
14:33:48, 14:34:09 e 14:37:39 -03, total de 10 near e 11 far contando o far inicial. Orientação
efetiva com paisagem e `portrait (1)` às 14:34:13 -03, última `faceUp (5)` às 14:36:58 -03.
Fator de backlight só em zero e um no período relevante, sem intermediário registrado. Defeitos
abertos sem causa provada: far demorando cerca de 8 minutos, rotação demorando cerca de 10 s e
tampar o topo sem mudar o ambient light; brilho automático não observado.

## Fila da digital etapa 3, preparada e sem boot (2027-01-02)

Desenho e critérios completos em [IMPRESSAO-DIGITAL.md](IMPRESSAO-DIGITAL.md). Dois boots pela RAM, um passo por
boot e o segundo só se o primeiro passar: `tkinibi=3` lê e confere os cabeçalhos dos dois trustlets no vendor sem
carregar nenhum, inicia o Kinibi e pede a versão dele pelo MCP; `tkinibi=3 tkinibi_ta=1` repete e abre e fecha o
driver seguro e o aplicativo de impressão digital, sem comando a nenhum dos dois e sem alimentar o leitor. Imagem
gerada na máquina do aparelho com a receita do troika, `restart_to=fastboot`, armazenamento somente leitura, sem
`tchub` nem `tsens` no mesmo boot, tamanho e SHA-256 conferidos dos dois lados antes de cada boot, trava por sessão,
retorno ao fastboot no slot `b` e ausência da trava conferidos ao fim, log bruto fora do repositório e nenhuma
partição escrita por este kernel. Parada nomeada em qualquer passo encerra a fila sem repetir o boot. Nada foi
bootado nesta rodada e a autorização do primeiro boot é do mantenedor.
