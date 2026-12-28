# Temperatura no troika

Estado em 2026-12-27: **testado no aparelho; a leitura funciona** (ver "Resultado").

## Por que o primeiro boot mostrava -273000

1. `core/devices/troika/configs/troika.config` deixava o driver fora (`# CONFIG_HAKIOS_A50_TMU is not set`).
2. Mesmo com ele, faltava o argumento `tmu9610=N`: sem ele `core/drivers/power/hakios.a50_tmu.c` não faz nada
   (`a50_tmu_init`).
3. O `hello` lê `kern.hakios.thermal_max_mc` (`core/userland/src/hello.c`), que só tem valor quando um driver se
   registra em `hakios.thermal_provider.c`. O do TMU do 9610 não se registrava (só publicava `kern.hakios.temp.*`),
   então nem no A50 esse nome teria leitura.

Agora: driver ligado, `CONFIG_BOOTARGS="tmu9610=3 tmu_log=5"` e o driver se registra a partir do passo 2.

## Rodar

    cd core
    make troika_defconfig && LC_ALL=C make kernel
    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika.img
    fastboot boot xnu-troika.img

A linha `mkimage.sh: boot-args:` deve conter `tmu9610=3`. Primeiro teste: aparelho frio, teste curto, na mão.
Depois, ler o log pelo TWRP ([BOOT.md](BOOT.md)).

## O que esperar no log (`grep -E "a50_tmu|thermal_"`)

| Linha | Significado |
|---|---|
| `a50_tmu: CMU_PERI BUSIF_TMU PCLK gate ...` | o driver rodou |
| `a50_tmu: CONTROL ... STATUS ... TRIMINFO0 ...` | o bloco respondeu |
| `a50_tmu: hardware trip ARMED / not armed` | proteção do próprio chip (ver abaixo) |
| `a50_tmu: sensor N thresholds ...` | limites deixados pelo bootloader/firmware |
| `a50_tmu: 0=NN.N 1=... degrees; hottest NN.N` | leitura, a cada 5 s. `-273.0`: sensor sem leitura |
| `kern.hakios.thermal_max_mc=NNNNN` | o mesmo valor visto do espaço de usuário (milésimos de grau) |

No A50 só os sensores 0 e 2 respondem. Espere valores plausíveis (perto de 30 a 50 °C com o aparelho frio, subindo
pouco). Valor fora disso, ou parado, não serve de proteção.

### Se não houver temperatura

| Última mensagem | Causa | Próximo passo |
|---|---|---|
| nenhuma `a50_tmu` | imagem sem o argumento ou kernel antigo | refazer `troika_defconfig` e o kernel |
| `the gate is forced shut` | o bootloader deixou o relógio do bloco fechado | abrir o gate em `CMU_PERI + 0x2024` (escrita; ainda não implementada) |
| `the block is not running (CORE_EN clear)` | o bootloader da Motorola não ligou o TMU | ver o plano abaixo |
| `NO sensor reads` | bloco ligado, códigos zerados | anotar `CONTROL` e `STATUS`; mesmo plano |
| trava logo após `gate` | o acesso ao bloco falhou | tirar `tmu9610` e anotar |

Plano para os casos de TMU parado: no Android quem inicia e lê o TMU é o firmware APM, por ACPM
(nó `acpm_tmu`, `acpm-ipc-channel = 7` no device tree). O kernel já tem o transporte ACPM
(`drivers/core/hakios.exynos_acpm.c`); faltaria o comando de inicialização do TMU, tirado do BSP do 9610. A
alternativa é configurar o bloco direto (fusíveis, `CONTROL`, `CORE_EN`), como o `hakios.exynos_tmu.c` do S9. Os dois
escrevem no hardware e devem vir depois de ver o log.

## Proteção térmica

- **Software, novo:** com `tmu9610=3`, três leituras seguidas (2 s cada) a 95 °C ou mais (`tmu_stop=`, 50 a 110)
  devolvem o aparelho ao loader, que reinicia. Não visto disparar. Só vale se houver leitura e se o kernel estiver vivo.
- **Redução de clock:** não há. O port não troca frequências aqui (`CPUFREQ` desligado; a sonda de clocks só lê,
  [ENERGIA.md](ENERGIA.md)).
- **Hardware:** o TMU pode desligar o aparelho sozinho (`CONTROL` bit 12, `THERM_TRIP_EN`). **Não se sabe** se o
  bootloader o arma; a linha `hardware trip` responde. Os limites são impressos supondo o mapa de registradores do
  9810, não confirmado no 9610.
- O device tree do aparelho descreve limites para o Android (BIG até `big-hot` 115 °C), aplicados pelo Linux; aqui
  ninguém os aplica.

**Não subir clocks** antes de ver leituras que acompanhem a carga.

## Resultado no aparelho (21:02)
Imagem `9eed174df765a6055bf25821d1f09f7ae155ea1b781884cf853091fade7fbba2`, dois núcleos, bateria 100% e 25,4 °C.
[Log](logs/2026-12-27-tmu-console.log), lido no TWRP.

- TMU já ligado pelo firmware: `CONTROL 0x9403`, **`hardware trip ARMED`** (modo 4; limites lidos 114 a 125 °C,
  pelo mapa de registradores do 9810, não confirmado no 9610).
- Sensores **0 e 2** respondem: 35,8 a 37,7 °C em 96 s, subindo devagar. Sensor 1: -242,5 (leitura inválida);
  3 a 7 sem leitura. Igual ao A50.
- `kern.hakios.thermal_max_mc` chega ao espaço de usuário.
- O desligamento por software (95 °C) não foi visto disparar.
