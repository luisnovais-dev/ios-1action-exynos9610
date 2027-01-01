# Áudio, vibração e lanterna: fila da primeira sessão no aparelho (2026-12-31)

Os testes 1 a 6 rodaram no aparelho em 2026-12-31 (resultado no fim desta página); o nível 3 no iOS não rodou. Este roteiro substitui o da branch `claude/troika-vibracao` (2026-12-29),
que testava vibração e lanterna nas imagens de 2026-12-28: aquelas imagens são anteriores às correções da
revisão off-line de 2026-12-31 ([PERIFERICOS.md](PERIFERICOS.md)) e **não devem ser usadas**. Regras comuns:
[sessoes/README.md](sessoes/README.md); hardware, pinos e limites: [PERIFERICOS.md](PERIFERICOS.md). A sessão rodou na vez dela na fila do aparelho, um teste por vez.

## Remontar as imagens (antes da sessão, no computador)

Kernel desta branch compilado (`make troika_defconfig && LC_ALL=C make kernel`, mais `make loader-open` e
`make hello`), imagens com `hello` como PID 1, teto de 120 s, `restart_to=fastboot` e `usb_gadget=5` em todas.
São imagens privadas (boot de fábrica e `ufs_native_ref_fnv` do aparelho): não publicar nem commitar. Registrar
o SHA-256 de cada uma ao montar, nesta página ou no log da sessão.

    cd core
    devices/troika/mkimage.sh -b /caminho/boot_stock.img -o xnu-troika-perif-audio1.img \
        restart_to=fastboot usb_gadget=5 troika_snd=1
    devices/troika/mkimage.sh -b /caminho/boot_stock.img -o xnu-troika-perif-vibra1.img \
        restart_to=fastboot usb_gadget=5 aw8695=1
    devices/troika/mkimage.sh -b /caminho/boot_stock.img -o xnu-troika-perif-lanterna1.img \
        restart_to=fastboot usb_gadget=5 s2mu106_torch=1
    devices/troika/mkimage.sh -b /caminho/boot_stock.img -o xnu-troika-perif-audio2.img \
        restart_to=fastboot usb_gadget=5 troika_snd=2
    devices/troika/mkimage.sh -b /caminho/boot_stock.img -o xnu-troika-perif-vibra2.img \
        restart_to=fastboot usb_gadget=5 aw8695=2
    devices/troika/mkimage.sh -b /caminho/boot_stock.img -o xnu-troika-perif-lanterna2.img \
        restart_to=fastboot usb_gadget=5 s2mu106_torch=2

O `s2mu106=1` já vai no defconfig. Conferir nos boot-args impressos pelo `mkimage.sh` que `restart_to=fastboot`
está lá antes de qualquer `fastboot boot`: sem ele, o reinício tenta o slot `b` e o aparelho entra em bootloop
([AGENTS.md](../../AGENTS.md)).

Imagens remontadas em 2026-12-31 a partir desta branch (`09abb8a`), kernel, loader e `hello` compilados na
mesma máquina do boot de fábrica, `restart_to=fastboot` conferido nos boot-args impressos de cada uma, copiadas
para a máquina do aparelho com SHA-256 idêntico dos dois lados. Cada uma tem 27.963.392 bytes. A sessão rodou em 2026-12-31 na vez dela na fila do aparelho, depois do modem.

| Imagem | SHA-256 |
|---|---|
| `xnu-troika-perif-audio1.img` | `2b631f5941d3893d0ead8fdcec218b92bf9cc61b6afea52e8112424a44ded151` |
| `xnu-troika-perif-vibra1.img` | `6073e30b7895647d327e56b76e2247fd66223fd5bc2d3c6e1ec01783205fcff6` |
| `xnu-troika-perif-lanterna1.img` | `7824737c46a20abddbdffae562c9751e66bde6d269f96b541c0171d68e06d410` |
| `xnu-troika-perif-audio2.img` | `5a33d0ff632701bc67d18c083232711ba8914fb8d7c808d67b087dc6a9287ac0` |
| `xnu-troika-perif-vibra2.img` | `b18281bd545caf2da4a21451d9c11fa8684f7ae2cec7c89621cbee26f32e01e9` |
| `xnu-troika-perif-lanterna2.img` | `cd559687379a6c461fed3bda6c0da743da8b5eed70eab8f154f8c922bb82e47d` |

