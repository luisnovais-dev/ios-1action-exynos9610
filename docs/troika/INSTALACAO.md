# Instalação do port no Motorola One Action (troika)

Estado em 2026-12-27: o port já inicia pela RAM ([PRIMEIRO-BOOT.md](PRIMEIRO-BOOT.md)), mas **este instalador nunca
gravou nada no aparelho**; dele só `check-twrp` (leitura) rodou lá. Os scripts foram testados só com
adb/fastboot de mentira (`installer/troika/tests/run-tests.sh`). Tudo marcado **A VERIFICAR** depende do
aparelho ou de código que ainda não existe.

O `INSTALL.md` da raiz e `installer/update-binary` são de outro aparelho (Galaxy S9+, star2lte): não usar.

## O que falta antes do primeiro uso (código)

O shim, o loader e o empacotamento do troika existem desde 2026-12-27 ([BOOT.md](BOOT.md), já rodados no
aparelho); as listas de proteção do armazenamento foram corrigidas ([UFS.md](UFS.md)); no aparelho, o kernel leu o UFS ([log](logs/2026-12-27-ufs-b-console.log)) e o autoteste de escrita passou ([log](logs/2026-12-27-ufs-escrita-console.log)); faltam montar os volumes e o painel.

**2026-12-28: a gravação por `dd` via `adb exec-in` no TWRP falhou** ([IOS-BOOT.md](IOS-BOOT.md): ali o `dd` recusa
`conv=`, o `head -c` para em 2 GB e o fim do arquivo foi cortado). **Corrigido no código, ainda sem gravação real por esse caminho:**
o instalador manda o arquivo em pedaços de 256 MiB por `adb push` para o `/tmp` (RAM), confere o hash de cada um no
TWRP, grava com `dd` sem `conv=` e no fim relê a faixa inteira da flash e compara o SHA-256. Testado só com o `adb` de
mentira (`installer/troika/tests/run-tests.sh`, 56 verificações). No mesmo dia o USB do aparelho sob o TWRP caiu várias vezes depois de
segundos; a causa (cabo, porta ou TWRP) não foi isolada. Para o `userdata` há o caminho sem TWRP
([abaixo](#privatevar-persistente)). A tabela é o levantamento anterior.

Levantamento (antes dos testes):

| Onde | O quê |
|---|---|
| `core/devices/a50/soc/shim/shim.c` | versão troika do shim: framebuffer (reservado em 0xEC000000; desenho em 0xED000000, passo 4320, **A VERIFICAR**), 1080x2520 |
| `shim.c` `PAYLOAD_BASE` | 0xF0000000 cai dentro de `modem_if` do troika (0xF0000000 + 0x8A00000, conferido no device tree): mover |
| defconfig do troika | não habilitar melfas, sm5713, ea8076, tfa9872, rt5665, campwr, vib, torch (pinos errados: torch = reset do toque, vib = IRQ do S2MU106) |
| `core/xnuloader/loader.c` | `platform_troika` (hoje o troika é tratado como `a50`): framebuffer, log em 0xF94AF800 (RAMOOPS.md), regiões reservadas do DT do troika, `.data_part = "userdata"` (**minúsculas**: a comparação diferencia) |
| `core/mkxnuimg.py` | empacotamento troika: cabeçalho v1, página 2048, **`--second` com o device tree de `boot_stock.img`** e **`--cmdline`** (o do A50 não leva nenhum dos dois) |
| loader, reinício | o retorno ao recovery usa registradores da Samsung; na Motorola **A VERIFICAR** |
| painel | o HX83112A é modo vídeo; o caminho de flip do A50 é modo comando |

Argumentos de boot de partida para o armazenamento (**A VERIFICAR**), em vez dos nomes em maiúsculas do A50:

    system_apfs=ufs_system_b  ufs_native_ro=0  ufs_native_write=userdata  ufs_native_data=1  var_hfs=ufs_userdata_data  var_save_ms=0
    ufs_native=4  ufs_native_soc=exynos9610  ufs_native_ref_fnv=<o que check-twrp mostrar>

Só juntar `ufs_native_write` depois de montar `system_b` somente leitura, na ordem de [UFS.md](UFS.md). O instalador
recusa uma imagem com `ufs_native_write=` em `ramboot` e `boot` sem `--allow-disk-write`. Antes disso,
`ufs_native_ro=1` e `/var` na RAM.

Na linha de comando do **cabeçalho** (lida pelo shim), para o primeiro teste:
`scion.fb=0xed000000,1080,2520,4320 scion.kick=0`. O 0xEC000000 é só o início da reserva; o desenho em
0xED000000 (SysMMU do display desligado) vem da desmontagem do bootloader, **A VERIFICAR** no aparelho.

O XNU guarda só cerca de 607 caracteres de linha de comando.

## Partições

| Partição | Conteúdo |
|---|---|
| `boot_b` | XNU (shim + loader + kernel). `boot_a` continua com TWRP |
| `system_b` (3 GiB) | volume de sistema do iOS |
| `userdata` | `/private/var` (HFSX vazio) |

O padrão é o slot **b** porque a `vbmeta_b` já está com a verificação desativada (GUIA.md); o slot a exigiria
gravar `vbmeta_a`. O script grava por `dd` só `boot_<slot>`, `system_<slot>` e `userdata`.
Nunca: persist, persist2, efs, modem, bootloader, utags, proinfo, cid, hw.

## Preparar

Precisa de `adb`, `fastboot`, `python3`, `gzip`, e da pasta local `troika/` (firmware, boots, TWRP, cópias das
partições). Ela contém IMEI: **nunca commitar nem enviar**. O mesmo vale para `troika-state/`, que o script
cria com cópias de boot e do início do disco.

Todo comando é **simulação** até receber `--execute`. A simulação confere hashes e imagens, e só imprime o
resto. Os comandos que gravam ainda pedem uma frase digitada.

    I=installer/troika/troika-install.sh
    O="--files /caminho/troika --state /caminho/fora-do-git/troika-state -m /caminho/troika-build.conf"

O instalador recusa imagem: sem payload XNUP; sem device tree em `second`; sem `scion.kick=0`; com kernel
(shim + payload) acima de 63,5 MiB; ou com argumento de driver do A50.

## Roteiro

Entre no bootloader (`adb reboot bootloader`). Os passos marcados (fb) partem do fastboot, os (tw) do TWRP.

1. **Conferir** (fb): `bash $I $O --execute check`
2. **TWRP pela RAM** (fb → tw): `bash $I $O --execute twrp`, depois `bash $I $O --execute check-twrp`.
   Anote o número de blocos de userdata e o `ufs_native_ref_fnv`.
3. **Primeiro boot, só pela RAM** (fb). Use uma imagem de teste **sem nenhum argumento de armazenamento**
   (PID 1 `userland/hello`, sem `ufs_native_write`), para nada no disco poder ser escrito:

       bash $I $O manifest xnu-teste.img
       bash $I $O --execute ramboot

   Se você viu a imagem iniciar: `bash $I $O --execute confirm-ramboot`. Sem isso, `system` e `userdata`
   recusam rodar. Se não iniciar, segure o power para reiniciar; nada foi gravado.
4. **Volumes** (comandos e tamanhos em [IMAGENS.md](IMAGENS.md)). Sistema: `system.apfs` de `core/userland/build.sh` (até 3 GiB; a do A50 tem 2,5 GB,
   **A VERIFICAR**). Dados: `python3 core/tools/mkdatavol.py --userdata BLOCOS dados/`.
   Imagem final, com o sistema nos argumentos de boot, e o manifesto completo:

       bash $I $O manifest xnu-troika.img system.apfs dados/

   Com `system_b` já gravado (hoje foi por `fastboot flash`), o sistema é opcional:
   `bash $I $O manifest xnu-troika.img dados/`, e só o `userdata` do passo 5 é possível.

5. **Sistema e dados** (tw: `bash $I $O --execute twrp`): `bash $I $O --execute system` e `bash $I $O --execute userdata`.
   **Daqui em diante o Android do aparelho está destruído.** Cada gravação é relida e conferida por SHA-256.
6. **Imagem final pela RAM** (fb): `adb reboot bootloader`, `ramboot`, `confirm-ramboot`.
7. **Gravar o XNU** (tw, via `twrp`): `bash $I $O --execute boot`. Exige o `confirm-ramboot` dessa mesma
   imagem, salva o boot atual em `troika-state/` e não reinicia.
8. Reiniciar com o slot b ativo (`fastboot --set-active=b`, se preciso).

A VERIFICAR no passo 8: o bootloader A/B pode contar tentativas e marcar o slot como não inicializável, já que
o XNU não se declara "successful". Antes e depois, olhe `fastboot getvar all` (`slot-successful:b`,
`slot-retry-count:b`, `slot-unbootable:b`).

## `/private/var` persistente

**Feito no aparelho em 2026-12-28:** o volume em `userdata` montou e o que o primeiro boot escreveu estava lá no
segundo. Linhas dos dois logs (os logs completos não vão para o git):

    /private/var: HFS Plus from /dev/ufs_userdata_data, kept between boots
    run 1 on this data volume, its first
    ...
    run 2 on this data volume: what the runs before wrote is here
    [SystemShell] System shell "com.apple.springboard" finished startup after 10.43s.

A gravação foi **sem o TWRP**, com `userdata-fastboot`. O volume tem de ter o tamanho que o bootloader informa em
`getvar partition-size:userdata`: **29046498** blocos de 4096, 5 a menos que o do kernel e o do TWRP (29046503).

    python3 core/tools/mkdatavol.py --userdata 29046498 dados/ newfs_hfs      # Linux: mkfs.hfsplus
    bash $I $O manifest xnu-troika-var.img dados/
    bash $I $O --execute userdata-fastboot                                    # apaga os dados do Android

A imagem de boot é a do iOS com estes argumentos por cima; sem compilar nada:

    python3 core/tools/troika-reargs.py xnu-troika-ios3-7n.img xnu-troika-var.img \
        ufs_native_ro=0 ufs_native_write=userdata ufs_native_data=1 var_hfs=ufs_userdata_data var_save_ms=0

Foram 474 caracteres de argumentos (o XNU guarda cerca de 607). Boot com `--allow-disk-write --execute ramboot`. Se
o log disser `a memory filesystem instead`, nada persiste.

Limites do que se sabe:

- O `userdata-fastboot` não relê a partição por hash: a prova foi o iOS montar o volume.
- Os dois boots terminaram com `return` pela USB. Corte no meio de uma escrita (recuperação pelo journal) não foi
  testado.
- Não iniciar o Android do outro slot: ele não reconhece o `userdata` e pode formatá-lo.

## Restaurar

O fastboot do bootloader não é tocado, e `fastboot boot` do TWRP funciona sem depender do que está no disco.

**Só o boot** (volta TWRP ou o boot de fábrica em boot_b; não desfaz system/userdata):

    bash $I $O --execute twrp
    bash $I $O --execute restore-boot twrp-magisk      # ou twrp, ou stock

**Android completo** (depois de `system`/`userdata`). Extraia o zip de `troika/firmware/` para uma pasta:

    bash $I $O --execute restore-factory /caminho/extraido

Confere os MD5 do `flashfile.xml` antes de gravar e grava só `vbmeta_a`, `dtbo_a`, `boot_a`, `system_a`,
`system_b`, `vendor_a`; apaga userdata e ativa o slot a. Ficam de fora, de propósito, pit, fwbl1, ldfw,
keystorage, bootloader, modem, oem e logo: este instalador nunca os altera. O Android volta sem root e sem
TWRP. **A VERIFICAR:** essa restauração reduzida nunca foi executada (o pacote é RETEU, o aparelho retbr).

Se a restauração reduzida não iniciar, a lista completa de fábrica está em GUIA.md; ela regrava bootloader e
modem, então é decisão sua, fora deste script.

## Pendências de verificação

- O bootloader da Motorola aceita `fastboot boot` de uma imagem com o shim.
- `getvar unlocked`/`securestate` respondem como o script espera (se não, ele para sem gravar).
- TWRP pela RAM enxerga `/dev/block/by-name/` e `userdata` está em `sda` (LUN 0).
- Desmontagem de `userdata` no TWRP (dm/criptografia): o script recusa se continuar presa.
- `adb push` de pedaços de 256 MiB para o `/tmp` do TWRP e a releitura final (falha não passa em silêncio).
- Contagem de tentativas do slot, retorno ao recovery, painel, e tudo da tabela de código acima.
