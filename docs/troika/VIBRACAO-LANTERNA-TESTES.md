# Vibração e lanterna: roteiro de testes (2026-12-29)

Nada disto rodou no aparelho ainda. As imagens e o roteiro estão prontos; a sessão de testes **aguarda autorização**
do mantenedor. Regras comuns: [sessoes/README.md](sessoes/README.md); hardware, pinos e limites:
[PERIFERICOS.md](PERIFERICOS.md).

## Imagens prontas

| # | Imagem | SHA-256 | O que é |
|---|---|---|---|
| 1 | `imagens-troika/xnu-troika-perif-vibra.img` | `06bb767afb7a256680cd04b6aa763b25d0e5f5a1492f654699f260263103670d` | `hello`, `aw8695=2`: ID e um toque de 200 ms |
| 2 | `imagens-troika/xnu-troika-perif-lanterna.img` | `b2bbb7d36c22a28979b05233159351c50787113763b56a575542b5399d8d202c` | `hello`, `s2mu106=1 s2mu106_torch=2`: LED por 2 s |
| 3 | `imagens-troika/vibra-lanterna/xnu-troika-ios-vibra-lanterna.img` | `c8d8ba95a991f750a7f7ca5b23421f7f8584f42698143569809a025005d044c9` | iOS da `completa-3` com `aw8695=3 s2mu106_torch=3` |

As imagens 1 e 2 são as já documentadas; os hashes conferem com [PERIFERICOS.md](PERIFERICOS.md). A 3 foi montada
em 2026-12-28 a partir das partes da `xnu-troika-completa-3.img` (kernel, ramdisk e loader idênticos; só os
argumentos mudam) e tem teto de 600 s (`loader_return_after=600`). O kernel já leva os dois drivers. As três levam
`restart_to=fastboot` e `usb_gadget=5`.

São imagens privadas (levam o `ufs_native_ref_fnv` do aparelho): não publicar nem commitar.

## Ordem e tempo

Uma sessão por vez; não rodar em paralelo com outro tópico. Antes de cada teste: `fastboot devices` e conferir que
ninguém lê `/dev/cu.usbmodem*`. Em todos, capturar o log pela serial e mandar `echo return > /dev/cu.usbmodem*` assim
que o marco esperado aparecer. Cada teste de nível 2 ocupa o aparelho por cerca de 20 s; o nível 3, pelo tempo do
boot do iOS mais as duas verificações manuais (uns 1 a 2 min no total). Todas voltam ao fastboot sozinhas no fim do
teto (120 s nas imagens 1 e 2; 600 s na 3).

### 0. Aparelho no fastboot

Conferir `fastboot getvar current-slot`: deve ser `b`. Se o aparelho estiver no iOS (porta serial presente), mandar
`echo return > /dev/cu.usbmodem01` e esperar o fastboot. Se o slot não for `b`, parar e avisar o mantenedor (não iniciar
o Android: `userdata` é o `/var` do iOS).

### 1. Vibração, nível 2 (`perif-vibra`)

1. Iniciar a captura da serial e `fastboot boot` a imagem 1.
2. Esperar no log, nesta ordem:
   - `aw8695: 1: ID 0x95 (an AW8695)`
   - `aw8695: 2: a 200 ms buzz`
   - `aw8695: 2: stopped (ok)`
3. Observar no aparelho um toque curto de 200 ms.
4. Mandar `return` para voltar ao fastboot (ou esperar os 120 s).

Falha: `no answer`, ID diferente de `0x95` ou `a write failed` no lugar de `stopped (ok)`. Parar e registrar o log; não
passar ao nível 3.

### 2. Lanterna, nível 2 (`perif-lanterna`)

1. Iniciar a captura e `fastboot boot` a imagem 2.
2. Esperar no log:
   - seis linhas `s2mu106 torch: 1: register 0x.. = 0x..` (registradores 0x14, 0x54, 0x57, 0x5c, 0x5d e 0x5e);
   - `s2mu106 torch: 2: on for 2 s: written`;
   - `s2mu106 torch: 2: off`.
3. Observar o LED do flash aceso por cerca de 2 s e apagado em seguida.
4. Mandar `return` (ou esperar os 120 s).

Falha: `not read`, `on for 2 s: failed` ou `did not take`; parar e registrar o log. Os limites de [PERIFERICOS.md](PERIFERICOS.md)
continuam valendo (50 mA por canal, 2 s).

### 3. iOS, nível 3: haptics e lanterna (imagem 3)

1. Iniciar a captura e `fastboot boot` a imagem 3.
2. No começo do boot, o driver repete o autoteste: 200 ms de vibração e 2 s de LED. No log, devem aparecer as linhas
   de nível 1 e 2 de `aw8695` e `s2mu106 torch` e depois:
   - `aw8695: 3: /dev/hakios-haptic`
   - `s2mu106 torch: 3: /dev/hakios-torch`
3. Quando a tela inicial aparecer:
   - **Vibração:** fazer um toque longo num ícone da tela inicial (ou acionar o teste de vibração do System Check).
     Observar o motor vibrar e, no log, `hakios: audio: the actuator plays: ... frames, peak ...` **sem** `(no
     /dev/hakios-haptic: not felt)`.
   - **Lanterna:** abrir a Central de Controle e tocar o botão da lanterna. Observar o LED acender e, no log,
     `hakios: mediaserverd: the flashlight at 1000 of 1000` **sem** `(NOT TAKEN by /dev/hakios-torch)`. Tocar de novo;
     o LED apaga e o log mostra `... at 0 of 1000`.
4. Mandar `return` ao terminar. O driver apaga a lanterna no fim da execução.

Falha: `no /dev/hakios-haptic`/`no /dev/hakios-torch`; `(no /dev/hakios-haptic: not felt)`; `(NOT TAKEN by
/dev/hakios-torch)`; ou ausência do `flashlight at ...`. Registrar o log e parar antes de tentar remédios.

## Captura no Mac

Com o aparelho já no fastboot (porta serial ausente), para os testes 1 e 2:

    LOG=/tmp/vibra-nivel2.log
    : > "$LOG"
    ( while [ ! -e /dev/cu.usbmodem01 ]; do sleep 0.2; done; cat /dev/cu.usbmodem01 > "$LOG" ) &
    fastboot boot IMAGEM
    until grep -q 'MARCO' "$LOG"; do sleep 0.5; done
    echo return > /dev/cu.usbmodem01

Usar `aw8695: 2: stopped` como `MARCO` no teste 1 e `s2mu106 torch: 2: off` no teste 2. Uma leitura por vez da serial
(parar o `cat` antes de `usb-shot.py`). Guardar os logs fora do git; depois de anonimizar, ir para
`docs/troika/logs/2026-12-29-...log` com `git add -f`. Atualizar [PERIFERICOS.md](PERIFERICOS.md), [ESTADO.md](ESTADO.md)
e esta sessão com o que foi visto no aparelho, o que só compila e o que não se sabe.

## Aceite

- [ ] imagem 1: ID `0x95` e toque de 200 ms sentidos
- [ ] imagem 2: LED aceso 2 s e apagado
- [ ] imagem 3: autoteste e haptic no iOS sentidos
- [ ] imagem 3: lanterna da Central de Controle acende e apaga
- [ ] logs anonimizados commitados e docs atualizados