## Ordem: um teste por vez, do menor risco para o maior

Antes de cada teste: `fastboot devices`, `fastboot getvar current-slot` deve ser `b` (se não for, parar e avisar
o mantenedor; não iniciar o Android, porque `userdata` é o `/var` do iOS), e conferir que ninguém lê a serial.
Capturar o log pela serial desde antes do `fastboot boot`. Volta em todos: `echo return > /dev/cu.usbmodem01`
assim que o marco aparecer, ou esperar o teto de 120 s, que volta ao fastboot sozinho pelo `restart_to=fastboot`.
Se um teste falhar, parar a fila naquele periférico, registrar o log e não passar ao nível seguinte dele; os
outros periféricos podem seguir.

### 1. Áudio nível 1: só leitura, nada escrito

- Objetivo: os blocos SPI mapeiam e os pinos estão como o device tree diz, sem tocar nos chips.
- Ação: `fastboot boot xnu-troika-perif-audio1.img`.
- Sucesso: linha `troika_snd: 1: gpg1 CON ... DAT ...; gpg3 CON ... DAT ...` e o `hello` no log.
- Falha: ausência da linha (driver não subiu) ou panic. Registrar e parar o áudio.

### 2. Vibração nível 1: ID do AW8695

- Objetivo: o chip responde no `hsi2c_6` depois do reset, sem vibrar.
- Ação: `fastboot boot xnu-troika-perif-vibra1.img`.
- Sucesso: `aw8695: 1: ID 0x95 (an AW8695)` e nenhum toque sentido.
- Falha: `no answer` (barramento, pinos ou alimentação) ou ID diferente de `0x95`. Se não responder, o próximo
  candidato é o `s2mu106-haptic` do device tree ([PERIFERICOS.md](PERIFERICOS.md)); não tentar o nível 2.

### 3. Lanterna nível 1: registradores do bloco de flash, só leitura

- Objetivo: o `i2c_1` da bateria sobe e o bloco de flash responde, sem acender nada. É o primeiro exercício da
  corrida do `i2c1_ready` corrigida em 2026-12-31: a thread da lanterna espera o barramento ficar pronto.
- Ação: `fastboot boot xnu-troika-perif-lanterna1.img`.
- Sucesso: seis linhas `s2mu106 torch: 1: register 0x.. = 0x..` (0x14, 0x54, 0x57, 0x5c, 0x5d e 0x5e), LED
  apagado o tempo todo, e as linhas da bateria (`s2mu106: cable:`) no mesmo log.
- Falha: `register ... not read` (conferir `s2mu106=1` e `s2mu106_cable` diferente de 0 nos boot-args) ou
  travamento logo no começo, que apontaria para a corrida de volta. Registrar o log inteiro.

### 4. Áudio nível 2: IDs dos dois chips

- Objetivo: CS35L41 e CS47L35 respondem fora do reset (dependem do LDO42 do PMIC); nada toca.
- Ação: `fastboot boot xnu-troika-perif-audio2.img`.
- Sucesso: `troika_snd: 2: CS35L41 OTP boot done after N ms`, `CS35L41 ID 0x35a40` e `CS47L35 ID 0x6360`.
- Falha: OTP `not done`, ID `0x0` ou tudo `0xff` (provável trilho desligado, não necessariamente chip morto) ou
  `the transfer did not finish`. Registrar valores exatos; não concluir morte do chip só por isso.

### 5. Vibração nível 2: um toque de 200 ms

