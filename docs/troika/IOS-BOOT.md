# Primeiros boots do iOS no troika (2026-12-28)

**O iOS 16.5 iniciou no troika** no 2º boot: imagem `xnu-troika-ios2.img` (SHA-256
`33dcdf87a455b7173c4c6d93ee563ae6b481f2568ff9601d5942bac4933f1971`, guia no commit 80a43e0), 1 núcleo, renderização
por software (sem `gpu=` nos argumentos). O usuário confirmou na tela ("ios iniciou") e que o power acordou a tela.

Do log do 2º boot:

    [ ok ] mount a memory filesystem on /private/var
    [BootUI] removeOverlayWithAnimationSettings: Removing the overlay
    [Backlight] Setting CoreBrightness backlight factor:1.000000 with fade duration:0.185000
    [SystemShell] System shell "com.apple.springboard" finished startup after 38.07s.

## Tela inicial (observação do usuário)

<img src="img/ios-home.jpg" alt="Tela inicial do iOS 16.5 no Motorola One Action" width="280">

| Visto | |
|---|---|
| Certos | ícones, dock, relógio e data |
| Com defeito | o relógio da barra de status fica coberto pelo furo da câmera; os widgets Weather e Calendar saem em branco; o ícone de bateria aparece vazio |
| Não é do port | as listras na tela são defeito físico do painel deste aparelho |

A causa dos widgets em branco e da bateria vazia não foi investigada.

**Limites:** sem toque no iOS, sem GPU, `/var` na RAM (some no reinício). Estabilidade não se sabe.

## Núcleos (decisão de 2026-12-28)

- Daqui em diante o iOS vai com **7 núcleos**: `cpus=7 bootcpu=4 psci_low=0xDA400000` (o vigia fica no núcleo 0).
- **8 núcleos** (`cpus=8 bootcpu=0`, sem vigia) só se os 7 ficarem estáveis com o iOS.
- Substitui a ordem anterior, "primeiro boot com 1 núcleo" ([DECISOES.md](DECISOES.md)), que foi cumprida: os dois
  boots abaixo usaram `cpus=1`. **O iOS ainda não rodou com 7 nem com 8**; as imagens estão prontas (guia no commit 80a43e0) e não foram
  iniciadas.

## O que os logs mostram

Imagens pela RAM, argumentos entre outros `cpus=1 tmu_stop=85 usb_gadget=5 system_apfs=ufs_system_b
restart_to=fastboot`, `ufs_native_ro=1`. Os logs vieram pela USB e **não estão no repositório**: trazem o
`ufs_native_ref_fnv` e texto do sistema da Apple. Abaixo, só as linhas que sustentam cada afirmação.

| Boot | Kernel (`hakios_kver`, fim) | Resultado |
|---|---|---|
| 1º | `g1185f2cd-dirty` | o `launchd` subiu como PID 1 sobre `system_b` e recusou os jobs por permissão, `backboardd` e `SpringBoard` entre eles. Terminou com o power segurado |
| 2º | `g926b9906-dirty` | nenhuma recusa; `SpringBoard[8]` iniciado. Máximo lido 42,7 °C |

    -- the system image on /dev/ufs_system_b as the root --
    <Error>: Failed to bootstrap path: path = /redwood/LaunchDaemons/com.apple.SpringBoard.plist, error = 122: Path had bad ownership/permissions
    exynos_keys: the power key held for six seconds: back to the loader
    <Notice>: Successfully spawned SpringBoard[8] because system support

A primeira, a segunda e a terceira são do 1º boot; a quarta, do 2º. A maçã na tela é observação do usuário, não sai do
log. O log do 2º boot termina sem pânico registrado; como a execução acabou não se sabe por ele.

A correção das permissões é o commit 5859419 (`chmod -R go-w` no ramdisk, branch `claude/infallible-shamir-c5f969`,
já na `main`), assim como o `restart_to=fastboot`.

## 7 núcleos (uma execução completa)

