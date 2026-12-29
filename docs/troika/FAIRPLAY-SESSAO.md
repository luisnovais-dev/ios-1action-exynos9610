# FairPlay no troika: a peça e a fila de uma sessão só

Estado em 2026-12-29. Onde a fila parou, o mecanismo de injeção do fork, o desenho da peça mínima que
responde no lugar do `fairplayd` e a fila de testes para **uma sessão só**. A investigação de fundo está em
[FAIRPLAY-APPSTORE.md](FAIRPLAY-APPSTORE.md). A peça está escrita e **só compilada**; nada rodou no aparelho.

**Atualização de 2026-12-29, mais recente que o resto deste documento:** a peça rodou no aparelho (ver
"Segunda/terceira imagem" abaixo) e o próximo muro, o Anisette, já tem gancho escrito e compilado —
[FAIRPLAY-APPSTORE.md](FAIRPLAY-APPSTORE.md#o-gancho-do-anisette-a-sequência-de-rede-e-a-imagem-2026-12-29).
A quarta imagem da loja (com esse gancho) também nunca foi iniciada.

## Onde a fila parou e qual é o próximo passo

Visto no aparelho (2026-12-28, 22:14–22:20, imagem completa-2, SHA-256 `11a47c3a…efe66`;
[detalhe](FAIRPLAY-APPSTORE.md#rodada-realizada-em-2026-12-28-22142220)):

- Com Wi-Fi conectado, a App Store mostrou **Cannot Connect to App Store** na aba Apps.
- Log de 17.558 linhas, com 72 `failed lookup` de `com.apple.fairplayd(.versioned)`, `No such process`.
  Nenhuma evidência de bag, Anisette, login ou catálogo.
- O relógio da tela marcava 10:18. **Pode ser 22:18 em formato de 12 horas**: não conferido.

**Próximo passo:** montar no Linux a imagem com `STORE=1` e rodar a fila. A peça responde a pergunta sobre o
FairPlay para então medir bag e catálogo.

## O mecanismo de injeção do fork

Lido no código. Já é usado em `backboardd`, SpringBoard e outros.

| Etapa | Onde | O que faz |
|---|---|---|
| Lista | [build.sh](../../core/userland/build.sh), linhas 192–198 | `INJECT`, uma linha `LIBRARY NOME NOME…`; `BT=1` acrescenta a do `BlueTool` |
| Arquivo | [build.sh](../../core/userland/build.sh), linhas 641–653 | grava `root/etc/inject.conf`, pulando biblioteca de `/redwood/lib` que não foi construída |
| Ativação | [init.c](../../core/userland/src/init.c), `configure_inject()`, linha 1588 (chamada na 1723) | junta as linhas com `;` e grava o sysctl `kern.exec_inject` |
| Kernel | [hakios.patch](../../core/xnu/hakios.patch), linhas 720–793 e a chamada em `exec_extract_strings` | a cada `exec`, compara o **nome do arquivo** e acrescenta `DYLD_INSERT_LIBRARIES`; várias bibliotecas unidas por `:` |

- O kernel faz isso porque o launchd recusa variáveis `DYLD_` na descrição de um job.
- Limite: `exec_inject_conf[512]` (linha 729 do patch). A lista padrão tem 273 caracteres; com a linha nova,
  327. Com a lista dos widgets (307, [rc.jobs.widgets](../../core/userland/rc.jobs.widgets)), uns 361.

## A peça mínima

Código: [inject_store.c](../../core/userland/src/inject_store.c). Compila para arm64 (SDK do iOS 27.3; a imagem usa
o 16.5) e passa em [inject-store-test.sh](../../core/tools/inject-store-test.sh), com classes de imitação no Mac. Isso
não é teste no aparelho. No console, as linhas começam por `hakios-store:`; o que não aparecer
em 30 s é dito como `not found`.

O fato vem das [notas do upstream](../../core/docs/ru/notes.md) (seção sobre o `appstored`): `fairplayd` era a
raiz de uma fila de promessas do AMS, e responder **uma pergunta** sobre ele fez o bag carregar. A biblioteca
`inject_store.c` de lá saiu da árvore; a daqui é escrita de novo.

| Item | Desenho |
|---|---|
| Arquivo | `core/userland/src/inject_store.c` → `obj/libhakios.store.dylib` |
| Entrada no `INJECT` | só com `STORE=1` (molde do `BT`): `/redwood/lib/libhakios.store.dylib appstored AppStore`; copiada para `root/lib` |
| Substitui 1 | `-[AMSUserAgent _sharedComponentFairPlayDeviceType]` → `@"REDWOOD-INJECTED-NOT-A-FAIRPLAY-DEVICE"` |
| Substitui 2 | `-[ACAccount ams_storefront]` → a vitrine da conta se houver; se for `nil`, `143503-2,8` (Brasil; trocar pelo país do Apple ID) |
| Substitui 3 | `-[ACAccountStore _ams_localiTunesAccountAfterUpdatingStorefront:]` → responde na hora com a conta local, sem esperar a atualização |
| Onde escreve | `/dev/console`, com prefixo próprio: cada substituição instalada, cada chamada, e a classe ou seletor que faltar |
| O que não faz | não toca chave, enrollment, identidade nem keychain; não descriptografa; não grava arquivo; não se passa por `fairplayd` |

- Valor marcado, nunca zero nem vazio: viajaria no User-Agent e no Mescal parecendo dado.
- Método ausente ou que não devolve objeto: registrar e seguir, sem criar.
- **Conferido no cache do iOS 16.5 (20F66, IPSW do iPhone X), por leitura dos metadados Objective-C:** os três
  existem, são de instância, do `AppleMediaServices`, e devolvem objeto. O terceiro recebe um `BOOL`;
  `ams_localiTunesAccount`, que a biblioteca usa para responder, também existe. Não diz o que cada um devolve
  em execução.
- O upstream mediu que a biblioteca precisa estar no `appstored` **e** no `AppStore`.
- Vitrine `143469` das notas é a da Rússia; não copiar.

## A fila de testes, numa sessão só

Uma imagem, um hash, um log, um boot. A fila para no primeiro critério que estourar.

| # | Teste | Objetivo | Evidência esperada | Critério de parar |
|---|---|---|---|---|
| 1 | Relógio | hora certa antes de qualquer pedido assinado | Ajustes → Data e Hora com data, hora e fuso iguais aos do computador (±2 min); ativar 24 horas | não corrige pelos Ajustes: montar outra imagem (`epoch` novo); não seguir |
| 2 | Wi-Fi | rede dentro do iOS | Safari abre uma página HTTPS; tráfego no log | página não abre em 3 min: parar |
| 3 | Catálogo sem login | medir a peça | após o primeiro uso, na aba Hoje, cartões de aplicativos; no log, `bag.xml` e `jetpack` com 200 | "Cannot Connect" ou "LOADING" por 3 min: parar antes do login |
| 4 | Login com Apple ID reserva | sessão de conta | conta nos Ajustes e na App Store; fluxo sem recusa no log | **uma tentativa**; recusa ou erro de ativação: registrar o texto e parar |
| 5 | Download gratuito | loja até a instalação | ícone na tela inicial e o app abre | falha no download ou instalação: parar |
| 6 | Aplicativo protegido | registrar até onde vai sem autorização FairPlay | o app abre, ou fecha ao abrir com o erro no log | último; registrar e encerrar |

Cada teste só roda se o anterior passou.

### Expectativas, para não ler errado o resultado

- **Teste 2:** os Ajustes mostram WPA2 como WEP e IP em branco mesmo com a rede funcionando
  ([WIFI-BT.md](WIFI-BT.md#sétimo-teste-scsc6-no-ios)). Não usar esses campos como critério.
- **Teste 3:** o upstream, depois do bag, parou em "LOADING" com o `jetpack` recebido. É um resultado provável,
  e já é avanço sobre "Cannot Connect".
- **Teste 4:** a recusa é o resultado mais provável. Sem SEP o `mobileactivationd` não ativa o aparelho, e o
  fork não tem a camada que gera códigos de login e se apresenta como Mac. Vale adiar o teste 4 até ela
  existir, se não se quiser arriscar a conta reserva.
- **Teste 6:** **sem autorização importada de outro aparelho.** O escopo exclui chaves ou identidade copiadas de
  outro equipamento, o que inclui a autorização do M1 antes cogitada em
  [FAIRPLAY-APPSTORE.md](FAIRPLAY-APPSTORE.md). O esperado é o aplicativo não abrir.

### Antes de ligar o aparelho

- Imagem montada em 2026-12-29 no Mac, sem recompilar o que já foi testado: kernel, loader e argumentos da
  completa-2, e o ramdisk dela reconstruído (sem mudança, sai idêntico byte a byte) com `libhakios.store.dylib` e a
  linha nova no `inject.conf`. **Nunca iniciada.** O `epoch=` é o da montagem, então montar de novo na hora do
  teste (o hash muda; anotar o do boot). Não passou pelo `build.sh` com `STORE=1`.
- Argumentos da [IMAGEM-COMPLETA.md](IMAGEM-COMPLETA.md), **com `restart_to=fastboot`** (o `mkimage.sh` não o
  acrescenta sozinho). A linha precisa caber em 920 caracteres.
- A data é o `epoch=` da montagem ([mkimage.sh](../../core/devices/troika/mkimage.sh), linha 54); o troika não
  tem RTC ligado.
- **Autorização específica:** a imagem completa monta `/var` de `userdata` para escrita. A conta e o app baixado
  ficam gravados ali depois da sessão.
- Rede 2,4 GHz WPA2; Apple ID reserva com o segundo fator à mão.
- Boot: `fastboot boot <imagem>`, uma vez, slot `b` conferido.

### Durante e ao sair

- Um leitor só na porta (`/dev/cu.usbmodem*` no Mac, `/dev/ttyACM0` no Linux): parar o `cat` antes do
  `usb-shot.py --log` e de cada comando ([IOS-BOOT.md](IOS-BOOT.md#controlar-o-ios-pela-usb-sem-toque-físico)).
- Sair: `echo return > porta`; o aparelho volta ao fastboot em cerca de 6 s.
- `python3 core/tools/store-diagnose.py <log>`; registrar veredito e hash em
  [FAIRPLAY-APPSTORE.md](FAIRPLAY-APPSTORE.md).
- **O log bruto depois do login não vai para o repositório**: pode trazer e-mail, tokens e identificadores.

## O que ainda não se sabe

- Se a peça muda algo no troika. No upstream o `fairplayd.H2` iniciava e saía; aqui o launchd responde
  `No such process`, e a chamada pode falhar na hora em vez de travar.
- A falta do processo está explicada na [rodada de 2026-12-29](FAIRPLAY-APPSTORE.md#rodada-de-2026-12-29-0707-com-a-peça-de-loja): o programa não vai no volume de sistema.
- Se as buscas de `promotedcontent` e `amsengagementd` bloqueiam alguma coisa.
- Se outros métodos vizinhos precisam entrar, e se o terceiro seletor chega a ser chamado.
- O Anisette (`-45052`/`-45061` no `adid`): avaliação e o módulo ADI vendorizado em
  [FAIRPLAY-APPSTORE.md](FAIRPLAY-APPSTORE.md#avaliação-do-apple-auth-para-o-anisette-e-o-que-entrou-2026-12-29),
  só compilado no computador, nada ligado no aparelho ainda.

## Segunda imagem, com o `fairplayd` e os logs

Montada em 2026-12-29, **não iniciada**. Sobre a imagem anterior: o `fairplayd.H2` do IPSW em `/redwood/sbin`, com o
job dele apontando para lá; `OS_ACTIVITY_DT_MODE` e console em `appstored`, `itunesstored`, `amsaccountsd`,
`amsengagementd` e `akd`; e a biblioteca pedindo o mesmo dentro do `AppStore` (não se sabe se o `libtrace` ainda lê
a variável nesse ponto). Cerca de 55 MB.

No log, ver nesta ordem: o `fairplayd` fica de pé ou sai (`com.apple.fairplayd.H2`, `exited due to`); ainda há
`failed lookup`; e o que o `appstored` diz sobre o bag. O esperado, pelo upstream, é sair com `exit(0)`.
O log pode trazer identificadores: não vai para o repositório.

## Terceira imagem, com o log do `adid`

Montada em 2026-12-29, **não iniciada**: a segunda mais `OS_ACTIVITY_DT_MODE` e console no job do `adid`, o serviço
iniciado quando a App Store pede o Anisette (erro -45061). No log, ver o que o `adid` diz entre o início dele e o
erro. Conectar o Wi-Fi antes de abrir a App Store.