- Objetivo: o motor vibra uma vez, nível 112, boost desviado, e para.
- Ação: `fastboot boot xnu-troika-perif-vibra2.img`, aparelho na mão ou sobre a mesa.
- Sucesso: `aw8695: 2: a 200 ms buzz`, um toque curto sentido, `aw8695: 2: stopped (ok)`.
- Falha: `a write failed`, toque que não para (mandar `return` na hora; o fim da execução segura o chip em
  reset) ou silêncio com `stopped (ok)`, que apontaria para F0/nível ou motor diferente do LRA_0832 suposto.

### 6. Lanterna nível 2: LED por 2 s a 50 mA por canal

- Objetivo: o LED acende pelo modo SYS e apaga, dentro dos limites de [PERIFERICOS.md](PERIFERICOS.md).
- Ação: `fastboot boot xnu-troika-perif-lanterna2.img`, olhando o LED do flash.
- Sucesso: as seis linhas do nível 1, `s2mu106 torch: 2: on for 2 s: written`, LED aceso cerca de 2 s,
  `s2mu106 torch: 2: off` e LED apagado.
- Falha: `on for 2 s: failed` ou `did not take` (escrita recusada; o driver para de escrever na execução), LED
  que não acende com `written` (modo/corrente/canal a rever) ou LED que não apaga (mandar `return`; o
  quiesce apaga e volta o modo a AUTO).

### 7. iOS nível 3: haptics e lanterna na Central de Controle

Só depois de os testes 5 e 6 serem vistos. Imagem do iOS da receita vigente com `aw8695=3 s2mu106_torch=3`
acrescentados, `restart_to=fastboot`, teto de 600 s; montar a partir das partes da imagem completa em uso, sem
trocar kernel, ramdisk ou loader além dos argumentos, e registrar o hash.

- Objetivo: o iOS vibra e acende a lanterna pelos `/dev/hakios-haptic` e `/dev/hakios-torch`.
- Ação: `fastboot boot` da imagem; no começo do boot o autoteste repete o toque de 200 ms e o LED de 2 s.
  Na tela inicial, toque longo num ícone (ou o teste de vibração do System Check) e o botão da lanterna na
  Central de Controle, ligando e desligando.
- Sucesso: `aw8695: 3: /dev/hakios-haptic` e `s2mu106 torch: 3: /dev/hakios-torch` no log; motor sentido com
  `hakios: audio: the actuator plays: ...` sem `(no /dev/hakios-haptic: not felt)`; LED aceso e apagado com
  `hakios: mediaserverd: the flashlight at 1000 of 1000` e depois `at 0 of 1000`, sem
  `(NOT TAKEN by /dev/hakios-torch)`.
- Falha: qualquer um dos parênteses acima, ausência das linhas de nível 3 ou do `flashlight at ...`. Registrar
  o log e parar antes de tentar remédios.

## Captura no Mac

Com o aparelho já no fastboot (porta serial ausente), para os testes de nível 1 e 2:

    LOG=/tmp/perif-teste.log
    : > "$LOG"
    ( while [ ! -e /dev/cu.usbmodem01 ]; do sleep 0.2; done; cat /dev/cu.usbmodem01 > "$LOG" ) &
    fastboot boot IMAGEM
    until grep -q 'MARCO' "$LOG"; do sleep 0.5; done
    echo return > /dev/cu.usbmodem01

`MARCO` é a última linha de sucesso de cada teste (`troika_snd: 1:`, `aw8695: 1: ID`, `s2mu106 torch: 1: register
0x5e`, `CS47L35 ID`, `aw8695: 2: stopped`, `s2mu106 torch: 2: off`). Uma leitura por vez da serial (parar o
`cat` antes de `usb-shot.py`). Guardar os logs fora do git; depois de anonimizar, ir para
`docs/troika/logs/` com `git add -f`. Atualizar [PERIFERICOS.md](PERIFERICOS.md), [ESTADO.md](ESTADO.md) e
esta página com o que foi visto no aparelho, o que só compila e o que não se sabe.

## Aceite

