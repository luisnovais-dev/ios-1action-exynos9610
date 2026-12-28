# Sensores (acelerômetro, giroscópio, bússola, proximidade, luz)

**Estado (2026-12-28): driver escrito, nada foi testado no aparelho.** O que está abaixo como ligação vem do device
tree do aparelho, do log do Android do próprio aparelho e do kernel GPL da Motorola
([vizPilot/kernel_motorola_exynos9610](https://github.com/vizPilot/kernel_motorola_exynos9610)).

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

## Falta medir no aparelho

1. Qual barramento tem cada chip, e se as alimentações já vêm ligadas do bootloader.
2. A orientação do acelerômetro e da bússola (deitar o aparelho e virar em cada eixo).
3. O limiar da proximidade e a escala da luz (hoje são contagens cruas, não lux).
4. Se o iOS gira a tela e apaga no ouvido.
