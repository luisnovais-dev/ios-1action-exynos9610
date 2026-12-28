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

Conferido: `7z t` leu `system.apfs` e `root.apfs` sem erro; o SHA-256 do `userdata-head` descomprimido bate com o
de `userdata.txt`. **Não** conferido: `apfsck` (`CHECK=1` não foi usado), o manifesto do instalador (pede a
imagem de boot) e qualquer boot.

## Diferenças para o A50

- O volume de sistema é o userland do iPhone X e não depende do aparelho.
- Nenhum firmware do A50 entrou (`fw-scsc`, `fw-a50cam` e outros não existem aqui). Os drivers ficam no kernel
  (`troika_defconfig`), não nestas imagens.
- Sem `GL=1`: não há Mesa nem GPU Mali nas imagens. Para incluir, `tools/mk-mesa.sh` baixa e compila o Mesa, e
  o `root.apfs` cresce.

## Resolução 1080x2520 (A VERIFICAR)

As imagens não fixam a resolução; ela vem dos argumentos de boot. O padrão do iPhone X (1125x2436) é mais largo
que o painel, então o esperado é precisar de `fbwidth=1080 fbheight=2520`. A biblioteca `fb_nativeui`
(`core/userland/src/display_native.c`) não tem perfil para 1080x2520: não usar `fb_nativeui=` por enquanto. O
resultado na tela ainda não foi visto.

## Imagem de boot (ainda não gerada)

Depois do kernel ([BOOT.md](BOOT.md)):

    devices/troika/mkimage.sh -b boot_stock.img -r userland/root.apfs -s 0 fbwidth=1080 fbheight=2520 <argumentos>

Os argumentos de armazenamento estão em [UFS.md](UFS.md) e [INSTALACAO.md](INSTALACAO.md). Argumentos na linha
de comando substituem os da configuração do kernel. O instalador recusa shim + payload acima de 63,5 MiB; o
`root.apfs` usa 4 MiB.
