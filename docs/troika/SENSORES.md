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

### Subida do CHUB em estágios, desenho (2027-01-01, noite)

Depois do `tsens=6`, o mantenedor decidiu desenhar a subida do CHUB em estágios, começando só de
leitura, em vez de desenhar o controlador USI do SHUB, que usa os mesmos pinos e o mesmo protocolo
do bit-bang que já não respondeu e não separa alimentação. Esta seção é desenho: nenhum código de
subida foi escrito, nenhuma escrita em registrador, regulador ou gate foi implementada e nenhum boot
novo foi feito. O inventário abaixo vem do kernel GPL da Motorola e da Samsung lido só como fonte de
fatos, sem cópia de código, de listagens públicas do vendor e da documentação do AOSP, com a fonte
nomeada em cada item; nenhum arquivo proprietário entra no repositório.

**Inventário: o que fecha.** O hub é o bloco `contexthub_0` (`compatible = "samsung,exynos-nanohub"`)
do device tree do SoC, com seis regiões MMIO nomeadas: mailbox em `0x11980000` (janela `0x200`), SRAM
do hub em `0x11200000` com 256 KiB, dump de registradores em `0x111f0000`, reset em `0x11863d20`,
janela BAAW em `0x11100000` e QCH do CMU em `0x11003010`, além de `reset-mode = "block"` e da janela
BAAW que dá ao hub acesso ao bloco APM/CMGP (`arch/arm64/boot/dts/exynos/exynos9610.dtsi`, nó
`contexthub_0`, no kernel `LineageOS/android_kernel_motorola_exynos9610`). A SRAM de execução não é
DRAM reservada: a única DRAM reservada do hub é a de dump, `chub_rmem` em `0xFD000000` com 320 KiB,
reservada pelo device tree compilado e consumida pelo kernel só para despejar a SRAM quando o
firmware cai (`exynos9610-rmem.dtsi`, nó `chub_rmem`; `drivers/staging/nanohub/chub_dbg.c`). Não há
mailbox nem RAM compartilhada em DRAM: o mailbox é o bloco MMIO e a área compartilhada fica dentro da
própria SRAM, em offsets que o driver deriva de uma estrutura de bootargs em SRAM+256, dentro da
imagem do bootloader do hub (`drivers/staging/nanohub/chub_ipc.c` e `chub_ipc.h`).

O firmware são dois binários em `/vendor/firmware/`, carregados pelo AP via `request_firmware` e
copiados crus para a SRAM, sem parse de cabeçalho e sem checagem de assinatura ou hash no lado do AP
(`drivers/staging/nanohub/chub.c`, função de download de imagem). Primeiro vai `bl.unchecked.bin`, o
bootloader do hub, com 1016 bytes na listagem pública do vendor, para a base da SRAM. Depois vai a
imagem do OS para SRAM mais o offset de código do bootargs. Correção ao que esta página dizia no
início: na placa troika o nome inicial declarado é `os.checked_0.bin`, pelo `os-type` do arquivo
comum da robusta2 que a placa inclui, e não `os.checked_2.bin`; as variantes `_0` a `_8` existem
todas no vendor, com tamanhos públicos entre 113340 e 151308 bytes conforme a variante, e a troca
para outra só acontece no caminho multi-OS, em que o próprio firmware pede o número da imagem por um
registrador compartilhado do mailbox e o AP baixa essa variante por cima e repete a prova de vida.
Quem confere o OS, se confere, é o bootloader do hub: o significado de “checked” não está documentado
em fonte pública encontrada, e isso é inferência a partir do nome, não fato.

A ordem de subida do driver também fecha como fato. No probe ele não liga o hub: lê `os-type`,
`reset-mode` e `os-select`, registra as duas IRQs, mapeia as seis regiões, habilita a DLL do APM e
chaveia o mux do barramento do SHUB para ela, faz prepare e enable dos clocks listados no nó, que na
robusta2 são o barramento do SHUB e os barramentos dos sensores magnético, de proximidade e de luz
ambiente, configura a janela BAAW com habilitação de leitura e escrita e registra o mailbox como do
AP. Não há nó de domínio de energia para o contexthub e a inicialização do PMUCAL do SHUB é vazia,
então o driver pressupõe o bloco já alimentado e configurado por quem veio antes. Na primeira
subida, a ordem é zerar os 256 KiB de SRAM, baixar o bootloader, montar o mapa de IPC do bootargs,
baixar o OS e só então o power-on de hardware: escrever modo de boot e taxa de clock no bootargs,
ligar o dump de registradores, ajustar o QCH do CM4 em `0x11003018`, liberar o reset da CPU com o
bit 15 (`0x8000`) no registrador de opção em `0x11863d28`, que é o mesmo bit que as sessões `tsens`
leram limpo, esperar o bit 0 da configuração em `0x11863d20` subir com tentativas de 1000 ms,
reajustar o QCH e provar vida repetindo o evento de alive do mailbox a cada 100 ms. O caminho de
reset é mais completo que o da primeira subida e é ponto de atenção do desenho: no modo `block`, o
desligamento chama as sequências PMUCAL de assert e de configuração de liberação, com endereços e
ordem nomeados em `pmucal_shub_exynos9610.h`, e faz uma chamada SMC para ajustar o TZPC do SHUB,
reconfigurando o BAAW em seguida. O mailbox tem dezesseis eventos, com canais de dados nos três
primeiros, controle em seguida, log no evento quatorze e alive no quinze, quatro registradores
compartilhados com usos sobrepostos por fase, e as IRQs do AP são SPI 39 para o mailbox e SPI 111
para o watchdog do hub, declaradas no nó do contexthub.

**Inventário: o que não fecha.** Os offsets e tamanhos internos da SRAM vivem no binário do
bootloader do hub e não no kernel, então onde começa o OS, o IPC e a área compartilhada só se lê do
bootargs dentro do `bl.unchecked.bin` do próprio aparelho. Quem deixa o domínio do SHUB alimentado,
com isolamento aberto e TZPC ajustado antes da primeira subida não está em fonte pública: o driver só
faz isso no caminho de reset, e nenhuma fonte consultada mostra o bootloader do AP fazendo essa
parte, o que importa porque o nosso boot não é o Android e o estado herdado pode ser outro. A taxa
final do clock de barramento do SHUB em hertz vem da árvore de clocks do CAL e o driver só a lê e
repassa ao firmware. O protocolo de mensagens acima do mailbox não fechou para este hub: o modelo do
AOSP contexthub, com eventos de sensor, configuração por evento e pacotes host-hub, é referência, e
a presença de biblioteca de conexão de hub e de HAL de sensores HIDL 1.0 com serviço Motorola de
calibração no vendor da família sugere reaproveitamento dessa pilha, mas isso é inferência rotulada,
não prova de que o firmware deste aparelho fala o protocolo do AOSP sem alteração. Também não
fecharam a lista nominal de sensores que o Android expõe neste aparelho, com handles, wakeup,
faixas e FIFOs, os sensores virtuais realmente expostos, separados dos tipos que o AOSP conhece e
das funções que o LSM6DSM tem no chip, onde a calibração mora de forma persistente entre hub, HAL,
serviço Motorola e persist, a matriz de eixos e sinais entre chips, hub e Android, e o consumo
numérico do hub ligado ou do acordar do AP. Especificações públicas chamam o SoC do XT2013-1 de
Exynos 9609 enquanto kernel e vendor da família usam `exynos9610`; a divergência fica registrada sem
resolução por chute, porque o desenho usa os endereços do device tree, não o nome comercial.

