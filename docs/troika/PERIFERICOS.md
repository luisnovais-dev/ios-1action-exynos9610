# Lanterna, vibração e áudio

Estado em 2026-12-28: **só compilado. Nada disto rodou no aparelho.** Os três drivers ficam desligados sem o
boot-arg. Endereços e pinos vêm do device tree e dos drivers GPL do kernel da Motorola
(`vizPilot/kernel_motorola_exynos9610`, branch `twelve`), lidos como fatos, sem cópia.

| Periférico | Chip e barramento | Boot-arg | Driver |
|---|---|---|---|
| Lanterna | bloco de flash do S2MU106 (0x3D, `i2c_1` 0x13840000), canais 1 e 2 | `s2mu106_torch=1..3` (com `s2mu106=1`) | `drivers/camera/hakios.s2mu106_torch.c` |
| Vibração | AW8695 (0x5A, `hsi2c_6` 0x11D40000), reset em gpa2-5 | `aw8695=1..3` | `drivers/haptic/hakios.aw8695.c` |
| Chips de áudio | CS35L41 (`spi_6`, reset gpg3-3) e CS47L35 (`spi_9`, reset gpg3-2, enable gpg1-1) | `troika_snd=1..2` | `drivers/audio/hakios.troika_snd.c` |

## Limites de segurança

- Lanterna: no máximo 50 mA por canal (o padrão do Android), 30 s por vez, desliga acima de 45 °C de bateria e no
  fim da execução. O chip é também o carregador: só os registros 0x54, 0x57, 0x5C, 0x5D e 0x5E são escritos, pelo
  driver da bateria, que é dono do barramento.
- Vibração: nível de acionamento 112 (o do device tree), boost desviado, 2 s por vez, reset do chip no fim.
- Alto-falante: **nada toca**. O driver só lê o ID e devolve os chips ao reset. O limite de ganho terá de ser
  aplicado quando houver driver de reprodução.
- Não usar `vib=1` nem `torch=1` (pinos de outros chips neste aparelho).

## O que falta para haver som

O CS35L41 não é alimentado pelo SoC: no device tree, a ligação `codec-left-amp` vai do AIF2 do CS47L35 ao
amplificador. O caminho é ABOX → UAIF0 → CS47L35 (AIF1) → mistura no codec → AIF2 → CS35L41. Falta:

1. Confirmar no aparelho que os dois chips respondem (os dois dependem do LDO42 do PMIC).
2. ABOX no troika (`hakios.exynos_abox.c` tem o caso do 9610 do A50, com o alto-falante na UAIF2).
3. Codec: FLL, rotas e AIF1/AIF2. O `hakios.cs47l93.c` do S9 é da mesma família e serve de base.
4. Amplificador: PLL, boost (o device tree dá 4,5 A de pico, 1 µH, 15 µF), ganho limitado e o
   `hakios.guard.c`, porque o DSP de proteção do chip não vai rodar.
5. Microfone: o codec (entradas IN1/IN2 e MICBIAS) e a captura do ABOX.

O aparelho também tem um `s2mu106-haptic` no device tree. Se o AW8695 não responder, é o próximo a testar.

## Teste no aparelho

Uma imagem por periférico, `hello` como PID 1, por `fastboot boot`, com `restart_to=fastboot` e
`usb_gadget=5`, 120 s. São geradas com `devices/troika/mkimage.sh` e não são publicadas.

| Imagem | SHA-256 | O que observar |
|---|---|---|
| `xnu-troika-perif-lanterna.img` | `b2bbb7d36c22a28979b05233159351c50787113763b56a575542b5399d8d202c` | LED aceso 2 s; linhas `s2mu106 torch:` |
| `xnu-troika-perif-vibra.img` | `06bb767afb7a256680cd04b6aa763b25d0e5f5a1492f654699f260263103670d` | um toque de 200 ms; linhas `aw8695:` com `ID 0x95` |
| `xnu-troika-perif-audio.img` | `21ddf93045fada0a0754be7fdb51e3f735c715774c7696cbf8857ee1b421adf1` | linhas `troika_snd:`; IDs `0x35a40` e `0x6360` |

Nível 3 de lanterna e vibração cria `/dev/hakios-torch` e `/dev/hakios-haptic` para o iOS; usar só depois de o
nível 2 ser visto.
