# Gerar as imagens do iOS para o troika

Feito em 2026-12-27 num Linux x86-64, sem o celular. **Nenhuma destas imagens foi iniciada nem gravada.**
Imagens e arquivos da Apple nunca vão para o git.

## Precisa

- IPSW `iPhone10,3,iPhone10,6_16.5_20F66_Restore.ipsw` (6 165 698 198 bytes).
- theos em `~/theos` (toolchain Linux e `iPhoneOS16.5.sdk`), clang do sistema, `python3`, `7z` 23 ou mais novo,
  `mkfs.hfsplus`, `cc`.
- Uns 12 GB livres (a extração ocupa 5,3 GB depois de pronta).

Não é preciso rodar `xnu-deps/setup.sh` nem compilar o kernel para estas imagens. Falta só o link `ld64`.

## Passos

Na raiz do repositório, com `IPSW` apontando para o arquivo e `OUT` para uma pasta fora do git:

    cd core
    ln -sfn ~/theos/toolchain/linux/iphone/bin/ld xnu-deps/host/bin/ld64
    sysimage/unpack.sh "$IPSW"
    LDID=~/theos/toolchain/linux/iphone/bin/ldid ALONE=1 RC=rc.launchd REST=1 userland/build.sh
    python3 tools/mkdatavol.py --userdata 29046503 "$OUT/dados"
    cp userland/system.apfs userland/root.apfs "$OUT/"

`ALONE=1 RC=rc.launchd` faz o `root.apfs` servir de raiz até o `init` montar o sistema da partição
(`system_apfs=`). Sem `ALONE=1` ele não tem `/sbin/launchd`.

O `build.sh` deixa `userland/var/preferences/` na árvore (nome do aparelho, gerado): não commitar.

A extração leva uns 15 minutos e o `system.apfs` mais uns 20, num computador com 13 GB de RAM.

29046503 é o número de blocos de 4096 de `userdata`, confirmado pelo kernel no aparelho ([UFS.md](UFS.md)).

## Resultado de 2026-12-27

| Arquivo | Bytes | Destino |
|---|---|---|
| `system.apfs` | 2 504 351 744 | `system_b` (3 221 225 472): sobram 716 873 728 |
| `root.apfs` | 4 194 304 | ramdisk dentro da imagem de boot |
| `dados/userdata-head.img.gz` | 1 347 374 (1 385 664 512 descomprimido) | início de `userdata` |
| `dados/userdata-tail.img` | 4 096 | bloco 29046502 de `userdata` |

Nesta máquina estão em `~/Documentos/ios-sweet/imagens-troika/`, com `SHA256SUMS`.

### Conferências

- `7z t` leu `system.apfs` e `root.apfs` sem erro.
- O leitor APFS do próprio kernel (`tools/apfs/apfs-tool`) leu os dois volumes inteiros:
  - `root.apfs`: idêntico à árvore `userland/root` (nada falta, nada sobra, nada difere).
  - `system.apfs`: 62 363 entradas. Os arquivos vindos de `sysimage/` têm o mesmo tamanho e conteúdo, menos
    158: `/sbin/launchd` (trocado pelo `stage0`) e 157 `Info.plist` (alterados por `mkhighrate.py`).
- `installer/troika/lib.py manifest` aceitou `system.apfs` e o volume de dados, junto de uma imagem de boot
  antiga (de teste do UFS, sem iOS).
- `apfsck -cw` (apfsprogs no commit fixado em `tools/apfs/check-image.sh`) saiu com 0 e sem mensagens nas
  duas imagens.
- **Não feito:** nenhum boot destas imagens.

Sem `libssl-dev`, o `tools/apfs/build-tool.sh` não compila (falta `openssl/sha.h`). Aqui foi usado um cabeçalho
temporário com as quatro funções de SHA-256, ligado à `libcrypto.so.3` do sistema.

## Diferenças para o A50