- [x] teste 1: linha `troika_snd: 1:` vista
- [x] teste 2: ID `0x95` visto, sem vibrar
- [x] teste 3: seis registradores lidos (LED apagado não confirmado por olho)
- [ ] teste 4: OTP done e IDs `0x35a40`/`0x6360` vistos
- [ ] teste 5: toque de 200 ms sentido e parado
- [ ] teste 6: LED aceso 2 s e apagado
- [ ] teste 7: haptic e lanterna do iOS sentidos/vistos
- [x] logs anonimizados commitados e docs atualizados

## Resultado da sessão de 2026-12-31

Sessão sem o mantenedor, só `fastboot boot` pela RAM, slot `b` conferido antes de cada teste e retorno ao
fastboot slot `b` entre eles, trava liberada ao fim com a ausência lida de volta. Logs anonimizados em
`logs/2026-12-31-perif-*.log`; os brutos ficam fora do git.

1. **Áudio nível 1, passou:** `troika_snd: 1: gpg1 CON 10000 DAT 31; gpg3 CON 10011 DAT 13`.
2. **Vibração nível 1, passou:** `aw8695: 1: ID 0x95 (an AW8695)`.
3. **Lanterna nível 1, passou:** seis registradores lidos, `0x14 = 0`, `0x54 = 0xe9`, `0x57 = 0xe9`,
   `0x5c = 0x6`, `0x5d = 0`, `0x5e = 0`, com as linhas `s2mu106: cable:` no mesmo log. É o primeiro exercício
   da corrida do `i2c1_ready` corrigida: a thread da lanterna esperou o barramento e leu sem travamento.
4. **Áudio nível 2, falhou:** `CS35L41 OTP boot done after 1 ms (IRQ1_STATUS4 0xffffffff)`,
   `CS35L41 ID 0xffffffff (0x35a40 expected)` e `CS47L35 ID 0xffff (0x6360 expected)`. IDs todos em `0xff`
   apontam trilho desligado ou barramento flutuando (o LDO42 é o candidato), sem concluir chip morto. A fila
   do áudio parou aqui; o próximo passo é provar a alimentação antes de repetir a sonda.
5. **Vibração nível 2, passou no log:** `aw8695: 2: a 200 ms buzz` e `aw8695: 2: stopped (ok)`. Se o toque
   foi sentido fica não sabido, porque a sessão foi sem o mantenedor.
6. **Lanterna nível 2, passou no log:** as seis linhas do nível 1, `s2mu106 torch: 2: on for 2 s: written` e
   `s2mu106 torch: 2: off`. Se o LED acendeu fica não sabido, pelo mesmo motivo.

Visto no aparelho: os marcos de log acima. Só compila: o nível 3 no iOS, que não rodou. Não sabido: toque
sentido, LED aceso, e todo o caminho de som e microfone.

## Próxima sessão do áudio: o trilho LDO42 (preparada em 2026-12-31; nível 3 rodou e falhou na leitura)

Causa provável dos IDs em `0xff`, por leitura e com confiança alta: o LDO42 estava desligado, porque nada
neste kernel o ligava e os drivers do fabricante ligam as alimentações antes de soltar o reset
([PERIFERICOS.md](PERIFERICOS.md)). Remontar pelo roteiro acima, com o kernel desta branch:
`xnu-troika-perif-audio3b.img` com `restart_to=fastboot usb_gadget=5 troika_snd=3 troika_pm=2` e
`xnu-troika-perif-audio4.img` com `restart_to=fastboot usb_gadget=5 troika_snd=4 troika_pm_write=1`,
registrando o SHA-256 de cada uma ao montar. Um teste por vez, slot `b` conferido antes, log serial desde
antes do `fastboot boot`, volta por `return` ou pelo teto de 120 s.

Imagens montadas em 2026-12-31 a partir desta branch (`1d70b85`), kernel, loader e `hello` compilados na
mesma máquina do boot de fábrica, `restart_to=fastboot usb_gadget=5` conferidos nos boot-args impressos de
cada uma, com retorno em 120 s, copiadas para a máquina do aparelho com SHA-256 idêntico dos dois lados.
Cada uma tem 27.963.392 bytes. Aguardam a vez na fila do aparelho; nada foi bootado na preparação.