Imagem `xnu-troika-ios2-7n.img` (SHA-256 `df7217af657b8d543b6bf3a2e3e060417c3909ce0953026d5eaeb5b22d9816a2`,
`cpus=7 bootcpu=4 psci_low=0xDA400000`), [log](logs/2026-12-28-ios4-7nucleos-usb.log):

- o `SpringBoard` terminou a inicialização em **20,90 s** (38,07 s com 1 núcleo); o usuário viu a interface desenhar
  muito mais rápido;
- os widgets Weather e Calendar desenharam ("No weather data", "Monday 28"), e o papel de parede apareceu;
- sensor de temperatura mais alto: 57 °C;
- um teste durante o boot mostrou `hw.ncpu 7` e `hw.activecpu 4`; a entrada dos 3 núcleos restantes **não aparece no
  log**;
- **com defeito:** texto de log desenhado por cima da tela inicial; relógio atrás do furo da câmera; sem toque (a imagem
  não liga o driver `himax`).

Uma tentativa anterior foi interrompida aos 14 s porque o power foi segurado por 6 s
([log](logs/2026-12-28-ios3-7nucleos-interrompido-usb.log)). Nessa vez o aparelho não caiu no fastboot: ficou
reiniciando, e o bootloader trocou o slot ativo para o `a`, onde recusa `fastboot boot`. `fastboot set_active b`
resolveu. Por que o reinício não caiu no fastboot não se sabe.

Logs com 1 núcleo: [1º boot](logs/2026-12-28-ios1-1nucleo-usb.log), [2º boot](logs/2026-12-28-ios2-1nucleo-usb.log).

## Com GPU: Mesa (Panfrost) na Mali-G72

Imagem `xnu-troika-ios3-7n-gl.img` (SHA-256 `dea6b929b40b249ffab9b71939ed6ec4fec5c1b2c9cf12743ff7d20b6c24f48c`,
7 núcleos, `mali=9 mali_troika=1`, GPU no clock do boot, 260 MHz). Uma execução:

- o `SpringBoard` terminou a inicialização em **13,94 s** (12,93 s na imagem igual sem GPU: a partida não ficou mais
  rápida; a fluidez não foi medida);
- o log mostra o CoreAnimation usando OpenGL ES 3.1 do Mesa 25.0.7, `Mali-G72 (Panfrost)`, fora da tela;
- nenhuma falha de GPU apareceu no log; sensor mais quente: 57 °C.

## Controlar o iOS pela USB, sem toque físico

Com `usb_gadget=5`, a porta `/dev/ttyACM0` aceita linhas de comando (lista completa: `help`). Testados em 2026-12-28
na imagem com GPU:

| Comando | O que aconteceu |
|---|---|
| `shot 3` (use `core/tools/usb-shot.py -n 3 -o tela.png`) | captura de 360×840 da imagem enviada ao painel, sem os defeitos físicos dele |
| `touch 614 710` (milésimos da tela) | tocou no ícone Settings: **os Ajustes abriram** |
| `swipe u 1 300` | a lista dos Ajustes rolou |
| `button home` | voltou à tela inicial |
| `return` | encerrou a execução; o aparelho voltou ao fastboot em cerca de 6 s (`restart_to=fastboot`) |

Uso:

    echo "touch 614 710" > /dev/ttyACM0
    python3 core/tools/usb-shot.py -n 3 -o tela.png --log usb.log

Só um programa pode ler a porta por vez: pare o `cat` do log antes do `usb-shot.py`. O console não alcança os sysctls
`kern.hakios.mali_*` (`EPERM`), então a carga da GPU não se lê por ele. As capturas não estão no repositório (mostram a
interface da Apple). Isto testa a entrada do iOS, **não** o driver de toque `himax`.

## Relatado pelo usuário, sem log no repositório

- Segurar o power por 6 s levou o aparelho de volta ao **fastboot**.
- `system_b` foi gravado com `fastboot flash` e conferido por SHA-256.
- A gravação por `dd` via `exec-in` no TWRP **falhou**: a opção `conv=` está desativada ali, o `head -c` não passou de
  2 GB e o fim do arquivo foi cortado. O instalador foi corrigido depois ([INSTALACAO.md](INSTALACAO.md)), sem uso no aparelho ainda.
