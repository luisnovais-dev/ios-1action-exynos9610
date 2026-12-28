# Toque: testes no aparelho

Driver: `core/drivers/input/hakios.himax_tp.c`. Protocolo e ligações: [TOQUE.md](TOQUE.md). Interpretação dos 56 bytes
testada no computador: `core/tools/himax-report-test.sh`.

## Próximo teste (teste 2: barramento rápido e arraste)
Ainda **não rodado**. Como em [BOOT.md](BOOT.md) (só pela RAM, nunca `fastboot flash`). Argumentos dados ao
`mkimage.sh` substituem os do defconfig:

    cd core
    make loader-open && make troika_defconfig && LC_ALL=C make kernel
    make hello SHELL=/bin/bash
    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika.img \
        cpus=1 tmu9610=3 tmu_log=5 himax=1 himax_steps=5 himax_div16=1 himax_scale=15 himax_lift=1 himax_trace=60
    fastboot boot xnu-troika.img

`himax_steps=5` não publica nada. São cerca de 90 s; filme a tela. Depois de `step 5`:
1. três dedos **parados** por 3 s cada (um de cada vez);
2. dez toques curtos no meio da tela;
3. arrastes lentos, sem levantar: de cima a baixo, da esquerda à direita e nas duas diagonais.

| No log | Passa quando | Se não |
|---|---|---|
| `IICCON` no passo 3 | o bit 0x40 (divisor 512) está zerado, `IICCON af` | a imagem não levou `himax_div16` |
| `ICID 0x83112a` | responde como antes | falha de I2C: tirar `himax_div16` e usar `himax_scale=1` (metade do tempo atual) |
| `a read takes N us on average` | perto de 2300 (antes 18311) | anotar: dá o clock real do PERI |
| `wrong checksum (M with an empty tail)` | menos que os 5,5% de antes | se não cair, o tempo de leitura não é a causa; guardar as linhas `wrong checksum` |
| `contact: ... 3000 ms` nos dedos parados | um só contato por dedo | vários de ~1000 ms: o chip não repete o dedo parado e o limite de 1 s está curto |
| `contact: ... N moves` nos arrastes | um contato por arraste, origem e fim coerentes | arraste partido: anotar o tempo e o `no report for` perto |
| `no report for 1000 ms` | não aparece | o levantar do dedo não foi lido |

Passando o teste 2: `himax=1 himax_div16=1 himax_scale=15` (etapa 6, publica em `/dev/hakios-touch`; cinco dedos por
1,5 s voltam ao loader). Isso **ainda não destrava o iOS**: falta o userspace que lê a fila.

## Teste 1 (2026-12-27, 21:11): **o toque lê**
Imagem `e8fbe7d5411fde15353b306493e8197e8931196373de838a15618c4986eefbbe` (kernel do 5c6af6f,
`himax=1 himax_steps=5 himax_trace=40 cpus=1`). [Log](logs/2026-12-27-toque-1-console.log), lido no TWRP.

- `ICID 0x83112a` sem pulso de reset; nenhum firmware enviado.
- Cantos: sup. esq. 126,239; sup. dir. 982,148; inf. dir. 944,2358; inf. esq. 129,2404. **0,0 é o canto superior
  esquerdo**, sem eixo trocado ou invertido.
- 26 toques em 90 s; 0 de 9465 transferências com falha; 0 ESD; 0 relatórios zerados.
- Cada leitura: 18311 µs.
- 174 de 3154 leituras com checksum errado (5,5%): 144 até os 30 s, 30 entre 30 e 60 s, nenhuma depois (sem toques).
- Os contatos curtos nas bordas entre 44 e 48 s foram propositais (confirmado por quem testou). `himax_trace=40`
  cortou em 47,7 s: **arraste não verificado**.

### Checksum errado: o que se sabe
A única leitura ruim guardada (14,9 s, levantar do primeiro toque):

    00 7e 00 ef ff ff ... ff 37

- **Medido:** `00 7e 00 ef` é X=126, Y=239, a posição daquele toque. Os outros 52 bytes são o relatório vazio, com o
  checksum dele (`37`). A soma falha só pelos 4 bytes velhos.
- **Medido:** dois toques (464,98 e 508,114) passaram 1 s sem nenhum relatório bom e foram soltos pelo limite.
- **Hipótese:** ao levantar o dedo, o relatório novo não cobre os 4 primeiros bytes (ou o chip o reescreve durante a
  leitura de 18 ms) e às vezes fica assim até o toque seguinte. Explicaria os erros concentrados nos toques e o
  levantar atrasado de 1 s. Há uma amostra só; o teste 2 guarda até 8 diferentes (`himax_bad=N`).
- `himax_lift=1` (novo, desligado por padrão) aceita a leitura com essa cauda vazia como "nenhum dedo". A contagem
  `with an empty tail` sai com ou sem a opção.

### Tempo por leitura: o que se sabe
- São 65 bytes no fio (585 bits). Em 18,3 ms isso dá SCL de uns 32 kHz, ou seja, PERI perto de 66 MHz com o
  divisor 512 × 4 (**conta, não medida**).
- Com `himax_div16=1 himax_scale=15` (PERI / 16 / 16): uns 260 kHz e 2,3 ms, abaixo dos 400 kHz do device tree.
- O driver espera o barramento ocupando o núcleo: hoje 18 ms a cada 28 ms (uns 65% de um núcleo; 1052 leituras em
  30 s confirmam o período). A 2,3 ms a cada 12 ms, uns 20%.

## Se não der certo

| O que se vê | O que quer dizer |
|---|---|
| `reset gpa1-3 LOW` no passo 1 | o bootloader deixou o chip em reset: o passo 4 dá o pulso |
| `the bus is busy: stopping` | pinos ou barramento: rodar `himax_steps=2` e guardar as linhas |
| `the id cannot be read (I2C step N ...)` | 2: sem ACK do endereço; 5: tempo esgotado |
| `the ICID answers but NO REPORT has come` | o chip não está varrendo. O driver não envia firmware; plano B em [TOQUE.md](TOQUE.md) |
| `asks for ESD recovery` | o chip pede reset; a recuperação (etapa 7) não foi escrita |

## Boot-args

| Argumento | Para quê |
|---|---|
| `himax=1` | liga o driver |
| `himax_steps=N` | para depois da etapa N (padrão 6) |
| `himax_irq=1` | lê só com o pino em nível baixo (padrão: leitura periódica) |
| `himax_ms=N` | período (10; 4 com `himax_irq=1`) |
| `himax_scale=`, `himax_div16=1` | divisor do barramento (padrão PERI / 512 / 4) |
| `himax_trace=N` | N primeiras amostras de dedo; também liga o resumo por contato |
| `himax_lift=1`, `himax_bad=N` | cauda vazia solta os dedos; quantas leituras ruins diferentes mostrar (8) |

Dedo parado não gera MOVE repetido. Com dedo na tela e 1 s sem relatório bom, o driver solta todos os dedos.

## Toques publicados (23:13): **passou**
Imagem `f4dc815cea03b457002026cf5b60d49df7f501151d3c243cd2befb985f736c40` (`cpus=1 himax=1 himax_trace=40`).
[Log](logs/2026-12-27-toque-2-console.log).

- `step 6: ... publishing to /dev/hakios-touch`; cinco dedos (0 a 4) lidos juntos.
- `--- 5 fingers held on the screen for 1500 ms: back to the loader ---`: o aparelho voltou.
- Isso prova a publicação na fila, **não** que o iOS receba os toques.
