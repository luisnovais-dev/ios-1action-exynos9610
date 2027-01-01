# Lanterna, vibração e áudio

Estado em 2026-12-31: **níveis 1 e 2 rodaram no aparelho** (sessão sem o mantenedor, só log): vibração e
lanterna passaram nos marcos de log, a sonda de áudio nível 1 passou e a de nível 2 leu IDs todos em `0xff`,
porque o LDO42 estava desligado, como o reteste do mesmo dia provou: com o trilho ligado a 1,8 V só durante
a sonda, o CS47L35 respondeu o ID `0x6360` e o CS35L41 seguiu em zero.
Toque sentido e LED aceso ficam não sabidos; o nível 3 no iOS só compila. Resultado teste a teste em
[VIBRACAO-LANTERNA-TESTES.md](VIBRACAO-LANTERNA-TESTES.md#resultado-da-sessão-de-2026-12-31). Os três drivers ficam desligados sem o
boot-arg. Endereços e pinos vêm do device tree e dos drivers GPL do kernel da Motorola
(`vizPilot/kernel_motorola_exynos9610`, branch `twelve`, commit `87c931b`), lidos como fatos, sem cópia; licenças
conferidas arquivo a arquivo em [REFERENCIAS.md](REFERENCIAS.md#áudio-vibração-e-lanterna-2026-12-31).

Revisão off-line de 2026-12-31 (branch `investigacao/audio-vibracao-lanterna`), antes do primeiro teste, corrigiu
defeitos provados por leitura: a corrida de publicação do `i2c1_ready` (store sem barreira, lido fora do
`chain_lock`: em ARM quem visse "pronto" podia ver o barramento ainda não publicado; agora release/acquire, e o
mesmo par no `leaving` e nos `ready` dos dois drivers); a lanterna sem o modo SYS do `FLED_CTRL0` que o Android
põe antes de acender por registrador (e volta a AUTO ao apagar) e com a máscara de corrente larga demais
(`0x3f` mexia no bit do timer de flash; a do chip é `0x1f`); a vibração com o F0 e o tempo de acionamento do
outro motor do driver do fabricante (170 Hz/`0x9a`, do LRA_0619; o compilado para este aparelho é o LRA_0832,
235 Hz/`0x73`), sem o filtro passa-baixas do `DATCTRL` e sem os períodos de freio do `BEMF_NUM`; e a sonda de
áudio lendo os IDs sem as esperas dos drivers do fabricante (boot OTP do amplificador, até 100 ms; janela de
boot do codec, 25 ms). Uma escrita curta em `/dev/hakios-torch` também lia nível não inicializado: agora
`EINVAL`. As imagens `perif-*` de 2026-12-28 são anteriores a estas correções: **não usar**; remontar pelo
roteiro de [VIBRACAO-LANTERNA-TESTES.md](VIBRACAO-LANTERNA-TESTES.md).

| Periférico | Chip e barramento | Boot-arg | Driver |
|---|---|---|---|
| Lanterna | bloco de flash do S2MU106 (0x3D, `i2c_1` 0x13840000), canais 1 e 2 | `s2mu106_torch=1..3` (com `s2mu106=1`) | `drivers/camera/hakios.s2mu106_torch.c` |
| Vibração | AW8695 (0x5A, `hsi2c_6` 0x11D40000), reset em gpa2-5 | `aw8695=1..3` | `drivers/haptic/hakios.aw8695.c` |
| Chips de áudio | CS35L41 (`spi_6`, reset gpg3-3) e CS47L35 (`spi_9`, reset gpg3-2, enable gpg1-1) | `troika_snd=1..4` | `drivers/audio/hakios.troika_snd.c` |

## Limites de segurança

- Lanterna: no máximo 50 mA por canal (o padrão do Android), 30 s por vez e no fim da execução. Desliga acima
  de 45 °C **quando a temperatura é conhecida**: hoje ela não é lida neste aparelho ([ESTADO.md](ESTADO.md)),
  então esse corte não protege ainda. O chip é também o carregador: só os registros 0x54, 0x57, 0x5C, 0x5D e
  0x5E são escritos, pelo driver da bateria, que é dono do barramento. Precisa de `s2mu106=1` com o barramento
  do cabo ligado (`s2mu106_cable` diferente de 0): sem ele, o `i2c_1` nunca é montado e a lanterna não lê nada.
- Vibração: nível de acionamento 112 (o do device tree), boost desviado, 2 s por vez, reset do chip no fim.
- Alto-falante: **nada toca**. O driver só lê o ID e devolve os chips ao reset. O limite de ganho terá de ser
  aplicado quando houver driver de reprodução.
- Não usar `vib=1` nem `torch=1` (pinos de outros chips neste aparelho).

## O que falta para haver som

O CS35L41 não é alimentado pelo SoC: no device tree, a ligação `codec-left-amp` vai do AIF2 do CS47L35 ao
amplificador. O caminho é ABOX → UAIF0 → CS47L35 (AIF1) → mistura no codec → AIF2 → CS35L41. Falta:

1. Alimentação provada em parte no aparelho em 2026-12-31. A causa dos IDs todos em `0xff` da sonda de
   nível 2 era o LDO42 desligado, porque nada neste kernel o ligava: no device tree do fabricante
   (`exynos9609-robusta2_common.dtsi`) ele alimenta o `VA` do CS35L41 e
   `AVDD`/`DBVDD1`/`DBVDD2`/`CPVDD1` do CS47L35, e `VP`/`SPKVDD` são o `V_SYS` fixo. O nível 3 com
   `troika_pm=2` leu `LDO42 reads 2c: NOT on, voltage field 44: 1800 mV` e o nível 4, só com
   `troika_pm_write=1` também, ligou a 1,8 V com leitura de volta (`reads ec: on`), repetiu a sonda e
   devolveu o trilho ao estado encontrado (`put back as found (2c)`). O codec respondeu
   `CS47L35 ID 0x6360`; o amplificador não: OTP não concluído em 100 ms com status 0 e
   `CS35L41 ID 0`. Causa provável do que resta, provada por leitura em 2026-12-31 e ainda sem prova
   no aparelho: o relógio do `spi_6`. A sonda deixava o divisor da CMU em 0, um SCLK nominal de
   50 MHz (200 MHz / 1 / 4, como o log dizia), contra o teto de 9,6 MHz do nó do CS35L41 no device
   tree do fabricante (o do codec é 11 MHz) e os 4 MHz que o driver do fabricante usa para ler o
   OTP; o codec respondeu mesmo assim, o amplificador leu zeroes. O resto confere com o fabricante:
   `VP` é o `V_SYS` fixo de 4,2 V sempre ligado, reset gpg3-3 ativo em baixo com pulso de 2 ms e
   espera de 2 ms, pinos gpp2-0..3 na função 2, modo SPI 0, endereços do ID (`0x0`) e do
   `IRQ1_STATUS4` (`0x1001c`, bit `0x02`) e a espera do OTP de até 100 ms. A correção divide os
   dois barramentos por 16 (SCLK nominal de 3,125 MHz, abaixo dos três tetos) e só compila até o
   próximo boot da fila em [VIBRACAO-LANTERNA-TESTES.md](VIBRACAO-LANTERNA-TESTES.md); se o
   amplificador seguir em zero, os candidatos passam a ser reset, `VP` e os pinos do `spi_6`, sem
   concluir chip morto. O bloqueio do `troika_pm` só
   abre esse registrador, nessa faixa de tensão, com os dois argumentos ([ENERGIA.md](ENERGIA.md)).
   Resultado e logs em [VIBRACAO-LANTERNA-TESTES.md](VIBRACAO-LANTERNA-TESTES.md).
2. ABOX no troika (`hakios.exynos_abox.c` tem o caso do 9610 do A50, com o alto-falante na UAIF2).
3. Codec: FLL, rotas e AIF1/AIF2. O `hakios.cs47l93.c` do S9 é da mesma família e serve de base.
4. Amplificador: PLL, boost (o device tree dá 4,5 A de pico, 1 µH, 15 µF), ganho limitado e o
   `hakios.guard.c`, porque o DSP de proteção do chip não vai rodar.
5. Microfone: o codec (entradas IN1/IN2 e MICBIAS) e a captura do ABOX.

O aparelho também tem um `s2mu106-haptic` no device tree. Se o AW8695 não responder, é o próximo a testar.

## Teste no aparelho

A fila curta, um teste por vez do menor risco para o maior (só leitura, IDs, toque, LED, iOS), com objetivo,
ação, sinal de sucesso, sinal de falha e volta ao fastboot, está em
[VIBRACAO-LANTERNA-TESTES.md](VIBRACAO-LANTERNA-TESTES.md). As imagens são remontadas lá com
`devices/troika/mkimage.sh`, `hello` como PID 1, `restart_to=fastboot` e `usb_gadget=5`, 120 s, e não são
publicadas (levam o boot de fábrica e o `ufs_native_ref_fnv` do aparelho). Os hashes das imagens de
2026-12-28 (`perif-lanterna` `b2bbb7d3…`, `perif-vibra` `06bb767a…`, `perif-audio` `21ddf930…`) são do kernel
anterior às correções de 2026-12-31 e ficam só como registro.

Nível 3 de lanterna e vibração cria `/dev/hakios-torch` e `/dev/hakios-haptic` para o iOS; usar só depois de o
nível 2 ser visto com o mantenedor (toque sentido e LED aceso), o que ainda não aconteceu.