**Estágios desenhados, nenhum executado.** Cada estágio só avança com o anterior fechado, e escrita
em registrador, regulador ou gate só entra com decisão registrada do mantenedor sobre o estágio
desenhado, sem presumir autorização futura.

0. **Inventário no vendor do próprio aparelho, somente leitura.** Objetivo: fechar o que a fonte
   pública não fecha sem tocar no hub. Lê nomes e tamanhos de `/vendor/firmware/` para confirmar
   `bl.unchecked.bin` e as nove variantes `os.checked_N.bin` nesta unidade, a lista de sensores do
   Android com handles e wakeup, e o bootargs dentro do bootloader do hub para os offsets da SRAM,
   sem copiar binário proprietário para o repositório, só nomes, tamanhos, hashes e números.
   Prova: firmware presente e mapa da SRAM fechado. Sucesso é os dois binários existirem com
   tamanhos compatíveis com a listagem pública e o mapa derivável. Falha é binário ausente ou mapa
   ilegível, e aí a frente para e volta à decisão entre USI e registrar acelerômetro e giroscópio
   sem dados como escopo. Não depende de gesto do mantenedor, mas depende de acesso ao vendor, que é
   decisão dele. Nenhuma escrita.
1. **Leitura de estado do hub num boot curto pela RAM, sem liberar a CPU.** Objetivo: confirmar o
   estado herdado no nosso boot, que pode diferir do Android. Lê os registradores de configuração,
   status e opção do reset, que as sessões `tsens` já leram com o bit 15 limpo, e, se a leitura for
   segura com o domínio como encontrado, versão e status do mailbox e os primeiros bytes da SRAM,
   sem gerar evento de mailbox e sem escrever nada. Prova: domínio alimentado ou não, CPU em reset
   e mailbox legível. Sucesso é valores coerentes com o mapa e bit 15 limpo. Falha é leitura
   travando, valores impossíveis ou bit 15 já liberado sem explicação, e a fila para ali. Reversão
   é o retorno ao fastboot do boot pela RAM. Não depende do mantenedor. Nenhuma escrita; se alguma
   leitura exigir ligar clock ou gate antes, ela sai deste estágio e vira escrita a decidir.
2. **Carga do firmware na SRAM sem liberar a CPU.** Objetivo: provar a cópia sem executar. Com os
   binários lidos do vendor do próprio aparelho, tamanho e SHA-256 conferidos antes, zera a SRAM,
   copia o bootloader para a base e o OS para o offset do bootargs, lê de volta e confere hash do
   que foi escrito, e para antes do registrador de opção. Prova: SRAM escrevível pelo AP neste
   estado e mapa de offsets certo. Sucesso é leitura de volta idêntica. Falha é SRAM não escrevível,
   leitura divergente ou tamanho que não cabe na região do mapa, e a fila para sem liberar CPU.
   Reversão é reiniciar: nada foi executado e o hub segue em reset. Não depende do mantenedor durante
   o boot, mas é escrita em SRAM do hub e exige decisão registrada dele sobre este estágio. Nenhum
   binário proprietário entra no repositório nem na imagem publicada; a carga é do vendor do próprio
   aparelho para a SRAM dele.
3. **Liberação da CPU com a ordem fechada.** Objetivo: o hub vivo. Antes, o caminho direto para:
   bússola, proximidade e luz deixam de ser lidos pelo AP, porque dono único por chip é a regra e o
   firmware assume os barramentos que configura. Depois, a ordem do driver como fato: modo de boot
   e taxa de clock no bootargs, dump de registradores ligado, QCH ajustado, bit 15 do registrador
   de opção, espera do bit 0 da configuração com timeout, QCH reajustado e prova de vida pelo
   evento de alive com timeout. Se o firmware pedir outra variante no caminho multi-OS, baixar a
   variante pedida é parte deste estágio e precisa estar na decisão. Prova: CPU fora do reset e
   alive respondendo. Sucesso é alive dentro das tentativas. Falha é timeout de configuração ou de
   alive, watchdog do hub disparando ou panic, e a parada é não repetir liberação atrás de
   resultado melhor: registra, volta ao fastboot e o caminho direto só volta depois de desligamento
   ordenado do hub provado ou de reinício que o devolva ao reset. É escrita em registrador e gate e
   exige decisão registrada do mantenedor sobre a ordem inteira, incluindo parar o caminho direto.
4. **Mailbox e primeira mensagem somente leitura.** Objetivo: falar sem ligar sensor nenhum. Com o
   hub vivo, ler versão, estado e, se o protocolo fechar no estágio 0, a lista de sensores que o
   firmware anuncia, sem comando de ligar, sem calibração e sem escrita em chip. Prova: protocolo
   entendido e lista real deste firmware. Sucesso é lista coerente com os chips nomeados pelo log
   do Android. Falha é mensagem sem resposta, formato divergente do modelo ou lista vazia, e aí o
   desenho volta ao inventário em vez de chutar comando. Reversão é desligar o hub pelo caminho
   provado ou reiniciar. Não depende do mantenedor durante o boot. Escreve só em mailbox, o que
   também entra na decisão registrada do estágio.
5. **Leitura dos sensores do hub, um por vez.** Objetivo: o LSM6DSM respondendo pelo hub. Ligar
   primeiro acelerômetro e giroscópio, com taxa baixa e latência zero, e ler amostras com
   timestamp; depois bússola, proximidade e luz pelo hub, comparando com os valores que o caminho
   direto já provou. Prova: gravidade perto de 1 g em módulo, giroscópio parado perto de zero e
   os três sensores já conhecidos coerentes. Sucesso é amostra estável dos cinco. Falha é sensor
   que não liga, amostra zerada ou divergente sem explicação, e para naquele sensor sem desligar
   os que já provaram. Reversão é desligar os sensores ligados e o hub pelo caminho provado.
   Orientação de eixos não se prova aqui: depende do mantenedor deitar e virar o aparelho.
6. **Publicação no `hello` e no iOS.** Objetivo: traduzir o hub para a interface que já existe.
   Expandir lotes em registros individuais de `/dev/hakios-sensors` preservando timestamp de
   referência e deltas, converter unidades para o contrato que o `inject.c` já espera, aplicar a
   matriz de eixos medida com o mantenedor e manter contagem de referências no AP para ligar e
   desligar, sem presumir arbitragem no firmware. Prova: primeiras amostras no iOS dos cinco
   sensores e System Check com acelerômetro e giroscópio com dados, lido pelo olho do mantenedor.
   Sucesso é os cinco publicando sem quebrar bússola, proximidade e luz. Falha é regressão nos três
   já provados, e a reversão é voltar ao caminho direto para eles mantendo o hub só para o
   LSM6DSM, se a coexistência parcial for provada, ou desligar o hub inteiro se não for.

