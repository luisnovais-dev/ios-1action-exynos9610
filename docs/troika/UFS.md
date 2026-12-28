# UFS no troika

Estado em 2026-12-27: **leitura e autoteste de escrita passaram no aparelho** (resultados no fim). O texto antes deles é o
roteiro escrito para os testes.

O troika não tem UEFI, então não há serviço de blocos do loader: o kernel usa o próprio driver
(`core/drivers/storage/hakios.ufshc.c` e `hakios.ufs.c`), com `ufs_native=4 ufs_native_soc=exynos9610`, o mesmo
caminho do A50 (mesmo SoC, controlador em 0x13520000). O controlador é usado como o bootloader o deixou: sem reset,
sem link startup, sem mexer em PHY ou clocks. No fim, a lista de transferências original é devolvida.

## O que impede uma gravação

1. **Sem `ufs_native_write=`, o modo é somente leitura**, e `ufs_native_ro=1` vence qualquer `ufs_native_write=`.
   Nos dois casos a lista de comandos do controlador recusa todo dado em direção ao aparelho, antes de o driver
   assumir o controlador.
2. **Lista de permissão por nome** (`core/xnu/files/bsd/sys/hakios.ufs_guard.h`): só `userdata`, `USERDATA` (S9) e
   `darwin` (POCO), com maiúsculas e minúsculas exatas. `userdata_a` não vale.
3. **Lista de proibição**, conferida antes, com sufixos `_a`/`_b` e sem diferenciar maiúsculas: persist, persist2,
   efs, efsbk, modem, bootloader, utags, utagsBackup, proinfo, cid, hw, sp, boot, qualquer nome com `efs`, e as
   outras do arquivo.
4. **Janela do controlador:** um `WRITE` só passa dentro dos blocos da partição liberada. Unidade de boot ou
   protegida contra escrita não recebe janela.
5. Os dispositivos de bloco (`/dev/ufs_NOME`) nunca gravam. A exceção é o `/dev/ufs_userdata_data`, que só existe
   com a escrita ligada.

`system_b` e `boot_b` **não** estão liberadas para o kernel: quem as grava é o instalador, pelo TWRP
([INSTALACAO.md](INSTALACAO.md)).

Teste no computador dos itens 2 e 3: `core/tools/ufs-guard-test.sh`. Os itens 1, 4 e 5 não têm teste no computador;
a lista de comandos se testa sozinha no aparelho a cada início (linha `whitelist tried ... as it should`).

## Primeiro teste (somente leitura, só pela RAM)

Precisa do `ufs_native_ref_fnv` deste aparelho: `troika-install.sh --execute check-twrp` o mostra ([SONDA.md](SONDA.md)).
Ele identifica o aparelho: **não commitar nem publicar**. A imagem também não.

    cd core
    make loader-open
    make hello SHELL=/bin/bash
    make troika_defconfig && LC_ALL=C make kernel

Os argumentos dados ao `mkimage.sh` substituem os do defconfig, por isso `tmu9610=3 tmu_log=5` se repetem.

**Teste A: só olhar** (nenhum registrador do controlador é alterado, nenhum comando vai ao UFS):

    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-ufs1.img \
        cpus=1 tmu9610=3 tmu_log=5 ufs_native=4 ufs_native_soc=exynos9610 ufs_native_step=1
    fastboot boot xnu-ufs1.img

Só se o teste A terminar em `step 1 done`, o **teste B: ler as tabelas de partições**:

    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-ufs5.img \
        cpus=1 tmu9610=3 tmu_log=5 ufs_native=4 ufs_native_soc=exynos9610 ufs_native_ref_fnv=SEU_VALOR
    fastboot boot xnu-ufs5.img

O `mkimage.sh` acrescenta `ufs_native_ro=1`. **Não usar `fastboot flash`.** Se travar, segure o power.

## O que esperar no log

Na tela e no pstore ([BOOT.md](BOOT.md) diz como ler), nesta ordem:

| Linha (trecho) | Teste | Significado |
|---|---|---|
| `ufs: own: READ ONLY (ufs_native_ro=1)` | A, B | escrita recusada. **Se não aparecer, desligar** |
| `ufs: native: whitelist tried on ... as it should` | A, B | a lista de comandos se conferiu (`WRONG`: parar) |
| `ufs: own: exynos9610: step 1 of 5` | A | |
| `ufs: own: exynos9610 controller at 13520000: CAP ..., HCE ..., HCS ...` | A, B | o controlador responde |
| `ufs: own: step 1 done: looked, nothing changed` | A | pode passar ao teste B |
| `ufs: own: layout read: FNV-1a X, the host's ufs_native_ref_fnv= X` | B | os dois valores iguais |
| `ufs: own: layout read: ... THE SAME as the loader's` | B | descritores certos e aparelho certo ("loader's" é a referência) |
| `ufs: own: LUN 0: GPT right (...)` | B | a tabela foi lida e os CRCs conferem |
| `ufs: own: N partitions on M logical units as /dev/ufs_NAME ...` | B | **objetivo** |
| uma linha por partição (`persist`, `system_b`, `userdata`, ...) | B | `userdata` deve ter 29046503 blocos (SONDA.md) |

Depois o `hello` roda e o aparelho reinicia como no primeiro boot.

## Se falhar

| O que se vê | Causa provável |
|---|---|
| trava depois de `step 1 of 5`, sem a linha do controlador ou no meio dos registradores | clock ou energia do UFS desligados pelo bootloader da Motorola |
| `ufs: own: not used: enabled, but no device present or the transfer list not ready` (ou `not enabled ...`) | o bootloader não deixou o UFS pronto; precisaria de inicialização que este driver não faz |
| `the layout read ... failed` | tamanho da entrada PRDT: tentar outra imagem com `ufs_native_prd=128` (FMP ligado) |
| `NOT THE SAME as` com FNV diferente | referência errada (outro aparelho, ou a tabela mudou): rodar `check-twrp` de novo |
| `no partitions read: ...` | a linha diz qual conferência da GPT falhou |

Em todas essas falhas a lista original é devolvida e nada é gravado. Se aparecer `UEFI's list is NOT back`,
reinicie pelo power.

## Como a escrita seria ligada (não fazer antes do teste B passar)

Argumentos, além dos do teste B:

    ufs_native_ro=0 ufs_native_write=userdata

- `ufs_native_ro=0` é necessário porque o `mkimage.sh` acrescenta `ufs_native_ro=1` quando o argumento não é dado.
- A primeira escrita deve ser o autoteste: acrescentar `ufs_native_test=1`. Ele confere as recusas e grava um
  padrão no começo, no meio e no fim da partição liberada, relê e devolve o que havia. **Isso grava em
  `userdata`**: só depois de o Android poder ser perdido.
- Para `/private/var`: `ufs_native_data=1 var_hfs=ufs_userdata_data`, com o volume já gravado pelo instalador.
- O sistema iOS vem de `system_apfs=ufs_system_b` (só leitura).
- O instalador recusa uma imagem com `ufs_native_write=` sem `--allow-disk-write`.
- A linha de comando do XNU guarda cerca de 607 caracteres: conferir o que o `mkimage.sh` imprime.

Não conferido no troika: se `ufs_native_slots` maior que 1 funciona (o padrão é 1), a escrita em si, e o
`SYNCHRONIZE CACHE` no fim.

## Resultado no aparelho (21:25 e 21:28): **A e B passaram, sem gravar nada**
- A (`b8af0692…`): `step 1 done: looked, nothing changed` ([log](logs/2026-12-27-ufs-a-console.log)).
- B (`3de2ec6d…`): descritores iguais aos do bootloader (0 de 8192 bytes), GPT certa, 42 partições, `userdata` com
  29046503 blocos, `0 writes, 0 bytes written` ([log](logs/2026-12-27-ufs-b-console.log)).
- Os logs publicados não têm o `ufs_native_ref_fnv`.

## Autoteste de escrita (21:32): **PASSOU**
Imagem `7c84e00414246f87f07c8e77f0283a6eb40eca34dbd98986dcc2e45bab7d7328` (`ufs_native_ro=0 ufs_native_write=userdata
ufs_native_test=1`). [Log](logs/2026-12-27-ufs-escrita-console.log). `ufs-guard-test.sh` antes: 67 conferidos, 0 erros.

- 47 recusas como esperado: todas as outras partições (na camada de partições) e, no controlador, o bloco antes e
  depois de `userdata`, a outra unidade e o cabeçalho GPT.
- 64 KB no começo, no meio e no fim de `userdata`: gravados, relidos iguais e restaurados. 393216 bytes, 0 erros,
  `SYNCHRONIZE CACHE: 0`.
- O Android iniciou normalmente depois.