| Imagem | SHA-256 |
|---|---|
| `xnu-troika-perif-audio3.img` | `fab23e224b9912ab2edd69dafc09a3ab7b2cf2ea09a79b2140e64f2ea696fea9` (**não usar**: sem `troika_pm=2`, o ACPM fica passivo e a leitura falha com `ENXIO`; ver o resultado do reteste abaixo) |
| `xnu-troika-perif-audio3b.img` | `5601dbcbc40c0aab6a2877b6ac28e3507c4c824274254caf8d440b12b900780b` |
| `xnu-troika-perif-audio4.img` | `8faec96af0055f0962f40b23382f669e75589e0f076d8f8ff222531d48866c6e` |

### Áudio nível 3: estado do trilho, só leitura

- Objetivo: saber se o LDO42 está ligado e em que tensão, sem escrever nada e sem soltar reset.
- Ação: `fastboot boot xnu-troika-perif-audio3b.img`.
- Sucesso: `troika_snd: LDO42 reads ..: on` ou `NOT on`, com o campo de tensão e os milivolts. Qualquer um
  dos dois é resultado válido: ligado a 1,8 V refuta a causa provável e manda rever SPI/reset; desligado
  ou em outra tensão a confirma o bastante para o nível 4.
- Falha: `no ACPM` ou `could not be read`. Registrar e parar o áudio; não passar ao nível 4.

### Áudio nível 4: trilho ligado a 1,8 V só durante a sonda

Só depois do nível 3 lido. Se o nível 3 mostrar o trilho ligado em outra tensão, não rodar: o driver se
recusa a tocar nele, e a decisão volta ao mantenedor.

- Objetivo: com o LDO42 a 1,8 V, os dois chips respondem aos IDs, e o trilho volta ao estado encontrado.
- Ação: `fastboot boot xnu-troika-perif-audio4.img`.
- Sucesso: `LDO42 reads ec: on` (ou já estava assim), `CS35L41 OTP boot done` com status diferente de
  `0xffffffff`, `CS35L41 ID 0x35a40`, `CS47L35 ID 0x6360` e, se foi ligado aqui,
  `LDO42 put back as found`.
- Falha: IDs ainda em `0xff` com o trilho lido ligado a 1,8 V (a causa passa a ser SPI, pinmux ou reset;
  registrar o log inteiro e parar), escrita recusada pelo bloqueio (`troika_pm: refused`, conferir os dois
  boot-args) ou leitura de volta diferente do escrito. Nada toca em nenhum caso.


## Resultado do reteste de 2026-12-31 (nível 3)

Sessão sem o mantenedor, só `fastboot boot` pela RAM, slot `b` conferido antes, retorno ao fastboot
slot `b` e trava liberada com a ausência lida de volta. Log anonimizado em
`logs/2026-12-31-perif-audio3.log`; o bruto fica fora do git. O hash da imagem conferiu antes do boot.

- **Áudio nível 3, falhou:** `troika_snd: LDO42's register could not be read (6)`, com o nível 1
  repetido no mesmo log (`gpg1 CON 10000 DAT 31; gpg3 CON 10011 DAT 13`) e o ACPM dizendo o canal do
  PMIC utilizável. Pelo roteiro, o áudio parou aqui e o nível 4 não rodou.
- Causa do erro, provada por leitura: o 6 é `ENXIO` de `hakios_acpm_request`, que recusa pedidos com o
  ACPM passivo; no troika o ACPM fica passivo sem `troika_pm` de nível 2 ou mais e sem
  `troika_pm_write=1` (`troika_places`), e a imagem do nível 3 não levava nenhum dos dois. A imagem do
  nível 4 leva `troika_pm_write=1`, mas rodá-la sem o nível 3 lido contrariaria este roteiro.