**Comparação honesta.** O caminho direto atual já provou bússola, proximidade e luz no `hello` e no
iOS, sem firmware fechado, com cada leitura auditável e sem dono disputando barramento; o que ele
não alcançou é o LSM6DSM, e o BH1726 ficou em NACK com a luz assumida pelo TMD3702. O CHUB entrega,
se subir, o caminho do fabricante inteiro: o firmware configura pinos e trilhos do jeito original,
pode expor sensores virtuais e funções always-on como pedômetro, detecção de passo e significant
motion, que o chip tem e o AOSP conhece, mas que neste firmware seguem não provados, e pode
batchar amostras acordando o AP menos, o que é direção qualitativa sustentada pela documentação,
sem número de consumo fechado para esta plataforma. O preço é um subsistema com binário fechado que
não se audita por dentro, calibração cuja morada não fechou, e o risco de quebrar o que já funciona:
subir o hub pode disputar os mesmos chips e barramentos, mudar endereçamento e interromper as
leituras diretas, por isso a regra de dono único por chip e a parada do caminho direto antes da
liberação. Sono e coexistência longa com o hub ligado são não sabidos. O USI não escolhido segue
desenhado e bloqueado: ele provaria a cadeia do AP ao chip pelos mesmos pinos, sem separar
alimentação, e continua sendo o ponto de saída se o inventário mostrar peça que não fecha, junto
com registrar acelerômetro e giroscópio sem dados como decisão de escopo, sem afirmar ausência do
chip. A primeira decisão executável que fica para o mantenedor é liberar o estágio 0, o inventário
somente leitura no vendor do próprio aparelho; nenhum estágio de escrita está autorizado por este
desenho. Seguem o olho do mantenedor no System Check com a imagem `tsens3-ios2` e, só com o
giroscópio respondendo, a sessão de eixos, limiar de proximidade, escala de luz e rotação da tela
que decide o portrait sem esticar. A impressão digital segue fora, com a etapa 1b somente leitura
ainda por fazer e sem misturar com o CHUB de sensores.

### Sequência somente leitura executada (2027-01-01, noite)

O mantenedor autorizou a sequência só de leitura: estágio 0 do CHUB e etapa 1b da digital na mesma
passada pelo vendor, implementação e montagem da imagem do estágio 1 e boot curto dela pela RAM,
parando na primeira divergência. Nenhuma partição foi escrita, nenhum binário proprietário foi
copiado para o repositório e nenhum estágio de escrita foi executado.

**Estágio 0, visto no aparelho.** Pelo TWRP temporário bootado só pela RAM, com `vendor_a` e
`vendor_b` montados somente leitura, os dois slots trazem o mesmo firmware: `bl.unchecked.bin` com
1016 bytes e SHA-256 `14b1f13afe621d87cf3e8b9cc94a0429c94dc17268f539b305e2bff276840483`, e as nove
variantes `os.checked_0.bin` a `os.checked_8.bin` com 113340, 144476, 151308, 136828, 143660,
142412, 149244, 134740 e 141572 bytes, na faixa pública registrada, hashes lidos e conferidos no
relatório da sessão. O bootargs em SRAM+256 dentro do bootloader lê, em palavras de 32 bits, a
magia `Nanohub OS` seguida de `00000000`, `0002e6b0`, `00000000`, `00000800`, `00000800`,
`0002a800`, `0002a800`, `0002ec00`, `0002ec00`, `00040000`, `00040000`, `00040000`, `00000000`,
`00040000`, `00000000` e `00000001`: offsets plausíveis dentro dos 256 KiB da SRAM, sem que o papel
de cada palavra feche em fonte pública, então o mapa segue parcialmente não sabido. A HAL de
sensores do vendor declara `sensors.rp.so` e `sensors.chub.so`; os nomes na biblioteca do hub
incluem acelerômetro e giroscópio `LSM6DS3-C`, magnetômetro `MMC5603NJL`, luz `BH1726` e
proximidade `TMD3702`, ao lado de alternativas de outros aparelhos da família, e os virtuais
significant motion, step counter, step detector, ChopChop e Glance, sem handles nem wakeup
fechados por esta fonte. O nome `LSM6DS3-C` da HAL difere do `LSM6DSM` do log do hub e fica
registrado como divergência de nome, não de presença.

**Estágio 1, visto no aparelho.** Implementado atrás de `tchub=1`, somente leitura: registradores
de configuração, status e opção do reset no PMU, lidos duas vezes, e as palavras QCH do CMU que o
desenho nomeia. Mailbox e SRAM ficaram fora, com motivo registrado no código: offsets de versão e
status do mailbox e efeitos colaterais de leitura não fecham em fonte do fabricante, e se a SRAM
responde com o domínio como encontrado é justamente o não sabido. Imagem
`xnu-troika-sensores-tchub1.img`, `hello` com `restart_to=fastboot` e `tchub=1`, 27.963.392 bytes,
SHA-256 `fc0cc55b8fdadd0e402f5006e15849c19065473c068670053ffd8a2084bd3e4a`, copiada à máquina do
aparelho com tamanho e hash idênticos. Boot só pela RAM às 22:58:29 -03 com trava adquirida, retorno
ao fastboot no slot `b` conferido às 23:00:14 -03, trava liberada com ausência conferida e log
bruto de 33.874 bytes fora do repositório. As duas leituras foram idênticas: configuração
`00000001`, status `00010000`, opção `00000000` com o bit 15 limpo, CPU em reset como nas sessões
`tsens`, e QCH e QCH do CM4 ambos `003f0002`. Sucesso do estágio pelo critério desenhado, sem
gerar evento de mailbox e sem escrever nada.

**Só compila e não sabido.** Só compila: carga do firmware, liberação da CPU, mailbox, leitura
pelo hub e publicação, estágios 2 a 6 desenhados e não executados. Não sabido: papel de cada
palavra do bootargs, quem deixa domínio, isolamento e TZPC prontos antes da primeira subida fora
do Android, significado de “checked”, protocolo acima do mailbox, calibração, matriz de eixos,
handles e wakeup da lista nominal e se o `LSM6DS3-C` da HAL é o mesmo silício que o log chama de
LSM6DSM. A decisão que fica para o mantenedor é o estágio 2, carga do firmware na SRAM sem liberar
a CPU, escrita que exige decisão registrada dele; nenhum estágio de escrita está autorizado por
esta sequência.

### Estágio 2 do CHUB liberado e implementado, sessão aguardando a vez (2027-01-01, noite)

