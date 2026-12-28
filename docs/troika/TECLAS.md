# Teclas no troika

Estado em 2026-12-27: **as três teclas funcionam no aparelho, no kernel.** O iOS ainda não as recebe (falta o
userspace). Driver: `core/drivers/input/hakios.exynos_keys.c`, com `exynos_keys=2` (o mesmo do A50), já no defconfig.
Ele só lê os registradores: não muda nenhum pino.

| Tecla | Pino | Registrador |
|---|---|---|
| volume+ | gpa1-5 | `DAT` 0x11850044, bit 5 |
| volume- | gpa1-6 | bit 6 |
| power | gpa1-7 | bit 7 |

O pino lê 0 com a tecla apertada.

## Confirmado no aparelho

Uma execução, imagem `13f71daee47fcba460f0f81167332b663e48257b349b0b9396eb0a8664847377`, dois núcleos, kernel
`g9f9d3302`. [Log](logs/2026-12-27-teclas-console.log).

| O quê | Evidência no log |
|---|---|
| os três pinos entram como `CON 0 (input)`, soltos | linhas `bank 0x40 pin 5/6/7, CON 0 (input), released` (5,84 s) |
| pinos e nomes certos | `volume-up`, `volume-down` e `power` geram `down`/`up` (nomes conferidos por quem apertou) |
| 19 apertos, 19 solturas, sem evento sobrando | volume+ 5, volume- 8, power 6, de 20,6 s a 95,5 s |
| o resumo de um minuto bate | `presses power 6, volume-up 5, volume-down 5` (66,2 s) |
| nenhuma repetição por contato | menor aperto 99 ms; menor intervalo entre soltar e apertar a mesma tecla 359 ms |
| a sondagem não atrapalhou o resto | temperatura máxima 38,8 °C; o segundo núcleo entrou em 33,7 s |

O fim do log é um `panic ... initproc failed to start ... exit status 0` aos ~96 s: é o `hello` saindo, não as teclas.

## Não testado

- Power segurado por 6 s (volta ao loader).
- Os dois volumes juntos (`both volume keys held`).
- Tecla segurada: o aperto mais longo foi de 239 ms.
- Qualquer combinação de teclas, e tecla já apertada no início.
- Um núcleo (`cpus=1`), e 4, 7 ou 8 núcleos com as teclas sendo apertadas.
- Entrega a um programa: nada leu `/dev/hakios-touch`.

## Como o driver se comporta (lido no código)

- **Debounce:** lê a cada 10 ms e aceita a mudança quando duas leituras seguidas concordam: 10 a 20 ms de atraso.
  Um pulso que só uma leitura vê é ignorado. O log não mostra o que foi filtrado; não há motivo para mudar.
- **Repetição:** só há `down` e `up`. Segurar não gera eventos: a repetição do volume fica com o iOS (não visto aqui).
- **Tecla presa no início:** só vale depois de ser vista solta uma vez.
- **Power por 6 s:** chama `loader_return()`.
- **Dois volumes por 0,7 s:** troca `kern.hakios.orientation`; os dois `down` também vão para a fila. É um arranjo do
  A50, sem acelerômetro.

## O que falta para o iOS receber as teclas

1. **Armazenamento:** o sistema (`system_apfs=ufs_system_b`) e o `/private/var` montados. Estado em [UFS.md](UFS.md).
2. **Userspace com o `inject.c` no `backboardd`** (`etc/inject.conf`): ele lê `/dev/hakios-touch`, cria o serviço HID
   "HakiOS buttons" e envia power, volume+ e volume-. No código atual esse serviço só é criado **depois** que o da
   tela de toque é criado com sucesso.
3. **Toque** ([TOQUE-TESTE.md](TOQUE-TESTE.md)): não há quarta tecla (o "home" do S9 é a Bixby), então voltar à tela
   inicial e desbloquear dependem do gesto na tela.
4. Conferir no aparelho, nesta ordem: volume curto (aparece o indicador), volume segurado (repete), power curto
   (apaga e acende), power + volume+ (captura de tela), power + volume segurados (desligar/SOS).

Ao apagar a tela, lembrar que o toque pode perder energia junto ([TOQUE.md](TOQUE.md)); o power é o caminho de volta.

## Pendências sugeridas (nenhuma feita)

O driver é o mesmo do A50: cada mudança precisa manter o comportamento dele.

| Pendência | Por quê | Sem regressão |
|---|---|---|
| **Antes de ligar a escrita no UFS com `/private/var`:** o power de 6 s deve chamar `hakios_var_save_on_return()` antes de `loader_return()` | hoje ele pula o sync que o gesto dos cinco dedos (`hakios.input.c`) e o fim do tempo fazem; as últimas escritas podem se perder | a função não faz nada sem partição liberada para escrita |
| Descartar a fila quando o `inject.c` abrir `/dev/hakios-touch` | apertos feitos durante o boot ficam na fila (512 registros) e chegariam atrasados ao iOS. Hipótese pelo código | não descartar o que o `rwtouch` grava para testes; conferir no QEMU |
| Decidir os gestos do driver quando o iOS rodar | 6 s de power e os dois volumes podem colidir com desligar/SOS e captura do iPhone X | deixar como está até ver no aparelho; se mudar, por boot-arg, com o padrão atual |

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

    exynos_keys: power: bank 0x40 pin 7, CON 0 (input), released
    exynos_keys: volume-up: bank 0x40 pin 5, CON 0 (input), released
    exynos_keys: volume-down: bank 0x40 pin 6, CON 0 (input), released
    exynos_keys: watching every 10 ms: power is the side button
    exynos_keys: volume-up down
    exynos_keys: volume-up up
    exynos_keys: volume-down down
    exynos_keys: volume-down up
    exynos_keys: power down
    exynos_keys: power up

`CON f (interrupt)` também vale. Depois de um minuto sai um resumo com o número de apertos de cada tecla. As linhas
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
