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

## No macOS

Em 2026-12-28 as imagens do iOS (`root.apfs`, `system.apfs` e o volume de dados) foram geradas do IPSW num Mac M1
(8 GB, Xcode 27.3, 7-Zip 26, Python 3 do sistema). **Nenhuma delas foi iniciada nem gravada no aparelho.**

`system.apfs` do Mac contra o do Linux: os mesmos 62 363 caminhos. Diferem o conteúdo de dois programas do projeto
(`/sbin/launchd`, que é o `stage0`, e `HakiosTriangle`, compilados por outro compilador) e a permissão de 14 entradas
que vêm do disco de quem gerou (`755`/`644` no Mac, `775`/`664` no Linux). O `7zz t` leu a imagem sem erro; o `apfsck`
não rodou no Mac.

### Testado no Mac, comparando com o Linux

| Etapa | Resultado |
|---|---|
| `mkapfs.py` com o conteúdo de `root.apfs`, `root-boot.apfs`, `root-boot2.apfs` e `root-boot-gl.apfs` do Linux | os quatro **idênticos byte a byte** |
| `mkdatavol.py --userdata 29046503` com o `newfs_hfs` do macOS | cabeça com os mesmos 1 385 664 512 bytes descomprimidos e cauda com 4 096; o `fsck_hfs -fn` aprovou o volume. O conteúdo não foi comparado com o do Linux (leva data e identificador próprios) |
| `tools/apfs/build-tool.sh` (leitor APFS do kernel) | compila com o `openssl@3` do Homebrew |

O conteúdo das quatro imagens foi extraído com o `apfs-tool` e reconstruído: isso prova o gerador da imagem, não a
compilação dos programas. Para sair idêntico, o arquivo de saída precisa se chamar `root.apfs` (o `mkapfs.py` deriva os
UUIDs do nome). O `mkapfs.py` passou a gravar os links simbólicos com permissão `0777`, como no Linux (no macOS eles
nascem `0755`).

| `system.apfs` do Linux (`6c128db59359...`) lido com o `apfs-tool` | 62 363 entradas; na imagem pronta nenhum par de nomes difere só em maiúsculas |
| Imagem de boot reconstruída a partir das partes de uma imagem do Linux | loader, kernel, ramdisk e argumentos iguais byte a byte; só mudam o shim (outro compilador) e o hash do cabeçalho |

### Imagem de boot no Mac sem o IPSW

Uma imagem de boot do Linux traz o loader com a identidade do iPhone. Testado no Mac, sem iniciar no aparelho.
Em `core/`, com `P` numa pasta fora do git:

    python3 tools/bootimg-parts.py imagens-troika/xnu-troika-ios3-7n-toque.img "$P"
    cp "$P/loader.efi" xnuloader/loader.efi          # ignorado pelo git
    make troika_defconfig
    devices/troika/mkimage.sh -b boot_stock.img -k hakios-kernel -r "$P/ramdisk" -o "$OUT" -s 600 ARGUMENTOS

`-k` recebe o seu kernel (ou `"$P/kernel"`) e `-r` o ramdisk que quiser (`root-boot-gl.apfs` para a GPU). Os
argumentos extras da imagem original estão em `"$P/cmdline"`; o arquivo tem o `ufs_native_ref_fnv`, e o `mkimage.sh`
também o imprime: não colar em lugar público.

### Procedimento (testado)

