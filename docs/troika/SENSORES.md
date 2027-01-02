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
| `tsens=5` | o LSM6DSM depois do MISO mudo do `tsens=4`: se o AP dirige os pinos `gph0` com o hub em reset, se o MISO segue o pull do SoC e a variante I2C nos mesmos pinos com CS alto (`WHO_AM_I`, `CTRL3_C` e `CTRL4_C` crus); só leitura, pinos restaurados |
| `tsens=6` | o LSM6DSM depois do `tsens=5`: nível de cada linha de `gph0` e `gph1` contra pull-up, pull-down e nenhum pull, SPI modos 3 e 0 capturando MISO e MOSI (o SIM de 3 fios responde no MOSI) e I2C com nível de repouso impresso e com SCL/SDA trocados; só leitura, pinos restaurados |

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

### O silêncio do LSM6DSM, hipóteses separadas off-line (2027-01-01, depois da quarta sessão)

O `tsens=4` viu MISO em `00 00` nas três tentativas. Quatro hipóteses foram separadas off-line com o
device tree e o kernel GPL da Motorola como fonte de fatos, sem cópia, e com o datasheet do chip. Nenhuma
está provada; o estágio `tsens=5` existe para separar as três primeiras num boot curto, só leitura.

**Alimentação: nenhum LDO pode ser nomeado.** O device tree da placa não tem nó do LSM6DSM nem
`*-supply` para ele ou para o CHUB, e o driver do hub no kernel do AP não liga regulador de sensor
nenhum, o que sustenta alimentação sempre ligada, pré-configurada ou comandada fora do caminho do AP,
sem provar nenhuma das três. Os LDOs genéricos capazes de 1,8 V e marcados always-on (LDO3, LDO7,
LDO13, LDO14 e LDO39) são candidatos só por eliminação, e o S2MPU09 tem ainda LDO15 a LDO32 com
registradores definidos mas ausentes do device tree, então o trilho pode estar num LDO que o AP nem
expõe. Os valores lidos no `tsens=4` (`LDO_CTRL1 = 15`, `LDO_CTRL2 = 01`, `EXT_EN = 00`, erro 0) provam
o caminho ACPM, não tensão em pino nenhum: a semântica bit a bit desses três registradores não está nas
fontes públicas consultadas, e `EXT_EN = 00` não prova LDO desligado. O chip aceita `Vdd` de 1,71 V a
3,6 V e `Vdd_IO` de 1,62 V a 3,6 V, então um trilho só de 1,8 V serve aos dois, e bússola e TMD3702
respondendo provam que existe trilho de sensor de 1,8 V ativo, sem provar que o LSM6DSM esteja nele.
Não sabido: qual LDO alimenta `Vdd` e `Vdd_IO`, se compartilham trilho e se algum enable externo
participa. Nenhuma escrita em regulador entra na fila sem essa identificação.

**Pinos `gph0`: dirigíveis pelo AP é provável, não provado.** O bloco de pinos do SHUB
(`pinctrl@11080000`) é nó do Linux do AP e o PMUCAL separa liberar a configuração do bloco de liberar a
CPU do CHUB, então com só a CPU em reset e o domínio alimentado o AP deve dirigir os pinos. Se o reset
for o do bloco inteiro, com power e bus desligados, não dirige. O `tsens=5` prova isso direto: dirige
CLK, MOSI e CS_N em dois padrões e lê o DAT de volta, e testa o MISO contra pull-up, pull-down e nenhum
pull do SoC. DAT seguindo o padrão prova pinos do AP; MISO seguindo o pull prova que nada do lado do
chip o dirige naquele estado, o que aponta alimentação ou chip em I2C/3 fios; MISO segurando nível
próprio contra o pull prova o chip dirigindo.

**Variante I2C nos mesmos pinos: fechada no datasheet, implementada no `tsens=5`.** Com CS alto o chip
seleciona I2C: SCL no pino de CLK (`gph0-0`), SDA no de MOSI (`gph0-1`) e o bit de endereço no pino
SDO/SA0, que é o MISO (`gph0-2`), então os endereços são `0x6a` com SA0 baixo e `0x6b` com SA0 alto, e
os dois são sondados com o nível do SA0 lido antes. SCL e SDA são open-drain por mão: puxados para
baixo como saída e liberados como entrada com pull-up do SoC, devagar, com espera de clock stretching;
o datasheet pede pull-up externo de referência 10 kΩ para `Vdd_IO`, e se o pull interno do SoC basta é
parte do que o boot prova ou refuta. A leitura é só identidade: `WHO_AM_I` (`0x0f`, quer `0x6a`) e, se
algo der ACK, `CTRL3_C` (`0x12`) e `CTRL4_C` (`0x13`) crus. ACK com `0x6a` prova chip alimentado e
pinos certos, e o caminho fecha por I2C mesmo sem SPI. NACK nos dois endereços com pinos dirigíveis
aponta alimentação, `I2C_disable` gravado ou mapeamento errado, sem provar ausência.