O mantenedor liberou o estágio 2 às 23:07 -03: carga do firmware na SRAM sem liberar a CPU,
leitura de volta conferida e parada antes do registrador de opção, sem mailbox, sem QCH, sem
modo de boot ou clock do hub e sem parar o caminho direto, que são o estágio 3. O mapa da SRAM
fechou contra a estrutura do driver do fabricante e as palavras do estágio 0: `0002e6b0` é
190128, a versão de IPC exigida, e os pares são bl `0..0x800`, code `0x800..0x2a800`, ipc
`0x2a800..0x2ec00`, ram `0x2ec00..0x40000`, shared vazia em `0x40000` e dump `0..0x40000`, então
o OS vai para SRAM+`0x800`. Implementado atrás de `tchub=2` com firmware embutido só na imagem
de teste por cabeçalho gerado do vendor do próprio aparelho, fora do repositório, tamanhos e
SHA-256 conferidos antes de escrever, SRAM zerada, bootloader na base, OS em `0x800` e leitura
de volta da SRAM inteira. Só compila por enquanto: a sessão não rodou porque o aparelho esteve
com outra frente sob trava durante toda a rodada, sem boot desta frente e sem partição escrita.
Não sabido segue se a SRAM responde à escrita com o domínio como encontrado, que é justamente a
prova do estágio. Detalhe e critério na nona fila de [SENSORES-TESTES.md](SENSORES-TESTES.md).

### Estágio 2: extração e imagem prontas, boot aguardando o aparelho voltar (2027-01-02, manhã)

O mantenedor autorizou tudo às 10:26 -03 e declarou o aparelho disponível. A trava
`fairplay-126` seguia no MacBook desde 23:42:39 -03 da véspera, sem processo de sessão ativo e
com o aparelho em fastboot no slot `b`; com a declaração do mantenedor, ela foi tratada como
resíduo e substituída pela trava desta frente às 10:29:48 -03. Extração somente leitura pelo
TWRP temporário bootado só pela RAM, `vendor_a` e `vendor_b` montados `ro`: os dois slots
trazem `bl.unchecked.bin` de 1016 bytes com SHA-256
`14b1f13afe621d87cf3e8b9cc94a0429c94dc17268f539b305e2bff276840483`, igual ao estágio 0, e
`os.checked_0.bin` de 113340 bytes com SHA-256
`2c7726601b58854e35772fcb84067078c23b7cfa9be4ef84651885af72fee7d5`, idênticos slot a slot.
Aparelho devolvido ao fastboot no slot `b` e trava liberada com ausência conferida às
10:30:54 -03, para gerar off-line sem prender o aparelho.

A primeira geração produziu imagem sem firmware embutido: o cabeçalho gerado ia para
`core/drivers/input/`, mas o fonte compilado é a cópia em `xnu-src/bsd/dev/`, e o kernel não
recompilava. Corrigido o script de geração no desktop para pôr o cabeçalho nos dois lugares e
tocar a cópia compilada, com as strings do kernel conferindo o caminho com firmware. Imagem
`xnu-troika-sensores-tchub2.img`, `hello` com `restart_to=fastboot` e `tchub=2`, retorno em
120 s, 28.078.080 bytes, SHA-256
`92e6169b11e4cb8d37a2a8a1f4738e160296169cedd87edddeb68fa341a67c22`, bancada de conversões com
570 conferências sem falha, copiada à máquina do aparelho com tamanho e hash idênticos e
6,2 GiB livres. O boot do estágio 2 não rodou: às 10:34 -03 o
aparelho saiu do USB do MacBook, sem fastboot, sem ADB e sem serial, e seguiu ausente nas
reconferências. Nenhuma partição foi escrita e nada foi escrito na SRAM. Falta o mantenedor
reconectar o aparelho em fastboot no slot `b`; a sessão roda então com pré-voo e trava, sem
regerar a imagem.

Pesquisa off-line dos estágios seguintes, no kernel GPL do fabricante só como fonte de fatos:
o estágio 3 fechou em ordem e valores, exceto os registradores da DLL do APM e a taxa em Hz
de `chub_bus` no estado herdado, que o driver lê do clock framework e repassa ao firmware no
campo `chubclk` do bootargs. Fechados: BAAW em `0x11100000` com `0x40300`, `0x40800`,
`0x11900` e `0x80000003`; clocks do probe `chub_bus`, `cmgp_usi01`, `cmgp_usi03` e
`cmgp_i2c` nesta ordem; `ISSR0` com `os_load = 1`; `bootmode = 0x7733` e `runtimelog = 2` no
bootargs; dump de registradores com `1` em `0x111f0000`; QCH do CM4 de `003f0002` para
`003f0004`, liberação com bit 15 da opção, espera do bit 0 da configuração e QCH reajustado
para `003f0006` e de volta a `003f0002`; alive pelo evento 15 com `ISSR3 = 1`, geração em
`INTGR1` bit 15, resposta em `INTSR0` bit 31 limpa em `INTCR0`, até 4 envios a cada 100 ms
com espera de 200 ms; caminho multi-OS com número do OS em `ISSR1`/`ISSR2` e pronto com 99.
O estágio 4 fechou: transporte IPC em SRAM com filas de dados e eventos, pacote host-hub com
sync `0x31`, sequência, razão, comprimento e CRC próprio, versão pela razão `0x1000`, apps
pela `0x1002` e lista de sensores pelo `SensorMap` na área IPC sem ligar sensor. Os estágios
5 e 6 não fecharam: o payload de ligar e configurar sensor vive no HAL do vendor e o kernel
só transporta bytes opacos nas razões `WRITE 0x1091` e `READ 0x1090`; formato de lote,
unidades e timestamps seguem não sabidos sem essa fonte ou observação controlada autorizada.

### Estágio 2 visto no aparelho (2027-01-02, manhã)

Com o aparelho reconectado em fastboot no slot `b`, o boot curto da imagem do estágio 2 rodou só
pela RAM às 10:38:32 -03, com trava, pré-voo de tamanho e hash conferidos e log bruto de
57.717 bytes fora do repositório, retorno ao fastboot no slot `b` e trava liberada com ausência
conferida. Visto: configuração `00000001`, status `00010000` e opção `00000000` com o bit 15 em
reset antes e depois, QCH e QCH do CM4 `003f0002` intocados, firmware conferindo com o estágio
0, SRAM zerada com bootloader na base e OS em `0x800` e leitura de volta idêntica nos 256 KiB
inteiros. Sucesso pelo critério desenhado: a SRAM do hub é escrevível pelo AP neste estado, o
mapa de offsets está certo e nada foi executado. Não sabido segue o que só a liberação prova:
domínio, isolamento e TZPC prontos para a CPU rodar, DLL do APM, taxa de `chub_bus`, payload
do HAL dos estágios 5 e 6, eixos, limiar, luz e rotação.

### Estágios 3 e 4 implementados off-line, imagens prontas, sem boot (2027-01-02, manhã)

Com o estágio 2 visto no aparelho, os estágios 3 e 4 foram implementados e as imagens montadas sem bootar
e sem pegar trava, na autorização do mantenedor das 10:26 -03. Os offsets que faltavam fecharam na fonte do
fabricante (kernel GPL `LineageOS/android_kernel_motorola_exynos9610`, `drivers/staging/nanohub`, o CAL do
Exynos 9610 e o device tree da placa, só fatos, sem cópia de código), e os dois bloqueios registrados antes
fecharam também, então nenhum caminho para antes da escrita que dependia deles.

