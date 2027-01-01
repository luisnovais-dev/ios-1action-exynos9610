# Sensores (acelerômetro, giroscópio, bússola, proximidade, luz)

**Estado (2027-01-01): driver escrito e compilado, conversões provadas na bancada; a segunda sessão no aparelho,
nos barramentos corrigidos, achou a bússola MMC5603NJ e o TMD3702 de proximidade e luz respondendo e publicando
amostras estáveis no `tsens=3` com `hello`. O LSM6DSM de acelerômetro e giroscópio e o BH1726 de luz seguem sem
responder em I2C.**
O que está abaixo como ligação vem do device tree do aparelho, do log do Android do próprio aparelho e do kernel
GPL da Motorola ([vizPilot/kernel_motorola_exynos9610](https://github.com/vizPilot/kernel_motorola_exynos9610)),
lido só como fonte de fatos, sem cópia. A fila da primeira sessão no aparelho está em
[SENSORES-TESTES.md](SENSORES-TESTES.md) e o desenho da impressão digital, com o limite de não haver Touch ID sem
SEP, em [IMPRESSAO-DIGITAL.md](IMPRESSAO-DIGITAL.md).

## Como estão ligados

No Android os sensores ficam atrás do **CHUB**, o hub de sensores do SoC (um Cortex-M4 em `0x11200000`, driver
`drivers/staging/nanohub` do kernel da Motorola). O AP carrega nele o firmware `os.checked_2.bin` do `/vendor` e
conversa por mailbox. O log do hub, visto no Android deste aparelho, nomeia os chips:

| Chip | Faz | Identidade (registrador = valor) | Endereço I2C usado na procura |
|---|---|---|---|
| ST LSM6DSM | acelerômetro e giroscópio | 0x0F = 0x6A | 0x6A, 0x6B |
| MEMSIC MMC5603NJ | bússola | 0x39 = 0x10 | 0x30 |
| AMS TMD3702 | proximidade e luz | 0x92 = 0x10 | 0x49, 0x39 |
| ROHM BH1726 | luz | 0x92 = 0x72 (visto no log do hub) | 0x29, 0x39 |

Não há barômetro: nenhum chip de pressão é nomeado pelo log do hub, então o barômetro que o System Check espera
fica sem dados neste aparelho, registrado como ausente e não inventado. O lado do iOS não cria serviço de pressão e
descarta amostra desse tipo se alguma chegar (`inject.c`, caso `HAKIOS_SENSOR_PRESSURE`).

Não há nó desses chips no device tree do Android: os barramentos são do hub. A primeira sessão procurou nos
barramentos das USI 3 e 4 do CMGP (`hsi2c@11D60000` a `11D90000`, pinos `gpm12` a `gpm19`), inferidos de estarem
desligados para o Android, e nenhum chip respondeu. A leitura do device tree da placa depois da sessão corrige a
inferência: os pinos nomeados são `gpm4`/`gpm5` como `SENSOR_SCL_1.8V`/`SENSOR_SDA_1.8V` e `gpm6`/`gpm7` como
`LT_SENSOR_SCL_1.8V`/`LT_SENSOR_SDA_1.8V`, com pull-up no estado normal, que são os barramentos
`hsi2c@11D20000` (USI01 do CMGP, função 2) e `hsi2c@11D30000` (sua metade I2C, função 3), nunca sondados.
`gpm16`/`gpm17` estão marcados NC no estado de sono. Os comentários de clock do nó do CHUB nomeiam
`CMGP01_USI` para o magnetômetro, `CMGP03_USI` para o TMD3702 e `CMGP_I2C` para o BH1726, por isso o
`hsi2c@11D60000` segue na procura e o `hsi2c@11D70000` fica como controle; o comentário do magnetômetro nomeia
outro chip, então comentário é indício, não prova. Os nomes de sono `ACC_SPI_CLK/MOSI/MISO/CS_N` em `gph0`
sugerem que o LSM6DSM pode estar em SPI para o hub, e não em I2C: não achá-lo em I2C não prova ausência. O
endereço `0x49` do TMD3702 vem do datasheet da variante VC; a variante da placa é não sabida, e `0x39` segue
na procura. Qual LDO do PMIC S2MPU09 alimenta cada chip é não sabido: nenhum supply de sensor é declarado, e o
driver do hub no Android não liga regulador nenhum.

## O caminho escolhido

O driver [hakios.troika_sensors.c](../../core/drivers/input/hakios.troika_sensors.c) deixa o hub em reset e lê os chips
direto pelo processador. Assim não entra firmware da Motorola na imagem nem no repositório. A alternativa (carregar o
firmware no CHUB e falar o protocolo dele) fica para o caso de o processador não alcançar esses barramentos.

As amostras saem em `/dev/hakios-sensors`, a mesma interface do driver do Galaxy S9
([hakios.ssp.c](../../core/drivers/input/hakios.ssp.c)). O lado do iOS já existe em
[inject.c](../../core/userland/src/inject.c): rotação, proximidade, luz, giroscópio e bússola como serviços HID.

## Como testar (tudo pela RAM, `fastboot boot`)

| Argumento | O que faz |
|---|---|
| `tsens=1` | só lê: estado do CHUB, modo das USI, pinos, gates, mux e divisor de clock |
| `tsens=2` | liga os quatro barramentos e **lê** a identidade de cada chip, três tentativas por endereço com o erro de cada uma no log; nada é escrito nos chips |
| `tsens=3` | configura os chips encontrados e publica as amostras; uma linha `tsens: accel raw …` a cada 5 s |
| `tsens=4` | os dois chips que o `tsens=2` não achou: identidade do BH1726 nos I2C do CMGP nunca sondados e `WHO_AM_I` do LSM6DSM por bit-bang SPI nos pinos `gph0`, restaurando os pinos; nada escrito nos chips |

Outros: `tsens_ldo=1` (com o `tsens=1` ou o `tsens=4`, lê os registradores de controle dos LDOs do S2MPU09 via
ACPM, sem escrever em registrador do PMIC; a imagem precisa levar `troika_pm=2`, senão o ACPM passivo devolve
`ENXIO` em tudo), `tsens_accel=` e `tsens_mag=` (orientação do chip, três letras com sinal,
padrão `+x+y+z`), `tsens_near=` (limiar de proximidade, padrão 100), `tsens_force=1` (seguir mesmo com o CHUB
fora do reset).

Riscos: o acesso a um barramento protegido pelo firmware pode travar o kernel (o aparelho volta ao Android ao
reiniciar). As escritas são só em registradores voláteis do SoC e dos chips; nada é gravado.

## Provado na bancada, sem aparelho

As conversões moram em `core/drivers/input/hakios.troika_sensors.h`, em C simples, e
`core/tools/troika-sensors-test.sh` as confere nesta máquina sob os sanitizers: 570 conferências, nenhuma falha em
2026-12-31. O que isso fecha:

- A escala 8 da amostra do acelerômetro é a faixa em g, não um multiplicador: `sys/hakios.sensors.h` diz que 32768
  contagens são a escala em g e o `inject.c` multiplica por escala/32768, então 1 g do LSM6DSM a ±8 g (0,244 mg por
  contagem, 4098 contagens) lê 1,0005 g no iOS.
- O fator do giroscópio, 1148, é exato: 70 mdps por contagem a 2000 dps são 70/1000 × 16400 das contagens de
  1/16400 de grau por segundo do lado do iOS, sem transbordar int32 no fundo de escala.
- O fator da bússola, 6510/1000, está a menos de um décimo por cento do exato 100/1024/0,015 em toda a faixa, e
  campo zero lê zero.
- A proximidade tem histerese de um quarto abaixo do limiar para sair de "perto", sem oscilar sobre o limiar. O
  limiar em si continua sem calibração.

## Visto no aparelho (2027-01-01)

Sessão curta, um boot por vez pela RAM, imagens e hashes em [SENSORES-TESTES.md](SENSORES-TESTES.md), log bruto
guardado fora do repositório.

- `tsens=1` (só leitura): o hub está em reset (opção `00000000`, bit 15 limpo; configuração `00000001`, status
  `00010000`), como o desenho espera. Os barramentos `tsens-usi03` e `tsens-usi04` estão em modo USI 0 e as metades
  `tsens-i2c03` e `tsens-i2c04` em modo 4, os oito pinos `gpm12` a `gpm19` com CON 0 e PUD 1 (DAT 1 só em
  `gpm18`/`gpm19`), gates `200000` e Q-channel `3f0002` nos quatro. O `hello` subiu e o aparelho voltou ao fastboot
  pelo teto de 120 s, no slot `b`.
- `tsens=2` (só identidades, nada escrito nos chips): nenhum chip respondeu em barramento nenhum. O resumo foi
  `LSM6DSM: not found`, `MMC5603NJ: not found`, `TMD3702: not found` e `BH1726: not found`, sem nenhuma linha de
  identidade. O kernel não travou, o `hello` subiu e o aparelho voltou ao fastboot no slot `b`. Pelo critério da
  fila, o `tsens=3` não rodou.

Isso derrubou a inferência de que os sensores estavam naqueles quatro barramentos. As hipóteses, separadas
off-line em 2027-01-01 com o device tree da placa e o kernel GPL da Motorola como fonte de fatos: barramentos
errados é a mais sustentada, pelos nomes de pino acima; endereço errado do TMD3702 é sustentado pelo datasheet
da variante VC; alimentação desligada sem o hub segue possível, mas enfraquecida, porque muitos LDOs do
S2MPU09 são always-on na placa e o driver do hub não liga regulador nenhum no Android; função dos pinos está
refutada como causa, porque 2 e 3 são as funções certas de SCL e SDA nesses barramentos; relógio está
enfraquecido, porque o `default-clk` de todos os HSI2C do CMGP é 200 MHz, como o driver assume, e o modo 4 é
I2C. Não sabido: o barramento exato de cada chip, se o LSM6DSM está em SPI para o hub, qual LDO alimenta cada
chip e se o firmware do hub faz alguma etapa de ligação além dos clocks que o AP liga no Android. A próxima
fila está em [SENSORES-TESTES.md](SENSORES-TESTES.md): `tsens=1` com `tsens_ldo=1` só de leitura, depois o
novo `tsens=2` nos barramentos corrigidos, parando na primeira falha.

### Segunda sessão (2027-01-01, barramentos corrigidos)

Imagens copiadas para a máquina do aparelho com SHA-256 idêntico dos dois lados, um boot por vez pela RAM, log
bruto guardado fora do repositório; horários e tamanhos de log em [SENSORES-TESTES.md](SENSORES-TESTES.md).

- `tsens=1 tsens_ldo=1` (só leitura): hub em reset (opção `00000000`), `tsens-usi01` em modo USI 0 com
  `gpm4`/`gpm5` CON 0 DAT 1 PUD 1, `tsens-i2c01` em modo 4 com `gpm6`/`gpm7` CON 0 DAT 1 PUD 1, gates
  `200000`, mux 1, divisor 1 e Q-channel `3f0002` nos quatro barramentos. DAT em 1 nos pinos nomeados sustenta
  pull-up e alimentação de barramento, contra DAT 0 em `gpm12` a `gpm15`. Os controles de LDO1 a LDO44 do
  S2MPU09 voltaram todos com erro 6 via ACPM, então quais LDOs já vêm ligados segue não sabido por esse caminho.
- `tsens=2` (identidades, nada escrito nos chips): o MMC5603NJ respondeu em `tsens-usi01`, endereço `0x30`,
  registrador `0x39 = 0x10`, e o TMD3702 respondeu em `tsens-i2c01`, endereço `0x49`, registrador
  `0x92 = 0x10`, confirmando a variante de endereço `0x49` e os barramentos corrigidos. O LSM6DSM e o BH1726
  não responderam em barramento nenhum, com erro 400 nas tentativas dos barramentos com pull-up e erro 1 em
  `tsens-usi03`, cujos pinos ficaram com DAT 0. O resumo foi `MMC5603NJ: tsens-usi01`,
  `TMD3702: tsens-i2c01`, `LSM6DSM: not found` e `BH1726: not found`.
- `tsens=3` com `hello`: amostras publicadas a cada 5 s com bússola estável (em torno de -3280, -14780, -14200),
  luz estável em torno de 1383 contagens cruas, proximidade entre 87 e 107 com o aparelho parado, fila sem
  perda e erros de barramento parados em 18, 12, 12 e 12, sem crescer. O acelerômetro saiu zerado, porque o
  LSM6DSM não foi encontrado. O `tsens=3` com o iOS não rodou nesta sessão.

Visto no aparelho, portanto: bússola, proximidade e luz do TMD3702 funcionando pelo caminho direto, sem o hub.
Só compila e segue sem prova no aparelho: acelerômetro e giroscópio do LSM6DSM, a luz do BH1726 e a publicação
no iOS como serviços HID. Não sabido: se o LSM6DSM está em SPI para o hub, como os nomes de sono sugerem, onde
está o BH1726 ou se a luz dele é redundante com a do TMD3702 neste aparelho, quais LDOs alimentam os chips, a
orientação dos eixos, o limiar de proximidade, a escala de luz em lux e se o iOS gira a tela e apaga no ouvido.

### Os dois que faltam, separados off-line (2027-01-01, depois da segunda sessão)

**LSM6DSM: a evidência é forte de SPI de 4 fios para o bloco SHUB, e não I2C do CMGP.** Os nomes de sono da
placa são `ACC_SPI_CLK/MOSI/MISO/CS_N` em `gph0-0` a `gph0-3` e `ACCEL_GRY0_INT1/INT2` em `gph1-0/1`, no bloco
de pinos do SHUB (`pinctrl@11080000`), cujo controlador é o `spi@110C0000` (USI do SHUB, modo em
`usi@11013000`), nunca habilitado pelo Linux do AP nesta placa: quem o liga é o firmware do CHUB. O datasheet
do chip fecha o protocolo: SPI até 10 MHz, clock parado em nível alto, dado acionado na descida e capturado na
subida (modo 3), leitura com o byte `0x80 + registrador`, `WHO_AM_I` em `0x0f = 0x6a`; com o CS alto ele
responderia em I2C nos pinos de CLK e MOSI, mas sem pull-up nesses pinos e com o estado de sono em entrada com
pull-down, o CS tende a baixo, o que desabilita o I2C do próprio chip. Não sabido: se o chip está alimentado
com o CHUB em reset, se os pinos `gph0` aceitam ser dirigidos pelo AP nesse estado e se um firmware anterior
deixou o bit de 3 fios gravado. O estágio `tsens=4` separa isso sem escrever no chip: lê o estado dos pinos,
faz três leituras de `WHO_AM_I` por bit-bang SPI lento em modo 3 e restaura os pinos. Sucesso é o segundo byte
`0x6a` repetido; silêncio (`0x00` ou `0xff` sempre) é resultado e aponta alimentação, pinos ou 3 fios, não
prova ausência. Só depois disso faz sentido o controlador USI em `0x110C0000`, cujos registradores de clock do
CMU_SHUB ainda não foram levantados, ou concluir que o caminho é subir o CHUB. Nos ports vizinhos ninguém leu
esse chip direto: no Galaxy A50 a rotação segue manual porque o acelerômetro está atrás do CHUB, e no S9 ele
está atrás do hub Broadcom.

**BH1726: endereço e protocolo estavam certos; resta barramento ou alimentação.** O datasheet do BH1726NUC
fecha endereço `0x29` ou `0x39` pelo pino ADDR, comando `0x80 + registrador` e PART ID em `0x12 = 0x72`,
exatamente o que o driver sondou e o que o log do hub mostrou no Android, então o chip existe nesta unidade e
o silêncio não é protocolo. Ele pede VCC de 2,3 V a 3,6 V, enquanto bússola e TMD3702 são de 1,8 V, então os
dois respondendo não prova o trilho dele ligado. O comentário da placa o põe no clock `CMGP_I2C`, que é o
clock compartilhado de todos os I2C dedicados do CMGP, e os dois nunca sondados são `0x11D50000` (pinos do SAR,
`gpm10/11`) e `0x11D90000` (`gpm18/19`, com DAT 1 na primeira sessão). O `tsens=4` lê a identidade dele nesses
dois, só leitura. Se der NACK nos dois, fecham endereço e barramento e resta alimentação ou, contra o log do
Android, chip não populado; nesse caso a luz do TMD3702 assume no iOS com o motivo registrado, porque ele já
publica luz estável com faixa e canais superiores, e o BH1726 não acrescentaria cor nem lux calibrado pronto.
O desenho original tratava o BH1726 como sensor de luz e o TMD3702 como proximidade, então sair do desenho é
decisão de escopo, não conclusão de que ele não existe.

**Erro 6 dos LDOs: era boot-arg faltando, não o PMIC.** O erro 6 é o `ENXIO` local do driver ACPM, devolvido
antes de qualquer pedido sair do AP, porque a imagem levava só `tsens=1 tsens_ldo=1` e sem `troika_pm=2` o
ACPM nasce passivo no troika. Índice, canal e registradores estavam certos, e o mesmo caminho já leu o S2MPU09
neste aparelho com `troika_pm=2`. A correção é montar o estágio com `troika_pm=2`, sem `troika_pm_write=1`, que
destravaria escrita sem necessidade. O dump também passou a nomear os registradores pelo endereço, porque o L2
tem dois controles e a contagem simples deslocava os rótulos. O estágio fica na fila de carona num boot de
leitura, sem merecer sessão só para ele: para bússola e TMD3702 ele não muda decisão nenhuma, e o valor dele é
separar trilho desligado de chip em outro barramento para os dois que faltam.

### Terceira sessão (2027-01-01, noite): o iOS caiu antes de publicar

A terceira fila rodou com trava das 20:40:11 às 20:41:56 -03 e parou no primeiro estágio pelo critério
documentado. No `tsens=3` com o iOS, boot às 20:40:40 -03 e retorno ao fastboot às 20:40:50 -03, log bruto de
81.373 bytes fora do repositório, o driver leu o hub em reset e as identidades do MMC5603NJ em `tsens-usi01`
`0x30` e do TMD3702 em `tsens-i2c01` `0x49`, e o `/dev/hakios-sensors` existia no ramdisk, mas o `initproc`
caiu em panic com `failed to query hardware target: 22` antes de qualquer linha de primeira amostra, sem System
Check para ler. O `tsens=4` não rodou nesta sessão. Visto: as duas identidades de novo e o panic da imagem
completa. Só compila: o `tsens=4` e a publicação no iOS. Não sabido: a causa do `hardware target`, que é da
receita da imagem completa e não do driver de sensores, além do LSM6DSM, do BH1726 e dos LDOs, que o
`tsens=4` pronto e hasheado ainda vai separar. Detalhe e critério em [SENSORES-TESTES.md](SENSORES-TESTES.md).

## Falta medir no aparelho

1. O caminho do LSM6DSM, acelerômetro e giroscópio, possivelmente em SPI para o hub, e o do BH1726 de luz,
   pelo `tsens=4` já pronto.
2. O `tsens=3` com o iOS: System Check com bússola, luz e proximidade, e acelerômetro e giroscópio esperando
   enquanto o LSM6DSM não responder, depois de a imagem completa sustentar o `initproc`.
3. A orientação da bússola e, quando houver, do acelerômetro (deitar o aparelho e virar em cada eixo).
4. O limiar da proximidade e a escala da luz (hoje são contagens cruas, não lux).
5. Se o iOS gira a tela e apaga no ouvido, o que também decide o portrait sem esticar, que depende do giroscópio.

### Quarta sessão (2027-01-01, noite): LDOs lidos, BH1726 fechado, LSM6DSM mudo e amostras no iOS

A causa do panic da terceira sessão era a identidade placeholder do `make loader-open` sobrescrevendo o
`identity.h` real; remontada com `make loader`, a imagem do iOS apresentou `hardware target: d22ap` e
publicou no iOS as primeiras amostras de bússola (tipo 3), proximidade (tipo 6, com `proximity near`) e
luz (tipo 5), sem panic. O System Check em si ainda pede o olho do mantenedor. Antes dela, o `tsens=4`
rodou primeiro: controles de LDO do S2MPU09 com valores e erro 0 pelo ACPM com `troika_pm=2`, BH1726 com
NACK nos endereços `0x29` e `0x39` em `tsens-i2c02` e `tsens-i2c04`, fechando endereço e barramento e
deixando a luz com o TMD3702, e `WHO_AM_I` do LSM6DSM por bit-bang SPI modo 3 em `gph0` voltando `00 00`
nas três tentativas, MISO mudo sem provar ausência. Visto: LDOs, NACK do BH1726, silêncio do LSM6DSM e
amostras publicadas no iOS. Só compila: acelerômetro e giroscópio. Não sabido: alimentação e pinos do
LSM6DSM, trilho ou população do BH1726, eixos, limiar, escala de luz e rotação. Próximo passo do
LSM6DSM é a variante I2C nos mesmos pinos ou o controlador USI do SHUB; se responder, ligá-lo no
`tsens=3` com gravidade perto de 4098 contagens e giroscópio. Detalhe em
[SENSORES-TESTES.md](SENSORES-TESTES.md).
