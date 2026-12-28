# Toque: primeiro teste no aparelho

Driver: `core/drivers/input/hakios.himax_tp.c` (plano em [TOQUE.md](TOQUE.md)). Em 2026-12-27 o kernel do troika
compilou com ele e a interpretação dos 56 bytes passou no computador (`core/tools/himax-report-test.sh`).
**No aparelho: a leitura funciona (etapa 5); a publicação (etapa 6) não foi testada.** Resultado no fim.

## Gerar e rodar
Como em [BOOT.md](BOOT.md) (só pela RAM, nunca `fastboot flash`), com os boot-args do toque. Argumentos dados ao
`mkimage.sh` substituem os do defconfig, por isso o `cpus=1`:

    cd core
    make loader-open && make troika_defconfig && LC_ALL=C make kernel
    make hello SHELL=/bin/bash
    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika.img \
        cpus=1 himax=1 himax_steps=5 himax_trace=40
    fastboot boot xnu-troika.img

`himax_steps=5` lê e mostra os toques **sem publicar nada**. São cerca de 90 s (o tempo do `hello`): quando aparecer
`step 5`, toque os quatro cantos e arraste um dedo de cima a baixo. Filme a tela.

## O que esperar na tela e no log
Linhas começadas por `himax:`, no meio do texto do kernel. Depois do reinício, as mesmas saem no
`console-ramoops-0` pelo TWRP ([BOOT.md](BOOT.md), "Ler o log").

| Linha | Esperado |
|---|---|
| `step 1` e os registradores | `reset gpa1-3 high` |
| `step 2` | no `gpp1 CON`, os dois nibbles de baixo passam a `2` |
| `step 3` | `IICSTAT` sem o bit 0x20 (barramento livre) |
| `step 4`, `ICID 0x83112a: the HX83112A answers` | sem pulso de reset, imagem intacta |
| `a read of the event stack takes N us` | alguns milissegundos |
| `step 5: reading the event stack every 10 ms, publishing NOTHING` | |
| `the first good report: ...` | 56 bytes em hexadecimal |
| `finger 0 down at X,Y`, `moved`, `up` | X de 0 a 1080, Y de 0 a 2520; anotar em que canto fica o 0,0 |

A cada 30 s sai um resumo (leituras, relatórios bons, zeros, checksum errado, vezes que o pino foi visto baixo).

## Se não der certo

| O que se vê | O que quer dizer |
|---|---|
| `reset gpa1-3 LOW` no passo 1 | o bootloader deixou o chip em reset: anotar; o passo 4 dará o pulso |
| `the bus is busy: stopping` | pinos ou barramento: rodar `himax_steps=2` e guardar as linhas |
| `the id cannot be read (I2C step N ...)` | 2: sem ACK do endereço; 5: tempo esgotado (I2C_4 sem clock?) |
| `ICID 0x... not 0x83112a` | o barramento anda, a leitura não bate: guardar os bytes |
| `the ICID answers but NO REPORT has come` | o mais importante a distinguir. Se continuar mesmo tocando, o chip não está varrendo ou não tem firmware. **O driver não envia firmware**; o plano B é o `himax-hix83112a-hx83112a-0C00-208-troika.bin` do vendor (nunca commitar) |
| só `wrong checksum` | guardar a linha hexadecimal; tentar `himax_scale=7` (barramento mais lento) |
| `asks for ESD recovery` | o chip pede reset; a recuperação é a etapa 7, ainda não escrita |
| a imagem some ou pisca no pulso de reset | anotar: o pulso no toque perturba o painel |

## Depois

| Boot-args | Para quê |
|---|---|
| `himax=1 himax_trace=40` | etapa 6: publica em `/dev/hakios-touch`. Cinco dedos por 1,5 s voltam ao loader |
| `himax_irq=1` | lê só com o pino em nível baixo (se `pin seen low` indicar nível, não pulso) |
| `himax_ms=20` | lê menos vezes: a sondagem ocupa o único núcleo durante cada leitura |
| `himax_div16=1 himax_scale=15` | barramento mais rápido (PERI / 16 / 16); o clock do PERI não está confirmado |

A etapa 6 sozinha **não destrava o iOS**: este boot só leva o `hello`, sem o userspace que lê a fila (falta o
armazenamento).

## Escolhas que o plano não detalhava
- Dedo parado não gera MOVE repetido.
- Com dedo na tela e 1 s sem relatório bom, o driver solta todos os dedos.

## Resultado no aparelho (21:11): **o toque lê**
Imagem `e8fbe7d5411fde15353b306493e8197e8931196373de838a15618c4986eefbbe` (kernel do 5c6af6f, `himax_steps=5`,
`cpus=1`). [Log](logs/2026-12-27-toque-1-console.log), lido no TWRP.

- `ICID 0x83112a` sem pulso de reset; nenhum firmware enviado.
- Cantos tocados na ordem pedida: sup. esq. 126,239; sup. dir. 982,148; inf. dir. 944,2358; inf. esq. 129,2404.
  **0,0 é o canto superior esquerdo**, sem eixo trocado ou invertido.
- 26 toques em 90 s; 0 falhas de I2C; 0 ESD.
- 174 de 3154 leituras com checksum errado (5,5%), todas nos primeiros 60 s.
- Cada leitura leva 18 ms: caro para um núcleo só (ver `himax_div16` acima).
- `himax_trace=40` cortou as linhas em 47,7 s. Os contatos curtos ao longo das bordas entre 44 e 48 s foram toques
  separados, feitos de propósito (confirmado por quem testou). O arraste ainda não foi verificado no log: só há
  um `moved`.

### A melhorar
- [ ] 5,5% das leituras com checksum errado (174 de 3154), todas nos primeiros 60 s.
- [ ] Cada leitura leva 18 ms com um núcleo só: testar `himax_div16=1 himax_scale=15`.
- [ ] Repetir o arraste com `himax_trace` maior.