**Offsets e valores fechados.** No bootargs em SRAM+256, `chubclk` é a palavra em +68 e `bootmode` e
`runtimelog` são os 16 bits baixos e altos da palavra em +72; o firmware embutido traz `chubclk` 0,
`bootmode` 1 e `runtimelog` 0, e o estágio escreve `bootmode = 0x7733` e `runtimelog = 2` nessa palavra.
No mailbox em `0x11980000`: geração `INTGR0` em +0x008 e `INTGR1` em +0x01c, limpeza `INTCR0` em +0x00c e
`INTCR1` em +0x020, status `INTSR0` em +0x014 e `INTSR1` em +0x028, versão em +0x070 no Exynos 9610 e os
registradores compartilhados `ISSR0` a `ISSR3` em +0x080 a +0x08c. A janela BAAW em `0x11100000` são
quatro palavras em +0, +4, +8 e +0xc, com `0x40300`, `0x40800`, `0x11900` e `0x80000003`, os três primeiros
do device tree da placa e o último a habilitação de leitura e escrita do driver. O dump de registradores é
`1` em `0x111f0000`. O QCH do CM4 é a palavra em `0x11003018`, com bits de habilitação, pedido de clock e
ignorar o desligamento forçado nos bits 0, 1 e 2, e a sequência `003f0002` para `003f0004`, liberação com
o bit 15 da opção em `0x11863d28`, espera do bit 0 da configuração em `0x11863d20` por até quatro leituras
de 1000 ms, e QCH para `003f0006` e de volta a `003f0002`. O alive é o evento 15 com `ISSR3 = 1`, geração
no bit 15 de `INTGR1`, resposta no bit 31 de `INTSR0` limpa em `INTCR0`, até quatro envios a cada 100 ms
com espera de 200 ms, e onze envios no caminho multi-OS, como o driver faz depois de baixar a variante.

**DLL do APM e `chubclk`: resolvidos na fonte, sem chute.** A DLL fica em `0x118b0000`, com `n_dco` em +4
escrito `0x1574`; o controle fica no SYSREG do APM em `0x11810000`, com `0x111` em +0x440 e o bit de trava
em +0x444, esperado por até 1000 tentativas de 10 µs; depois o mux do usuário da DLL em `0x11800120` ganha
o bit 4, com o bit ocupado 7 esperado limpar, e o mux do barramento do SHUB em `0x11801000` ganha o bit 0,
com o bit ocupado 16 esperado limpar, exatamente a ordem e os valores da função do CAL que o probe chama.
A taxa não é um número fixo do driver: ele lê a taxa de `chub_bus` do clock framework e a repassa ao
firmware. Essa cadeia fecha nas tabelas do CAL: o mux do usuário do SHUB em `0x11000100`, bit 4, escolhe
entre o RCO de 26 MHz e o ramo dividido; o divisor fica em `0x11801800`, razão nos bits 0 a 2; e a taxa da
DLL é `(n_dco + 1) × 65536` Hz, ou seja 359989248 Hz com o `n_dco` do fabricante, sem arredondar para
360 MHz. O estágio lê mux, divisor e `n_dco` como encontrados depois de habilitar a DLL, computa a taxa
desses campos e escreve esse valor em `chubclk`, com os três campos no log para a conferência. Ligar clock
no probe não escolhe mux nem divisor, então o estágio também não escolhe: habilita só os gates folha, na
ordem `chub_bus`, `cmgp_usi01`, `cmgp_usi03` e `cmgp_i2c` do device tree da placa. O gate do `chub_bus`
fica em `0x11802010`; os gates e Q-channels do CMGP são os mesmos que o caminho direto já provou nesses
barramentos, com mux e divisor lidos e logados sem alteração, nenhum controlador resetado e nenhum pino
tocado, porque o firmware configura os próprios barramentos. Os offsets de mux e divisor do CMGP conferem
com as tabelas do CAL: USI01 em +0x100c e +0x180c, USI03 em +0x1014 e +0x1814 e o I2C compartilhado em
+0x1004 e +0x1804, na base `0x11c00000`.

**O que o `tchub=3` faz e onde para.** Estado completo lido antes (reset, QCH, mailbox, BAAW, dump, DLL,
muxes, divisores, gates e Q-channels do CMGP), recusa se a CPU já estiver fora do reset, firmware conferido
contra o estágio 0 antes de qualquer escrita, e o caminho direto parado nesta imagem, sem `tsens` junto:
se os dois argumentos vierem, o log diz que o direto fica parado e o hub assume os barramentos. Depois, na
ordem do fabricante: DLL do APM, clocks do probe, janela BAAW, carga igual à do estágio 2 com leitura de
volta dos 256 KiB, mapa de IPC inicializado na SRAM (magia em ipc+96, tamanho do log e do log cru nos
campos que o driver escreve), `ISSR0 = 1`, `chubclk` computado, `bootmode` e `runtimelog`, dump ligado,
QCH do CM4 ajustado, bit 15 da opção uma única vez, espera do bit 0 da configuração, QCH reajustado e a
prova de vida. O `bootmode` embutido ser 1 é o que o driver lê como multi-OS: o primeiro OS pede a
variante pelo interrupt de alive com o número em `ISSR1`/`ISSR2`, e o AP baixa essa variante por cima,
escreve `ISSR0 = 1` e o pronto 99 em `ISSR1`/`ISSR2` e repete o alive. Só o `os.checked_0` está embutido
nesta imagem, porque só ele foi extraído do vendor até aqui e extrair outra variante exige o aparelho, que
esta rodada não toca. Se o pedido for a variante 0, ela é baixada de novo e o alive fecha o estágio; se for
outra, o estágio nomeia o número pedido e para ali, sem repetir a liberação, e esse número é o que a
próxima imagem precisa embutir. Falha em qualquer passo é nomeada com o estado relido, e nenhuma liberação
se repete atrás de resultado melhor.

**O que o `tchub=4` faz e onde para.** A mesma subida do estágio 3 e, só com o alive respondido, leitura
sem ligar sensor nenhum: o registrador de versão do mailbox, o `SensorMap` na área de IPC (magia, índice e
cada tipo com id de fabricante diferente de zero) e dois pacotes host-hub pelo transporte IPC em SRAM, filas
de dados e de eventos nos offsets que as estruturas do fabricante definem. O pacote é sync `0x31`,
sequência, razão, comprimento e CRC próprio do fabricante, com vetores fixados na bancada; as consultas são
versões pela razão `0x1000`, sem carga, com tipo de hardware, hardware, bootloader, OS e variante na
resposta, e a lista de apps pela razão `0x1002`, índice na ida e id, versão e tamanho na volta, até ela
parar de responder. Nenhuma razão de leitura ou escrita de sensor, nenhum comando de ligar, nenhuma
calibração. Se a subida parar no pedido multi-OS ou no alive, o estágio 4 para no mesmo lugar nomeado e
não tenta falar com um hub que não provou vida.