**Bit de 3 fios: lê-se, não se escreve ainda.** O SIM é o bit 3 do `CTRL3_C`, padrão 0 para 4 fios; com
SIM ativo o dado de leitura sai pelo MOSI e o MISO fica mudo, o que é consistente com o `00 00` sem ser
prova. O `I2C_disable` é o bit 2 do `CTRL4_C` e, se estiver ativo, o I2C não limpa o próprio bit. O
`tsens=5` lê os dois registradores crus sem escrever; limpar SIM só entra depois, com
leitura-modificação-escrita preservando os demais bits e leitura de volta, se a leitura mostrar o bit.

**Controlador USI do SHUB: levantado, desenhado e bloqueado.** O bloco em `0x110C0000` é o USI_SHUB00
em modo SPI, núcleo Samsung da família `s3c64xx`, janela `0x100`, FIFO de 64 bytes; a palavra de modo
em `0x11013000` vale `0x2` para SPI, CLK/MOSI/MISO usam função 2 em `gph0-0` a `gph0-2` e o CS em
`gph0-3` pode ser nSS do controlador (função 2) ou GPIO (função 1), sem o device tree decidir. Os
clocks foram levantados das fontes do fabricante: cadeia CMU_APM para o bus SHUB, mux de usuário e
divisor do USI00 no CMU_SHUB (`0x11000000`), gates folha e QCH com endereços e campos nomeados, e SCK
igual a um quarto do IPCLK no caminho `clk_from_cmu`. O que não fecha para implementar no escuro: se o
domínio SHUB já vem alimentado e liberado neste estado de boot, a semântica prática de QCH/HWACG em
bare-metal, se `USI_OPTION` precisa dos bits de HWACG e a escolha do CS. Esse estágio só entra depois
que o `tsens=5` disser se pinos e chip respondem; se o chip responder por I2C, o USI nem é necessário
para fechar sensores. Se responder, a ligação no `tsens=3` já está desenhada sem estar ligada: o
transporte I2C do `tsens=5` é reutilizável, com gravidade perto de 4098 contagens em módulo e
giroscópio publicando, para a sessão seguinte provar no `hello` e no iOS.

### O `tsens=5` no aparelho (2027-01-01, noite)

O boot curto do `tsens=5` separou parte das hipóteses acima. Visto no aparelho: com a CPU do CHUB em
reset (opção `00000000`, bit 15 limpo), o AP dirige CLK, MOSI e CS_N em `gph0`, porque DAT dirigido 9 leu
de volta 9 e DAT dirigido 2 leu de volta 2; a hipótese de bloco SHUB não liberado para os pinos está
refutada neste estado de boot. O MISO/SA0, com CS alto, leu 0 com pull-up, pull-down e nenhum pull: não
seguiu o pull, então algo do lado do chip segura a linha em nível baixo, compatível com o chip dirigindo
baixo e também com chip sem alimentação segurando a linha, sem provar alimentação sozinho. A variante
I2C deu NACK nos dois endereços, `0x6a` e `0x6b` com ACKs `0 0 0` e valor `00`, sem `WHO_AM_I` e sem
`CTRL3_C` ou `CTRL4_C` legíveis. Com os pinos provados, sobram alimentação, `I2C_disable` gravado e
mapeamento errado como hipóteses, sem provar ausência do chip; o bit de 3 fios segue não sabido, porque
ele só se lê se algo der ACK. Função, pull e DAT foram restaurados ao final.

O próximo passo não é repetir boot atrás de resultado melhor: é separar alimentação de `I2C_disable` e
de mapeamento off-line, com o controlador USI do SHUB em `0x110C0000` e subir o CHUB como caminhos
desenhados que exigem decisão registrada antes de qualquer escrita em registrador, regulador ou gate.
Só compila: acelerômetro e giroscópio, que dependem do LSM6DSM responder, e a ligação dele no `tsens=3`
pelo transporte que responder, com gravidade perto de 4098 contagens e giroscópio publicando. Não sabido
segue qual LDO alimenta o chip e se o MISO baixo é direção do chip ou linha segurada sem alimentação.