- Correção preparada em 2026-12-31, sem tocar no aparelho: imagem nova
  `xnu-troika-perif-audio3b.img` com `restart_to=fastboot usb_gadget=5 troika_snd=3 troika_pm=2`,
  boot-args conferidos nos impressos do `mkimage.sh`, retorno em 120 s, 27.963.392 bytes, SHA-256
  `5601dbcbc40c0aab6a2877b6ac28e3507c4c824274254caf8d440b12b900780b`, copiada para a máquina do
  aparelho com hash idêntico dos dois lados. A `audio3` antiga fica marcada como não usar na tabela
  acima. Fila repetida: `audio3b` primeiro, só leitura do trilho; só depois de lido, a `audio4` já
  pronta.
- O `troika_pm=2` é só leitura, provado por leitura do código: em `hakios.troika_pm.c`,
  `hakios_troika_pm_start` no nível 2 só chama `pmic_reads`, que lê o registrador 0 dos blocos do PMIC
  e os registradores de saída dos três bucks por `hakios_acpm_pmic_read` (pedido com a palavra de
  operação 0, que o bloqueio `hakios_troika_pm_check` deixa passar como leitura), e a tabela DVFS é
  lida da SRAM do APM; nenhum registrador do PMIC é escrito, só a fila e a caixa de correio do APM
  recebem o pedido. É esse nível que tira o ACPM do passivo (`troika_places` em
  `hakios.exynos_acpm.c`: `acpm_passive = level < 2 && allow != 1`). A `audio4` já leva
  `troika_pm_write=1`, que também tira o ACPM do passivo pela mesma linha, então a leitura interna
  dela não precisa de `troika_pm=2` junto e a imagem segue a mesma.

Visto no aparelho: a recusa `ENXIO` e o nível 1 repetido. Só compila: o nível 4. Não sabido: o estado
real do LDO42, que segue sem leitura, e se os chips respondem com o trilho ligado.

## Resultado do reteste repetido de 2026-12-31 (níveis 3b e 4)

Sessão sem o mantenedor, só `fastboot boot` pela RAM, trava das 22:38:47 às 22:39:03, slot `b`
conferido antes de cada boot e no retorno, trava liberada com a ausência lida de volta. Hashes das
duas imagens conferidos antes do primeiro boot. Logs anonimizados em
`logs/2026-12-31-perif-audio3b.log` e `logs/2026-12-31-perif-audio4.log`; os brutos ficam fora do git.

- **Áudio nível 3b, passou:** `troika_snd: LDO42 reads 2c: NOT on, voltage field 44: 1800 mV`. O
  trilho estava desligado, com o campo de tensão já em 1,8 V. Isso confirma a causa provável dos
  IDs todos em `0xff` da sonda de nível 2: sem alimentação, os dois chips flutuavam.
- **Áudio nível 4, parcial:** `LDO42 reads ec: on, voltage field 44: 1800 mV`, com leitura de volta,
  e o codec respondeu: `CS47L35 ID 0x6360 (0x6360 expected)`. O amplificador não:
  `CS35L41 OTP boot not done after 100 ms (IRQ1_STATUS4 0)` e `CS35L41 ID 0 (0x35a40 expected)`.
  Ao fim, `LDO42 put back as found (2c)`: o trilho voltou a desligado. Nada tocou.
- O que resta do amplificador não é mais o LDO42, que estava ligado e lido a 1,8 V durante a sonda:
  candidatos são o `VP`/`SPKVDD` (`V_SYS` fixo no device tree), o reset gpg3-3, o `spi_6`
  (pinmux/clock) ou a espera do boot OTP. Chip morto não se conclui.

Visto no aparelho: trilho desligado, trilho ligado a 1,8 V com leitura de volta, ID do CS47L35,
OTP e ID do CS35L41 em zero e devolução do trilho. Só compila: o nível 3 no iOS. Não sabido: por
que o CS35L41 não responde, toque sentido, LED aceso e todo o caminho de som e microfone.

## Próxima sessão do áudio: o relógio do spi_6 (preparada em 2026-12-31)