**Imagens, bancada e compilação.** Bancada de conversões com 586 conferências sem falha nesta máquina e na
geração, incluindo o CRC do pacote, pacote montado conferido inteiro, byte virado, comprimento errado e
sync errado recusados, e a taxa do barramento nos dois ramos. Compilação no desktop pelo caminho de geração
existente, firmware embutido só na imagem por cabeçalho gerado fora do repositório e apagado depois, strings
do kernel conferindo o caminho novo. Imagem `xnu-troika-sensores-tchub3.img`, `hello` com
`restart_to=fastboot` e `tchub=3`, retorno em 120 s, 28.110.848 bytes, SHA-256
`cc0f76efec3d296259c0cb98dd3ff9e90a7521fa6c805acf5ec5602b3fb63435`. Imagem
`xnu-troika-sensores-tchub4.img`, idem com `tchub=4`, 28.110.848 bytes, SHA-256
`89305b1f99285f6dea329d0514f5f57ee4cafbacbf42b20aa4602dd19b29d815`. As duas foram copiadas à máquina do
aparelho em pasta própria, com tamanho e SHA-256 idênticos dos dois lados e 6,1 GiB livres depois, sem
apagar imagem de outra frente. Nenhum boot foi feito, nenhuma trava foi pega e o aparelho não foi tocado
nesta rodada; só compila, portanto, tudo o que os estágios 3 e 4 fazem.

**Critério do boot de cada um e o que falta para a sessão.** No `tchub=3`, sucesso é bit 0 da configuração
subindo, QCH reajustado, pedido multi-OS atendido da variante embutida ou ausente, alive respondido e
estado depois coerente com a CPU fora do reset; pedido de variante não embutida é resultado nomeado que
fecha o número a extrair e embutir, não sucesso do estágio, e timeout de configuração ou de alive é falha
sem repetir a liberação. No `tchub=4`, sucesso é o do estágio 3 mais versão do mailbox, `SensorMap`
coerente com os chips nomeados pelo log do Android e versões e apps respondendo aos pacotes, sem sensor
ligado. Para a sessão falta só a vez do aparelho: pré-voo de tamanho e hash na máquina dele, trava, um boot
pela RAM de cada imagem parando na primeira divergência, log bruto fora do repositório e retorno ao
fastboot no slot `b` conferido. Se o pedido multi-OS nomear outra variante, a sessão seguinte extrai essa
variante do vendor somente leitura, embute, regenera e repete o estágio antes do 4.

### Estágio 3 visto no aparelho: o primeiro OS pediu a variante 1 (2027-01-02, manhã)

O boot do `tchub=3` rodou visto no aparelho, um boot só pela RAM: trava às 10:49:29 -03, boot às
10:49:30 -03, retorno ao fastboot no slot `b` às 10:51:12 -03, trava liberada às 10:51:14 -03 e log
bruto de 62.723 bytes guardado fora do repositório. Nenhuma partição foi escrita. A sequência inteira
fechou na ordem do fabricante até o pedido multi-OS: DLL do APM habilitada e travada com `n_dco`
`00001574`, clocks ligados na ordem do probe, `chubclk` computado dos registradores como encontrados em
359989248 Hz, janela BAAW lida de volta, carga na SRAM com leitura de volta idêntica nos 256 KiB, mapa
de IPC inicializado, `ISSR0` com `os_load` 1, `bootmode` 7733 e `runtimelog` 2 lidos de volta, dump de
registradores ligado, QCH do CM4 de `003f0002` para `003f0004`, bit 15 da opção uma única vez com a opção
em `00008000`, configuração `00000001` após 1 s com o bit 0 subido, QCH reajustado por `003f0006` de
volta a `003f0002` e o pedido multi-OS da variante 1, com `ISSR1` `00000001` e `ISSR2` `00000000`. Como
só o `os.checked_0` estava embutido, o estágio nomeou a variante e parou ali, sem segunda liberação e sem
prova de vida. O estado depois foi configuração `00000001`, status `00000001`, opção `00000000` com o
bit 15 em reset, `INTSR0` `40000000` e `ISSR` 0, 1, 0 e 0. Visto no aparelho, portanto: a DLL trava, os
clocks e o BAAW aceitam a ordem do probe, a CPU sai do reset com o bit 15, a configuração sobe em 1 s e o
primeiro OS roda o bastante para pedir a variante 1 pelo caminho multi-OS. Só compila segue o resto: a
descida da variante pedida, o pronto e o alive, e tudo o que o estágio 4 lê depois do alive. Não sabido:
se a variante 1 responde ao alive e anuncia os sensores, e o payload dos estágios 5 e 6, que segue no
HAL do vendor.

A variante pedida foi extraída somente leitura dos dois slots do vendor pelo TWRP temporário bootado só
pela RAM: `os.checked_1.bin` e `os.checked_1.b.bin` com 144476 bytes cada e SHA-256
`1e9e96ca1dfd90d6551b1b58c64e0fd743e2b351aeadd2ce72053f5db4c401ac` idêntico slot a slot, copiados para
fora do repositório ao lado dos demais binários, no desktop e na máquina do aparelho. O aparelho ficou
livre em fastboot no slot `b`, com a trava liberada às 10:55:38 -03.

### Variante 1 embutida e imagens regeneradas, sem boot (2027-01-02, manhã)

Os estágios 3 e 4 passaram a embutir também o `os.checked_1`, sem bootar e sem pegar trava nesta rodada.
O cabeçalho gerado fora do repositório leva agora o bootloader, o `os.checked_0` e o `os.checked_1`, e o
kernel confere tamanhos e SHA-256 dos três contra os valores registrados no estágio 0 e na extração
somente leitura antes de qualquer escrita, incluindo o hash da variante 1 acima. Os 144476 bytes da
variante 1 cabem na região code do bootargs, `0x800..0x2a800` com 172032 bytes, terminando em `0x23c5c`.
Pedido multi-OS da variante 0 ou da 1 é atendido na ordem e nos valores já fechados do driver do
fabricante: a variante pedida é baixada por cima na região code, `ISSR0 = 1`, o pronto 99 vai em
`ISSR1 = 99` com `ISSR2 = 0` e a prova de vida segue pelo alive, até onze envios. Pedido de variante
diferente de 0 e 1 segue nomeado e para o estágio sem segunda liberação, e esse número é o que a imagem
seguinte precisa embutir. A bancada cobre as variantes embutidas e o encaixe na região code, com 595
conferências sem falha nesta máquina e na geração.

A regeneração no desktop pelo caminho existente teve uma tentativa parada nas strings, antes de imagem
alguma sair: tocar a cópia compilada na árvore do kernel impedia a sincronização do fonte novo, e o
kernel compilado ainda trazia o texto antigo, sem a variante 1. Corrigido o script para tocar o fonte em
`drivers/`, a sincronização copiou o fonte novo e as strings conferiram o caminho novo, com a linha da
variante baixada por cima da região code e a dos tamanhos e SHA-256 incluindo o `os.checked_1`. Firmware
só na imagem, cabeçalho gerado apagado depois da geração e nenhum identificador no repositório nem nas
imagens além do que a receita já leva. Imagens `hello` com `restart_to=fastboot` conferido nos boot-args
impressos de cada uma e retorno em 120 s, em pasta própria nova no desktop e na máquina do aparelho, sem
apagar nem sobrescrever as imagens anteriores nem imagem de outra frente, com tamanho e SHA-256 idênticos
dos dois lados e 6,1 GiB livres na máquina do aparelho depois da cópia:

| Imagem | Tamanho | SHA-256 |
|---|---|---|
| `xnu-troika-sensores-tchub3.img` (`tchub=3`) | 28.241.920 bytes | `2d92b637a72008a0de9ad00df0e8bc4ee162635e8705f0f76727238661dffdeb` |
| `xnu-troika-sensores-tchub4.img` (`tchub=4`) | 28.241.920 bytes | `a6fe51b97f7a1008a763192293022f505f8105c9c1604be455b95a28c5dd5b0e` |

**Critério do próximo boot de cada estágio.** No `tchub=3`, sucesso é repetir a sequência já vista até o
pedido multi-OS e fechar o que faltou: variante 1 baixada por cima na região code com 144476 bytes,
`ISSR0 = 1`, pronto `ISSR1 = 99` com `ISSR2 = 0`, alive respondido dentro dos onze envios, linha de
conclusão do estágio e estado depois coerente com a CPU fora do reset, sem segunda liberação. Pedido de
variante diferente de 0 e 1 é resultado nomeado que fecha o número a extrair e embutir, e timeout de
configuração ou de alive, watchdog ou panic é falha que para a fila sem repetir a liberação. No
`tchub=4`, que só roda depois do `tchub=3` fechar, sucesso é o do estágio 3 mais o registrador de versão
do mailbox, o `SensorMap` coerente com os chips nomeados pelo log do Android e as consultas de versões e
de apps respondendo aos pacotes host-hub, sem sensor ligado, sem razão de leitura ou escrita de sensor e
sem calibração. Para a sessão falta só a vez do aparelho: pré-voo de tamanho e hash na máquina dele,
trava, um boot pela RAM de cada imagem parando na primeira divergência, log bruto fora do repositório e
retorno ao fastboot no slot `b` conferido.

## Estágios 3 e 4 vistos no aparelho (2027-01-02)

A sequência fechou no aparelho, um boot pela RAM por imagem, trava por sessão e retorno ao fastboot no
slot `b` conferido em todas, nenhuma partição escrita. O primeiro `tchub=3` (trava 10:49:29, retorno
10:51:12 -03, log bruto de 62.723 bytes fora do repositório) repetiu a ordem do fabricante inteira, DLL
do APM travada, clocks na ordem do probe, `chubclk` 359989248 Hz como encontrado, BAAW, carga com
leitura de volta idêntica, mapa IPC, bootargs, dump, QCH e bit 15 uma única vez, e o firmware pediu a
variante multi-OS 1, que a imagem não embutia, parando nomeado sem segunda liberação. A variante 1 foi
extraída somente leitura dos dois slots do vendor pelo TWRP só pela RAM, idêntica nos dois, 144476
bytes, SHA-256 `1e9e96ca1dfd90d6551b1b58c64e0fd743e2b351aeadd2ce72053f5db4c401ac`.

Com as variantes 0 e 1 embutidas, três boots diagnósticos recusaram antes de escrever por hash do
`os.checked_0` divergente. A causa provada foi transcrição do hash esperado deslocada de um nibble no
código, corrigida com os hashes passando a vir do cabeçalho gerado a partir dos arquivos extraídos, sem
transcrição à mão. O boot seguinte pediu a variante 2: o número pedido muda entre boots, sem explicação
fechada, então as nove variantes `_0` a `_8` foram extraídas somente leitura, idênticas slot a slot, e
passaram a ir todas embutidas, conferidas por tamanho e SHA-256 do cabeçalho gerado antes de qualquer
escrita. Bancada com 597 conferências sem falha.

O `tchub=3` com as nove variantes (trava 11:19:45, retorno 11:21:27 -03, log de 63.179 bytes, imagem de
29.243.392 bytes, SHA-256 `8b9c5454095cc124a47f9e6122287d39354f18d1b8cbbd401247ecafefeb374d`) fechou
pelo critério: variante 2 pedida e baixada por cima na região code com 151308 bytes, `ISSR0 = 1`, pronto
99 em `ISSR1` com `ISSR2 = 0`, alive respondido no primeiro dos onze envios e linha de conclusão com a
CPU fora do reset, sem segunda liberação.

O `tchub=4` leu, sem ligar sensor nenhum, o registrador de versão do mailbox `00000002` e o `SensorMap`
com magia e índice 8: tipos 1, 2, 4, 5, 8, 14, 16 e 35 com ids de fabricante 11, 15, 13, 17, 24, 16, 14
e 12, coerente com acelerômetro, magnetômetro, giroscópio, luz, proximidade e os três não calibrados. A
primeira tentativa panickou na consulta IPC por endereço do byte pendente truncado para 32 bits
(`pending & ~3u`), corrigido para 64 bits; a segunda mostrou as respostas do hub com um byte `ff` antes
do sync do pacote, e o enquadramento aceito passou a ser o que o CRC prova. O boot final (trava
11:27:35, retorno 11:29:18 -03, log de 81.390 bytes, imagem de 29.243.392 bytes, SHA-256
`9b45c6e8488b17c175e7455a748717e394ef5c81bd91594dda75715622f1cc10`) fechou pelo critério: versões com
tipo de hardware `9610` e variante 9, e 17 apps listados por id e versão até a lista acabar no índice
17, sem razão de leitura ou escrita de sensor, sem comando de ligar e sem calibração.

Visto no aparelho: hub sobe, pede variante, aceita a baixada e responde alive e consultas host-hub. Só
compila: publicação pelo hub e leitura de sensores pelo hub. Não sabido: por que o número da variante
pedida mudou de 1 para 2 entre boots, o significado de “checked”, e o payload de ligar e configurar
acelerômetro e giroscópio, que vive no HAL do vendor com o kernel transportando bytes opacos nas razões
`WRITE 0x1091` e `READ 0x1090`; os estágios 5 e 6 seguem bloqueados nesse payload, sem formato
inventado. A lista do estágio 4 não fechou esse payload.

### Estágios 5 e 6 vistos no aparelho (2027-01-02, tarde)

O payload fechou por fonte e observação: `ConfigCmd` de 20 bytes com evento de configuração `0x300`,
ligar, desligar e flush, taxa em q10 e lote com cabeçalho de 16 bytes e amostras de três ou um eixo,
do `hubconnection.h` e `hubconnection.cpp` do AOSP contexthub sob Apache-2.0 conferida, confirmados na
desmontagem da `libhubconnection.so` do próprio aparelho fora do repositório. O poll `READ` leva o
boottime do AP em 8 bytes, fato do `nanohub_comms_rx_retrans_boottime` do kernel do fabricante lido só
como fonte de fatos; sem ele o firmware responde `hostIntfFindHandler failed` e nenhuma amostra chega,
com ele as amostras fluem. Tipos internos observados em varredura de 1 a 35 num boot: giroscópio 6 perto
de zero parado, bússola 8 em µT, luz 12 em lux com 404 lux, proximidade 13 em cm com 5 cm e
acelerômetro com configuração 1 e evento 32. O log do firmware provou os quatro chips inicializados sob
o hub, LSM6DSM com sucesso e BH1726 identificado.