### Alimentação, `I2C_disable` e mapeamento, separados off-line (2027-01-01, depois do `tsens=5`)

O `tsens=5` provou os pinos e deixou três hipóteses. A separação abaixo usa o datasheet do LSM6DSM
(DocID028165), o device tree da placa e o kernel GPL da Motorola só como fonte de fatos, sem cópia.
Nenhuma hipótese está provada; o estágio `tsens=6`, só leitura, existe para separar as três num boot
curto, e nenhuma escrita em registrador, regulador ou gate entra sem decisão registrada do mantenedor.

**`I2C_disable` sozinho não explica os dois silêncios.** O bit 2 do `CTRL4_C` (`0x13`) tem padrão 0,
com os dois barramentos habilitados, e gravado desabilita só o I2C: o SPI continua respondendo, porque
é o caminho por onde o bit se grava e se limpa. Quem o gravaria é um firmware que fala SPI com o chip
e quer o I2C fora do caminho, plausível no firmware do hub, e ele só persiste enquanto o chip segue
alimentado, porque registrador volátil volta ao padrão sem alimentação. Como o SPI também voltou
`00 00`, `I2C_disable` gravado explica no máximo o NACK do I2C, nunca o MISO mudo. O que explica os
dois silêncios com um fato só é alimentação ausente ou insuficiente, mapeamento errado, ou a
combinação SIM gravado com `I2C_disable` gravado: o SIM, bit 3 do `CTRL3_C` (`0x12`), padrão 0 para
4 fios, faz a leitura SPI responder pelo pino MOSI e deixa o MISO sem dado, que é o que o `tsens=4`
viu sem olhar o MOSI. A combinação não explica sozinha o MISO preso em 0 contra pull-up, porque o
SIM gravado habilita pull-up interno de 30 kΩ a 50 kΩ no pino SDO/SA0 e o `I2C_disable` gravado só
desabilita o pull-up interno do CS: o 0 forte pede ainda SA0 amarrado ao terra, linha segurada sem
alimentação, saída dirigindo baixo ou mapeamento errado. O `tsens=6` captura MISO e MOSI ao mesmo tempo, nos modos 3 e 0, com
o MOSI liberado com pull-up no segundo byte: `0x6a` no MOSI prova SIM gravado e chip alimentado, e
fecha o caminho por SPI de 3 fios sem escrita nenhuma.

**Alimentação: o MISO baixo não prova nem refuta, mas o estado como encontrado aponta trilho vivo.**
Com CS alto o pino SDO/SA0 é entrada de endereço no I2C e saída em alta impedância no SPI, então um
chip alimentado não deveria dirigir essa linha baixo contra o pull-up do SoC; segurar 0 contra
pull-up, pull-down e nenhum pull é mais compatível com pull-down externo da placa, com SA0 amarrado
ao terra para o endereço `0x6a`, ou com chip sem alimentação segurando a linha pelo caminho de
proteção para um trilho morto, do que com o chip dirigindo. Contra a falta total de alimentação, o
estado como encontrado do `tsens=5` tem linhas altas contra pull-down do SoC: `gph0` DAT 2, o MOSI
alto, e `gph1` DAT 5, o INT1 alto, os dois com PUD de pull-down nos pinos. Linha de entrada do chip
alta contra pull-down pede pull-up externo para um trilho vivo, e INT1 é saída push-pull do chip se
ele estiver alimentado, embora o padrão do chip seja INT forçado ao terra em repouso, então INT1
alto pede configuração deixada pelo firmware, pull-up externo ou mapeamento diferente do assumido. Isso sustenta `Vdd_IO` ou o trilho dos pull-ups vivo, sem provar `Vdd`: o
datasheet pede `Vdd` de 1,71 V a 3,6 V e `Vdd_IO` de 1,62 V até `Vdd + 0,1 V`, então os dois trilhos
são separados e um pode estar vivo sem o outro. Segue sem LDO nomeável, como já registrado, e os
valores de LDO lidos provam o ACPM, não tensão em pino. A leitura que separa é a matriz de linhas do
`tsens=6`: cada linha de `gph0` e `gph1` como entrada contra pull-up, pull-down e nenhum pull.
Linha que segue o pull não é dirigida do lado do chip; INT1 e INT2 segurando nível contra os pulls
provam saída do chip alimentada; todas as linhas presas em 0 contra pull-up apontam trilho morto
segurando as linhas; MOSI e INT1 altos contra pull-down e o resto seguindo o pull apontam pull-ups
externos vivos com o chip sem responder, o que empurra a causa para `Vdd`, SIM com `I2C_disable` ou
mapeamento.