Causa provável do CS35L41 em zero com o LDO42 ligado, provada por leitura e ainda sem prova no
aparelho: o SCLK. A sonda deixava o divisor da CMU em 0 nos dois barramentos, um SCLK nominal de
50 MHz (200 MHz / 1 / 4; o log do nível 4 dizia `divider 0 (200 MHz / 1 = 200 MHz, SCLK a quarter
of it)`), contra o teto de 9,6 MHz do nó do CS35L41 e o de 11 MHz do CS47L35 no device tree do
fabricante (`exynos9609-robusta2_common.dtsi`, `spi-max-frequency`) e os 4 MHz que o driver do
fabricante usa para ler o OTP (`CS35L41_SPI_MAX_FREQ_OTP`). O codec respondeu mesmo assim; o
amplificador leu zeroes no OTP e no ID. O resto da sonda confere com o fabricante, linha a linha:
alimentações antes do reset e 15 ms de espera (o Madera pede 10 ms e a rampa do LDO42 é de
12 ms), reset gpg3-3 ativo em baixo com pulso de 2 ms e espera de 2 ms depois de soltar, pinos
gpp2-0..3 na função 2 com o chip-select em gpp2-3, modo SPI 0, formato de 32 bits de endereço com
o bit 31 de leitura e 16 de enchimento, `IRQ1_STATUS4` em `0x1001c` com o bit `0x02` de OTP
concluído polled por até 100 ms, ID em `0x0` e `VP` no `V_SYS` fixo de 4,2 V sempre ligado. Os
offsets dos divisores (`0x1804` do SPI0 e `0x180c` do SPI2 na CMU_PERI) conferem com a tabela CAL
do fabricante.

Correção, só compila até rodar: divisor 15 nos dois barramentos, SCLK nominal de 3,125 MHz
(200 MHz / 16 / 4), abaixo dos três tetos. Nada muda nos níveis nem nos boot-args: é a mesma sonda
de nível 4 com o relógio dentro do especificado, e o trilho continua devolvido ao estado
encontrado. Um boot só, na vez da fila, slot `b` conferido antes, log serial desde antes do
`fastboot boot`, volta por `return` ao marco ou pelo teto de 120 s:

    devices/troika/mkimage.sh -b /caminho/boot_stock.img -o xnu-troika-perif-audio5.img \
        restart_to=fastboot usb_gadget=5 troika_snd=4 troika_pm_write=1

- Objetivo: com o LDO42 a 1,8 V e o SCLK dentro do teto, o CS35L41 conclui o boot OTP e responde
  ao ID, e o trilho volta ao estado encontrado.
- Ação: `fastboot boot xnu-troika-perif-audio5.img`, com o hash conferido antes.
- Sucesso: `LDO42 reads ec: on`, `CS35L41 OTP boot done` com status diferente de `0` e de
  `0xffffffff`, `CS35L41 ID 0x35a40`, `CS47L35 ID 0x6360` e `LDO42 put back as found (2c)`.
- Falha: OTP e ID ainda em zero com o relógio corrigido e o trilho lido ligado (a causa passa a
  ser reset gpg3-3, `VP` ou os pinos do `spi_6`; registrar o log inteiro e parar o áudio, sem
  concluir chip morto), ou o codec deixar de responder com o relógio novo (registrar e rever o
  divisor do `spi_9` antes de qualquer outro boot). Nada toca em nenhum caso.

Imagem montada em 2026-12-31 a partir desta branch (`4c72e5c`), kernel, loader e `hello`
compilados na máquina do boot de fábrica, `restart_to=fastboot usb_gadget=5 troika_snd=4
troika_pm_write=1` conferidos nos boot-args impressos, retorno em 120 s, copiada para a máquina
do aparelho com SHA-256 idêntico dos dois lados: `xnu-troika-perif-audio5.img`, 27.963.392
bytes, SHA-256 `f30135077644d94fe1f40efbf4f82008acefda9932ebf0ae442cd2ecf256fb17`. Aguarda a vez
na fila do aparelho; nada foi bootado na preparação.
