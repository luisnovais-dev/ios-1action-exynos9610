# Teclas: primeiro teste no aparelho

Driver: `core/drivers/input/hakios.exynos_keys.c`, com `exynos_keys=2` (o mesmo do A50). Em 2026-12-27 o kernel do
troika compilou com ele. **Testado no aparelho: as três teclas funcionam** (no fim). O driver só lê os registradores: não muda nenhum pino.

| Tecla | Pino | Registrador |
|---|---|---|
| volume+ | gpa1-5 | `DAT` 0x11850044, bit 5 |
| volume- | gpa1-6 | bit 6 |
| power | gpa1-7 | bit 7 |

O pino lê 0 com a tecla apertada.

## Gerar e rodar

Como em [BOOT.md](BOOT.md) (só pela RAM, nunca `fastboot flash`). O `exynos_keys=2` já está no defconfig:

    cd core
    make loader-open && make troika_defconfig && LC_ALL=C make kernel
    make hello SHELL=/bin/bash
    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika.img
    fastboot boot xnu-troika.img

Se passar argumentos ao `mkimage.sh`, eles **substituem** os do defconfig: inclua `exynos_keys=2`, por exemplo
`cpus=2 bootcpu=2 psci_low=0xDA400000 tmu9610=3 tmu_log=5 exynos_keys=2`. A linha `mkimage.sh: boot-args:` deve
conter `exynos_keys=2`.

## Teste

O tempo é o do `hello` (cerca de 90 s). Filme a tela. Quando aparecer `exynos_keys: watching`, aperte e solte cada
tecla, uma de cada vez, com um segundo entre elas: volume+, volume-, power. Toques **curtos** no power.

## O que esperar no log (`grep exynos_keys`)

    exynos_keys: power: bank 0x40 pin 7, CON f (interrupt), released
    exynos_keys: volume-up: bank 0x40 pin 5, CON f (interrupt), released
    exynos_keys: volume-down: bank 0x40 pin 6, CON f (interrupt), released
    exynos_keys: watching every 10 ms: power is the side button
    exynos_keys: volume-up down
    exynos_keys: volume-up up
    exynos_keys: volume-down down
    exynos_keys: volume-down up
    exynos_keys: power down
    exynos_keys: power up

`CON 0 (input)` também está certo. Depois de um minuto sai um resumo com o número de apertos de cada tecla. As linhas
aparecem na tela, no meio do texto do kernel, e depois no `console-ramoops-0` pelo TWRP.

## Cuidados

| Ação | Efeito |
|---|---|
| power segurado por 6 s | o kernel volta ao loader, que reinicia o aparelho (de propósito) |
| os dois volumes juntos por 0,7 s | só muda `kern.hakios.orientation` (`both volume keys held`); sem efeito neste boot |
| power segurado por mais tempo | o PMIC pode reiniciar o aparelho por conta própria; o log em RAM pode se perder |

## Se não der certo

| O que se vê | O que quer dizer |
|---|---|
| nenhuma linha `exynos_keys` | imagem sem `exynos_keys=2` ou kernel antigo |
| `SOMETHING ELSE: not a key here` | o bootloader deixou o pino em outra função: anotar o valor de `CON` |
| `reads as held` sem ninguém apertar, sem `seen released` | o pino fica em 0: anotar; o mapa de pinos pode estar errado |
| `watching`, mas apertar não gera linha | pino errado ou sem pull-up: anotar qual tecla |
| nomes trocados (volume+ diz `volume-down`) | corrigir a tabela `keys_a50` para o troika |

As teclas vão para `/dev/hakios-touch`, mas este boot só leva o `hello`, que não lê a fila (falta o armazenamento).

## Resultado no aparelho (21:15): **as três teclas funcionam**
Imagem `13f71daee47fcba460f0f81167332b663e48257b349b0b9396eb0a8664847377` (dois núcleos).
[Log](logs/2026-12-27-teclas-console.log).

- Pinos e nomes certos: volume+ gpa1-5, volume- gpa1-6, power gpa1-7; `CON 0 (input)`.
- Cada aperto gerou `down` e `up`; no primeiro minuto: power 6, volume+ 5, volume- 5.
- Máximo de 38,7 °C. Não testados: power segurado por 6 s e os dois volumes juntos.