1. `brew install sevenzip ldid openssl@3`
2. O IPSW de [Precisa](#precisa), com o SHA-256 `c1091c401f67e3aa7cdfeb2cc19e6c79be3c957aae4e097a019e9ccea07d52f2`.
3. Um volume que diferencie maiúsculas, com um clone do repositório dentro (foi assim o teste):

       hdiutil create -type SPARSE -fs "Case-sensitive APFS" -size 40g -volname troikabuild troikabuild.sparseimage
       hdiutil attach troikabuild.sparseimage
       git clone URL_OU_PASTA /Volumes/troikabuild/repo

4. Em `core/`:

       xnu-deps/setup.sh --stage1     # liga o ld64 do Xcode e baixa o iPhoneOS16.5.sdk (uns 220 MB)
       sysimage/unpack.sh "$IPSW"     # uns 8 minutos
       LDID=ldid ALONE=1 RC=rc.launchd REST=1 userland/build.sh     # uns 10 minutos
       python3 tools/mkdatavol.py --userdata 29046503 "$OUT/dados"

O `setup.sh --stage1` também baixa fontes para compilar o kernel; no teste ele foi interrompido depois do SDK, e as
ligações do `ld64` e o `unzbm` foram feitos com as mesmas linhas do script.

Espaço: IPSW 6,2 GB, mais uns 14 GB no volume. Com 8,8 GB livres depois da extração, a geração coube.

O 7-Zip 26 não cria um link que aponta para outro link (`Dangerous link via another link`) e deixa um arquivo vazio
(`usr/lib/libstdc++.dylib` no cryptex). O `unpack.sh` agora os recria a partir do log.

### Em aberto

- `GL=1`: o `PATH` do `mk-mesa.sh` foi ajustado, mas ele não rodou no Mac.
- O `apfsck` (`CHECK=1`) no macOS.
- Iniciar no aparelho uma imagem gerada no Mac.

## Diferenças para o A50

- O volume de sistema é o userland do iPhone X e não depende do aparelho.
- Nenhum firmware do A50 entrou (`fw-scsc`, `fw-a50cam` e outros não existem aqui). Os drivers ficam no kernel
  (`troika_defconfig`), não nestas imagens.
- Sem `GL=1`: não há Mesa nem GPU Mali nas imagens. Para incluir, `tools/mk-mesa.sh` baixa e compila o Mesa, e
  o `root.apfs` cresce.

## GPU

`GL=1` (Mesa 25.0.7, panfrost) entra só no `root.apfs`, que vai na imagem de boot. O `system.apfs` **não muda** (mesmo
SHA-256 depois do build). O `mk-mesa.sh` baixa o Mesa (46,8 MB, SHA-256 conferido) e, sem um ambiente Python pronto,
instala `mako`, `pyyaml` e `packaging` do PyPI; aqui eles já existiam (`venv --system-site-packages`). O
`install_name_tool` é o do theos. Roteiro e testes da GPU: [GPU.md](GPU.md).

    LDID=... ALONE=1 RC=rc.launchd REST=1 GL=1 userland/build.sh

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

## Primeiro boot do iOS com log por USB

Gerada em 2026-12-28 com o código de `7e075de`. **Nunca foi iniciada.**

`imagens-troika/xnu-troika-ios-usb.img` (32 047 104 bytes), SHA-256
`1ca2528f50e24b2c2cc411d71e256176c75c109788b7d365887fd6908e38c0d3`.

Os argumentos são os da seção abaixo mais `usb_gadget=5` (o `-r` é o mesmo `root-boot.apfs`; só o kernel é novo).
Com o que o loader põe na frente, são uns 420 dos 607 caracteres. `system.apfs` **não muda** (SHA-256
`6c128db59359f1f642a79af987f4b4884afd880891d7c1deecb46a87b990a5f9`): de `ed7015c` a `7e075de`, em `userland/` só
entrou `src/ufs_test.c`, que o `build.sh` não usa.

Os boot-args `unentitled_ios_sim_launch=1 ignition_level=1 launchd_unsecure_cache=1` (guia Open Mapple) **não
entraram**:

- `unentitled_ios_sim_launch`: no XNU só existe em kernel de macOS `DEVELOPMENT` (`kern_exec.c`); não está neste
  binário.
- `launchd_unsecure_cache`: o texto não aparece no `launchd` nem no `dyld` do 16.5 usado, e o nosso volume não leva
  `xpc/launchd.plist`.
- `ignition_level`: o `dyld` o lê (libignition, que monta os cryptexes). Aqui quem monta os cryptexes é o `init`,
  e mudar o nível é um segundo experimento. **Não testado** com nem sem.

No Linux, deixe rodando antes do `fastboot boot` (no Mac, o laço de [USB.md](USB.md)):

    while :; do [ -e /dev/ttyACM0 ] && sudo sh -c 'stty -F /dev/ttyACM0 raw -echo; cat /dev/ttyACM0' | tee -a ios.log; sleep 0.2; done

Quando a porta aparecer, `echo log | sudo tee /dev/ttyACM0` (noutro terminal) pede o log desde o começo.

Atenção ao slot: com `_b` ativo e `system_b` regravado, o Android do slot b não existe mais. Depois dos 600 s o
aparelho reinicia e tenta esse slot. Entre no bootloader (ou troque o slot, se o outro tiver um Android) antes de
contar com o sistema.

### Com volta para o fastboot

`imagens-troika/xnu-troika-ios-usb-fastboot.img` (32 047 104 bytes), SHA-256
`00504e1a73867913c09662ee303fac832e5b227972087331689dc10f7e3a3702`.

Os mesmos argumentos da anterior mais `restart_to=fastboot`, com o `loader.c` do commit `3df462f` (branch
`claude/volta-fastboot`, já na `main`); kernel, `root-boot.apfs` e `system.apfs` são os mesmos. O
`restart_to=fastboot` passou no aparelho com outra imagem; **esta nunca foi iniciada**. Com ela, a volta depois dos
600 s deve parar no fastboot em vez de tentar o slot b.

### Permissões do ramdisk (`xnu-troika-ios2.img`)

No primeiro boot, com o `init` já no `launchd` da Apple, ele recusou todos os jobs de `/redwood/LaunchDaemons`:
`Caller specified a plist with bad ownership/permissions`. O dono era root (o `mkapfs.py` já faz isso), mas o modo
vinha do disco de quem gerou: com `umask 002`, `664` e `775`. O `build.sh` agora faz `chmod -R go-w root` antes de
montar o `root.apfs`.

| Arquivo em `imagens-troika/` | SHA-256 |
|---|---|
| `xnu-troika-ios2.img` (32 047 104 bytes) | `33dcdf87a455b7173c4c6d93ee563ae6b481f2568ff9601d5942bac4933f1971` |
| `root-boot2.apfs` (já dentro da imagem) | `896f4993085d80e03bdd3b4c7a55d5d5eba54e63ab561619479cb784bc7b2891` |

Argumentos, kernel e loader são os da imagem com `restart_to=fastboot`; o conteúdo do ramdisk é o mesmo, só os modos
mudaram. `system.apfs` não muda: ele tem 15 entradas graváveis por grupo vindas do disco (pastas e o app de teste
`HakiosTriangle`), nenhuma onde o `launchd` procura jobs. **Ainda não iniciada.**

### Com 7 e 8 núcleos

A `xnu-troika-ios2.img` só com os núcleos trocados. **Nenhuma foi iniciada.** São uns 455 dos 607 caracteres.

| Arquivo em `imagens-troika/` | Argumentos | SHA-256 |
|---|---|---|
| `xnu-troika-ios2-7n.img` | `cpus=7 bootcpu=4 psci_low=0xDA400000` | `df7217af657b8d543b6bf3a2e3e060417c3909ce0953026d5eaeb5b22d9816a2` |
| `xnu-troika-ios2-8n.img` (segunda opção) | `cpus=8 bootcpu=0 psci_low=0xDA400000` | `78abd224809a8b29a362a01e5e7553326776fff590eea7733a37244c4fda56cc` |

Riscos a mais do que com um núcleo ([SMP.md](SMP.md)):

- O UFS nunca leu sob carga com vários núcleos (só 4 pedidos, perto dos 6 s). Aqui a raiz do sistema vem dele.
- Temperatura: o maior teste foi 56 °C em cerca de 90 s com 7 núcleos. O iOS roda até 600 s, não há redução de clock
  e a parada a 85 °C nunca foi exercitada. Deixar o power à mão.
- Com 8 não há vigia: se travar, só o power, e o log no ramoops pode se perder.

Widgets em branco no primeiro boot: [WIDGETS.md](WIDGETS.md).

## Imagens `ios3`: texto sobre a tela, bateria e GPU

No boot de 7 núcleos apareceram linhas do `launchd` desenhadas sobre a tela inicial: com `-v`, o console de texto
continua desenhando depois que o iOS assume (o modo gráfico sozinho não o desliga). O `MiniIOMobileFramebuffer` agora
solta a tela no primeiro quadro, sem cortar a saída do log. As duas imagens levam isso e o `s2mu106=1` (commit
`aeee23b`), com 7 núcleos e `restart_to=fastboot`. **As duas iniciaram no aparelho** ([IOS-BOOT.md](IOS-BOOT.md)).

| Arquivo em `imagens-troika/` | SHA-256 |
|---|---|
| `xnu-troika-ios3-7n.img` (32 030 720 bytes) | `c03caa5b6da85ef2ee02c0f76298c741b4a0fc3e82a10c3bf2cbc4a6d4816dc4` |
| `xnu-troika-ios3-7n-gl.img` (39 788 544 bytes), com `mali=9 mali_troika=1` | `dea6b929b40b249ffab9b71939ed6ec4fec5c1b2c9cf12743ff7d20b6c24f48c` |

As duas chegaram à tela inicial. O clock fica em 260 MHz, sem redução por temperatura. Toque (`himax`) fora, de
propósito, para não misturar causas.

### Com toque

`imagens-troika/xnu-troika-ios3-7n-toque.img` (32 030 720 bytes), SHA-256
`696ab801e7905602cc4ba642c9d8c6130eda023401ac3c8c916d72a4f42b3a5a`.

A `ios3-7n` mais `himax=1 himax_div16=1 himax_scale=15 himax_lift=1` (uns 515 dos 607 caracteres). Quem lê
`/dev/hakios-touch` é o `libhakios.dylib` dentro do `backboardd` (`userland/src/inject.c`), já no `root.apfs`: no boot
de um núcleo o log mostrou o serviço de toque criado. `system.apfs` **não muda**. **Iniciou em 2026-12-28 e o toque funcionou**
([ESTADO.md](ESTADO.md)).

## Imagem de boot do iOS

Gerada em 2026-12-27 com o código de `ed7015c` mais os documentos da `main`. **Esta nunca foi iniciada**; o iOS iniciou com imagens posteriores ([IOS-BOOT.md](IOS-BOOT.md)).

| Arquivo em `imagens-troika/` | SHA-256 |
|---|---|
| `xnu-troika-ios.img` (32 030 720 bytes) | `4609de3692eb42ee8ea5d6d1b6dc628124eb6a96cd1ebe218fb24de15ed32c6b` |
| `root-boot.apfs` (já dentro da imagem) | `ecd32f9b9e776687d9bc1ab1b571c0333f6d460fab7b2c3e3c79418cfa5c31ab` |

Argumentos:

    usb_gadget_soc=exynos9610 -v isa_floor=1 wdt=0 fb_hz=55 hello_wait=90 ufs_native_ro=1 cpus=1 tmu9610=3
    tmu_log=5 tmu_stop=85 scsc_conf=leman_s620_troika_dualfem exynos_keys=2 ufs_native=4
    ufs_native_soc=exynos9610 ufs_native_ref_fnv=SEU_VALOR system_apfs=ufs_system_b

mais `loader_return_after=600` e `epoch=`. Não há `ufs_native_write=`: nada é gravado, `/var` fica na RAM e some
ao reiniciar. Depois de 600 s volta sozinha.

**Precisa estar no aparelho:** `system.apfs` gravado em `system_b`. Sem isso a imagem não chega ao iOS. Essa
gravação **destrói o Android do slot b** ([INSTALACAO.md](INSTALACAO.md)). `userdata` não precisa ser gravada.

`ufs_native_ref_fnv` cobre o cabeçalho da GPT. Se o slot ativo mudar depois do teste do UFS, o valor pode mudar e
o driver recusa o UFS: conferir com `check-twrp` e gerar de novo.

Sem toque: o driver não está ligado. O teste 2 de [TOQUE-TESTE.md](TOQUE-TESTE.md) não rodou.

### Como foi gerada

1. O iOS precisa do loader com a identidade do iPhone (`make loader`), **não** do `make loader-open`. O
   `xnuloader/mkidentity.sh` decodifica a árvore do IPSW com LZFSE (`lzfse`, o módulo Python, ou um `git clone` que
   ele mesmo faz). Aqui não havia nenhum dos três primeiros e nada foi baixado: o fluxo foi embrulhado num DMG
   mínimo e aberto com o `7z` (ele avisa `Data Error`, mas a saída tem os 186 040 bytes declarados e os 259 nós),
   e passado a `xnuloader/mkidentity.py`.
2. `make loader && make troika_defconfig && LC_ALL=C make kernel SHELL=/bin/bash`, com um `python` no `PATH` e
   `xnu-src` e `xnu-deps` copiados de um worktree já compilado (sem `BUILD`).
3. O `build.sh` acima, de novo (o `inject.c` mudou; o `system.apfs` não mudou).
4. Empacotar:

       devices/troika/mkimage.sh -b boot_stock.img -r root-boot.apfs -o xnu-troika-ios.img -s 600 \
         ufs_native=4 ufs_native_soc=exynos9610 ufs_native_ref_fnv=SEU_VALOR system_apfs=ufs_system_b

   Os argumentos entram por cima dos do defconfig, pelo nome.

Para `/var` gravável (outra imagem, só depois de o instalador gravar `userdata`), acrescentar
`ufs_native_ro=0 ufs_native_write=userdata ufs_native_data=1 var_hfs=ufs_userdata_data var_save_ms=0`
([UFS.md](UFS.md)). Com vários núcleos, `cpus=7 bootcpu=4 psci_low=0xDA400000` ([SMP.md](SMP.md)); UFS só foi
testado com um.

A imagem leva o device tree do seu boot de fábrica e a identidade tirada do IPSW: não publicar, não commitar.
