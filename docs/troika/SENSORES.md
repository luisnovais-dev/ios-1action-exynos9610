# Sensores (acelerômetro, giroscópio, bússola, proximidade, luz)

**Estado (2027-01-01): driver escrito e compilado, conversões provadas na bancada; primeira sessão no aparelho rodou
`tsens=1` e `tsens=2` e parou no `tsens=2`, sem nenhum chip respondendo nos quatro barramentos. Nenhum sensor foi
visto funcionando ainda.**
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
| AMS TMD3702 | proximidade e luz | 0x92 = 0x10 | 0x39 |
| ROHM BH1726 | luz | 0x92 = 0x72 (visto no log do hub) | 0x29, 0x39 |

Não há barômetro: nenhum chip de pressão é nomeado pelo log do hub, então o barômetro que o System Check espera
fica sem dados neste aparelho, registrado como ausente e não inventado. O lado do iOS não cria serviço de pressão e
descarta amostra desse tipo se alguma chegar (`inject.c`, caso `HAKIOS_SENSOR_PRESSURE`).

Não há nó desses chips no device tree do Android: os barramentos são do hub. O que há é que as USI 3 e 4 do bloco
CMGP (`hsi2c@11D60000` a `11D90000`) estão desligadas para o Android, enquanto as USI 0 a 2 têm uso. **Inferência, a
confirmar no aparelho:** os sensores estão nesses quatro barramentos.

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
| `tsens=1` | só lê: estado do CHUB, modo das USI, os oito pinos, os gates de clock |
| `tsens=2` | liga os quatro barramentos e **lê** a identidade de cada chip; nada é escrito nos chips |
| `tsens=3` | configura os chips encontrados e publica as amostras; uma linha `tsens: accel raw …` a cada 5 s |

Outros: `tsens_accel=` e `tsens_mag=` (orientação do chip, três letras com sinal, padrão `+x+y+z`), `tsens_near=`
(limiar de proximidade, padrão 100), `tsens_force=1` (seguir mesmo com o CHUB fora do reset).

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

Isso derruba, por ora, a inferência de que basta ligar esses quatro barramentos para alcançar os chips. Não sabido
ainda qual é a causa: alimentações dos sensores desligadas sem o hub, barramentos diferentes dos inferidos, função
dos pinos, relógio assumido dos barramentos ou outra etapa de ligação que o Android faz e este driver não faz. O
próximo passo é voltar ao desenho com essas hipóteses separadas, não repetir o boot atrás de resultado melhor.

## Falta medir no aparelho

1. Por que nenhum chip respondeu no `tsens=2`, e só depois qual barramento tem cada chip e se as alimentações já
   vêm ligadas do bootloader.
2. A orientação do acelerômetro e da bússola (deitar o aparelho e virar em cada eixo).
3. O limiar da proximidade e a escala da luz (hoje são contagens cruas, não lux).
4. Se o iOS gira a tela e apaga no ouvido, o que também decide o portrait sem esticar, que depende do giroscópio.
