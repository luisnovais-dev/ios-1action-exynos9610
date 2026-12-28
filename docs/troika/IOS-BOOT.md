# Primeiros boots do iOS no troika (2026-12-28)

**O SpringBoard iniciou e a maçã apareceu na tela, com 1 núcleo.** Não se viu tela de bloqueio nem tela inicial
registrada aqui, e nada se sabe sobre toque no iOS, `/private/var` no UFS ou estabilidade.

## Núcleos (decisão de 2026-12-28)

- Daqui em diante o iOS vai com **7 núcleos**: `cpus=7 bootcpu=4 psci_low=0xDA400000` (o vigia fica no núcleo 0).
- **8 núcleos** (`cpus=8 bootcpu=0`, sem vigia) só se os 7 ficarem estáveis com o iOS.
- Substitui a ordem anterior, "primeiro boot com 1 núcleo" ([DECISOES.md](DECISOES.md)), que foi cumprida: os dois
  boots abaixo usaram `cpus=1`. **O iOS ainda não rodou com 7 nem com 8.**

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
**fora da `main`**). O `restart_to=fastboot` está no branch `claude/volta-fastboot`, também fora da `main`.

## Relatado pelo usuário, sem log no repositório

- Segurar o power por 6 s levou o aparelho de volta ao **fastboot**.
- `system_b` foi gravado com `fastboot flash` e conferido por SHA-256.
- A gravação por `dd` via `exec-in` no TWRP **falhou**: a opção `conv=` está desativada ali, o `head -c` não passou de
  2 GB e o fim do arquivo foi cortado. **O instalador ([INSTALACAO.md](INSTALACAO.md)) precisa de correção.**
