# Toque: testes no aparelho

Driver: `core/drivers/input/hakios.himax_tp.c`. Protocolo e ligações: [TOQUE.md](TOQUE.md). Interpretação dos 56 bytes
testada no computador: `core/tools/himax-report-test.sh`.

## Teste 2 (2026-12-28, barramento rápido e arraste): **arraste passou; checksum errado não caiu**
`cpus=1 tmu9610=3 tmu_log=5 himax=1 himax_steps=5 himax_div16=1 himax_scale=15 himax_lift=1 himax_trace=60`
([log](logs/2026-12-28-toque-3-console.log), 90 s; nada publicado). Quem testou deu como aprovado.

| Medido | Valor |
|---|---|
| `IICCON`, ICID | `af`, `0x83112a` |
| tempo por leitura | 2785 µs em média, 2893 no máximo (antes 18311) |
| leituras | 6920: 6351 boas, 569 com checksum errado (8,2%), 6 delas com cauda vazia; 0 zeradas, 0 ESD |
| transferências com falha | 0 de 20763 |
| toques | 43 até os 90 s, um dedo por vez; arrastes até as bordas, o mais longo de 5084 ms |
| `no report for 1000 ms` | não apareceu |

- O critério "menos que 5,5%" **não passou**. Os dois testes não tiveram os mesmos gestos, então as taxas não se comparam bem.
- Dedo parado por 3 s não aparece no log (os contatos sem MOVE duram perto de 100 ms): **não verificado**.
- A conta dos dois tempos (18311 e 2785 µs, divisores 2048 e 256) dá PERI perto de 67 MHz, SCL perto de 265 kHz e
  uns 0,57 ms fixos por leitura. **Conta, não medida.** O driver ocupa uns 22% de um núcleo (2,8 ms a cada 13 ms).
- O pânico no fim (`initproc failed to start`) vem depois dos 90 s do teste, do userspace, não do toque.

### Checksum errado no barramento rápido
As 8 leituras guardadas (`himax_bad`) têm todas o mesmo formato: X e Y plausíveis do dedo 0, `FF` nos outros pontos,
largura 41 a 43, um dedo em `f1`, e a soma abaixo de zero por pouco (de −8 a −17, módulo 256).

- **Medido:** nenhum `FF` nem zero corrompido. Não parece ruído do barramento mais rápido.
- **Hipótese forte:** o chip troca o relatório no meio da leitura: os pontos são do quadro antigo e o byte 55 é do
  novo. Todas as 8 são de um arraste para a direita (X crescendo, cerca de 1 px/ms), e a diferença é do tamanho do
  avanço de X num quadro, com o sinal esperado.
- **Não verificado:** não há amostra de arraste para a esquerda, onde a hipótese prevê soma **acima** de zero.
- Efeito: a leitura é descartada e a seguinte vem uns 13 ms depois. Nenhum contato partido foi visto com certeza.

### Próximas mudanças sugeridas (não feitas)
1. Com checksum errado, reler **uma vez** na hora, e continuar descartando o que não soma. Contar quantas releituras
   dão certo: isso também testa a hipótese.
2. Comparar com `himax_irq=1` (ler quando o pino está baixo), que pode começar a leitura logo depois do quadro novo.
3. Guardar leituras ruins de gestos diferentes (hoje as 8 se esgotam no primeiro arraste).
4. Dedo parado por 3 s e dois a cinco dedos juntos, já em `himax_steps=6`.

Próxima imagem, para publicar (etapa 6): `himax=1 himax_div16=1 himax_scale=15 himax_lift=1`. Isso **ainda não destrava
o iOS**: falta o userspace que lê a fila.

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
  levantar atrasado de 1 s. Há uma amostra só; o teste 2 guardou 8 diferentes (abaixo do teste 2).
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