**Mapeamento: confirmado nas fontes públicas da placa, sem evidência de troca.** Os nomes
`ACC_SPI_CLK/MOSI/MISO/CS_N` em `gph0-0` a `gph0-3` e `ACCEL_GRY0_INT1/INT2` em `gph1-0/1` vêm do
arquivo comum da família da placa, que esta placa inclui, e o controlador USI do SHUB em função 2
nos mesmos pinos é consistente com essa ordem. DAT dirigível prova os pinos do SoC, não a rede até
o chip, então uma troca CLK e MOSI ainda explicaria os dois silêncios com um fato só, mas ela não
tem evidência a favor e fica atrás de alimentação e de SIM com `I2C_disable`. O `tsens=6` testa
essa permutação sem escrita mesmo assim, porque é barata: I2C com SCL e SDA trocados, nível de
repouso das linhas impresso antes do start, porque barramento que nunca sobe dá NACK por motivo
que não é o chip, e os dois endereços sondados de novo. ACK com `WHO_AM_I = 0x6a` na variante
trocada provaria mapeamento trocado contra as fontes e chip alimentado. Permutações que envolvem
CS ou MISO não entram neste estágio: dirigir um pino que pode ser saída do chip arrisca contenção,
e a matriz de linhas diz antes quais linhas são dirigidas do lado do chip.

**Caminhos seguintes, comparados, nenhum executado.** O estágio somente leitura `tsens=6` é o
menor custo e risco, um boot curto sem escrita, e separa SIM, troca SCL/SDA, linha presa e saída
INT alimentada; falha dele, com todas as linhas seguindo o pull e nenhum `0x6a` em linha nenhuma,
aponta alimentação do núcleo ou mapeamento além da troca testada, sem provar ausência. O controlador
USI do SHUB em `0x110C0000` segue levantado e bloqueado: falta fechar domínio alimentado e liberado
neste boot, semântica de QCH e HWACG em bare-metal e a escolha do CS entre nSS do controlador e
GPIO, e sucesso dele provaria a cadeia inteira do AP ao chip, mas ele não separa SIM nem alimentação
melhor que o bit-bang, porque usa os mesmos pinos e o mesmo protocolo. Subir o CHUB com o firmware
do vendor exige memória reservada com base e tamanho do fabricante, carga do binário sem copiar
proprietário para o repositório, mailbox e protocolo do nanohub levantados do driver GPL como fatos,
e ordem de domínio, clocks, isolamento e reset fechada antes; sucesso provaria a cadeia do jeito do
fabricante e entregaria os sensores do hub, mas falha dele separa quase nada e o custo é um
subsistema inteiro com binário fechado. Escrita em regulador ou registrador segue fechada: sem LDO
nomeável, sem nome, faixa, ordem e modo de fonte do fabricante e sem decisão registrada do
mantenedor, ela não entra. A recomendação é rodar o `tsens=6` na vez do aparelho e decidir o passo
seguinte pelo resultado dele: `0x6a` em qualquer linha fecha o transporte e liga o chip no
`tsens=3`; linhas presas ou seguindo o pull sem resposta empurram para alimentação e para o desenho
do USI ou do CHUB, com a decisão registrada antes de qualquer escrita.

### O `tsens=6` no aparelho (2027-01-01, noite)

Sessão autorizada pelo mantenedor, um boot só pela RAM com a imagem registrada em
[SENSORES-TESTES.md](SENSORES-TESTES.md), tamanho e SHA-256 conferidos antes do boot, trava adquirida
às 21:22:09 -03, boot às 21:22:09 -03, retorno ao fastboot no slot `b` conferido às 21:23:47 -03 e
trava liberada às 21:23:50 -03 com a ausência conferida. Nenhuma partição foi escrita, nenhum passo
dependeu do mantenedor e o log bruto, de 61.195 bytes, ficou fora do repositório. O `hello` subiu e o
panic do `initproc` ao sair é o caminho de retorno do loader, depois do estágio fechar. O hub leu os
mesmos valores das sessões anteriores, configuração `00000001`, status `00010000` e opção
`00000000`, e o estado como encontrado repetiu o do `tsens=5`: `gph0` CON `00000000`, DAT 2 e PUD
`00001111`, `gph1` CON `00000000`, DAT 5 e PUD `00000111`.

