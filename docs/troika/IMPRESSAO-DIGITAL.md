# Impressão digital: desenho e limites

**Estado (2027-01-02): sem driver de digital; a etapa 1 foi feita off-line, a etapa 1b foi somente leitura no vendor do próprio aparelho e a etapa 2 foi vista no aparelho, com o Kinibi respondendo sem inicialização. A etapa 3 está desenhada e implementada atrás de boot-arg, somente compilada em bancada isolada e ainda sem boot e sem autorização.**
O sistema seguro é o Kinibi 410/MobiCore da Trustonic, o leitor é o ET320 da EgisTec ligado por SPI com pinos
nomeados, e há um trustlet exposto com nome de fingerprint no vendor. Este documento é o desenho off-line da
frente de sensores e impressão digital, com fluxo próprio separado da fila `tsens`, porque a digital não é
leitura direta de chip: depende de sistema seguro e trustlet. A fila de testes dos sensores está em
[SENSORES-TESTES.md](SENSORES-TESTES.md).

## A referência do Galaxy S9, e o que ela muda

Em 2026-12-31 o mantenedor apontou o [jacobjjcc/s9-ios-fingerprint](https://github.com/jacobjjcc/s9-ios-fingerprint):
o leitor do Galaxy S9 Exynos (SM-G960F) funcionando no iOS 16.5 sobre o kernel do Scion, com driver que sobe o
sistema seguro do aparelho (Kinibi), alimenta o leitor e fala com o software de impressão digital da própria
Samsung, lido da partição VENDOR do próprio aparelho (`/vendor/app/mcRegistry/`, trustlets `.tlbin`/`.drbin` do
leitor, do aplicativo de impressão digital e do gatekeeper); página Touch ID nos Ajustes para cadastrar e apagar
dedo e ligar e desligar o desbloqueio; tela de bloqueio abrindo com o dedo cadastrado; pop-up de Touch ID para
apps; e app de teste passo a passo com log copiável. Agradecemos ao autor; os créditos dele vão para o Scion e o
HakiOS, os fatos de hardware foram lidos do kernel GPL da Samsung sem cópia de código, e a licença é APSL 2.0 no
kernel e MIT no restante, conferida no `LICENSE` dele arquivo a arquivo antes de qualquer uso aqui.

Estado declarado por ele, separado como este repositório separa: leitor sente, salva e reconhece o dedo, **visto no
aparelho**; dedo abre a tela de bloqueio, **visto no aparelho**; dedo salvo depois de reiniciar é problema
conhecido, com possível correção no código não confirmada no aparelho; pop-up para apps só visto em emulador com
leitor simulado. A cópia separada compila, linka e passa nos autotests, mas não rodou no aparelho nessa forma. Um
dedo por vez. RPMB só lido, com escrita recusada em dois lugares, e EFS intocado. Os patches são para o
scion-kernel num commit de 2026-12-09 e não encaixam nas versões de fim de dezembro.

Isso muda a figura do limite honesto: **desbloqueio por dedo sem SEP já foi visto num aparelho**, então não é mais
"no máximo toque e presença de dedo". O que continua verdade é que não é o Touch ID da Apple, e o custo está
declarado no documento dele (`files/docs/fingerprint-unlock.md`): sem Secure Enclave, uma cópia das chaves
protegidas pela senha fica na memória do kernel enquanto o dedo pode desbloquear, então o aparelho bloqueado fica
um pouco menos protegido que só com a senha — contra quem lê a memória do kernel, as classes protegidas valem como
num aparelho desbloqueado. Depois de reiniciar, ou com o interruptor desligado, volta a ser como antes, e a senha é
exigida uma vez antes de o dedo voltar a abrir. Os dados do dedo ficam selados pelo sistema seguro em
`/private/var/hakios-fp-finger`, com a calibração em `/private/var/hakios-fp-calibration`, nunca para compartilhar.
Nenhum arquivo proprietário de fabricante entra em repositório nenhum: o desenho que interessa é ler os trustlets
da partição do próprio aparelho.

## O que é transferível e o que é do S9

Transferível como arquitetura, porque não depende do chip: o driver que sobe o sistema seguro em estágios, um por
boot-arg e cada um dito antes de ser feito; falar com o trustlet do fabricante em vez de reimplementar a biometria;
ler os trustlets da partição do próprio aparelho, sem copiar arquivo de fabricante para o repositório; RPMB só
leitura, com escrita recusada; a página de Ajustes e o app de teste com log; e as regras de quando o dedo pode
desbloquear (depois de reiniciar só com a senha uma vez, sem senha nada, cinco dedos errados seguidos param, prazos
de 48 e 156 horas, dedo novo cadastrado pede a senha), com o custo de segurança declarado do mesmo jeito.

Específico do S9 e da Samsung, que não se presume aqui: os UUIDs e protocolos dos trustlets dele, o
leitor ET510 que o código dele nomeia, o pino de reset no chip do Bluetooth, os endereços e o caminho SMC do
Exynos 9810, e os patches, que são contra o scion-kernel de 2026-12-09. O leitor do troika é o **ET320, da
EgisTec**, e a identificação abaixo mostra que o sistema seguro dele também é Kinibi, da mesma família do S9;
família parecida não é protocolo igual, e UUID, trustlet e leitor seguem os deste aparelho, não os do S9.

Por isso, nesta rodada, **nenhum arquivo dele foi copiado**: o driver e as mensagens são do sistema seguro e dos
trustlets da Samsung naquele aparelho, e as regras de desbloqueio só fazem sentido depois que o sistema seguro
deste aparelho responder. O que entra aqui é o desenho e o crédito, em [REFERENCIAS.md](REFERENCIAS.md). Quando a
etapa do sistema seguro existir, a interface de mensagens e as regras são os primeiros candidatos a reaproveitar,
com licença conferida arquivo a arquivo, referência e agradecimento, e compilando na bancada.

## Etapa 1 feita off-line: o que está identificado (2027-01-01)

Fontes: device tree e kernel GPL da Motorola da família Exynos 9610
([LineageOS/android_kernel_motorola_exynos9610](https://github.com/LineageOS/android_kernel_motorola_exynos9610),
lido só como fonte de fatos, sem cópia), a árvore comum dos aparelhos Motorola Exynos 9610
([LineageOS/android_device_motorola_exynos9610-common](https://github.com/LineageOS/android_device_motorola_exynos9610-common),
só nomes públicos de arquivos) e o desenho do S9 acima. Nenhum arquivo proprietário foi baixado ou copiado.

**Sistema seguro: Kinibi 410/MobiCore, da Trustonic.** O kernel traz o driver em `drivers/gud/gud-exynos9610/`,
com a etiqueta de compilação `t-base-Exynos-Android-410a` e o comentário "Kinibi410"; a árvore comum declara
`BOARD_SEPOLICY_TEE_FLAVOR := mobicore`, empacota o daemon `mcDriverDaemon` e os dispositivos `/dev/mobicore` e
`/dev/mobicore-user`. Não é Teegris, OP-TEE nem Trusty. Não há nó de TEE, gatekeeper ou keymaster no device
tree, e há um nó `ufs-srpmb`, o que combina com RPMB só leitura no desenho. Gatekeeper 1.0 e keymaster 3.0
existem como serviços Android na árvore comum.

**Leitor: ET320 da EgisTec, por SPI.** O nó `et320` da placa da família declara `compatible = "egistec,et320"`,
chip select 0, barramento nos pinos `gpp2-4` a `gpp2-6` e chip select em `gpp2-7` (função 2, controlador USI),
interrupção em `gpa0-5`, reset em `gpa1-1` e habilitações de LDO de 3,3 V e 1,8 V em `gpg2-0` e `gpg2-2`, sem
regulador `*-supply` declarado e sem frequência SPI declarada. O driver do kernel é
`drivers/input/egistec/et320-int.c`, ligado no defconfig. A HAL é o serviço
`android.hardware.biometrics.fingerprint@2.1-service-rbs` com a interface EgisTec 4.0 `IBiometricsFingerprintRbs`,
e o dispositivo é `/dev/esfp0`. Ressalva honesta: o nó é idêntico entre o arquivo `wing` e o comum do
`robusta2`, e nenhuma fonte pública achada declara que `wing` é a placa de produção do XT2013-1, então a
ligação está provada para a família e é indício forte para este aparelho, a confirmar no overlay que o
bootloader seleciona nele.

**Trustlets: oito `.tlbin` nomeados, um exposto como fingerprint.** A listagem pública do vendor traz oito
arquivos em `mcRegistry`, sem nenhum `.drbin`, e um link chamado `vendor_etc_mcregistry_fingerprint_symlink`
expõe `ffffffff00000000000000000000000e.tlbin` também em `/vendor/etc/mcRegistry/`, que é a evidência pública
mais direta do trustlet da digital. A função dos outros sete não está provada além dos nomes; uma base pública
de terceiros associa um deles a keymaster e o mesmo UUID da digital a um trustlet de outro fornecedor em
aparelhos Samsung, então quem escreveu esse trustlet e qual protocolo ele fala seguem não sabidos, e o
trustlet de gatekeeper, se houver um, não está identificado. Tamanhos não foram levantados, porque a listagem
pública traz só nomes.

**Próximo estágio seguro, ainda sem boot novo (etapa 1b, somente leitura no próprio aparelho quando ele for
liberado):** listar nomes e tamanhos de `/vendor/app/mcRegistry/` e `/vendor/firmware/mcRegistry/`, ler os
argumentos com que o `mcDriverDaemon` sobe no log do Android e confirmar qual overlay de device tree o
bootloader seleciona para o XT2013-1. Sucesso é a lista do aparelho coincidir com os oito nomes públicos e o
overlay conter o nó `et320` com os pinos acima; qualquer divergência de nome, tamanho ou pino é registrada e
para a frente até ser entendida, sem alimentar o leitor e sem enviar comando a trustlet nenhum. Só depois
disso entra a etapa 2 da tabela abaixo.

**Etapa 1b executada (2027-01-01, noite), somente leitura.** Pelo TWRP temporário bootado só pela RAM, com
`vendor_a` e `vendor_b` montados somente leitura e nenhuma partição escrita, `/vendor/app/mcRegistry/` traz
exatamente os oito `.tlbin` nomeados, sem `.drbin`: `00060308060501020000000000000000.tlbin` com 66519 bytes,
`07010000000000000000000000000000.tlbin` com 25735, `0706000000000000000000000000004d.tlbin` com 159667,
`07061000000000000000000000000000.tlbin` com 14779, `09090000070100010000000000000000.tlbin` com 6911,
`FFFFFFFFD00000000000000000000016.tlbin` com 29179, `ffffffff00000000000000000000000e.tlbin` com 799985 e
`ffffffffd0000000000000000000000e.tlbin` com 12527, contagem igual nos dois slots. Não há
`/vendor/firmware/mcRegistry/` nem `/vendor/etc/mcRegistry/` nesta unidade, então o link público que expõe o
trustlet da digital não se confirmou aqui e a exposição segue só pelo nome em `app/mcRegistry`. O daemon sobe
por `mobicore.rc` como `mcDriverDaemon -r FFFFFFFF000000000000000000000001 -r
/vendor/app/mcRegistry/FFFFFFFFD00000000000000000000016.tlbin`, usuário `drmrpc`, com
`MC_AUTH_TOKEN_PATH` em `/mnt/vendor/persist/mobicore`. O device tree vivo no aparelho tem modelo `troika` e
nó `et320` com `compatible = "egistec,et320"`, e os dois `dtbo` trazem o fragmento `et320` com os GPIOs de
IRQ, reset e habilitações de LDO nomeados, confirmando o leitor neste aparelho; os pinos exatos seguem os do
desenho da família, sem leitura pino a pino nesta etapa. Sucesso pelo critério da 1b, sem alimentar o leitor,
sem comando a trustlet e sem dado de dedo. A etapa 2, subir o sistema seguro só leitura, segue sem autorização
e sem boot.

## As etapas, nesta ordem, e o que cada uma prova

Mesmo formato dos sensores (`tsens=`): boot-arg próprio, um estágio por boot pela RAM, imagem com
`restart_to=fastboot`, hash e log registrados, nenhuma escrita em partição, RPMB só leitura se ele entrar, e a fila
para na primeira falha. Nenhum quadro de imagem de digital em log, arquivo ou repositório em etapa nenhuma; dado de
dedo, quando existir, fica selado pelo sistema seguro no aparelho, nunca compartilhado.

| Etapa | O que faz | O que prova |
|---|---|---|
| 1. Identificar | device tree, vendor e log do Android, sem boot novo | qual é o sistema seguro, quais trustlets o leitor tem e como o ET320 está ligado |
| 2. Subir o sistema seguro, só leitura | a chamada de informação do TEE, sem carregar trustlet nenhum | o mundo seguro responde a este kernel |
| 3. Abrir os trustlets | carregar da partição do próprio aparelho e abrir e fechar, sem comando e sem alimentar o leitor | o sistema seguro roda o software do fabricante para este kernel |
| 4. Falar com o leitor | alimentar o ET320 e perguntar o tipo e o preparo, com lista vazia de dedos | o leitor responde e fica quieto sem dedo cadastrado |
| 5. Cadastrar | um dedo, com token do gatekeeper se houver um, dado selado no aparelho | cadastro funciona sem guardar imagem em lugar nenhum |
| 6. Desbloquear | reconhecer na tela de bloqueio, com as regras e o custo de segurança declarados | o dedo abre, e só quando as regras deixam |

A etapa 1 está feita off-line e a 1b é só leitura no próprio aparelho; a etapa 2 é a primeira que boota. Desbloqueio por dedo neste aparelho depende de o sistema seguro e o
trustlet do fabricante responderem nas etapas 2 a 4; se responderem, o desenho do S9 mostra o caminho inteiro,
incluindo o custo de segurança, que aqui seria declarado do mesmo jeito e nunca escondido. Touch ID de verdade, o
da Apple com Secure Enclave, continua fora do alcance.

## Não sabido

- Se o arquivo de placa `wing` é o do XT2013-1, a confirmar no overlay selecionado no aparelho (etapa 1b).
- Tamanhos e funções confirmadas dos oito trustlets, e qual é o trustlet de gatekeeper, se houver um.
- Frequência e modo do SPI do ET320, e quais trilhos os GPIOs de habilitação de LDO comandam além dos nomes
  3,3 V e 1,8 V.
- A região de memória reservada do mundo seguro e se o Kinibi responde a um kernel que não é o do Android.
- Se o leitor responde sem o serviço do Android que o acompanha, e se presença de dedo dá para ler sem capturar
  imagem.
- Se o dado selado sobrevive a reinício, que é justamente o problema conhecido aberto no S9.

## Etapa 2: protocolo fechado off-line, chamada ainda não feita (2027-01-02, manhã)

Pesquisa no driver GPL do MobiCore deste SoC, só como fonte de fatos: pedir informação do TEE
é uma fastcall SMC direta, `x0 = 0xBF000002` (`MC_FC_INFO`), `x1` com o ID da informação,
`x2 = x3 = 0`, resposta em `x0..x3` com retorno, estado e informação estendida. IDs úteis sem
carregar trustlet: 0 versão da interface MCI, 1 flags de controle, 16 configurado pelo daemon,
17 status de escalonamento e 18 status de runtime. Estados: 0 não inicializado, 1 init ruim,
2 inicializado e 3 halt. A chamada não usa memória compartilhada, não carrega trustlet, não
alimenta o ET320 e não toca RPMB, e o desenho prevê responder estado 0 antes de qualquer
inicialização. `MC_FC_INIT` e as trocas de mundo normais ficam fora, porque são mudança de
estado. Não sabido: versão do Kinibi propriamente dita, que não tem ID nesta lista, e se o
monitor seguro neste ambiente roteia a fastcall antes da inicialização, que é justamente a
prova da etapa. Nada foi implementado ou bootado nesta rodada; a chamada entra num boot pela
RAM com registradores de retorno registrados, sem LDO do leitor e sem dado de dedo.

## Etapa 2 vista no aparelho (2027-01-02)

A chamada foi feita em boot pela RAM com `tkinibi=2`, trava 11:30:40 a 11:32:17 -03, retorno ao
fastboot no slot `b`, log bruto de 57.353 bytes fora do repositório, imagem de 29.243.392 bytes com
SHA-256 `ceb4e297f0fc35799f44899b4bfa3b2acdc5f7a4c9cd755f51b61ddc0093b618`, nenhuma partição escrita.
O monitor seguro roteou a fastcall antes de qualquer inicialização: nos ids 0, 1, 16, 17 e 18 a
resposta veio com `x0` ecoando `0xBF000002`, `x1` e `x2` em zero e a informação em `x3`, com
`0x10007` no id 0, versão da interface MCI, `0x201` no id 1, flags de controle, e zero nos ids 16, 17
e 18. Estado zero em `x1` é o não inicializado previsto no desenho. Nenhum trustlet foi carregado, o
ET320 não foi alimentado, nenhum comando foi ao leitor, nenhum dado de dedo existe e o RPMB não foi
tocado. Visto: o Kinibi responde a este kernel sem inicialização. Não sabido: versão do Kinibi
propriamente dita e tudo das etapas 3 a 6, que seguem fora sem decisão e ação futuras de Luis, com
cadastro exigindo o dedo dele.

## Etapa 3: desenho fechado e implementação somente compilada (2027-01-02)

A etapa 3 foi dividida em dois boots, um passo por boot como nas outras frentes, e os dois estão implementados em
`core/drivers/input/hakios.troika_sensors.c`, atrás de boot-arg, sem nenhum boot feito e sem autorização pedida ainda
nesta rodada. No primeiro boot, `tkinibi=3`, os dois trustlets da digital são lidos da partição vendor do próprio
aparelho e os cabeçalhos deles são conferidos, mas nenhum dos dois é carregado; depois o sistema seguro é iniciado
com `MC_FC_INIT`, recebe os valores de inicialização, um `N-SIQ` vazio e tempo por `N_YIELD` até o estado ser 2, e
responde a um `GET_VERSION` pelo MCP. No segundo boot, só se o primeiro passar pelo critério abaixo,
`tkinibi=3 tkinibi_ta=1` repete isso e também abre e fecha os dois trustlets, primeiro o driver seguro
`ffffffffd0000000000000000000000e.tlbin` e depois o aplicativo de impressão digital
`ffffffff00000000000000000000000e.tlbin`, sem enviar comando a nenhum dos dois e sem alimentar o ET320. Em nenhum
dos dois boots este kernel escreve em partição alguma, pede armazenamento ao sistema seguro ou responde a pedido de
armazenamento dele. Se o próprio sistema seguro escreve no armazenamento protegido dele, o RPMB, ao iniciar ou ao
carregar um trustlet, isso não se sabe e não se afirma em nenhum dos dois sentidos; é a decisão que o mantenedor
toma ao autorizar o primeiro boot, sabendo que no Android esse mesmo sistema seguro inicia a cada boot com o daemon.

Os fatos do protocolo vieram do driver GPL do MobiCore deste SoC, lido só como fonte de fatos e sem cópia de código,
e cada um tem nome, valor e fonte. As chamadas são `MC_FC_INIT` em `0xBF000001` e `MC_FC_INFO` em `0xBF000002`, com
`N_YIELD` em 3 e `N_SIQ` em 4, de `mci/mcifc.h`; a segunda é a que a etapa 2 já viu respondida neste aparelho. O bloco
MCI segue a ordem e os tamanhos de `nq.c`: duas filas de notificação de 64 elementos, o buffer MCP de 160 bytes com
16 de flags e 144 de mensagem, 256 sessões inter-mundos de 112 bytes e o tempo de 32 bytes, num bloco estático de
32 KiB deste kernel, conferido contíguo página a página antes do `INIT`. Os valores de inicialização levam as flags
de tempo e de sessões inter-mundos e o número GIC da interrupção S-SIQ, 486, que é o SPI 454 do nó `tee` do device
tree do Exynos 9610 mais 32. Os comandos MCP são abrir sessão em 1, fechar em 3 e pedir a versão em 9, com o layout
da mensagem de abertura e a palavra de login `GPA1` de `mci/mcimcp.h`. Um buffer vai como tabela L1 falsa de
endereços físicos puros, 512 por tabela, que é o que o `mmu.c` deste SoC faz sempre; a página de controle, o TCI, é
uma página zerada, como a dos drivers que o daemon carrega, e nenhuma quando o cabeçalho do trustlet diz que não há
interface de controle. O cabeçalho MCLF e os tipos de serviço vêm de `mci/mcloadformat.h`: 1 é driver, 2 é trustlet
SP e 3 é trustlet de sistema. Um trustlet SP precisa de contêineres que o daemon acrescenta, então ele é recusado
antes de qualquer carga, e o estágio também para antes do `INIT` se o tamanho de um arquivo não for o da etapa 1b,
12.527 bytes o driver e 799.985 o aplicativo, se a magia ou o UUID do cabeçalho não forem os do nome do arquivo, ou
se o tipo de serviço não for o esperado, 1 no driver e 3 no aplicativo. Cada espera tem teto de 30 segundos, onde o
driver do Android espera para sempre, uma thread vigia cada chamada e diz no log se uma não voltar em 30 segundos, e
a thread do estágio fica presa ao núcleo em que começou, dizendo qual é pelo MPIDR, porque a do Android não é presa
a núcleo nenhum e aqui a sequência inteira fica num núcleo só.

A referência do S9 entrou só como arquitetura, um passo por boot, vigia e cada chamada registrada, e nenhum arquivo
dela foi copiado nesta rodada, com a licença conferida no `LICENSE` dela: kernel sob APSL 2.0 e o restante sob MIT.
As constantes dela não são as deste aparelho e não foram usadas: as fastcalls dela são `0xFF00000x`, a interrupção
S-SIQ dela é o SPI 233, as tabelas dela levam flags de PTE e um tipo WSM_L2 que o driver deste SoC não usa, e o TCI
de 36 bytes dela é o do aplicativo da Samsung, não o do aplicativo da EgisTec deste aparelho, cujo tamanho exato de
TCI segue não sabido e é justamente uma das coisas que o segundo boot pode revelar pela recusa, registrada com o
resultado MCP. Também não são abertos nesta etapa os drivers de partida que o daemon do Android registra, o UUID
`FFFFFFFF000000000000000000000001` sem arquivo no vendor e o gerenciador de chaves
`FFFFFFFFD00000000000000000000016.tlbin`; se a abertura de um trustlet for recusada por falta deles, o resultado fica
registrado e a fila para, sem abrir mais nada no mesmo boot. Um driver seguro pode recusar o fechamento, como o
comentário do `mcp.c` deste SoC avisa, então o fechamento do driver é registrado pelo resultado dele e não é critério
de sucesso; o do aplicativo é.

A fila, quando o mantenedor autorizar, é a mesma forma das sessões anteriores: imagem gerada na máquina do aparelho
com a receita do troika, porque a imagem leva o boot de fábrica e os argumentos com o identificador do aparelho, que
não entram no repositório nem no log; `restart_to=fastboot`, armazenamento somente leitura, `tkinibi=3` no primeiro
boot e sem `tchub` nem `tsens` no mesmo boot; tamanho e SHA-256 da imagem conferidos dos dois lados antes do boot;
trava da sessão, boot só pela RAM, retorno ao fastboot no slot `b` e ausência da trava conferidos ao fim; log bruto
fora do repositório. O primeiro boot passa se o log mostrar os dois arquivos lidos com os tamanhos da etapa 1b e os
cabeçalhos conferidos, o `INFO` antes do `INIT` com código 0, estado 0 e MCI `0x10007`, o `INIT` com código 0, o
estado 2 alcançado e o `GET_VERSION` com resultado 0 e a linha de produto e versões, terminando na linha de fim do
estágio que diz que nenhum trustlet foi carregado e o leitor não foi alimentado. Qualquer parada nomeada antes disso,
estado 1 ou 3, código diferente de zero, teto de espera estourado ou chamada que não volta, encerra a fila sem
repetir o boot e sem passar ao segundo. O segundo boot, com `tkinibi_ta=1` acrescentado e o resto igual, passa se os
dois `OPEN_SESSION` voltarem com resultado 0 e sessão diferente de zero, nenhuma notificação de saída vier dos dois
nos 500 milissegundos em que cada um recebe tempo sem comando, e o `CLOSE_SESSION` do aplicativo voltar com resultado
0, terminando na linha de fim que diz que os dois abriram sem comando e o leitor não foi alimentado. Recusa de
abertura com resultado MCP diferente de zero é resultado do estágio, registrado pelo número, e para a fila do mesmo
jeito. Nada disto foi visto no aparelho: o que existe é o desenho, o código atrás de boot-arg e a compilação isolada
do trecho novo para arm64 com as APIs simuladas, mais as bancadas de sensores, de drivers e de documentação verdes; a
compilação do kernel inteiro e a imagem ficam para a máquina do aparelho, na autorização do primeiro boot.
