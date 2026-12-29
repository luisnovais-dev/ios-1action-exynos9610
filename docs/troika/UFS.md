# UFS no troika

Estado em 2026-12-27: **leitura e escrita passaram no aparelho** (testes A e B e o autoteste de escrita,
[resultados](#resultado-no-aparelho-2125-e-2128-a-e-b-passaram-sem-gravar-nada)). O iOS já usou `system_b` como raiz ([IOS-BOOT.md](IOS-BOOT.md)); `/private/var`
em `userdata` passou em 2026-12-28 ([INSTALACAO.md](INSTALACAO.md#privatevar-persistente)). A leitura foi medida em 2026-12-28 ([UFS-BENCH-RESULTADOS.md](UFS-BENCH-RESULTADOS.md));
o que falta está [aqui](#o-que-ainda-não-foi-exercitado).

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

Teste no computador dos itens 2 e 3: `core/tools/ufs-guard-test.sh`. Os itens 1 e 4 também rodam no QEMU ([teste](#teste-no-qemu)).
No aparelho, o item 1 apareceu nos testes A e B (`READ ONLY`) e os itens 2 a 4 no
[autoteste de escrita](logs/2026-12-27-ufs-escrita-console.log); a escrita por `/dev/ufs_NOME` (item 5) não foi tentada.
A lista de comandos também se testa sozinha a cada início (linha `whitelist tried ... as it should`).

## Teste no QEMU

`core/tools/ufs-qemu-test.py core/hakios-kernel` roda o driver do próprio kernel (o do troika serve) no `-device ufs`
do QEMU, num disco com GPT e partições com os nomes do aparelho: somente leitura, APFS montado de `ufs_system_b`,
escrita pedida em `persist`, `efs` e `system_b` (recusada), o autoteste de escrita, HFS+ em `/dev/ufs_userdata_data`
em dois boots e o bench com 1 e 4 slots e buffers de 64 a 256 KB. Depois de cada execução, tudo fora de `userdata`
tem de estar igual byte a byte. O QEMU não é o controlador do Exynos: não diz nada sobre velocidade, clocks ou o mapa
de memória sem cache.

## Primeiro teste (somente leitura, só pela RAM)

Precisa do `ufs_native_ref_fnv` deste aparelho: `troika-install.sh --execute check-twrp` o mostra ([SONDA.md](SONDA.md)).
Ele identifica o aparelho: **não commitar nem publicar**. A imagem também não.

    cd core
    make loader-open
    make hello SHELL=/bin/bash
    make troika_defconfig && LC_ALL=C make kernel

Os argumentos dados ao `mkimage.sh` entram por cima dos do defconfig, pelo nome (desde o commit 9729f3c).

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

## Como ligar a escrita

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

## O que os logs mostram

| Ponto | No log | Leitura |
|---|---|---|
| estado entregue pelo bootloader | `HCE 00000001, HCS 0000010f`, PHY ligado, coherency `0x311` ([A](logs/2026-12-27-ufs-a-console.log)) | o driver não precisa inicializar o UFS |
| descritores | PRDT de 16 bytes, 0 de 8192 bytes diferentes ([B](logs/2026-12-27-ufs-b-console.log)) | `ufs_native_prd=` não é necessário |
| energia do dispositivo | `bCurrentPowerMode 33: waking it` ([B](logs/2026-12-27-ufs-b-console.log)) | o `START STOP UNIT` é parte necessária do caminho |
| unidades | LUN 0 com a GPT (42 partições); LUN 1 e 2 são de boot, sem GPT | unidades de boot nunca recebem janela |
| devolução do controlador | lista de volta a `ff256000`; `completion 00000000 ... at the switch 00000001, NOT AS IT WAS` ([B](logs/2026-12-27-ufs-b-console.log)) | o bit 0 do `UTRLCNR` que o bootloader deixou não é reposto. O Android iniciou depois do autoteste; nenhum efeito visto |

## Desempenho

**Medido em 2026-12-28:** pico de 171 MB/s com 7 núcleos e 95 MB/s com 1
([UFS-BENCH-RESULTADOS.md](UFS-BENCH-RESULTADOS.md)). O texto abaixo é o plano anterior à medição.

Os testes usaram **1 slot de 64 KB** e moveram menos de 1 MB. O `read 0.0 MB/s` do fim não é uma medida. O que há:
leituras de 4 KB em 111 µs em média (3 amostras, [B](logs/2026-12-27-ufs-b-console.log)) e, no autoteste, 19
requests com média de 183 µs e máximo de 441 µs ([escrita](logs/2026-12-27-ufs-escrita-console.log)).

- **Medir antes de mudar.** `ufs_native_bench=1 ufs_native_bench_part=system_b` (o bench só lê; sem o segundo
  argumento ele procura `darwin`, que o troika não tem).
- **Uma mudança por imagem**, com `ufs_native_ro=1`: primeiro `ufs_native_slots=4` (o valor que o
  [A50](../../core/devices/a50/README.md) usa; no S9, dois requests em voo travaram um slot antes de o `UTRLCNR` ser
  tratado), depois `ufs_native_buffer=131072` e `262144` (o máximo: 64 entradas PRDT de 4 KB). A memória reservada de
  4 MB comporta os buffers.
- **Suspeita, não medida:** a lista e os buffers são mapeados sem cache (`write-combined`, em `0xDA000000`), e cada
  leitura copia dali. Essa cópia pode limitar mais que o número de slots.

## Próximo passo: `system_apfs`, depois `/var`

Cada etapa depende da anterior. As duas primeiras gravam pelo TWRP ou não gravam nada pelo kernel.

1. **Gerar as imagens** (`core/userland/build.sh`, precisa do IPSW): `system.apfs` (até 3 GiB, o tamanho de `system_b`)
   e o `root.apfs` com `ALONE=1`, que vai na imagem de boot. O instalador recusa shim + payload acima de 63,5 MiB:
   **conferir o tamanho**.
2. **Gravar `system_b` pelo TWRP** (`troika-install.sh ... system`, [INSTALACAO.md](INSTALACAO.md)). Destrói o sistema
   do slot b.
3. **Montar o sistema, somente leitura**, pela RAM: `-r userland/root.apfs`, os argumentos do teste B e
   `system_apfs=ufs_system_b`. Esperar `mount the system image read only` e
   `the system image is the root`.
4. **Gravar o volume de dados** (`mkdatavol.py --userdata 29046503`, depois `troika-install.sh ... userdata`). Apaga o
   Android.
5. **`/var`**: `ufs_native_ro=0 ufs_native_write=userdata ufs_native_data=1 var_hfs=ufs_userdata_data var_save_ms=0`.
   Esperar `/private/var: HFS Plus from /dev/ufs_userdata_data, kept between boots`. Se a montagem falhar, o `init` usa
   memória e segue: **conferir essa linha**. Rodar duas vezes e ver se um arquivo persiste.
6. Só então reiniciar no meio de uma escrita, para ver o journal do HFS+ recuperar o volume.

## O que ainda não foi exercitado

- Montar APFS de `system_b`; o dispositivo `/dev/ufs_userdata_data`, o HFS+ sobre ele e o journal.
- `SYNCHRONIZE CACHE` pedido pelo sistema de arquivos (só o do autoteste rodou) e o do fim de uma execução com dados
  pendentes.
- Mais de um slot, buffers maiores que 64 KB, leituras longas, carga sustentada e temperatura durante elas.
- UFS com mais de um núcleo: os testes usaram `cpus=1`.
- A escrita depois de um reboot: os blocos foram relidos na mesma execução e o conteúdo anterior foi devolvido.
- Os atributos da GPT depois de trocar de slot no aparelho (abaixo: pela análise, não mudam).

## Troca de slot e `ufs_native_ref_fnv`

O `ufs_native_ref_fnv` cobre os blocos 0-1 da LUN 0, com o cabeçalho da GPT, que inclui o CRC da tabela. Pela análise
estática do `bootloader_a` deste aparelho (desmontado no computador, nada gravado), **trocar de slot não regrava a
GPT**:

- o estado dos slots fica na partição `slotinfo` (dois registros `EXBC`, nos deslocamentos 0x800 e 0x810, com ativo,
  bootável, bem-sucedido e tentativas);
- `partition_switch_slots` (chamada no boot e por `set_active`) altera esses bytes em memória e chama
  `save_slot_info`, que grava só essa partição (4 KB);
- a função que grava a GPT (`gpt_create`) tem um único chamador no código, o caminho de gravação de PIT.

Portanto o valor deve continuar o mesmo depois de uma troca de slot; muda se a tabela de partições for regravada. É
análise estática (chamadas indiretas não são seguidas): se o driver disser `NOT THE SAME as`, rodar `check-twrp`.