A prontidão do LSM6DSM é intermitente entre boots e decide a variante pedida. Nos boots das 13:06,
13:10 e 13:19 -03 o firmware pediu a variante 1, o log registrou `Gyroscope not ready - skipping!` na
inicialização e só bússola e proximidade amostraram, com acelerômetro, giroscópio e luz sem amostra; o
evento WAKEUP antes de ligar não mudou isso. Depois de um boot temporário do TWRP só pela RAM, sem
montar nem escrever, o boot das 13:25 -03 pediu a variante 2 e os cinco sensores amostraram no mesmo
boot do estágio 5: acelerômetro 219 amostras, giroscópio 176 com último 46, 24 e -23 milli-rad/s,
bússola 65 com último -19770, -231230 e -227221 milli-µT, luz 369 lux e proximidade 5 cm. O lote do
acelerômetro carrega contagens cruas int16, 10 bytes por amostra, primeiro trio -67, -102 e 4190
contagens, módulo perto de 1 g a 4098 contagens por g; o parser e a publicação passaram a tratar
contagem como contagem. Não sabido segue por que a prontidão some entre boots sem o reinício dos trilhos.

O estágio 6 ligando os cinco de uma vez publicou zero amostras, nem bússola e proximidade; ligando um
por vez com coleta e flush entre eles, depois do mesmo reinício pelo TWRP, o boot das 13:30 -03 pediu a
variante 2 e publicou em `/dev/hakios-sensors` com amostras crescendo a cada sensor ligado e 2613
amostras no último ciclo lido, retorno ao fastboot no slot `b` às 13:32:24 -03 e trava liberada com
ausência conferida. A imagem final do iOS com `tchub=6`, receita completa e retorno em 1800 s, está
pronta na máquina do aparelho com 53.452.800 bytes e SHA-256
`9a04c6bbbec05954d1b2a77093a0ef6ef65e63fe5957943f3222ff71cb101c72`.

A publicação no iOS foi vista no aparelho na verificação de retorno em 300 s. O boot das 14:00 -03
pediu a variante 1 e só proximidade amostrou; depois do reinício temporário pelo TWRP só pela RAM,
sem montar nem escrever, o boot das 14:07 -03 pediu a variante 2 e os cinco publicaram no iOS, com
primeiras amostras de bússola -3858, -15304 e -15538, proximidade 5000, luz 1776, giroscópio 46043,
22551 e -24431 e acelerômetro -302, -72 e 4290 em escala 8, módulo perto de 1 g, e 9572 amostras no
último ciclo lido antes do retorno ao fastboot no slot `b` às 14:12:27 -03. O System Check segue para
a sessão com o mantenedor, sem resultado de tela inventado. Eixos, limiar de proximidade, escala de
luz, rotação e apagar no ouvido seguem dessa sessão.


### SystemCheck com o mantenedor (2027-01-02, tarde)

A imagem final `xnu-troika-sensores-tchub6-ios.img`, com `tchub=6`, receita completa, retorno em
1800 s, 53.452.800 bytes e SHA-256
`9a04c6bbbec05954d1b2a77093a0ef6ef65e63fe5957943f3222ff71cb101c72`, bootou só pela RAM às
14:17:44 -03, com trava adquirida às 14:17:43 -03. O firmware pediu direto a variante 2, sem
reinício temporário pelo TWRP. As primeiras amostras publicadas no iOS foram proximidade 5000,
bússola -3811, -14449 e -15418, luz 1057, giroscópio 43224, 21612 e -21612 e acelerômetro -235,
145 e 4253 em escala 8, com módulo perto de 1 g. O último contador lido, às 14:47:37 -03, tinha
70.310 amostras em 3.256 lotes. O retorno automático ao fastboot no slot `b` foi registrado às
14:47:55 -03, a trava foi liberada às 14:47:57 -03 com ausência conferida, o log bruto ficou fora
do repositório com 5.901.501 bytes e nenhuma partição foi escrita.

Pelo olho do mantenedor no `SystemCheck`, ambient light, Proximity, magnetometer, acelerômetro e
gyroscope apresentaram valores. Barômetro e pedômetro ficaram em waiting for data, como esperado
por desenho. Com a mão em cima da tela, ele não viu mudança nos valores, mas viu 8 changes. A
interface girou com demora de cerca de 10 s; perguntado se girou dos dois lados e voltou ao
retrato ao endireitar, ele respondeu sim. Os números do acelerômetro mudaram ao mudar a posição.
O ambient light mudou de tempos em tempos, mas tampar o topo não mudou o ambient light, sem
duração nem posição exata presumidas. Ele não reparou brilho automático no dispositivo, o que
fica como não observado, não como ausência provada.

Separado do relato, o log registra o último `proximity near` dessa sequência no contexto das
14:24:27 -03 e, às 14:24:28 -03, fator de backlight zero, display blanked e painel dormindo. O
`proximity far` seguinte aparece no contexto das 14:32:30 -03 e, às 14:32:31 -03, o fator voltou
a um, o painel acordou e o blanked foi para não. Entre o near que apagou e o far que reacendeu
passaram cerca de 8 minutos, inclusive com o mantenedor relatando nada em cima do aparelho e topo
livre antes de a tela voltar. Depois disso o log ainda registra pares near/far nos contextos das
14:33:48, 14:34:09 e 14:37:39 -03, fechando a sessão com 10 eventos near e 11 far, contando o far
inicial. A orientação efetiva registrou paisagem e retrato, com `portrait (1)` às 14:34:13 -03 e
`faceUp (5)` como última orientação efetiva às 14:36:58 -03. No período relevante, o fator de
backlight só consta em zero e um, sem fator intermediário registrado, compatível com o brilho
automático não ter sido reparado, sem provar que ele esteja ausente. Os valores individuais
recentes de luz não são registrados linha a linha, só as primeiras amostras e os contadores.

Visto no aparelho: os cinco sensores com valores no `SystemCheck`, barômetro e pedômetro
esperando por desenho, proximidade apagando e reacendendo a tela, eixos respondendo, rotação dos
dois lados com volta ao retrato e ambient light variando de tempos em tempos. Defeitos abertos: a
demora de cerca de 8 minutos para voltar a far depois da mão, a demora de cerca de 10 s para a
interface girar e tampar o topo não mudar o ambient light. Causas não provadas: limiar ou
histerese, valor preso abaixo do limiar ou evento far tardio para a proximidade; onde nasce a
demora de rotação; e posição, escala, amostragem ou tradução da luz para o tampar sem mudança.
Brilho automático segue não observado.