**Matriz de linhas: trilho de pull-ups vivo, nem tudo segue o pull.** Com pull-up, `gph0` leu DAT 3 e
`gph1` DAT 7; com pull-down, `gph0` DAT 2 e `gph1` DAT 5; sem pull, `gph0` DAT 3 e `gph1` DAT 7. Na
ordem CLK, MOSI, MISO e CS_N, o CLK segue o pull e o INT2 também, então nada do lado do chip dirige
essas duas linhas neste estado. MOSI, INT1 e o terceiro pino de `gph1` seguram 1 contra o pull-down,
o que pede pull-up externo para um trilho vivo ou saída alimentada, e MISO e CS_N seguram 0 contra o
pull-up. Não é o quadro de todas as linhas presas em 0 contra pull-up, então trilho morto segurando
tudo está refutado e `Vdd_IO` ou o trilho dos pull-ups vivo segue sustentado, sem provar `Vdd`. O
CS_N preso em 0 como entrada pede pull-down externo da placa ou linha segurada do lado do chip; ele
não impediu os testes, porque o AP já provou dirigir esse pino alto no `tsens=5`.

**SPI: nenhum `0x6a` em linha nenhuma.** Nos modos 3 e 0, o `WHO_AM_I` voltou MISO `00` e MOSI `ff`.
O `ff` é alta impedância sob o pull-up, então o chip não dirigiu o MOSI: SIM de 3 fios gravado com o
chip alimentado está refutado como explicação, porque nesse caso a resposta viria pelo MOSI. A
combinação SIM com `I2C_disable` só continua de pé junto com núcleo sem alimentação ou mapeamento
errado, e sozinha não explica mais os silêncios. O MISO segue preso em 0.

**I2C: repouso alto e NACK nas duas orientações.** No repouso liberado, SCL e SDA leram 1 e o SA0 leu
0, tanto na orientação normal quanto na trocada, então o barramento sobe e não é linha presa que dá
o NACK. Os endereços `0x6a` e `0x6b` deram ACKs `0 0 0` e valor `00` nas duas orientações, sem
`WHO_AM_I = 0x6a`: a troca SCL e SDA está testada e não fecha o mapeamento. Função, pull e DAT de
`gph0` e `gph1` foram restaurados ao final, com leitura de volta CON `00000000` e PUD `00001111` e
`00000111`. Nada foi escrito no chip, em regulador, em gate ou em pinmux além de função e pull.

Visto no aparelho nesta sessão: matriz de linhas com MOSI, INT1 e o terceiro pino de `gph1` segurando
1, MISO e CS_N segurando 0, CLK e INT2 seguindo o pull, SPI sem resposta no MISO nem no MOSI nos
modos 3 e 0, e I2C em NACK nos dois endereços e nas duas orientações com repouso alto, somando ao
que já estava visto de bússola, proximidade e luz publicando no `hello` e no iOS e BH1726 em NACK. Só
compila: acelerômetro e giroscópio, que dependem do LSM6DSM responder, a ligação dele no `tsens=3`
pelo transporte que responder e o controlador USI do SHUB desenhado e bloqueado. Não sabido: se falta
`Vdd` do núcleo com `Vdd_IO` vivo, se o mapeamento difere além da troca testada, se o chip está
presente e íntegro, qual LDO alimenta cada trilho, eixos, limiar de proximidade, escala de luz em
lux e se a tela gira e apaga no ouvido.

O que sobra é alimentação do núcleo, mapeamento além da troca SCL e SDA ou chip sem responder por
motivo ainda não separado, sem provar ausência. O passo seguinte é decisão do mantenedor entre
desenhar o controlador USI do SHUB até fechar domínio, clocks, QCH, HWACG e CS, ou desenhar a
subida do CHUB com memória reservada, carga e mailbox, sempre com a decisão registrada antes de
qualquer escrita em registrador, regulador ou gate. Seguem faltando o olho do mantenedor no System
Check com a imagem `tsens3-ios2` e, só com o giroscópio respondendo, a sessão de eixos, limiar, luz e
rotação que decide o portrait sem esticar. A impressão digital segue fora, com a etapa 1b somente
leitura ainda por fazer.