- O volume de sistema é o userland do iPhone X e não depende do aparelho.
- Nenhum firmware do A50 entrou (`fw-scsc`, `fw-a50cam` e outros não existem aqui). Os drivers ficam no kernel
  (`troika_defconfig`), não nestas imagens.
- Sem `GL=1`: não há Mesa nem GPU Mali nas imagens. Para incluir, `tools/mk-mesa.sh` baixa e compila o Mesa, e
  o `root.apfs` cresce.

## GPU

Estas imagens não têm Mesa. O driver da GPU está no branch `claude/friendly-nash-516397` (ainda fora da `main`,
nada testado no aparelho); o `docs/troika/GPU.md` desse branch tem os testes, de `mali=1` a `mali=9`.

`GL=1` põe o Mesa no `root.apfs`, que vai dentro da imagem de boot. O `system.apfs` só tem links para
`/redwood`, então ligar a GPU não deve exigir regravar `system_b` (**A VERIFICAR**). Só vale gerar com `GL=1`
depois de `mali=9` passar no aparelho:

    LDID=... ALONE=1 RC=rc.launchd REST=1 GL=1 userland/build.sh

Isso chama `tools/mk-mesa.sh`, que baixa e compila o Mesa. Depois, conferir que o kernel (shim incluído) mais o
`root.apfs` ficam abaixo de 63,5 MiB.

## Tela 1080x2520

**Não passar `fbwidth=`, `fbheight=` nem `fb_nativeui=`.** O kernel apresenta ao iOS a tela do iPhone X
(1125x2436), a única para a qual ele tem interface, e escala cada quadro para o painel
(`MiniIOMobileFramebuffer.cpp`). Outro tamanho vira uma classe de tela desconhecida.

A escala é separada em cada eixo: 0,96 na largura e 1,034 na altura. A imagem enche o painel, mas fica cerca de
8% mais alta que o normal. Opções, para decidir depois de ver na tela:

1. Deixar como está (nada a mudar).
2. Manter a proporção: desenhar em 1080x2338 e deixar 182 linhas pretas. É uma mudança pequena em
   `drawLayer`, e o toque precisa usar o mesmo retângulo.
3. Perfil nativo 1080x2520: mudar `nativeArtworkIdentity` no kernel e `display_native.c`. É o mais trabalhoso.

## Imagem de boot do iOS (ainda não gerada)

1. Compilar o kernel do troika, como em [BOOT.md](BOOT.md):

       cd core
       make loader-open && make hello SHELL=/bin/bash
       make troika_defconfig && LC_ALL=C make kernel

   Num worktree novo, o primeiro `make kernel` baixa fontes. Para não baixar, copiar `core/xnu-deps` e
   `core/xnu-src` (sem `BUILD`) de um worktree já compilado.

2. Empacotar com o `root.apfs` como ramdisk (o loader acrescenta `rd=md0`):

       devices/troika/mkimage.sh -b boot_stock.img -r userland/root.apfs -o xnu-troika-ios.img -s 0 \
         tmu9610=3 ufs_native=4 ufs_native_soc=exynos9610 ufs_native_ref_fnv=SEU_VALOR \
         system_apfs=ufs_system_b

   Os argumentos dados **substituem** os do defconfig: juntar os de teclas e toque ([TECLAS.md](TECLAS.md),
   [TOQUE-TESTE.md](TOQUE-TESTE.md)). Assim o armazenamento fica só para leitura e `/var` na RAM. Para `/var`
   gravável, depois de o instalador gravar `userdata`, acrescentar ([UFS.md](UFS.md)):

       ufs_native_ro=0 ufs_native_write=userdata ufs_native_data=1 var_hfs=ufs_userdata_data

3. Limites: o XNU guarda cerca de 607 caracteres de argumentos, e o instalador recusa shim + payload acima de
   63,5 MiB. `system_apfs=` só funciona com `system.apfs` já gravado em `system_b`, o que **destrói o Android**
   ([INSTALACAO.md](INSTALACAO.md)).

A imagem leva o device tree do seu boot de fábrica: não publicar, não commitar. Rodar com `fastboot boot`.
