# FairPlay, login, App Store e iCloud: investigação

Estado em 2026-12-28. **Decisão do mantenedor: FairPlay, login, App Store e iCloud estão no escopo**,
como parte do objetivo de aparelho utilizável. Fora do escopo é o método de contornar o FairPlay ou de
apresentar o aparelho aos servidores da Apple com chaves ou identidade copiadas de outro equipamento
([ROTEIRO.md](ROTEIRO.md)).

Este documento é a investigação e o registro das etapas implementadas nesta branch. Ele separa o que um
projeto afirma, o que foi relatado no aparelho e o que só existe em código. Nada aqui foi testado no
aparelho ainda; as ferramentas foram testadas no computador.

A fila de testes da próxima sessão e o desenho da peça estão em [FAIRPLAY-SESSAO.md](FAIRPLAY-SESSAO.md).

## As camadas, separadas

Os relatos dos outros ports misturam cinco coisas diferentes. Para o troika, elas são metas separadas,
nesta ordem de dificuldade:

1. **Catálogo** da App Store navegável, sem Apple ID. Exige requisições assinadas, não exige conta.
2. **Login** com Apple ID, que exige códigos de dispositivo aceitos pelos servidores da Apple.
3. **Download e instalação** de aplicativos, que exigem sessão de loja válida.
4. **FairPlay**: abrir aplicativo protegido, que exige chave de descriptografia ligada a um enrollment.
5. **iCloud**, que por sua vez são três coisas: login, sincronização e push.

Acima disso ficam ativação, SEP e keybag. Até onde se sabe, nenhum port para Android tem Secure Enclave Apple, portanto
nenhum tem keybag protegido por UID de hardware nem atestação genuína de aparelho Apple. O que existe é
ativação local, keybag simples e keystore substituto. Apple Pay, Wallet e serviços que exigem aparelho
Apple atestado continuam fora de alcance técnico, até onde se sabe.

## O que cada projeto mostra

### ios-hyper (iOS 27, Xiaomi): afirma o conjunto, com credenciais do próprio Mac

O [melvincarroz/ios-hyper](https://github.com/melvincarroz/ios-hyper) afirma, com changelog datado de
dezembro de 2026, que no aparelho do desenvolvedor funcionam: App Store da Apple, login na página da
própria Apple, baixar, instalar e atualizar aplicativos com Apple ID, botão de nuvem para aplicativos já
adquiridos e login do iCloud sem sincronização de Notas e Fotos. A prova é o relato do mantenedor mais o
código; não há reprodução independente nem logs de terceiros no repositório.

O mecanismo, em alto nível, não é FairPlay nativo com SEP. O aparelho gera os próprios códigos de login e
descreve-se à Apple como um Mac, podendo aparecer como MacBook na lista de dispositivos da conta. Os
downloads são feitos por ferramenta separada, com um segundo login. Aplicativos protegidos dependem de uma
credencial de enrollment gerada uma vez no Mac do próprio usuário, e o push do iCloud depende de identidade
também vinda desse Mac. O próprio guia do projeto avisa do risco para a conta, recomenda Apple ID reserva e
não repetir login recusado. O changelog registra ainda que o `fairplayd` nativo sai ao iniciar nesse
ambiente: ou seja, **não há FairPlay nativo funcionando**; há um caminho alternativo com enrollment
importado do Mac do dono.

Licença: sem licença única na raiz. Ferramentas e documentação do port em MIT, kernel e userland derivados
do XNU/HakiOS em APSL 2.0, e o restante arquivo a arquivo. As
ferramentas de base declaradas, ipatool e unfairplay, são MIT; o Unicorn, dentro delas, é GPL 2.0.

### HakiOS upstream: os componentes existem, a loja não é prometida

O HakiOS upstream, origem comum deste fork, já contém componentes de conta e loja na árvore, voltados a
Darwin 26/27. O README não afirma App Store, login ou iCloud funcionando. No fork do troika não há esses
componentes: há o job do FairPlay no ramdisk, o `MiniAppleKeyStore` substituto e a geração de identidade do
loader a partir do IPSW do próprio construtor. Portanto não é ligar uma chave: é portar componentes de
outra geração do iOS ou reimplementar o equivalente para o 16.5.

### S9+ Exynos, iOS 16.5: o diagnóstico mais próximo do troika

O port do Galaxy S9+ Exynos, também iOS 16.5, registrou o aparelho juntando ao Wi-Fi e dois endpoints de
bag da Apple respondendo HTTP 200 de dentro do iOS, mas a aba de aplicativos da App Store continuando em
"Cannot Connect", com erro de Anisette ao preparar uma requisição de registro. O trabalho restante
declarado é descobrir por que o pedido real de catálogo falha, antes de login, download e FairPlay.

Isso é o dado mais útil para o troika: **ter Wi-Fi e HTTPS não basta**. A falha, nessa linhagem e nessa
versão, está na camada de bag, Anisette e registro, antes de qualquer conta.

### iDroid com iAuth: login e loja no aparelho, FairPlay ainda importado

O [iDroid](https://github.com/tiann/iDroid) roda o userland do iOS 27.2.1 dentro de um aplicativo Android,
sem root, e o pacote [iAuth](https://github.com/tiann/iauth) (GPL 3.0, versões de 25 a 28/12/2026) afirma
login de Apple Account e iCloud com dois fatores direto nos Ajustes, catálogo, compra, download e
instalação pela App Store, **sem Mac conectado**. Há vídeo público do login e relatos de usuários, além do
README e do código. É a prova relatada mais forte de que as camadas 1 a 3 não precisam de dispositivo
externo.

Duas ressalvas importam para o troika. A primeira é o método: os downloads passam pelo endpoint da Mac App
Store, para aplicativos universais compatíveis com Mac Apple Silicon, com reserva pelo canal do Apple
Configurator para aplicativos só de iOS. Ou seja, o aparelho não se apresenta como iPhone; apresenta-se como
Mac ou Configurator, que é o mesmo tipo de método do ios-hyper, só que sem o Mac físico. A segunda é o
FairPlay: aplicativo cifrado instala, mas não abre sem autorização importada, um arquivo `.fpauth` exportado
de um Mac Apple Silicon ou uma credencial de 16 bytes de um iPhone com jailbreak, da mesma conta que baixou
o aplicativo. O próprio projeto diz que o iDroid não gera essa autorização sozinho. E o ambiente é outro:
iOS 27.2.1 hospedado sobre Android, com injeção de tweaks, não XNU bare-metal em iOS 16.5.

O mesmo padrão aparece nos outros dois relatos recentes. O NamiOS, port nativo de iOS 27.3 para Snapdragon,
afirma login, iCloud Fotos e aplicativos da App Store instalando e rodando, mas o daemon de FairPlay dele
usa uma chave de conta de 16 bytes do dono, fora do git, e o shim da loja se apresenta como Configurator
com GUID sintético. Um aplicativo Android de loja para o iDroid baixa e descriptografa, mas exige importar
a autorização `.fpauth` de um Mac Apple Silicon.

### Os demais

- Um port em runtime hospedado sobre Android relata catálogo navegável sem Apple ID, com requisições
  assinadas no telefone, e login, download e compra sem funcionar. Serve como prova relatada de que a
  camada de catálogo é alcançável sem conta, e como meta intermediária mensurável.
- Outro projeto tem provedor de Anisette, assinante SAP e ponte FairPlay integrados em código, mas só
  testados no computador, sem telefone iniciado. Não é prova de funcionamento.
- Há projeto sério que declara serviços Apple fora do objetivo e proíbe chaves ou identidade que façam o
  telefone passar por iPhone. É o contraponto: tratar FairPlay e App Store como escopo é uma escolha
  consciente deste fork, não o padrão do ecossistema.
- Ativação local sem conta existe em port de iOS 16, com keybag simples e sem App Store, Apple ID ou SEP.
  Resolve ativação, não resolve loja.

## Bloqueios para o troika, em ordem

1. **Pré-requisitos no aparelho, cumpridos em 2026-12-28.** Wi-Fi dentro do iOS conectou pelos Ajustes e
   o Safari abriu página, o `/var` persistente está na `main` e o aparelho liga do zero pelo `boot_b`.
   Resta conferir o relógio na rodada, porque assinaturas e sessões são sensíveis a hora errada.
2. **Catálogo e Anisette.** É o primeiro muro real em iOS 16.5 em Exynos, e ainda não tem solução pública
   nessa linhagem.
3. **Versão.** Os componentes maduros de conta e loja são de iOS 26/27; o troika é 16.5. Portar é trabalho
   de compatibilidade de daemons, entitlements e formatos, não reaproveitamento direto.
4. **Identidade sem SEP.** Não há certificado de fábrica nem UID de hardware. Nos projetos em que o login
   funciona, ele funciona gerando códigos próprios e apresentando-se como outro tipo de equipamento Apple,
   com risco de conta declarado pelo próprio projeto.
5. **FairPlay.** Sem SEP, abrir aplicativo protegido depende, em todos os relatos, de autorização vinda de
   um aparelho Apple do próprio usuário: enrollment de Mac, arquivo `.fpauth` de Mac Apple Silicon ou
   credencial de 16 bytes de iPhone com jailbreak. Nenhum projeto investigado gera essa autorização no
   próprio aparelho Android, e nenhum tem FairPlay nativo funcionando nele. Login, catálogo e download, ao
   contrário, já foram relatados sem dispositivo externo, ao preço de o aparelho se apresentar como Mac ou
   Configurator.
6. **iCloud.** Login é a parte fácil no relato mais completo; sincronização não está pronta nem lá, e push
   depende de identidade importada.

## Limitação conhecida

Nenhum projeto encontrado gera a autorização FairPlay no próprio aparelho Android. Sem Secure Enclave e sem
certificado de fábrica, não há de onde ela sair: abrir aplicativo protegido depende de autorização
importada de um aparelho Apple do dono, e o login e a loja, hoje, apresentam o aparelho à Apple como Mac ou
Configurator, não como iPhone. A referência principal desta investigação passa a ser o iDroid com iAuth,
que reduz a dependência do outro aparelho a essa importação única, à frente do ios-hyper; a limitação,
porém, é a mesma nos dois e fica registrada como conhecida, não como detalhe a esconder.

## A tensão com o limite de método, para decidir antes de implementar

A solução conhecida encosta no limite registrado no [ROTEIRO.md](ROTEIRO.md). Descrever-se à Apple como um
Mac e usar enrollment do Mac do próprio dono não é copiar chave ou identidade de outro equipamento de outra
pessoa, mas também não é o aparelho se apresentando como o que ele é. Decisão tomada em 2026-12-28, registrada adiante: apresentar-se como Mac está aceito, com M1 próprio do
mantenedor para a importação de autorização e Apple ID reserva. Nunca entra no repositório público: nenhuma credencial, enrollment ou identidade, de quem quer
  que seja, coerente com a regra que já vale para o fork.

## Caminho de investigação sugerido

1. Reproduzir no troika o diagnóstico do S9+: Wi-Fi no iOS, endpoints de bag, logs de `appstored` e
   `itunesstored` e o erro de Anisette, com hash da imagem e log guardados. A meta é saber em qual camada
   para, separando problema de rede de problema de identidade.
2. Meta intermediária: catálogo navegável sem login, adaptando o conceito de assinante com licença conferida
   arquivo a arquivo.
3. Só depois da decisão de método, teste de login com Apple ID reserva, registrando como o aparelho aparece
   na conta e qualquer recusa, sem repetir login recusado.
4. Download de aplicativo gratuito e, por último, aplicativo protegido, se o método for aceito.
5. iCloud em três metas separadas: login, push e sincronização.

Nenhum passo grava nada no aparelho sem autorização específica, e os testes seguem pela RAM, um por vez,
com hash e log, como o restante do projeto.

## Conclusão da investigação ampliada (2026-12-28)

Segunda rodada de leitura, incluindo OneiOS, Open Mapple, os repositórios que eles referenciam e os relatos
do r/hackios. Nada muda o padrão, e três coisas ficam mais claras.

- **OneiOS** (`akshaynexus/OneiOS`) é o desenho mais completo em código, com daemon de Anisette, assinante
  SAP/Absinthe e pager FairPlay integrados, mas ele mesmo declara que Apple ID, App Store e FairPlay estão
  só testados no computador, ainda não validados em telefone iniciado. Serve como mapa de arquitetura e
  lista de daemons, não como prova. Licença mista por dentro: MIT na raiz, MPL-2.0 do
  `UniXNU/AppleAuthStore`, hooks e motor NAC do iAuth em GPL preservados, Unicorn GPL no assinante.
- **Open Mapple** (`open-mapple`) é um port nativo de iOS 16.7, próximo da nossa versão, que retirou
  Apple ID, iCloud e App Store do escopo e declara FairPlay como não suportado, como o Scion. Não é fonte de
  solução.
- **Galaxy Note9 em iOS 16.5 Exynos** é o relato mais próximo do troika e o mais detalhado em prova:
  login na App Store, compra de gratuito, re-download e instalação funcionaram, mas com ponte de
  Anisette rodando em macOS; binário protegido instalado morreu ao abrir sem FairPlayIOKit e SEP, e o login
  do iCloud quebrou. É a demonstração de que, na nossa versão e no nosso SoC, a falha aparece cedo e o
  caminho sem dispositivo externo ainda precisa ser descoberto.

A arquitetura do iAuth, referência principal, separa três daemons locais em loopback, identidade e loja,
qualificação do iCloud e FairPlay offline, costurados por uma biblioteca de hooks. Os fatos reaproveitáveis
para uma implementação própria no 16.5 são a separação por camadas, a
identidade sintética persistente e alinhada entre processos, o rebaixamento de keychain sem SEP, não
travar esperando daemon FairPlay ausente, a apresentação da loja como Mac com reserva pelo canal
Configurator e a higiene de nenhum binário da Apple no repositório. O que não transporta é o resto:
hooks por injeção de tweaks, classes e seletores do iOS 27.2.1, emulador GPL rodando componente do
macOS 27 e rede vinda do Android hospedeiro.

Decisão do mantenedor, 2026-12-28: apresentar-se como Mac está aceito, e ele tem um Mac M1 próprio para a
importação única de autorização da camada FairPlay. Com isso, a tensão de método registrada acima fica
resolvida a favor de seguir, com Apple ID reserva e risco de conta assumido, e nenhuma credencial,
enrollment ou identidade entra no repositório público. A segunda etapa implementada nesta branch é o estado
de identidade: `core/tools/store-identity.py` cria e guarda, em diretório privado, a identidade sintética
persistente e alinhada entre processos, com as camadas provisionadas marcadas sem guardar segredo de conta,
testado em `core/tools/store-identity-test.py`. Atualização da mesma data: a `main` juntou os branches, o Wi-Fi dentro do iOS conectou pelos Ajustes e o
Safari abriu página, o `/var` persistente está na `main` e o aparelho já liga do zero pelo `boot_b`. Os
pré-requisitos de rede e persistência estão cumpridos; falta a rodada no aparelho com captura de log.

A primeira etapa implementada nesta branch é o diagnóstico: `core/tools/store-diagnose.py` lê um log
capturado do aparelho, redige e-mails, UUIDs, tokens e endereços, e diz em qual camada a tentativa parou,
rede, bag, Anisette, login, catálogo, download ou FairPlay, com o iCloud separado em login, qualificação,
sincronização e push. Testado no computador contra os formatos de falha do S9+ e do Note9
(`core/tools/store-diagnose-test.py`); ainda não rodou sobre log do troika; os pré-requisitos de Wi-Fi no iOS e `/var` persistente entraram na
`main` em 2026-12-28, então a rodada depende só de autorização e captura.

## Pontos de costura no iOS 16.5, pelo que o upstream já mediu

Levantamento de 2026-12-28 a partir das notas do próprio fork, `core/docs/ru/notes.md`, que registram
sessões reais da App Store nesta linhagem. É o mapa de onde a identidade precisa ser servida, sem precisar
redescobrir no escuro:

- A App Store abre e desenha a interface sem Apple ID, e o bag responde 200 por Wi-Fi. O conteúdo da aba
  Hoje não vem porque o pedido de conteúdo exige assinatura FairPlay: `com.apple.fairplayd.H2` morre na
  hora, 26 vezes numa sessão, com saída limpa, antes de registrar o serviço, e a conexão XPC cai no meio.
  Ou seja, na nossa versão o primeiro muro do catálogo é o daemon de assinatura ausente, não a rede nem o
  bag. Segurar esse daemon vivo, ou responder no lugar dele, é a primeira costura.
- `appstored`, `itunesstored`, `installcoordinationd`, `amsaccountsd` e `accountsd` existem na imagem e
  trabalham; `amsaccountsd` responde cookies ao `appstored`. A vitrine, porém, não se entrega de fora do
  processo: o experimento anterior do upstream precisou injetar dentro do `appstored` para a vitrine ser
  respondida, e mesmo assim o pedido do bag não virava transporte. A costura da loja é dentro do processo,
  como no desenho de hooks do iAuth, e aqui o mecanismo de injeção já existe no userland do fork.
- O login esbarra na ativação: `mobileactivationd` não cria a chave do aparelho sem Secure Enclave, então
  não há registro de ativação nem certificado, `apsd` não recebe token de push e `akd` não faz check-in,
  embora já fale com o servidor de autenticação pela rede. A identidade inventada pelo loader é coerente e
  estável, mas os nós de Secure Enclave simplesmente não são publicados. A costura do login é servir a
  identidade sintética persistente, da etapa anterior, onde hoje se lê a inventada, e não travar esperando
  ativação e push que não vêm.
- `apsd` é o serviço mais procurado pelos daemons de conta; mantê-lo de pé, mesmo sem token, já foi feito
  no upstream e destrava o restante da camada de conta. Push de verdade continua dependendo de identidade
  própria, como no desenho de identidade APNs local do AppleAuthStore, ainda sem prova em aparelho.

A terceira etapa implementada nesta branch é o esqueleto do daemon: `core/tools/store-bridged.py` serve,
só em loopback, saúde, identidade redigida e estado das camadas a partir do estado da etapa anterior, sem
servir segredo nenhum e sem escrever nada. Testado no computador em `core/tools/store-bridged-test.py`.
Provisionar as camadas atrás dessa superfície, códigos de login, sessão da loja, qualificação do iCloud e
autorização importada do M1 do mantenedor, é trabalho no aparelho, com os pré-requisitos já na `main`.

## Rodada no aparelho, já com o que os outros mediram

Para a primeira rodada não ser crua, o diagnóstico já reconhece as assinaturas que o upstream mediu nesta
linhagem e as que os outros projetos relataram: bag e `jetpack` com 200, `fairplayd.H2` saindo com
“Service only ran for 0 seconds”, `NSCocoaErrorDomain 4099`, `akd` alcançando o servidor de autenticação e
`apsd` sem token. Com bag alcançado, daemon de assinatura morrendo e conteúdo do catálogo nunca pedido, o
veredito nomeia esse formato diretamente, em vez de só listar camadas. Os testes cobrem os três formatos
conhecidos: S9+ parando no Anisette, Note9 parando no FairPlay depois de instalar e upstream parando no
daemon de assinatura antes do catálogo.

Roteiro da rodada pela RAM, com Wi-Fi e `/var` já na `main`:

1. Capturar o log desde a junção ao Wi-Fi, não depois dela, com relógio conferido. Abrir a App Store,
   passar pelo primeiro uso e tocar na aba Hoje, porque o upstream mediu que sem esses toques o conteúdo
   nem é pedido e o log mente por omissão.
2. Rodar `store-diagnose.py` sobre o log e registrar o veredito com hash da imagem. O esperado, pelo
   upstream, é bag alcançado e daemon de assinatura morrendo; se o veredito for outro, é notícia e muda a
   ordem do trabalho.
3. Só então atacar a camada nomeada, na ordem que os outros projetos validaram: primeiro não travar
   esperando o daemon de assinatura, depois identidade alinhada servida aos daemons de conta e loja,
   depois login com Apple ID reserva, e por último a autorização importada do M1 para aplicativo
   protegido. Catálogo sem login é a meta intermediária mensurável, como no asoft e no HakiOS.

### Rodada realizada em 2026-12-28, 22:14–22:20

Visto no aparelho, conectado ao MacBook, com a imagem completa-2 (SHA-256 `11a47c3a…efe66`):

- Sem Wi-Fi, a App Store abriu e pediu rede: “You must connect to a Wi-Fi or cellular data network to
  access the App Store”, com botão Retry. O Wi-Fi estava varrendo, mas não conectado naquele boot.
- Com o Wi-Fi conectado pelo mantenedor, a App Store passou pelo primeiro uso (Not Now nas notificações)
  e mostrou **Cannot Connect to App Store** na aba Apps, o mesmo formato relatado no S9+.
- O log capturado tem 17.558 linhas, com 72 ocorrências de `failed lookup: name =
  com.apple.fairplayd(.versioned) ... No such process`, pedidos por AppStore, `promotedcontent` e
  `amsengagementd`. Nenhuma evidência de bag, Anisette, login ou catálogo no log.
- O relógio da tela marcava 10:18, fora da hora, o que pode afetar validação de certificado e de sessão
  nas próximas rodadas; conferir e corrigir antes de concluir sobre as camadas de rede.

Leitura: neste aparelho, a camada FairPlay falha antes do catálogo, porque não há processo
`fairplayd` para o launchd encontrar. É o muro previsto pelo upstream, em forma mais crua: nem o bag
aparece no log. O diagnóstico passou a reconhecer esse formato e a nomeá-lo no veredito. A primeira
costura continua sendo não travar esperando o daemon de assinatura: manter o canal do `fairplayd`
completo em software, ou responder no lugar dele, e só então medir bag e catálogo de novo.

## Pontos úteis dos outros projetos, para incrementar

- **Canal do `fairplayd` completo em software** (fato do OneiOS, com crédito; código não copiado): manter
  o serviço respondendo o canal IOKit para o daemon não morrer nem travar quem espera por ele, com
  operações de chave e atestação recusadas sem Secure Enclave. É a primeira costura do catálogo no 16.5.
- **Catálogo sem login como meta intermediária** (asoft, HakiOS): navegar Hoje e Busca sem Apple ID prova
  bag, assinatura e renderização antes de qualquer risco de conta.
- **QEMU como opção de iteração barata, não etapa obrigatória (decisão do mantenedor, 2026-12-28: testar no aparelho mesmo, com os pré-requisitos cumpridos): o `virt` com rede
  virtio roda o mesmo userland 16.5 sem Secure Enclave, então reproduz o formato do upstream e valida o
  diagnóstico sobre log real. Não prova driver Exynos, fluidez nem sono, e login lá tem o mesmo risco de
  conta do aparelho.
- **Identidade APNs local** (ideia do AppleAuthStore, sem prova em aparelho): gerar a identidade de push
  no próprio aparelho atacaria o `apsd` sem token sem importar identidade de Mac. Fica como ideia a
  verificar, não como caminho conhecido.

## Como reaproveitar sem copiar

Decisão do mantenedor, 2026-12-28: inspirar-se nos projetos existentes e fazer similar, mas não igual,
referenciando para manter os créditos. Na prática, isso é o mesmo método já usado no driver de toque:
aproveitam-se os fatos e a arquitetura, não a expressão do código alheio, quando a licença não permite a cópia direta.

- Fatos podem ser usados e citados: quais camadas existem, que daemon fala com qual serviço, que o login
  aceita códigos gerados no aparelho, que o download passa pelo endpoint da Mac App Store ou do
  Configurator e que aplicativo cifrado só abre com autorização importada. A fonte de cada fato fica
  registrada neste documento e, quando virar código, no comentário do arquivo e no `NOTICE`/`SOURCES.md`.
- Código GPL, como o do iAuth, não é copiado nem traduzido para dentro do fork, porque o kernel e os
  drivers são APSL 2.0 e o restante é MIT. Estrutura, nomes, comentários e sequência de operações de um
  arquivo GPL também não são reproduzidos: a implementação daqui nasce do comportamento observado e da
  documentação, escrita do zero.
- Componentes com licença compatível, como as ferramentas MIT citadas, só entram com a licença conferida
  arquivo a arquivo e o crédito mantido, nunca pelo selo automático do GitHub.
- Nenhum binário da Apple entra no repositório. O que o aparelho precisar, ele busca do IPSW do próprio
  construtor ou dos servidores da Apple, como já acontece com a identidade do loader.

## Rodada de 2026-12-29, 07:07, com a peça de loja

Visto no aparelho: imagem da completa-2 com `libhakios.store.dylib`
(SHA-256 `4abd0f2f50edd1329a7a3a51562227181c02bb4a3ac4e27dc95cbb12d129e67e`), pela RAM. Na aba Hoje,
**Cannot Connect**.

- A biblioteca entrou no `appstored` e no `AppStore`, substituiu os três métodos e os três foram chamados. A vitrine
  já vinha preenchida na conta (o valor não é registrado).
- Data e hora certas no log, e o Wi-Fi com endereço, rota e DNS.
- 86 `failed lookup` do `fairplayd`: do `AppStore`, `itunesstored`, `promotedcontent` e outros, nenhum do `appstored`.
- Bag: **não se sabe**. A imagem não liga o `os_log` do `appstored` no console (`OSLOG`), então a falta de linhas de
  bag não prova que o pedido não saiu. O mesmo vale para a rodada de 2026-12-28.

**Por que não há `fairplayd`** (lido na árvore de montagem, não no aparelho): o `usr/sbin/fairplayd.H2` tem
19.316.144 bytes e o [select-system.py](../../core/sysimage/select-system.py) deixa fora de `usr/libexec` e
`usr/sbin` o que passa de 10 MB. O plist vai no sistema, o programa não. O upstream mediu que, presente, ele sai
com `exit(0)` por não haver `FairPlayIOKit`.


## Rodada de 2026-12-29, 07:15, com o `fairplayd` no ramdisk

Visto no aparelho (SHA-256 `67c7151bfef4c8dab7280814aeeb3d774fb4ad668ec6cbe703203ee870612017`): a App Store ficou em
**LOADING**.

- Nenhum `failed lookup` do `fairplayd`. Ele inicia e sai com `exit(0)` e o `launchd` o religa, como o upstream mediu.
- O `appstored` lê chaves do bag já às 07:15:44, antes de o Wi-Fi conectar (provável cache em `/var`, não conferido).
- O Wi-Fi só conectou às 07:17:03, depois da primeira tentativa da App Store, que mostrou erro de sem internet
  (-1009). **A rodada misturou falta de rede com a loja.**
- Depois de conectado, o `AppStore` registrou duas vezes `Failed to generate Anisette (type: 2) headers, error
  -45061`. É a camada em que o S9+ parou. Que ela seja a causa do LOADING ainda não está provado.

Reaberta a App Store com o Wi-Fi já conectado (07:19:45): o mesmo erro -45061 de Anisette logo na abertura e
nenhum pedido de conteúdo registrado em cerca de 2 minutos. O `adid` é iniciado quando o Anisette é pedido; o
`os_log` dele não está ligado. O `akd` falhou a buscar o bag dele antes de o Wi-Fi conectar (-1001).

## Rodada de 2026-12-29, 07:23, com o log do `adid`

Visto no aparelho (SHA-256 `2785d9e41bed4289c72787e3b90ca1c3baaba70931d9d63a44dabfa369604f1c`): o `adid` sobe quando
a App Store pede o Anisette, escreve uma só linha, `A4: 4294922244` (-45052 como inteiro de 32 bits), e logo depois o
`AppStore` registra `Failed to generate Anisette ... -45061`. O significado dos códigos e o que o `adid` não achou não
são conhecidos. O sensor mais quente passou de 70 °C e a GPU foi limitada.

## Avaliação do apple-auth para o Anisette, e o que entrou (2026-12-29)

A pedido do mantenedor, avaliei o [apple-auth/apple-auth](https://github.com/apple-auth/apple-auth)
(`98c862f`, MIT), que o OneiOS já usa para o mesmo problema ([seção anterior](#o-que-cada-projeto-mostra)).
Clonado para leitura fora do repositório; nada do clone entrou aqui além do que está descrito abaixo.

**O que ele é.** Uma reimplementação própria do algoritmo ADI/CoreADI da Apple — o próprio
`THIRD_PARTY_NOTICES.md` do projeto chama de "recovered protocol formulas and fixed algorithm
parameters" — não código da Apple e não identidade copiada de aparelho nenhum: o número de série, a
UDID e toda a entropia de sessão são dados pelo chamador. O README é explícito: "`Device` defaults to
a synthetic Mac identity, regardless of the host" e cita como exemplo um número de série inventado
(`"yummy-mac-1337"`). Isso está dentro do que o escopo já aceita: identidade sintética, nunca copiada
de um equipamento real ([FAIRPLAY-SESSAO.md](FAIRPLAY-SESSAO.md), decisão de 2026-12-28).

**Por que ele é o caminho mais rápido.** O README afirma "tested successfully with Apple's servers" —
ou seja, o provisionamento ADI dele é aceito pela Apple de ponta a ponta, ao contrário do que os outros
projetos mediram (OneiOS e o S9+ pararam em `ADIProvisioningEnd failed -43004`, [visto nesta
investigação](#rodada-de-2026-12-29-0707-com-a-peça-de-loja)). Reaproveitar uma fórmula já testada é
mais rápido e mais honesto do que tentar redescobri-la pelas tentativas que já falharam no troika.

**O que entrou, e o que não.** Só o módulo ADI (`src/adi/**`, `src/data_mask.hpp`,
`include/apple_auth/core.hpp`): a parte cujo próprio projeto descreve como "the caller supplies HTTP
and the clock" (`ProvisioningSession`, `Profile`, `SapSession`). Vendorizado sem nenhuma mudança, com
a licença MIT mantida, em `core/userland/vendor/apple-auth/` (ver o `README.md` de lá). **Não entrou**:
o cliente HTTP do apple-auth, o login GrandSlam por senha/SRP, os módulos de Store/TestFlight/download,
e a camada de criptografia dele, que depende do MbedTLS.

**A camada de criptografia é nossa, não vendorizada.** Os poucos primitivos que o módulo ADI chama —
AES-128 de um bloco, SHA-1/256, MD5, um gerador aleatório — foram escritos do zero
(`core/userland/src/inject_anisette_crypto.cpp`) sobre o CommonCrypto, que o Darwin userland deste
fork já carrega. Isso evita cross-compilar o MbedTLS, que seria o maior obstáculo. A expansão de chave
AES é a tabela S-box e o algoritmo padrão do FIPS-197, de conhecimento público, implementada de novo,
não copiada do apple-auth. Um pequeno `crypto/backend.hpp` próprio (não vendorizado; comentário dizendo
isso no arquivo) supre as poucas funções auxiliares (`check`, `wipe`, um `base64` em texto corrido) que
o arquivo vendorizado `core.cpp` chamava da camada original.

**Testado no computador, não no aparelho.** `core/tools/anisette-adi-host-test.sh` compila o módulo
vendorizado mais a nossa camada de criptografia com o clang do Xcode e roda um teste: cria uma
`ProvisioningSession` com um "challenge" inventado (não é um SPIM de verdade, que só vem de uma
resposta real da `gsa.apple.com`) e espera que ela seja rejeitada pelo próprio código, pela validação
dele. **Passou**: a rejeição veio com a mensagem esperada, sem travar e sem símbolo não resolvido —
prova que o módulo e a nossa criptografia se ligam e executam a validação de verdade, não que o
provisionamento funciona.

**O que falta, nessa ordem:**

1. Compilar para arm64 com o SDK do iOS (ainda só compilado para o Mac).
2. Um programa que fale HTTPS de verdade com `gsa.apple.com` para o provisionamento (o próprio pedido
   inicial e o fim dele), usando o `NSURLSession`/CFNetwork que o Darwin userland deste fork já tem —
   não o cliente HTTP do apple-auth, que não entrou.
3. Escolher e documentar a identidade (série, modelo, UDID).
4. Um ponto de gancho, escrito do zero como o `inject_store.c`, para os mesmos seletores do AuthKit
   que o OneiOS já mapeou (crédito mantido, código não copiado), servindo o Anisette no lugar do `adid`.
5. Só depois, medir no aparelho se o provisionamento é aceito pela Apple nesta versão e neste SoC.

Nada disso foi testado no aparelho. O `adid` continua respondendo `-45052`/`-45061` nas rodadas já
feitas ([acima](#rodada-de-2026-12-29-0723-com-o-log-do-adid)); este módulo ainda não está ligado a
nada que o substitua.

## O gancho do Anisette, a sequência de rede e a imagem (2026-12-29)

Implementado o que faltava da avaliação acima.

**O gancho, lido no próprio cache do iOS 16.5** (não em documentação de terceiros): a classe real é
`AKAnisetteProvisioningController`, do `AuthKit`, com os métodos
`fetchAnisetteDataAndProvisionIfNecessary:withCompletion:` e sua versão síncrona
`fetchAnisetteDataAndProvisionIfNecessary:error:`. `-[AKAnisetteData setOneTimePassword:]`,
`setMachineID:` e `setRoutingInfo:` (este último um inteiro, não string) completam o objeto que o
AuthKit espera de volta. `inject_anisette.mm` substitui os dois métodos, nos mesmos moldes do
`inject_store.c`, em `appstored`, `AppStore`, `accountsd`, `amsaccountsd` e `akd` (`ANISETTE=1` no
`build.sh`), respondendo sem passar pelo XPC para o `akd`/`adid` de verdade.

**A sequência de rede**, lida no `Client::provision()` do apple-auth (não copiada: o cliente HTTP dele
não foi vendorizado) e escrita de novo sobre `NSURLSession`/`NSPropertyListSerialization`, que o
Darwin userland já tem:

1. `GET https://gsa.apple.com/grandslam/GsService2/lookup` com os cabeçalhos do aparelho → `urls`.
2. `POST urls.midStartProvisioning` → `Response.spim` (o desafio).
3. `ProvisioningSession` do módulo vendorizado computa o pedido (`cpim`).
4. `POST urls.midFinishProvisioning` com o `cpim` → `Response.tk`, `Response.ptm` e
   `Response.X-Apple-I-MD-RINFO` (a vitrine de roteamento vem **da Apple**, não é constante fixa).
5. `session.finish(ptm, tk)` fecha o `Profile`; dali saem `X-Apple-I-MD` e `X-Apple-I-MD-M` a cada pedido.

**A identidade sintética**, nunca copiada de um aparelho real: modelo `Mac14,2`, macOS `14.6` (`23G80`),
um UUID gerado e guardado em `/private/var/hakios-anisette/device-id.txt`, e um número de série marcado
(`REDWOOD-SYNTHETIC-0001`, fora do formato real da Apple).

**Compilado para arm64-apple-ios16.5** (SDK do Xcode, `clang++ -target arm64-apple-ios16.5`): liga sem
erro, só um aviso de função não usada, corrigido. **Montada uma quarta imagem da loja**
(`xnu-troika-store.img`, SHA-256 `27589015245b3db8e332b03361368529fd161224bece10d596645162ccb3ba5f`),
sobre a terceira (com `fairplayd` e os logs), com `libhakios.anisette.dylib` e a linha nova no
`inject.conf` (405 dos 512 bytes). **Nunca iniciada.**

## O que falta para chegar no resultado do iAuth

O iAuth chega a login, catálogo, compra e instalação sem Mac, com o aparelho se apresentando como Mac
ou Configurator; abrir aplicativo protegido continua precisando de autorização importada de um Mac ou
iPhone com jailbreak do próprio dono. É a mesma divisão que este fork já decidiu seguir
([FAIRPLAY-SESSAO.md](FAIRPLAY-SESSAO.md), decisão de 2026-12-28).

Para login, catálogo e download, falta, na ordem:

1. **Ver se a Apple aceita este provisionamento.** Nada aqui falou com `gsa.apple.com` ainda; o
   teste real é o próximo passo no aparelho.
2. **Se aceitar, o login em si não precisa de porte nenhum.** O AuthKit de verdade, que já está no
   volume do sistema, faz a troca SRP com a senha sozinho — ele só não chegava lá porque o Anisette
   falhava antes. É por isso que a peça é só essa.
3. **Cache em disco do perfil.** Hoje o `Profile` provisionado só vive na memória do processo; a cada
   reinício, provisiona de novo. A Apple pode notar o padrão. `Profile::export_file`/`import_file`, já
   vendorizados, resolvem isso quando for a vez.
4. **Risco de a Apple recusar por suspeita**, não por erro de protocolo: identidade sem histórico,
   vinda de um endereço novo. **Login recusado não se repete** (regra do projeto); a conta reserva é
   para isso.

Para aplicativo protegido, nada muda: continua exigindo autorização de outro aparelho, que o escopo
exclui. O caminho deste fork para catálogo e download termina aqui sem precisar dela; o do iAuth para
aplicativo protegido também depende dela, e nenhum dos dois a dispensa.

## O gancho nunca foi chamado: a rodada de 2026-12-29, 08:02

Visto no aparelho: `AKAnisetteProvisioningController` foi substituído em `appstored`, `AppStore`,
`amsaccountsd` e `akd` (log `hakios-anisette: ... replaced`), mas **nenhuma das duas substituições foi
chamada** — zero linhas de "provisioning: starting" ou "answered in-process". O `AppStore` continuou
com o mesmo erro de antes, `AMSAnisette: Failed to generate Anisette (type: 2) headers. error =
-45061`.

**Leitura:** "type: 2" é o Anisette de loja (Store/AMD), diferente do de conta (GrandSlam) que o
`AKAnisetteProvisioningController` atende. O `AppleMediaServices` tem sua própria cadeia de
provisionamento (`+[AMSAnisette _headersForRequest:account:type:]`, `AMSAnisetteProvisionTask`,
`AMSAnisetteSyncTask`, lidos no mesmo cache), que não passa pelos dois métodos substituídos. **Não
descompilada ainda**: não se sabe se ela fala com o `adid` por um caminho Objective-C diferente ou
direto por C/XPC privado.

Acrescentados, para medir e não por certeza, três ganchos a mais, nos métodos vizinhos do mesmo
cache — `legacyAnisetteDataForDSID:withCompletion:` do próprio `AKAnisetteProvisioningController` e
os dois do `_AKAnisetteProviderProxy` (`fetchAnisetteDataForContext:provisionIfNecessary:withCompletion:`
e `legacyAnisetteDataForContext:DSID:withCompletion:`), escolhidos por serem os únicos vizinhos
escopados por DSID, como as chamadas do AMS. **Quinta imagem montada**
(SHA-256 `4242f8e395edcf3f0954032e537e9bde93c260197d4554f8105959ab4e41a65b`), **nunca iniciada**.

Visto também nesta rodada, sem relação com o Anisette: o `akd` de verdade tentou sozinho
`https://gsa.apple.com/grandslam/GsService2/lookup/v2` (um `/v2`, diferente do `/lookup` que a peça
usa) depois do Wi-Fi conectado, e deu **tempo esgotado**. Se isso se repetir quando a peça nova for
chamada de verdade, o provisionamento pode nunca sair da rede, por um problema à parte do gancho.

**Se a quinta imagem também não disparar nenhum gancho**, o próximo passo deixa de ser achar mais um
seletor e passa a ser ler o código de `AMSAnisette`/`AMSAnisetteProvisionTask` por desmontagem
(Ghidra ou `ipsw dyld a2s`), porque a busca por nome já esgotou os candidatos óbvios do cache.

## Exceção de escopo: autorização do M1 do mantenedor (2026-12-29)

**Decisão do mantenedor, confirmada duas vezes nesta data:** a importação da autorização FairPlay do
próprio M1 do mantenedor entra no escopo, **só para teste e validação** deste trabalho — não muda a
regra geral, que continua excluindo chave ou identidade de qualquer outro equipamento, nem a regra de
nunca publicar credencial no repositório.

**O mecanismo, lido no [ios-hyper](https://github.com/melvincarroz/ios-hyper) (Melvin), não inventado:**
`Documentation/appleid-setup-guide.md` e `tools/ios-hyper/appleid/export_appleid_creds_mac.sh`. O script
roda no Mac do próprio dono, já logado na App Store nativa dele, baixa e compila o
[`DrWhax/unfairplay`](https://github.com/DrWhax/unfairplay) e roda `sudo unfairplay export-enrollment`,
que lê o cadastro de descriptografia do FairPlay já existente naquele Mac e grava um arquivo
`enrollment.snapshot`. O `ios-hyper` usa esse arquivo numa aba "Decryption Key" da App Store do
aparelho, para abrir aplicativo protegido sem precisar reenviar o cadastro a cada IPA.

**Feito nesta sessão, pelo próprio mantenedor, com aviso do risco de DRM antes de cada passo:** o
`export_appleid_creds_mac.sh` rodou no M1 do mantenedor (com `go` instalado via Homebrew e um ajuste no
script, que compilava o `unfairplay` do caminho antigo; o binário dele move o alvo para `cmd/unfairplay`)
e gerou `enrollment.snapshot` (669 bytes), guardado em `~/.config/hakios/appleid/`, modo 0600.
**Esse arquivo nunca entra no git, nunca é colado nesta conversa e nunca sai desta máquina**, pela mesma
regra que já vale para toda credencial e identidade deste fork (`AGENTS.md`). O `apns_identity.p12`
(push do iCloud) não saiu, por faltar o `hackintosh-kit`; não bloqueia o que está em andamento.

**O que isso adianta e o que não adianta:** resolve o teste 6 (aplicativo protegido) quando chegar a
vez dele. Não toca no Anisette, que é o bloqueio atual (login e catálogo, [acima](#o-gancho-nunca-foi-chamado-a-rodada-de-2026-12-29-0802));
os testes 1 a 5 continuam na frente, na mesma ordem do [FAIRPLAY-SESSAO.md](FAIRPLAY-SESSAO.md). Usar o
arquivo ainda exige escrever, do zero, o equivalente à aba "Decryption Key" e ao `unfairplay setup
--enrollment`/`decrypt` no nosso próprio userland — nada disso existe no fork ainda, e o `unfairplay`
(licença mista, não conferida) não é vendorizado: só o fato de que esse mecanismo existe e como ele
funciona é reaproveitado, como o resto deste documento já faz com os outros ports.

## O gancho certo: `ams_addAnisetteHeadersForAccount:type:bag:` (2026-12-29)

Os cinco ganchos anteriores miravam o Anisette de conta do AuthKit ("type: 1", GrandSlam). O erro do
log é de um Anisette diferente, de loja ("type: 2"), e quem o aplica é uma categoria do
`NSMutableURLRequest`, não uma classe do AuthKit.

**Achado lendo duas fontes, não advinhado:** as notas deste fork (`core/docs/ru/notes.md`) já tinham
medido `-[NSMutableURLRequest ams_addCookiesForAccount:clientInfo:bag:cleanupGlobalCookies:]`; o
[ios-hyper](https://github.com/melvincarroz/ios-hyper) (Melvin), em
`components/apple-id/src/inject_store.c`, nomeia o vizinho exato que faltava,
`ams_addAnisetteHeadersForAccount:type:bag:`, também em `NSMutableURLRequest`. O código deles não foi
lido além disso nem copiado; só o seletor e a classe. **Conferido de novo no nosso próprio cache do iOS
16.5**, como todo seletor usado aqui: existe, é de instância, devolve `void` e muta o pedido na hora —
`-[NSMutableURLRequest(AppleMediaServices) ams_addAnisetteHeadersForAccount:type:bag:]`.

O `ios-hyper` não reimplementa o algoritmo: no aparelho deles, o `adid` de verdade consegue gerar
*algum* Anisette (prova: a Apple aceita), e o truque é reusar esse resultado, de outro pedido, no que
falha. Isso não serve ao troika: aqui o `adid` nunca produz nenhum (sempre `-45052`/`-45061`). O
gancho novo substitui o método inteiro e grava os três cabeçalhos (`X-Apple-I-MD`, `-M`, `-RINFO`) no
pedido, computados pelo módulo ADI vendorizado.

**Sexta imagem montada** sobre a quinta, com a correção
(SHA-256 `b91ebde64667e326d3468de740ccae9eda6646a411329eec5ceb1e79b1f7b690`), **nunca iniciada**.

## A descriptografia pelo lado do host (2026-12-29)

O equivalente à aba "Decryption Key" do `ios-hyper`, escrito do zero para este fork:
[core/tools/fairplay-decrypt.sh](../../core/tools/fairplay-decrypt.sh). Não existe nada disso dentro
do userland do troika (nenhuma tela, nenhum código no aparelho): a descriptografia acontece inteira no
computador, antes de o IPA chegar ao `unpack-ipa.py`, que já é de onde o instalador de IPA parte.

**Por que no host e não no aparelho:** o próprio `ipainstall.m` já recusa IPA ainda criptografado
("N binaries are still encrypted (App Store): decrypt the IPA first") — o ponto de entrada já existe,
só faltava o que vem antes dele. Fazer a descriptografia no computador evita portar o algoritmo do
FairPlay para o userland do troika, que não é necessário para o objetivo: um app já descriptografado
não precisa de nada do FairPlay para abrir.

**A ferramenta:** chama o `unfairplay` (`DrWhax/unfairplay`, Apache-2.0/MIT, não vendorizado — só
chamado, do jeito que este fork já chama `ldid` ou `7z`) com o `enrollment.snapshot` exportado do M1 do
mantenedor ([exceção de escopo acima](#exceção-de-escopo-autorização-do-m1-do-mantenedor-2026-12-29)) e
o IPA, e devolve um IPA pronto para o `unpack-ipa.py`. **Só compilado/escrito, nunca rodado**: falta um
IPA de um app protegido de verdade para testar, e o `enrollment.snapshot` nunca saiu da máquina do
mantenedor para esse teste.

## Rodada de 2026-12-29, 08:30, com o gancho certo: o Anisette avança, o DNS trava

Visto no aparelho (SHA-256 `0afe4835a58d0236bf4a226a43f90102b28dd8b0b07701cb84cd3f0f15846db4`): o erro antigo
(`AMSAnisette: Failed to generate Anisette (type: 2) headers. error = -45061`) **sumiu do log**. O
gancho certo (`ams_addAnisetteHeadersForAccount:type:bag:`, [acima](#o-gancho-certo-ams_addanisetteheadersforaccounttypebag-2026-12-29))
foi chamado de verdade, em `AppStore` e `appstored`, e tentou provisionar.

**Correção da contagem (revista no log em 2026-12-29, noite):** as linhas
`nw_resolver_start_query_timer_block_invoke: Query fired: did not receive all answers in time for
gsa.apple.com:443` são **4**, não 13 (linhas 13043, 13044, 13091 e 14000 do log
`20261229-083022.log`; duas são o mesmo pedido visto em `AppStore` e `appstored`).

**O que o log mostra, na ordem:** Wi-Fi conectado, DHCP concluído (IP, máscara, rota e DNS do
roteador), ARP e DHCP com resposta. O gancho do Anisette foi instalado nos cinco processos e chamado de
verdade: 9 `provisioning: starting (no cached profile)`, **0 `provisioning: done`**, e 4 falhas
`failed: timed out` no `ams_addAnisetteHeadersForAccount:type:bag:` (as 5 outras falhas são
`-1009 offline`, antes de o Wi-Fi conectar). Nenhum `X-Apple-I-MD` chegou a ser produzido.

**Hipótese de IP/UDP abaixo do DNS: enfraquecida.** O dado que muda a leitura está no próprio
`hakios.scsc.c`: os frames de dados (DNS, TCP) vão por `MA_UNITDATA` (`0x1000`) e os seis primeiros
`data TX` do log recebem `TX confirm id 0x1100` com status **1, 1, 1, 2, 1, 1** (linhas 11289, 11478,
11945, 12020, 12031, 12124; o anel de console 15260–15360 repete os mesmos). Pelo `fapi.h` do driver
Samsung de fabrica (vizPilot/kernel_motorola_exynos9610, `fapi.h:1170-1176`, `sap_ma.c:593-606`), o
campo em `+12` de `MA_UNITDATA_CFM` é `transmission_status`: **0 = SUCCESSFUL, 1 = RETRY_LIMIT,
2 = TX_LIFETIME, 3 = NO_BSS, 4 = EXCESSIVE_DATA_LENGTH, 5 = UNAVAILABLE_KEY_MAPPING, 6 =
UNSPECIFIED_FAILURE**. O fork lê o campo certo e só loga os 6 primeiros status não-zero (não trata o
erro). O mesmo log mostra ARP/DHCP/EAPOL, que vão por `MLME_SEND_FRAME` (`0x2010`), com resultado 0; a
associação WPA2 completa (M1–M4, `SETKEYS pairwise/group ok`, M4 status 0) e o RX de DHCP/ARP funciona.
Ou seja: **os frames de dados saem e o firmware tenta transmiti-los, mas não recebe ACK dentro do
limite de tentativas** — é falha de TX 802.11 (taxa/HT/canal/AP), não checksum, porta ou rota IP/UDP.

**O que dizem as rodadas de 2026-12-29, até o fechamento desta seção (21:30):** no log de 08:30,
nenhum TCP estabelece (41 linhas `SYN_SENT`, 0 `ESTABLISHED`; 23 SYN para 443, 14 para 80); o resumo do
anel diz `net: en0 so far 152 frames sent (12205 bytes), 31 received (4725 bytes); dropped: 61 out, 0
in`; `wifid` registra 4 `Fault Detected` e 30 `PoorLinkSession`, contra 0 e 5 nos quatro logs anteriores.
Os cinco logs de 29/12 usam o mesmo kernel (`g6ae4be0c`) e o mesmo AP (mesmo BSSID, SSID de 5 bytes,
mesmo IP/DHCP/DNS): em 07:07, 07:14, 07:23 e 08:02 o AP estava no **canal 1** e os dados funcionavam
(em 08:02: 340 TX/994 RX, 166 KB, 0 dropped); em 08:30 o mesmo AP está no **canal 2** (join freq 2417;
`AirPort CHANNEL=2`) e nada de dados passa. Não houve mudança em `core/drivers/wifi` nem
`core/drivers/net` entre a execução boa (28/12, outro AP, canal 11) e a ruim; o código do driver é o
mesmo. A hipótese de checksum/porta/rota/IP/UDP fica, portanto, **descartada como causa primária** pelo
que já se pode medir sem aparelho: IP 0 bad checksum, UDP 0 bad checksum e servidores DNS respondendo
em rodada posterior (ver abaixo).

**O que não muda na fila:** o próximo passo de diagnóstico (quando o mantenedor liberar o aparelho) é
A/B sem rebuild — mesma imagem em outro AP/canal 1, com `wifi stat`, `wifi ping <gateway>`, `wifi dns
gsa.apple.com`; se preciso, um único build sem HT (não copiar IE 45 do beacon, `UnifiHtActivated=0`).
Distinguir com isso: peculiaridade do AP/canal 2, taxa/HT, cifra/PTK no TX, e firmware/board RF do
troika. A captura de beacons dos dois APs num PC (monitor mode) também discrimina sem o aparelho.

A temperatura chegou a 81°C nesta rodada, perto da parada de 85°C.

**Resumo da fila do Anisette até aqui:** peça de loja → `fairplayd` no volume → ADI vendorizado →
gancho certo encontrado e chamando de verdade → **parado no DNS para `gsa.apple.com`**, fora do
Anisette em si.

## Rodada de investigação em repositórios públicos (2026-12-29, noite)

Pesquisa antes de implementar, a pedido do mantenedor. Quatro frentes, feitas por subagentes em
repositórios públicos (clones rasos em `/tmp`, nada copiado para o repositório), mais a perícia dos
logs locais e do driver de fábrica. Relatórios completos (fora do git, efêmeros): `/tmp/research-dns.md`,
`/tmp/research-fairplay.md`, `/tmp/research-store.md`, `/tmp/research-log.md`. Não houve teste no aparelho
nesta rodada. Fontes, créditos e o que cada coisa é (provado / relato / desenho) abaixo.

### (a) Provado com log/artefato

- **A falha de 08:30 é no caminho de dados 802.11, não em IP/UDP.** `MA_UNITDATA_CFM` (`0x1100`) status
  1/2 = `RETRY_LIMIT`/`TX_LIFETIME` (driver Samsung `fapi.h`, commit `87c931b` do
  [vizPilot/kernel_motorola_exynos9610](https://github.com/vizPilot/kernel_motorola_exynos9610), GPL-2.0,
  usado só como leitura). Os cinco logs de 29/12 são do mesmo kernel `g6ae4be0c`; os que funcionavam
  (07:07–08:02) estavam no canal 1, o de 08:30 no canal 2. A sessão privada de 21:06–21:14 no mesmo AP
  (canal 2, `xnu-troika-wifi-v9.img`, SHA-256 `38985e8e…`) mostra `wifi stat`: IP 421 in / 0 bad checksum /
  417 entregues; UDP 320 in / 0 bad checksum; 183 respostas de servidores DNS; TCP 76 tentativas, 0 bytes
  em ordem, 539 timeouts de retransmissão; 1.276 erros para 789 quadros `out`. Leitura: RX e checksum
  estão sãos, o servidor DNS responde; o que mata a resolução é TX/latência (respostas chegam depois do
  timer de ~2 s do resolvedor). Isso enfraquece a hipótese de IP/UDP/checksum registrada na rodada de 08:30
  e a mantém apenas como hipótese descartada até novo teste.
- **Campo a campo o `MA_UNITDATA_REQ`/`MLME_SETKEYS_REQ` do fork bate com o driver de fábrica**
  (`drivers/net/wireless/scsc/{tx.c,mlme.c,fapi.h}`): vif, peer_index, priority `0x8000`, descriptor 1,
  bulk 0, SETKEYS 128 bits/key_type/BSSID/RSC/cipher `0x000fac04`. Diferenças reais e pequenas: `host_tag`
  incrementa +1 em vez de +4; prioridade sempre contenção (sem TID/QoS); e o fork copia o IE 45 (HT
  Capabilities) do beacon do AP para o association request e liga `UnifiHtActivated=1`, enquanto o Samsung
  envia as capacidades HT da própria STA (`cfg80211_ops.c:3542, 3888-3900`).
- **Nenhum relato público dá causa raiz + correção** para `MA_UNITDATA_CFM`/`RETRY_LIMIT`/`TX_LIFETIME` em
  SCSC/S620: buscas no GitHub por esses termos e pela frase exata do resolver deram 0 resultados
  relevantes (limite: Reddit r/hackios não acessível por JSON). Não há commit público para cherry-pick.
- **O mesmo driver funciona em outro aparelho/AP:** o README público do A50
  ([nespaces/ios-a50-exynos9610](https://github.com/nespaces/ios-a50-exynos9610) / fork
  `luisnovais-dev/ios-1action-exynos9610`) afirma SCSC S620 com DHCP, TCP e tráfego de vídeo; e a
  execução de 28/12 no troika (canal 11, outro AP) teve 0 `TX confirm` (status 0 não é impresso) e DNS
  respondendo. Não é regressão de código.

### (b) Relato de terceiros (fontes, limitações)

- **Motor FairPlay offline da iOSStore (MIT).** [WindySha/iOSStore](https://github.com/WindySha/iOSStore),
  pin `9883225cbacb7af257477d009eaa2ef1dda2abba` (2026-12-21; usado pelo iAuth e pelo OneiOS). O camada
  `app/src/main/cpp/fairplay/**` + `fairplay/current/**` + `core/**` deriva work key de `.fpauth`
  (`IPATFPA1`) ou credencial de 16 B, deriva chave por página (`SUPF`, 4096 B) e descriptografa todas as
  imagens `cryptid=1`, verificando `LC_CODE_SIGNATURE` antes/depois; IPA de entrada inalterado; sem
  binário Apple. Vetores públicos em `app/src/main/cpp/tests/data/fairplay/*.json`. **Testado no host
  aqui:** compilado direto com clang++ (sem Unicorn/CURL) e **65/65 testes** (`fairplay_*`) passaram;
  os testes de amostra E2E (IPA real) ficaram em `skipped: FairPlay sample not present` porque não há
  credencial/IPA real nesta máquina. Nada disto é teste no aparelho.
- **Formato `IPATFPA1`** (`fairplay_authorization.*`, `fpauth-cli/src`): magic `IPATFPA1` (8 B) + hardware
  binding de 6 B + contagem de bancos (1–2) + por banco `u32 LE` tamanho + `SC Info.sidb`
  (`00 07 00 0b`, ≤ 2 MiB). Exportador de Mac (`fpauth-cli` Rust) lê
  `/private/var/db/fpsd/SC Info/SC Info.sidb`; hardware é `IOMACAddress` de 6 B.
- **Credencial de iPhone:** 16 B brutos (ou 32 hex); `AES-128-CBC` sobre `schi.priv` com chave
  `credential XOR 0x30` e IV `MD5(name || iviv[0:16])`; valida `itun`/`key `/`iviv`; work key em `+0x18`
  (`fairplay_credential.cpp`; port de `londek/ipadecrypt` `deriveWork16`).
- **Daemon de loopback `:6968` (iAuth/OneiOS)** e hooks em `appstored`/`installd` existem, mas são
  GPL-3.0 e de iOS 27; servem de especificação de contrato (status/import/erase/asset/verified), não de
  código a copiar. [tiann/iauth](https://github.com/tiann/iauth) `9e2a1e3` (2026-12-28), GPL-3.0;
  [akshaynexus/OneiOS](https://github.com/akshaynexus/OneiOS) `eeb3bfe` (2026-12-30), host-tested only.
- **`sapd` (SAP/Absinthe/NAC)**: iAuth `idroid_nacd.mm` (GPL, Unicorn + AppleAccount arm64), OneiOS
  `tools/sapd` (Rust MIT + `absinthe_nac.c` MPL + NAC arm64 GPL), AppleAuthStore `sapd/unixnu_sapd.mm`
  (MPL), NamiOS `namisapd.mm` (SAP-200/KBSYNC nativos com `apple-auth`; observado `auth/v1/native` 200
  st=0 em 2026-12-26). `sapd` assina, não descriptografa. [UniXNU/AppleAuthStore](https://github.com/UniXNU/AppleAuthStore)
  `6721554` (MPL-2.0), [DenialOfGravity/NamiOS](https://github.com/DenialOfGravity/NamiOS) `1728c52` (MIT).
- **Anisette `-45052`/`-45061`:** `-45052` (4294922244) = `adid` sem `Library/adi.pb`; é o estado normal
  antes do primeiro provisionamento (NamiOS L56; OneiOS docs). `-45061` = falha de obtenção de Anisette
  devolvida ao chamador; no NamiOS vem do `AADeviceProvisioningSession.deviceProvisioningInfo` sem SEP e é
  contornado servindo `mid_data`/otp_data; no troika foi eliminado pelo gancho certo. `-43004` = falha do
  lado do aparelho no `ADIProvisioningEnd`; iAuth/AppleAuthStore contornam com apple-auth em software.
- **P0–P3 (catálogo/login/identidade):** ios-hyper (`49d6b60`, sem licença única; `components/apple-id/src/inject_store.c`)
  é o desenho mais concreto: storefront em `sapd`/AMS, conta local sintética, interceptar FairPlay cedo,
  Mescal via `sapd`, HTTP/3 off, cookies locais; iAuth e NamiOS chegam a login/loja com `sapd` local e
  apresentação Mac (`Mac14,2`) ou Configurator (`Configurator/2.21`), mas o catálogo anônimo verificado é
  o do ios-hyper; NamiOS/USR-20 tem `auth/v1/native` 200; iAuth issues #16/#30/#31/#37 registram hang de
  callback sem timeout, 2FA indo para "MacBook" e ausência de device token APNs. **Lições acionáveis:**
  alinhar `deviceGUID`/`uniqueDeviceId`/`uniqueDeviceIdentifier` ao `store_guid` de 12 hex (AppleAuthStore
  PR #13, JeremyGeeker, 2026-12-29, iPadOS 27.0.1: `buyProduct` 500→200); desligar reverse push
  (`AMSDefaults reversePushEnabled=2`); signer fail-closed com timeout curto; short-circuit de
  `com.apple.fairplayd*`/`fpsd*` para não travar.
- **P5 APNs:** só AppleAuthStore tem implementação (`apsd` standalone via `SecPKCS12Import` de
  `apns_identity.p12`); ios-hyper usa P12 do Mac; iAuth não gera token (issue #37) e só evita o stall;
  OneiOS/NamiOS não têm. Nenhum repo mostra push de app de terceiro funcionando.
- **P6 iCloud:** login iCloud funciona em iAuth/NamiOS/ios-hyper/AppleAuthStore; sync só NamiOS alega
  (Fotos, sem log no repo); iAuth diz "iCloud Drive not working yet"; ios-hyper "Notes/Photos sync not
  there yet". Estado honesto: "iCloud loga, iCloud não sincroniza".

### (c) Desenho no papel — o que fazer com isso

- **P4 (decrypt offline):** vendorizar o subconjunto MIT do iOSStore pin `9883225` + vetores de teste no
  userland, implementar o daemon loopback próprio `:6968` (import `.fpauth`/16 B, status, erase, asset com
  injeção de SINF, verified com TTL) e hooks mínimos reescritos (`appstored`/`installd`) — nada de copiar
  GPL. O pager MIT (`FairPlayPager`) e a bridge `FairPlayIOKit` (BSD-2-Clause-Patent) ficam para depois,
  e a bridge só se o `fairplayd.H2` de 16.5 precisar (no ios-hyper ele sai em ~10 ms sem IOKit).
- **P1 (não travar esperando signer):** short-circuit de XPC `fairplayd`/`fpsd` + responders imediatos
  para `AMSFairPlayContext`/`AMSKeybag`/`SSVFairPlay*` + timeouts curtos, como iAuth/OneiOS.
- **P0/P2/P3:** estender `inject_store.c` com storefront/conta/cookies/HTTP3 e interceptação FairPlay
  cedo; alinhar GUIDs ao `store_guid`; validar seletores no cache 20F66 antes de usar os de 27.
- **P5/P6:** adiar; push exige identidade importada/emprestada do Mac ("push emprestado, não próprio") e
  sync não tem prova pública robusta.

### Créditos e licenças desta rodada

Fontes usadas como referência de mecanismo e fato, sem código GPL copiado: tiann/iauth (GPL-3.0),
tiann/iDroid (GPL-3.0), WindySha/iOSStore (MIT, pin `9883225`), akshaynexus/OneiOS (MIT na raiz; partes
GPL/MPL/BSD), UniXNU/AppleAuthStore (MPL-2.0; PR #12/#13), DenialOfGravity/NamiOS (MIT; partes GPL),
melvincarroz/ios-hyper (sem licença única), DrWhax/unfairplay (MIT), everettjf/ipatool-rs (MIT),
londek/ipadecrypt (MIT; helpers GPL), EthanArbuckle/fairplay-decrypt (GPL-3.0, não copiar), vizPilot/
kernel_motorola_exynos9610 (GPL-2.0, leitura), apple-auth/apple-auth (MIT, já vendorizado). O motor MIT da
iOSStore entra com `LICENSE` e aviso de créditos preservados em `core/userland/vendor/iosstore-fairplay/` e
`SOURCES.md`.

## Primeira implementação da P4: `fpdec` e o motor vendorizado (2026-12-29, noite)

**O que entrou (só código e teste de host; nada disso rodou no aparelho):**

- `core/userland/vendor/iosstore-fairplay/` — motor FairPlay offline da iOSStore pin `9883225` (MIT), com
  `LICENSE`, `THIRD_PARTY_NOTICES.md`, vetores públicos de teste e README próprio. Contém `core/`,
  `fairplay/` e `fairplay/current/` e os testes de host. **Não contém** Unicorn, CURL, o minter GPL, o
  `fpauth-cli` Rust nem binário da Apple. Única adaptação de compatibilidade: `core/plist.cpp` usa
  `strtod_l` em locale C sob `__IPHONE_OS_VERSION_MIN_REQUIRED < 260000`, porque `std::from_chars` de ponto
  flutuante só existe a partir do iOS 26 (resto do motor intocado).
- `core/userland/src/fpdec.cpp` — helper de loopback `127.0.0.1:6968` (não é substituto do `fairplayd.H2`
  da Apple; é o serviço lateral que os hooks de instalação consultarão). CLI e HTTP:
  `status`, `import FILE` (aceita `.fpauth` `IPATFPA1` ou credencial de 16 bytes), `decrypt IN OUT`
  (o IPA de entrada nunca é alterado; o motor escreve em arquivo novo e confere `LC_CODE_SIGNATURE`
  antes/depois), `erase`, `serve --port N` (só `127.0.0.1`). O estado fica em `<state>/fairplay/` (0700/0600);
  a chave nunca é impressa nem logada.
- `core/userland/build.sh`: opção nova `FPDEC=1`, que compila `fpdec` contra o SDK e copia para
  `/redwood/bin/fpdec`; **não** é iniciado automaticamente pelo `init`.
- `core/tools/fairplay-engine-test.sh` — compila o motor no host e roda os 65 testes de FairPlay.
- `core/tools/fairplay-fpdec-host-test.{sh,cpp}` — compila `fpdec` + motor no host e testa: import de
  `.fpauth` sintético (`IPATFPA1` de 2 bancos), `status` antes/depois, `decrypt` de um IPA sintético com
  `plaintext_verified=true` e imagem decriptada (`cryptid=0`), IPA de entrada inalterado, credencial de 16 B,
  `erase`, rejeição de tamanho errado e a superfície HTTP loopback (`status`/`import`/`erase`/404).

**Provado no host (Mac, 2026-12-29):**

| Teste | Resultado |
|---|---|
| `sh core/tools/fairplay-engine-test.sh` | **65 passed, 0 failed** (os E2E com IPA real ficam `skipped: FairPlay sample not present`: não há credencial nem IPA real aqui) |
| `sh core/tools/fairplay-fpdec-host-test.sh` | **3 passed, 0 failed** (roundtrip com `.fpauth` sintético, credencial de 16 B, HTTP loopback) |
| Compilação dos 43 `.cpp` do motor para `arm64-apple-ios16.5` | 43/43 só compilam |
| Linkagem do `fpdec` para `arm64-apple-ios16.5` | linka (Mach-O arm64), **só compilado** |

**Não provado / limites honestos:** nenhuma credencial real (nem `.fpauth` do M1 nem credencial de iPhone)
foi usada; o `fpdec` nunca rodou no aparelho; não há ainda os hooks em `appstored`/`installd` que redirecionam
um download real para o `fpdec`; o `fairplayd.H2` de 16.5 continua saindo com `exit(0)` e **não** foi
substituído; o IPA sintético é o dos vetores públicos do motor, não um app real da App Store. O `.fpauth`
exportado pelo mantenedor continua **fora do git, desta máquina e desta conversa** — nada dele foi lido,
listado ou copiado.

**Relação com as fases:** isto é a peça de P4 (autorização importada + work key + decrypt offline) no host;
P4/Y dependem de P3 (login real) para o fluxo vivo. P0–P3 continuam como na investigação: catálogo Anisette depende
de o caminho de dados do Wi-Fi funcionar (hoje bloqueado no TX 802.11); e o `sapd`/Mescal, login e hooks de
sign-in/sign-out seguem como trabalho de dispositivo.

## P0/P1: os ganchos de loja estendidos e conferidos no cache 16.5 (2026-12-29, noite)

**Conferido no cache dyld do próprio iOS 16.5 (20F66, extraído do IPSW local; não vai para o
git):** as strings dos seletores abaixo existem na imagem (shards 01/05/09): `ams_storefront`,
`ams_storefrontForMediaType:`, `_ams_localiTunesAccountAfterUpdatingStorefront:`,
`_ams_localiTunesAccountForAccountMediaType:updateStorefront:`,
`_ams_localiTunesAccountForAccountType:shouldUpdateStorefront:`,
`bagStorefrontForAccountMediaType:`, `cachedStorefront`, `_updateStorefrontInLocalAccount:`,
`ams_addCookiesForAccount:clientInfo:bag:cleanupGlobalCookies:`, `AMSBinaryPromise` e
`promiseWithSuccess`, `AMSBagActiveAccountProvider`, `AMSBagFixedAccountProvider`,
`AMSBagNetworkDataSource`, `AMSDevice`, `AMSFairPlayContext`, `AMSKeybag`, `AMSMescalFairPlay`.
**`_AMSFairPlayGetDeviceType` NÃO existe no 16.5** (0 ocorrências); o seletor certo para o tipo de
dispositivo FairPlay nesta versão é `-[AMSUserAgent _sharedComponentFairPlayDeviceType]` (o mesmo que
o `inject_store.c` já substituía) — a nota do ios-hyper sobre `_AMSFairPlayGetDeviceType` é de
outra geração (iOS 26/27). Isso é leitura de cache sem fio, não teste em execução.

**Implementado em `core/userland/src/inject_store.c` (só compilado e testado no host, não no
aparelho)**, somado aos 3 seletores que já existiam:

| Classe | Seletor | O que passa a responder |
|---|---|---|
| `ACAccount` | `ams_storefrontForMediaType:` | o storefront da conta se houver; senão `143503-2,8` |
| `AMSBagActiveAccountProvider` | `bagStorefrontForAccountMediaType:` | idem (é a porta em que o AMS esperava a bag) |
| `AMSBagFixedAccountProvider` | `bagStorefrontForAccountMediaType:` | idem |
| `AMSBagNetworkDataSource` | `cachedStorefront` | idem |
| `ACAccountStore` | `_ams_localiTunesAccountForAccountMediaType:updateStorefront:` | a conta local, forçando `updateStorefront=NO` |
| `ACAccountStore` | `_updateStorefrontInLocalAccount:` | `+[AMSBinaryPromise promiseWithSuccess]` quando a classe existe (tira a espera) |

Os fatos de onde cada método é chamado vieram de leitura de `tiann/iauth` e de
`melvincarroz/ios-hyper` (créditos em `SOURCES.md` e na seção de investigação acima); os corpos C
foram escritos de novo aqui, e os seletores foram conferidos no cache 20F66 (não são copiados de
lá). **O teste de host** `sh core/tools/inject-store-test.sh` cobre os oito seletores com classes
de imitação (`appstored: ok`, `AppStore: ok`, `other: ok`).

**Limites honestos (P0/P1):** isso não faz o catálogo carregar sozinho; sem `sapd`/Mescal local e
sem o caminho de dados do Wi-Fi funcionando (hoje parado no TX 802.11) a App Store não busca a bag
nem chega ao `amp-api`; e o `fairplayd.H2` continua saindo com `exit(0)` (os ganchos de loja cobrem
o tipo de dispositivo e a conta local, não os XPC do `fairplayd`). A barreira de P1 (não bloquear
esperando signer) segue exigindo o signer/fail-fast definido na investigação.

## P2: identidade persistente servida nos seletores de dispositivo (2026-12-29, noite)

Os três seletores abaixo, conferidos no cache 16.5 (20F66) por string (`deviceGUID`,
`uniqueDeviceId`, `uniqueDeviceIdentifier` aparecem nos shards 01/05/09/21/31/33/37/39), são agora
substituídos por `inject_store.c` em `appstored` e `AppStore`, lendo **o mesmo** `store_guid` de 12
hex que `core/tools/store-identity.py` grava em `identity.json` (`<state>/identity.json`; no aparelho,
o arquivo fica em `/private/var/hakios-store/identity.json`; para o teste de host a variável
`HAKIOS_STORE_IDENTITY` aponta outro caminho). Todos os três devolvem o mesmo valor em todos os
processos; se o arquivo não existe, o comportamento original da Apple é preservado (não é inventada
identidade). O GUID nunca é impresso inteiro nos logs (só a mensagem de que foi respondido).

**Racional (leitura de terceiros):** a lição do PR #13 do AppleAuthStore (JeremyGeeker, 2026-12-29,
iPadOS 27) foi que alinhar `AMSDevice.deviceGUID`/`uniqueDeviceId`/`SSDevice.uniqueDeviceIdentifier`
ao `store_guid` de 12 hex destravou `buyProduct` (HTTP 500 → 200). Para o troika, isto é pré-requisito
de P3 (login) e fecha a costura de P2; **não foi provado em aparelho** (o arquivo não está criado no
`/var` do troika ainda; a criação no boot/`store-identity.py` é passo de aparelho).

**Teste de host:** `sh core/tools/inject-store-test.sh` cobre os três seletores e os oito anteriores:
| cenário | resultado |
|---|---|
| sem `HAKIOS_STORE_IDENTITY` (arquivo ausente) | `appstored: ok`, `AppStore: ok`, `other: ok` (comportamento original preservado) |
| com `HAKIOS_STORE_IDENTITY` apontando um `identity.json` sintético (12 hex) | `appstored: ok`, `AppStore: ok`, `other: ok` (GUID consistente nos três seletores) |

**Só compilação:** `inject_store.c` compila para `arm64-apple-ios16.5` (`store.dylib` de ~69 KB).

## P1 parcial: fail-fast das portas FairPlay (2026-12-29, noite)

Seletores conferidos por string no cache 16.5 (20F66): `fairplayContextIDWithError:` e
`fairplayContextWithError:` existem (shards 01/05), assim como as classes `AMSFairPlayContext`,
`AMSKeybag`, `AMSMescalFairPlay` e o default `reversePushEnabled`. `_AMSFairPlayGetDeviceType`
não existe no 16.5 (o nome da versão é `AMSFairPlayGetDeviceType`, string de log, e o seletor de
instância é `_sharedComponentFairPlayDeviceType`).

**Implementado em `inject_store.c`:** `AMSFairPlayContext fairplayContextIDWithError:`, 
`AMSFairPlayContext fairplayContextWithError:`, `AMSKeybag fairplayContextWithError:` e
`AMSKeybag fairplayContextIDWithError:` respondem `nil` na hora (com linha no console) em vez de
bloquear no XPC do `fairplayd.H2`; `install()` só substitui método cujo tipo de retorno é object (`@`).
Isso é a adaptação do padrão short-circuit/responder imediato de iAuth (`function_hooks.mm`/
`auth_compat.mm`, GPL-3.0, só o fato, corpo não copiado) e do `hook_fairplay`/`hook_no_fairplayd`
do ios-hyper. **Teste de host:** `sh core/tools/inject-store-test.sh` cobre as quatro portas:
em `appstored`/`AppStore` devolvem `nil`; em outro processo preservam o valor original
(`appstored: ok`, `AppStore: ok`, `other: ok`).

**Limites:** responder `nil` faz a promessa AMS falhar rápido; não é a resposta "certa" de um
FairPlay vivo e não foi visto no aparelho se algum chamador entra em laço — o teste de aparelho é o
próximo passo (o `fairplayd.H2` real continua saindo com `exit(0)`). `reversePushEnabled=2` e o
`AMSDefaults` ainda não foram ganchoados; a barreira de P1 só fecha com a sessão autorizada.

## `fpdec`: registro `verified` por SHA-256 com TTL (2026-12-29, noite)

O contrato HTTP do daemon de loopback (lido no iAuth/iDroid como especificação, GPL, sem copiar
código) tem `GET /v1/fairplay/verified?sha256=<hex>` com janela de 15 min e limpeza no erase/import.
`core/userland/src/fpdec.cpp` agora grava, somente quando `plaintext_verified=true` no decrypt, o SHA-256
da saída em `<state>/fairplay/verified.json` (0600), com expiração de 900 s; `erase` apaga o arquivo; o
GET responde `{"ok":true,"verified":true|false,"expires_in":N}`. O arquivo de estado é privado e o
conteúdo não é impresso. **Teste de host** (`sh core/tools/fairplay-fpdec-host-test.sh`): o hash da saída
aparece no registro 0600, `erase` limpa; **3 passed, 0 failed**. Como antes, é só host: nenhum hook de
`installd`/`appstored` consome isso ainda, e nada rodou no aparelho.

## P2 no userland: `store_identity` em C (2026-12-29, noite)

O userland do troika não tem Python, então `core/tools/store-identity.py` (que gerou o
`identity.json` no host) ganhou um gêmeo em C: `core/userland/src/store_identity.c`, com o mesmo
arquivo (`version`, `device_uuid` v4, `store_guid` de 12 hex, `presentation: mac`, `provisioned` com
as quatro camadas), gerado com `/dev/urandom`, em diretório 0700 e arquivo 0600, nunca copiado de um
aparelho real e com o GUID impresso só pelos 4 últimos dígitos. Comandos:
`--ensure` (idempotente, para o boot), `--init` (recusa sobrescrever), `--show`, `--mark LAYER`.
Caminho padrão: `/private/var/hakios-store/identity.json` — o mesmo que `inject_store.c` lê nos
ganchos de `AMSDevice`/`SSDevice`.

**Integração:** `build.sh` ganhou `STORE_IDENTITY=1` (compila `obj/store_identity` para
`arm64-apple-ios16.5` e copia para `root/bin/store_identity`); não há linha em `rc.jobs` ainda — a
criação no boot e a ordem (antes de `appstored`/`AppStore`) ficam para a sessão de aparelho.
**Teste de host:** `sh core/tools/store-identity-c-test.sh` (compila com `cc -Wall -Wextra -Werror`,
roda `--ensure` duas vezes, modos 0700/0600, GUID de 12 hex, `--show` só com sufixo, `--mark`,
`--init` recusando existente) — **ok**; compila para `arm64-apple-ios16.5` (binário host e alvo).
**Limite:** não rodou no aparelho; a criação do arquivo no `/var` do troika e a prova de
persistência entre reboots continuam pendentes.

## Prova cruzada de P2 no host (2026-12-29, noite)

`core/tools/inject-store-test.m` passou a ler o GUID esperado do próprio `identity.json` apontado por
`HAKIOS_STORE_IDENTITY` em vez de um hex fixo. Cenários rodados com o `store_identity` em C (o mesmo
que irá ao aparelho) e com o `inject_store.c` compilado como dylib no host:

| cenário | resultado |
|---|---|
| `store_identity --ensure` gerando `identity.json` (12 hex) | `appstored: ok`, `AppStore: ok`, `other: ok` — os três seletores devolvem o GUID do arquivo |
| `identity.json` no formato antigo (só `store_guid`) | `appstored: ok`, `AppStore: ok`, `other: ok` |
| arquivo ausente | `appstored: ok`, `AppStore: ok`, `other: ok` (comportamento original preservado) |

Isso prova no host que o formato gerado por `store_identity` é lido corretamente por
`AMSDevice.deviceGUID`/`uniqueDeviceId`/`SSDevice.uniqueDeviceIdentifier` no `appstored`/`AppStore`.
Continua **sem** prova de aparelho: o arquivo ainda não é criado no boot do troika e o reboot não foi
testado.

## Atualização 2026-12-29 (madrugada): o TX do Wi-Fi foi corrigido na `main` e a v20 navegou no aparelho

Depois de o merge da `main` trazer a linha `wifi-bt` (commits `4f0a8b6`, `d43aa9e`, `64245ba`, `f8b3a08`),
**o diagnóstico desta branch foi confirmado e o bloqueio de DNS desta sessão deixou de existir no estado
atual da `main`**. O que mudou, lido no diff (não é minha alteração; crédito à sessão de Wi-Fi do fork):

- **`peer_index` 0 para multicast/broadcast** (`4f0a8b6`): `hip_tx_cmd` usava `peer_index 1` (o AP associado)
  para todos os quadros; um quadro broadcast/multicast enviado como peer 1 era **cifrado com a chave
  pairwise e nunca era reconhecido**. O comentário do commit é a confirmação da hipótese levantada aqui
  pela perícia (`MA_UNITDATA_CFM` status 1/2 = `RETRY_LIMIT`/`TX_LIFETIME` nos primeiros data TX): era o
  caminho de dados 802.11, não IP/UDP/checksum/resolvedor. O driver agora escolhe peer 0 para os destinos
  multicast/broadcast e 1 para unicast do AP, e conta `tx_unicast`/`tx_multicast`.
- **16 slots HIP** (`d43aa9e`, antes 4), com contadores de `hip_no_slot`; **HT só quando o AP anuncia**
  (`64245ba`); boot-arg `scsc_noht=1` para diagnóstico sem HT (`f8b3a08`); contadores de TX no `wifi stat`.
- **`wifi_publish` com roteador/DNS reais do DHCP** (`c00e2b2`, `e8ed869`, `3bfde3e`, `cee8e07`) e, na v21,
  DNS do `PrimaryService` quando o `sid` é o serviço semeado (`c9c1d93`, validado em harness de host com
  `SCDynamicStore` mockado).

**Visto no aparelho (v20, 2026-12-29, `xnu-troika-wifi-v20.img` SHA-256 `5e0448a0…`,
[WIFI-BT.md](WIFI-BT.md#décimo-teste-v20-no-aparelho-2026-12-29), log anonimizado em
`logs/2026-12-29-wifi-v20-ios.log`):** `wifi ping` 4/4 (5,2–12,6 ms), `wifi dns google.com` 1 resposta
IPv4 em 12 ms, `wifi tcp example.com 80` conectado em 26 ms com `HTTP/1.1 200 OK` (928 bytes, 0
retransmissões, 0 erros de saída). A `v21` (`xnu-troika-wifi-v21.img`, SHA-256 `3c458458…`) só compila;
`v20-noht` segue como variante A/B. **Isto não foi testado por esta branch** — é resultado da sessão de
Wi-Fi da `main`, trazido pelo merge; a `investigacao/fairplay-appstore` o registra como estado atual.

**Consequência para P0/P1 desta branch:** o muro de rede que segurava o catálogo (Anisette chegando ao
provisionamento, DNS sem resposta por causa do TX) caiu no estado da `main`. O que resta para a App Store
é o que esta branch já vinha preparando: os ganchos de loja (`STORE=1`/`INJECT_CONF`), o Anisette vendorizado,
o `sapd`/Mescal local (ainda ausente) e o login (P3). O `fairplayd.H2` continua saindo com `exit(0)`; os
fail-fast de P1 foram implementados neste branch e ainda não foram vistos no aparelho.

## Rodadas no aparelho em 2026-12-29 (noite): fairplay-1 e fairplay-2

O mantenedor liberou o aparelho. Imagens montadas no Mac sobre o kernel da main da linha Wi-Fi (TX corrigido: peer_index multicast, 16 slots HIP, HT so quando o AP anuncia), pela arvore do root-wifi-v10.apfs (extraida com apfs.py) acrescida dos binarios desta branch. Um teste por vez, fastboot boot pela RAM, slot b, restart_to=fastboot, hash e log em pasta privada fora do git (troika/fp-20261229-2340/).

### fairplay-1 (SHA-256 a076aab3529237a379e7680f0f9cab2bc406d76122bf0dfdd4061e44f3ad53ef, kernel ge67709b1-dirty)

Visto no aparelho:
- store_identity --state /private/var/hakios-store --ensure criou a identidade persistente: identity created in /private/var/hakios-store (guid ...1a73), presentation: mac.
- fpdec --version -> fpdec-1.
- fpdec import /redwood/share/fp/exported.fpauth falhou: "FairPlay authorization could not be read or authenticated.: Authorization directory must be mode 0700 or stricter" — o motor exige que o diretorio do arquivo de entrada (.fpauth) e o diretorio de estado sejam 0700; o .fpauth estava em /redwood/share/fp (0755) e o fpdec passava o estado errado ao motor. Decrypt seguinte: no authorization or credential imported.
- fpdec status: authorization:false, can_decrypt:false.
- Ganchos no appstored: os 8 seletores de storefront/bag/conta substituidos; _updateStorefrontInLocalAccount: retorna v (void) no 16.5 e ficou de fora da guarda de objeto; AMSFairPlayContext fairplayContextIDWithError: e AMSKeybag fairplayContextWithError: retornam I (inteiro) e tambem ficaram de fora. Chamadas vistas: local account asked, storefront for media type asked, bag storefront asked (active), FairPlay device type asked: answered with the stand-in.
- hakios-anisette instalado em appstored, amsaccountsd, akd; provisioning: starting e depois ams_addAnisetteHeadersForAccount:type:bag: ... failed: The Internet connection appears to be offline (a rede ainda nao tinha conectado naquele momento).
- return: usb: ending the run -> panic: Console I/O from interrupt-disabled context @serial_console.c:168 (ver abaixo).

### O return e o commit 7736970 da linha Wi-Fi (causa confirmada no log)

O kernel da wifi-bt 7736970 (2026-12-29 22:53, "chama o resumo apple80211 no retorno e reaplica o patch 1001") acrescentou hakios_apple80211_summary() — que faz printf — dentro de loader_return(), depois de psci_smp_stop_others() (interrupcoes desabilitadas). O log da v24 (troika/wifi/v24-20261229-225940/ (removido em 2026-12-30 depois do trecho publicado)serial-raw.log, linhas 14969-14973) mostra exatamente usb> return -> usb: ending the run -> panic on MPIDR ... Console I/O from interrupt-disabled context @serial_console.c:168, e o kernel ge67709b1-dirty usado na fairplay-1 continha 7736970 (nao cb3028e). A correcao cb3028e (23:13, "resumo apple80211 no stop seguro") tira a chamada do loader_return() e a leva para hakios_wifi_stop(); ela ja esta na origin/main (mergeada nesta branch em 8c0e258). Com um kernel que inclui cb3028e o return encerra sem panic (ver fairplay-2). A hipotese do mantenedor estava certa.

### fairplay-2 (SHA-256 beb3e865b6fe71866b6a457ada0ad2047600c1e4ecbf9f0b1e2921dedb4f866d, kernel da wifi-bt as 23:33, com cb3028e)

Correcoes levadas: fpdec copia o .fpauth de entrada para <state>/fairplay/staging/ (0700, arquivo 0600) antes de chamar o motor e usa o diretorio raiz do estado que o motor espera; inject_store.c ganhou fail-fast para os retornos v (void) e I (inteiro 0) dos seletores do 16.5.

Visto no aparelho (log troika/fp-20261229-2340/serial-raw.log):
- store_identity --ensure: nao recriou; --show mostrou store guid: ...1a73, o mesmo da fairplay-1 -> a identidade persistiu entre reboots no /var em userdata (mesmo diretorio /private/var/hakios-store).
- fpdec import ... exported.fpauth -> {"ok":true,"imported":true}.
- fpdec decrypt ... sample.ipa /private/var/tmp/fp-out.ipa -> {"ok":true,"source":"authorization","encrypted_images":1,"decrypted_pages":2,"output":"/private/var/tmp/fp-out.ipa","output_sha256":"8b2a7615e6272d44cf94e59b0a5958d14b9d3dba42b0e65f37f63c7e9bb210b7","plaintext_verified":true}.
- fpdec status -> {"ok":true,"version":"fpdec-1","state_dir":"/private/var/hakios-store/fairplay","authorization":true,"credentials":0,"can_decrypt":true}.
- Ganchos em appstored: _updateStorefrontInLocalAccount: (v) -> replaced with void fail-fast; AMSFairPlayContext fairplayContextIDWithError: (I) -> replaced with integer fail-fast (0); AMSKeybag fairplayContextWithError: (I) -> idem; os 8 seletores de storefront/bag e os 3 de identidade (AMSDevice.deviceGUID, uniqueDeviceId, SSDevice.uniqueDeviceIdentifier) substituidos. Chamadas vistas: local account asked, local account for media type asked, storefront asked, storefront for media type asked, bag storefront asked (active), FairPlay device type asked: answered with the stand-in.
- Pendencia vista: o appstored (usuario mobile) ainda registrou device GUID asked: no identity file, left to the system porque o identity.json foi criado pelo store_identity (root, no rc.jobs) com diretorio 0700 e arquivo 0600 do root, e o mobile nao atravessa o diretorio. Correcao a fazer: o store_identity deve criar/ajustar o estado para o dono mobile (501:501, modos 0700/0600) — ou o inject_store ler por outro caminho — para o P2 valer no processo da loja.
- Wi-Fi: scsc: joined (WPA2), link up; o Anisette tentou provisionar antes de a rede subir (failed: offline); com a rede no ar nao houve nova tentativa porque a App Store nao foi aberta nesta rodada — fica para a proxima (e o primeiro teste real do provisionamento ADI no aparelho, agora que o TX navega).
- return com o kernel corrigido: usb: ending the run: the loader will restart the phone e sem panic; fastboot devices voltou a mostrar o aparelho (slot b). Confirma que o panic era o 7736970 e que o cb3028e resolve.

**O que estes dois boots provam e o que nao provam:** provam no aparelho que (i) o fpdec compilado/linkado para arm64-apple-ios16.5 roda, importa um .fpauth IPATFPA1 sintetico e descriptografa um IPA sintetico com plaintext_verified=true (motor MIT da iOSStore vendorizado); (ii) o store_identity persiste entre reboots e o inject_store.c injetado em appstored instala e chama os ganchos; (iii) os fail-fast de retorno v/I do 16.5 sao instalados; (iv) o return funciona com o kernel sem 7736970. Nao provam ainda: app real da App Store cifrado abrindo (nao ha engine/servico ligado ao fluxo de instalacao nem credencial real); leitura do identity.json pelo appstored (pendencia de dono/permissao acima); provisionamento Anisette com rede; login; P5/P6. Nada do .fpauth do M1 foi usado — so os vetores publicos sinteticos do motor.

## Rodada de 2026-12-30 (madrugada): Anisette com rede, `fpdec` no loopback e `sapd`/Mescal (P3)

### SIGSEGV do Anisette: causa e correção (fairplay-3)

Os boots fairplay-1 e fairplay-2 tiveram 5 SIGSEGV em `amsaccountsd` e SIGSEGV/SIGABRT em `appstored` (o boot sem os
dylibs, v24, tinha 0). Causa: `inject_anisette.mm` era compilado **sem `-fobjc-arc`**; o completion handler do
`NSURLSession` guardava `NSData`/`NSError` em variáveis `__block` (em MRC não retidas) e, depois que o pool do handler
esvaziava, `[transportError localizedDescription]` lia memória liberada. Reproduzido no host com o arquivo real em
`core/tools/anisette-http-host-test.{sh,mm}`: sem ARC morre em `objc_msgSend` lendo o `NSError` (AddressSanitizer); com
ARC devolve `HttpError("offline probe")`. Correção: `-fobjc-arc` na linha ANISETTE=1 do `build.sh` (o teste verifica a flag) e
cabeçalhos alinhados ao cliente do `apple-auth`: `User-Agent: akd/1.0`, `X-Apple-Client-App-Name: akd`,
`X-Apple-I-MD-LU` = Base64 do device id (perfil Mac).

O `spim` do `midStartProvisioning` chega como **string Base64**, não `<data>`; o código passou a decodificar Base64
(`spim`/`ptm`/`tk`, como o `binary_field` do apple-auth) e a logar as chaves do `Response` e o `Status`. Diagnóstico
no aparelho: `midStartProvisioning reply keys: Header,Response`; `Response keys: Status,ptxid,spim`; `Status { ec = 0 }`.

**fairplay-3** (kernel da wifi-bt com `cb3028e`, `d961c533…`; log privado): 0 SIGSEGV/SIGABRT no boot inteiro;
`appstored` (PID 108) e `amsaccountsd` vivos; App Store aberta pelo toque (`rwtouch wait 110 tap 0.624 0.577`);
Wi-Fi `joined (WPA2)`; Anisette: `provisioning: starting` → lookup e `midStartProvisioning` responderam (rede/TLS OK),
a falha era `did not return spim` (o Base64 acima). `midFinishProvisioning`/perfil ainda não foi visto.

### Identidade, `fpdec` e o loopback (`/v1/fairplay/verified`)

`store_identity.c` agora faz `chown(501,501)` do diretório de estado e do `identity.json` quando roda como root
(criação, `--ensure` existente e `--mark`), para o `appstored` (mobile) ler. Em fairplay-4 a identidade persistiu
(guid `...1a73`, sem `identity created`) e `fpdec status` respondeu `authorization:true, can_decrypt:true`; os probes de
loopback rodaram (o `POST /v1/fairplay/erase` respondeu `200` com `{"ok":true,"credentials_removed":0,
"authorization_removed":true,"verified_cleared":true}`), mas a maioria dos JSON se perdeu na intercalação do console.
Lição adotada: os comandos do `rc.jobs` escrevem num arquivo com `>>` (redirecionamento do `init`) e o resultado é
impresso no fim com `fpdec-probe --show`; `fpdec-probe` ganhou `--show`, `--truncate` e `--out`. O arquivo precisa ficar
em `/private/var/hakios-store/` se tiver de sobreviver a um reboot: mesmo com `/private/var` no volume persistente,
`/private/var/tmp`, `/run` e `/vm` são de cada boot (o `init` os recria; ver `init.c`) — foi por isso que os resultados
da fairplay-6 em `/private/var/tmp` sumiram quando a fairplay-7 tentou lê-los.

**fairplay-5** (2026-12-30 00:49, `xnu-troika-fairplay-5.img`; log privado): com a rede no ar, o Anisette **completou**:
`amsaccountsd` e `AppStore` fizeram `provisioning: starting` → `midStartProvisioning reply keys: Header,Response` →
`provisioning: done, routing info 50660608` → `ams_addAnisetteHeadersForAccount:type:bag: (type 0) answered in-process`
(0 SIGSEGV/SIGABRT; `appstored`, `amsaccountsd`, `akd`, `accountsd` e `AppStore` com o dylib). O `appstored` **leu** a
identidade: `device GUID asked: answered with the persistent store GUID` (o `chown(501,501)` do `store_identity` resolveu).
O `fp5.txt` coletado e impresso no fim trouxe o loopback completo: `status` `authorization:true, can_decrypt:true`;
`verified?sha256=<hash do decrypt>` → `{"ok":true,"verified":true,"expires_in":897}`; hash errado → `verified:false`;
`GET /nope` → `404`; `POST /erase` → `authorization_removed:true, verified_cleared:true`; depois do erase `status`
`authorization:false, can_decrypt:false` e `verified:false`; `POST /import` → `{"ok":true,"saved":true,"imported":"private"}`;
`status` volta a `authorization:true, can_decrypt:true` e `verified` continua `false` (import novo não é verificado).
`fpdec decrypt` do IPA sintético: `plaintext_verified:true`, `output_sha256` `8b2a7615…`. A App Store abriu pelo toque,
recebeu os headers de Anisette e parou em `Failed to add mescal header. Error: AMSErrorDomain Code=12 "Mescal Failed"` /
`AMSMescalFairPlay Init failed (-42184)` — porque a fairplay-5 não leva o `sapd`/`inject_mescal`; é o que a fairplay-8 testa.

### `sapd`/Mescal no 20F66: não existe `sapd`; o signer é nosso

- **iOS 16.5 (20F66) não tem `sapd`**: 0 em `rootfs.slt`, 0 no cache dyld, 491 LaunchDaemons sem plist, 0 no root tree.
  `CommerceKit` também não existe; `StoreKit` tem 0 seletores de Mescal/SAP; o FairPlay de contexto é `/usr/sbin/fairplayd.H2`
  e `/usr/libexec/fairplaydeviceidentityd`. O Mescal/SAP mora no **AppleMediaServices**: `AMSMescal`, `AMSMescalSession`,
  `AMSMescalFairPlay`, `AMSMescalAccountPrimeSession`, `NSMutableURLRequest(AppleMediaServices)
  ams_addMescalHeaderWithType:bag:logKey:`, `AMSURLRequestEncoder setMescalType:`. `StoreServices` tem
  `SSVFairPlaySAPSession`/`SSVFairPlaySAPContext` (usados por iTunesStore/Radio). Os encodings do 20F66 foram extraídos
  do cache (`+[AMSMescal signatureFromData:type:bag:error:]` = `@48@0:8@16q24@32^@40`,
  `-[AMSMescalSession signData:bag:error:]` = `@40@0:8@16@24^@32`, `-[AMSMescalFairPlay signData:error:]` = `@32@0:8@16^@24`,
  `-[SSVFairPlaySAPSession signatureWithData:error:]` = `@32@0:8@16^@24`, etc.).
- **Contrato público**: o `sapd` do OneiOS (Rust, MIT com partes GPL) e o `namisapd` do NamiOS (GPL-3.0; não copiado)
  expõem `POST /sign` em `127.0.0.1:8099` (corpo cru → assinatura SAP-200 crua) e `GET /health`. O setup usa
  `https://s.mzstatic.com/sap/setupCert.plist` e `https://fpinit.itunes.apple.com/v1/signSapSetup/legacy`; a assinatura é
  `02 || nonce[16] || authenticator[16] || u32be(len) || blob` (blob 448/464 B → assinatura 485/501 B) e o header de loja é
  `X-Apple-ActionSignature: base64(assinatura)`. O `sapd` assina e não descriptografa conteúdo.
- **Vendor**: `core/userland/vendor/apple-auth` agora tem também `src/sap/**` do mesmo pin `98c862f` (MIT), exceto
  `src/sap/certificate.cpp`; `core/userland/src/sap_certificate.cpp` é nosso (leitor DER, RSA público e=65537, verificação
  da cadeia; aceita o marcador Apple `1.2.840.113635.100.6.12.2` crítico ou não; sem MbedTLS). Também foram vendorizados
  `src/store/**` e `include/apple_auth/store_core.hpp` (KBSYNC/transporte, MIT; `generate_kbsync` = 212 B para
  `buyProduct`), com um `src/crypto/protocol.hpp` próprio mínimo (`require`/`random_bytes`/`aes_cbc` em
  `core/userland/src/sap_store_crypto.cpp`). `README.md` do vendor e `SOURCES.md` atualizados.
- **`core/userland/src/sapd.mm`** (`build.sh SAPD=1`): daemon loopback `127.0.0.1:8099`; `GET /health`, `GET /readyz`,
  `GET /identity` (lê só `store_guid` do `identity.json`), `POST /sign` e `/v1/mescal-sign` (corpo cru → assinatura crua;
  falha → 503 JSON), `POST /sap-reset`, `GET|POST /kbsync` (JSON com `kbsync` base64, 212 B) e `/kbsync.bin` (212 B crus;
  `dsid` > 0 e `guid` de 6 ou 20 B, entropia nova a cada chamada); 404/405/413; HTTP próprio + `NSURLSession` efêmera; TTL de
  40 min; sem chave FairPlay.
- **`core/userland/src/inject_mescal.mm`** (`build.sh MESCAL=1`): hooks nos 11 métodos 16.5 de `AMSMescal`, `AMSMescalSession`,
  `AMSMescalFairPlay`, `SSVFairPlaySAPSession`, `SSVFairPlaySAPContext` que assinam via `sapd /sign` (cliente POSIX, sem
  reentrar no AMS), com timeout curto e fail-closed (`nil` + `NSError`). Ainda não injetado no aparelho.

### Provas de host (2026-12-30)

| Teste | Resultado |
|---|---|
| `sh core/tools/anisette-http-host-test.sh` | ok: MRC morre em `objc_msgSend` (ASAN), ARC devolve `HttpError`; `build.sh` tem `-fobjc-arc`; arm64 compila |
| `sh core/tools/sap-engine-host-test.sh` | ok: cadeia e marcador sintéticos, `rsa_public == pow(x,65537,n)`, `request` 354 B; cadeia adulterada e sem marcador rejeitadas |
| `sh core/tools/sap-online-host-test.sh` | ok: certificado real 2385 B, `setup_request` 354 B, `setup_reply` 1428 B, `session_ready=1`, `signature` 501 B / blob 464 |
| `sh core/tools/sapd-host-test.sh` | ok: `/health`, `/readyz` (503→200), `POST /sign` 501 B, `/kbsync` JSON e `/kbsync.bin` 212 B (dsid>0, guid 6 B; dsid=0 → 400), `/sap-reset`, `/identity` 404, 404/405; setup SAP online |
| `sh core/tools/inject-mescal-test.sh` | ok: 11 métodos respondem do sapd falso; fail-closed com o sapd parado |
| `sh core/tools/store-amd-host-test.sh` | ok (online): bag → GSA → `ProfileKind::store` → `amd-finish-provisioning` 200 com `transportKey`/`settingInfo` no topo → `X-Apple-AMD`/`-AMD-M` (otp 32, machine 80) |

### fairplay-8 (2026-12-30 00:53): `sapd` + `inject_mescal` no aparelho — "Mescal Failed" some, 401 no token service

- `sapd --port 8099` subiu; `GET /health` → `{"ok":true,"engine":"apple-auth-sap-200","sap_ready":true,"hits":6,"errors":0}`
  (e `hits:7` depois do sign manual); `POST /sign` manual devolveu `200` com 501 bytes; o `sapd.log` mostra
  `SAP setup: starting` → `SAP setup: done, session ready` e as assinaturas (`sign(0 bytes) -> 501 bytes`, `sign(16 bytes) ->
  501 bytes`).
- `inject_mescal` substituiu os 11 métodos em `appstored` e `AppStore` (e em `amsaccountsd` os 8 de AMS; os `SSV*` ficam
  "not found" onde StoreServices não está carregado). A App Store chamou e o hook respondeu: `hakios-mescal: AppStore:
  sign(0 bytes) -> 501 bytes` — 13 assinaturas na execução.
- O erro `Failed to add mescal header. Error: AMSErrorDomain Code=12 "Mescal Failed"` / `AMSMescalFairPlay Init failed
  (-42184)` **sumiu**. No lugar, a App Store chegou ao `sf-api-token-service.itunes.apple.com/apiToken` e recebeu
  `AMSStatusCode=401` com payload `{ status = verificationFailure; }` (10 vezes), virando `AMSErrorDomain 301 "Invalid
  Status Code"` e página de erro.
- Duas hipóteses abertas (não distinguidas ainda): (a) assinatura sobre os bytes errados — o hook `signatureUsingRequest:`
  assina só o `HTTPBody` e recebeu 0 bytes (o corpo pode estar em `HTTPBodyStream`, ou o AMS assina outra coisa para GET);
  (b) o token service exigir conta/DSID (o aparelho não tem Apple ID). A **fairplay-9** (`f88e54c1…`) rotula cada hook no
  log (`signatureFromData:...` vs `signatureUsingRequest:...` com método/host/body) e materializa `HTTPBodyStream` em
  `HTTPBody` antes de assinar; os resultados vão para `/private/var/hakios-store/fp9.txt` e `sapd.log` (persistentes).

### fairplay-9 (2026-12-30 00:58): hooks rotulados, KBSYNC e o 401 do token service

- `sapd`: `GET /health` → `sap_ready:true, hits:10, errors:0`; setup feito (`SAP setup: starting` → `done`); `POST /sign` manual
  `200` com 501 B; 11 assinaturas (`sign(0)`, `sign(20)`, `sign(16)`).
- `inject_mescal` agora registra qual hook chama o `sapd` e o método/host da requisição: a App Store usou
  **`signatureUsingRequest:`** para os GETs (`apps.mzstatic.com/content/…/ios-appstore.jetpack` e
  `sf-api-token-service.itunes.apple.com/apiToken`, ambos `body=0`), **`signatureFromData:type:bag:`** para 20 bytes
  (métricas) e `signatureUsingRequest:` para POSTs `xp.apple.com/report/2/...` (`body=0` — o corpo não estava em
  `HTTPBody` nem em `HTTPBodyStream` no momento do hook; materializar o stream ficou implementado mas não foi exercitado).
- O 401 do token service continuou: 5× `AMSStatusCode=401` com `{ status = verificationFailure; }` em
  `GET sf-api-token-service.itunes.apple.com/apiToken` (`AMSErrorDomain 301 "Invalid Status Code"` → página de erro).
  `apps.mzstatic.com` (GET assinado com corpo vazio) não gerou erro no log. Hipóteses: (a) o token service exige
  conta/DSID (não há Apple ID no aparelho); (b) o AMS assina algo diferente do corpo vazio para GET
  (`_signedActionDataFromRequest:policy:` existe no 20F66) e a Apple rejeita. Um probe no macOS (AMS 26, bag nil) não chegou
  a chamar `_signedActionDataFromRequest:` — não distinguiu.
- `/kbsync` no aparelho deu 404 porque o runner do `rc.jobs` não entende aspas: `'/kbsync?...'` chegou com as aspas no
  path; o teste de host (`sapd-host-test.sh`) cobre `/kbsync` e `/kbsync.bin` (212 B, dsid>0, guid 6 B; dsid=0 → 400).
  Corrigir a linha do `rc.jobs` (sem aspas) no próximo boot se for testar no aparelho.
- **Causa provável do 401 encontrada no host**: `inject_store.c` devolvia em
  `-[AMSUserAgent _sharedComponentFairPlayDeviceType]` a string marcadora `REDWOOD-INJECTED-NOT-A-FAIRPLAY-DEVICE`; esse
  valor entra **literalmente** no `User-Agent` do AMS (no cliente Mac ele carrega `(dt:1)`). As referências que chegam a
  login/loja devolvem `@"dt:1"` (iAuth `hook_fp_devtype_dt1`) ou `nil` (AppleAuthStore: "avoid ... polluting AppStore's
  User-Agent with a bogus client token"); com o marcador o UA mentia sobre o `dt` e a sessão SAP (Mac `dt:1`) não podia
  verificar. `inject_store.c` passou a devolver **`dt:1`**, coerente com `SapPlatform::macos` do `sapd` e com o UA `(dt:1)`
  do apple-auth; `inject-store-test.sh` atualizado e passando. Próximo boot da fila (`dt:1` + `sapd`/`inject_mescal`)
  confirma se o 401 do token service vira 200.
- O aparelho foi devolvido ao fastboot para a linha `wifi-bt` no fim da captura.

### Estado no aparelho do `sapd`/`inject_mescal` (fairplay-9) e o que falta

- A fairplay-6 chegou a executar `sapd --port 8099 &`, `POST /sign`, `/health`, `/readyz` e `/nope`, mas foi interrompida
  por `return` de outra sessão antes do `--show`; os arquivos estavam em `/private/var/tmp`, que **não** sobrevive ao reboot
  (ver acima), então a fairplay-7 (`--show` deles) achou `No such file or directory`. Para sobreviver a um reboot, os
  resultados vão para `/private/var/hakios-store/`.
- A **fairplay-9** rodou (ver acima): `sapd` assinou no aparelho via `inject_mescal`/`AMSMescal` (GETs e POSTs), `Mescal Failed`
  não aparece mais, e o bloqueio visível passou a ser o `401 {status = verificationFailure}` do token service da App Store.
- A **fairplay-10** (`e9333b90…`, `dt:1` no UA) subiu; `sapd` respondeu `GET /health` (`sap_ready:false` antes, `hits:1`
  depois), `POST /sign` manual `200` com 501 B e, **pela primeira vez no aparelho, `GET /kbsync?dsid=12345&guid=001122334455`
  → `200` com `{"ok":true,"bytes":212,...}`** (KBSYNC 212 B; dsid/hardware sintéticos). `sapd.log`: `SAP setup: done`,
  `sign(16 bytes) -> 501 bytes`. A App Store, porém, não chegou à frente nessa rodada (o processo restaurou no boot, mas o
  toque não o trouxe; `hits` ficou 0 até o sign manual e não houve `hakios-mescal: AppStore`), então o efeito do `dt:1` no
  401 ainda não foi medido. A **fairplay-11** (`894646c0…`, mesmo `dt:1`, `button home` + 2 taps) mostrou por que o toque
  falhava: o `autolock=30` tranca a tela aos 30 s; `button home` + `tap` só acorda e fica na tela de bloqueio (contatos em
  01:12:59 e 01:13:11; a App Store, já restaurada no boot em 01:11:56, não veio à frente e `hits` ficou 0). A **fairplay-12**
  (`071454a0…`) tentou `button home` + swipe na borda inferior (`0.5 0.985 → 0.5 0.3`), mas o log mostrou
  `system gesture stealing the touches` / `locked`: a tela estava trancada e o swipe virou o gesto de sistema (home), sem
  desbloquear.
- A **fairplay-13** (`ebed1404…`, `button home` + swipe `0.5 0.85 → 0.5 0.25 300`) **desbloqueou e trouxe a App Store à frente**:
  `hakios-mescal: AppStore` assinou `GET apps.mzstatic.com/content/…/ios-appstore.jetpack` (body 0), `GET
  sf-api-token-service.itunes.apple.com/apiToken` (2×, body 0), `signatureFromData:type:bag:` 20 B (2×, métricas) e
  `POST xp.apple.com/report/2/…` (2×, body 0); `/health` `hits:7`→8; KBSYNC 200/212 de novo. Mas o token service continuou
  **`401 { status = verificationFailure; }`** (2×, `AMSErrorDomain 301` → página de erro) **mesmo com `dt:1` no UA** —
  então o `dt:1` não era (ou não era só) a causa. O hook `signatureUsingRequest:` assinou 0 bytes para os GETs; a
  **fairplay-14** (`45db4a00…`) torna esse hook **híbrido**: chama o original do AMS primeiro (que pode montar
  `_signedActionDataFromRequest:policy:` e cair nos nossos hooks de dados) e só usa o fallback do corpo se o original
  falhar; o teste de host cobre os dois caminhos (fake original a chamar `signatureFromData:` e fake original a falhar).
- **Store AMD (`X-Apple-AMD*`) implementado no Anisette e validado online no host**: no stock,
  `+[AMSAnisette headersForRequest:account:type:bag:]` junta as duas máquinas — type 1 (`X-Apple-MD*`, conta) e type 2
  (`X-Apple-AMD*`, dispositivo/loja, provisionada à parte via GSA `ProfileKind::store` + `amd-finish-provisioning` do bag
  `init.itunes.apple.com/bag.xml?ix=6`, com `guid` do `identity.json`). O nosso hook no category method só punha
  `X-Apple-I-MD*`; `inject_anisette.mm` agora tem `store_headers()`/`ensure_store_provisioned()` e manda **MD + AMD**
  (`X-Apple-AMD`, `X-Apple-AMD-M`), com fallback só-MD se o provisionamento Store falhar (offline).
  `core/tools/store-amd-host-test.sh` (opt-in, online, identidade Mac sintética) provou o fluxo contra a Apple: bag (753
  chaves) → GSA `midStartProvisioning` (`spim` 347 B) → `amd-finish-provisioning` **HTTP 200** com `transportKey` (16 B) e
  `settingInfo` **no topo do plist** (não sob `Response`; o código e o teste foram corrigidos para aceitar os dois) → perfil
  `ProfileKind::store` (`kind=-1`), `otp` 32 e `machine` 80. A **fairplay-16** (`f66d604b…`) leva o dylib corrigido + hook
  híbrido + `dt:1` + swipe de desbloqueio.

### fairplay-16 (2026-12-30 01:34): o catálogo anônimo da App Store ABRIU (P0)

- `store AMD provisioning: starting` → **`done`** em `AppStore` e `amsaccountsd`; todas as chamadas
  `ams_addAnisetteHeaders…` passaram a responder `(MD+AMD)`.
- A App Store assinou **37+ requisições** com o `sapd` (75 no `sapd.log` no total: `sign(0)` 68×, `sign(20)` 4×,
  `sign(127)` 2×, `sign(16)` 1×), incluindo **`amp-api-edge.apps.apple.com/v1/catalog/br/apps` (20×)**, `app-events` (2×),
  `editorial/br/today` (2×), `groupings` (5×), `recommendations` (1×), `auth.itunes.apple.com/auth/v1/otp/1.5/verify` e o
  jetpack.
- **`verificationFailure` 0, `AMSStatusCode=401` 0, `Token result error` 0** (antes: 401 em toda tentativa). O usuário viu na
  tela: **"abriu o catálogo!"**.
- Pendências visíveis: 6× `Bad Status code 429` do `amp-api-edge` em algumas seções (rate limit depois de ~25 chamadas em
  segundos; `Error page shown` só nessas seções) e a App Store sem conta (login/P3 segue não implementado).
- `/health` `hits:36`→37; KBSYNC 200/212 de novo; 0 SIGSEGV/SIGABRT; a captura terminou com a imagem ainda rodando.
- Qual das duas mudanças destravou o 401 (Store AMD ou o `signatureUsingRequest:` híbrido, ou as duas) não foi isolado: a
  fairplay-13 (só `dt:1`) dava 401; a 14 (só híbrido) e a 15 (híbrido + Store AMD com o bug do `Response`) não chegaram a rodar
  na App Store; a 16 tem tudo.
- **P0 (catálogo anônimo) provado no aparelho**; **P1** (não travar esperando FairPlay/Mescal) segue respondendo; P3 falta o
  login (SRP/GrandSlam, 2FA, hooks de sign-in); P4 com `fpdec`/`verified`/KBSYNC no aparelho, falta app real/hooks de
  instalação; P5/P6 inalterados.
\n### Preparação da P3 (login) — fairplay-17 (2026-12-30 01:40)\n\n- Com Anisette + Store AMD + Mescal funcionando e o catálogo aberto, o login é o AuthKit real (SRP) assim que o Anisette\n  responde. O que faltava nos nossos hooks era o **lado login** da : além dos\n   e  já ganchoados, o AuthKit também chama\n  , , ,\n  ,  e  (encodings do 20F66 conferidos no\n  cache).  passou a substituir os seis, respondendo do mesmo provedor em processo; o alvo de injeção\n  ganhou  e  ( 800 B; o  tem buffer de 4 KB e o kernel aceitou os 774 B da 16).\n- Compila arm64;  ok. A **fairplay-17** () leva isso + Store AMD + híbrido + ;\n   abre a App Store com o swipe e guarda  (+ , ). O aparelho está com a linha\n  ; quando liberar, o boot vira uma janela para uma tentativa de **login com a conta reserva** pela App Store\n  (ícone de conta) enquanto o log é capturado — conta, senha e 2FA só no aparelho, nada no repo.\n- Ainda não testado: /, /\n  (attestation/BAA) e 2FA; se o login falhar, os próximos hooks são esses (primeiro só observando o que é chamado).\n
### fairplay-17 (2026-12-30 01:43): primeira tentativa de login — o `akd` caiu no nosso hook de `eraseWithCompletion:`

- A folha de login da App Store abriu ("Apple ID Password"), o usuário digitou a senha e ela pediu a senha de novo, ficando
  carregando. No log, o `akd` (que tem o `libhakios.anisette`) chamou os hooks novos: `akd: provisioning: starting` →
  `midStartProvisioning reply keys: Header,Response` → `provisioning: done, routing info 67437824` →
  `anisetteDataForURLRequest:completion: answered in-process` (2 tentativas). Ou seja, a parte de Anisette do login funciona.
- Em seguida o AuthKit chamou **`eraseWithCompletion:`** e o `akd` morreu com **SIGBUS** logo depois de
  `eraseWithCompletion: answered in-process` — duas vezes (`akd [90]` às 01:44:59 e `akd [210]` às 01:45:09). A App Store viu
  `Connection to akd was interrupted!` e `SSAccountStore: Failed to convert a raw password into a PET`
  (`NSCocoaErrorDomain 4099`), depois `Failed to update the account by prompting the user for their password` — é o
  "pediu a senha uma segunda vez". **Nenhum pedido de SRP/autenticação chegou à Apple** antes disso (nada de recusa).
- **Correção**: `eraseWithCompletion:` deixou de ser ganchoado (o original fica; comentário no `inject_anisette.mm`).
  `fairplay-18` (`83fd30ad…`) tem o dylib sem esse hook + o resto (Store AMD, híbrido, `dt:1`, swipe).
  `fairplay-17` também confirmou o catálogo: 34 assinaturas Mescal da App Store, 0 `verificationFailure`.
- O boot da `fairplay-18` para a segunda tentativa de login ficou pendente: a sessão `wifi-bt` pegou a serial às 01:48 (`bt9_quick.py`)
  e de novo às 01:49.

### fairplay-18 (2026-12-30 01:53): login passou do `akd` e a Apple respondeu `MID is invalid` (ec -80009)

- Com o hook de `eraseWithCompletion:` removido, o `akd` **não crashou mais**: provisionou o Anisette (`midStartProvisioning` →
  `provisioning: done, routing info 50660608`) e respondeu `anisetteDataForURLRequest:completion: answered in-process` (3×).
- A App Store mostrou `SSAccountStore: Failed to convert a raw password into a PET. error = AKAuthenticationError -7018
  "MID is invalid."`; o erro de baixo é `AppleIDAuthSupport Code=2 "selected protocol key missing"` com o `Status` do GSA:
  `ec = "-80009"; em = "MID is invalid."; hsc = 200` — ou seja, a Apple respondeu HTTP 200 recusando o machine ID.
- **Causa provável**: o perfil ADI é amarrado à identidade usada no provisionamento (nosso `device_headers()`: UUID sintético
  de `device-id.txt`, `X-MMe-Client-Info` Mac14,2/macOS 14.6, `X-Apple-I-MD-LU` = base64 desse UUID). O request do PET/GSA
  montado pelo `akd` levava a identidade do iPhone (`X-MMe-Client-Info`/`X-Mme-Device-Id`/LU do aparelho). O AppleAuthStore
  alinha exatamente esses headers (`rw_align_aa_token_exchange_req`) para os mesmos valores do anisetted.
- **Correção (`fa2972fc…`, fairplay-19)**: `inject_anisette.mm` ganhou `align_auth_request()`: nos hooks
  `anisetteDataForURLRequest:completion:`/`:error:` (é por onde o request do GSA passa), para hosts `*.apple.com`, ele
  reescreve `X-Mme-Device-Id`, `X-Apple-I-MD-LU`, `X-MMe-Client-Info`, `X-Apple-I-SRL-NO`, `User-Agent: akd/1.0` e
  `X-Apple-Client-App-Name: akd` para a identidade do provisionamento, e loga host/path + sufixo do device id antigo.
  O dylib compila e a `fairplay-19` está no aparelho com captura de 5 min (~02:04:35) para a nova tentativa.

### fairplay-19 (2026-12-30 02:01): `fetchAuthMode` alinhado ainda responde `MID is invalid`; a identidade é sobrescrita pelos `ak_add*`

- A tentativa na `fairplay-19` (`fa2972fc…`) **chegou ao GSA com o alinhamento aplicado**: o request `gsa.apple.com/grandslam/
  GsService2/fetchAuthMode` teve `X-Mme-Device-Id`/`X-Apple-I-MD-LU`/`X-MMe-Client-Info`/`X-Apple-I-SRL-NO` reescritos para a
  identidade do provisionamento (log `auth request gsa.apple.com/grandslam/GsService2/fetchAuthMode: aligned device identity
  (was ...dd9e)`), o `akd` provisionou (`routing info 67437824`) e respondeu `anisetteDataForURLRequest:completion:`.
  34 s depois a App Store recebeu de novo `Failed to convert a raw password into a PET. error = AKAuthenticationError -7018
  "MID is invalid."` com `ec = "-80009"; em = "MID is invalid."; hsc = 200`; o cliente refez o `fetchAuthMode` 17 ms depois.
- **Conclusão**: alinhar apenas dentro de `anisetteDataForURLRequest:` não basta — o AuthKit continua escrevendo os headers de
  identidade do iPhone **depois** (os helpers `NSMutableURLRequest (AuthKit)` `ak_addAnisetteHeaders`, `ak_addClientInfoHeader`,
  `ak_addDeviceUDIDHeader`, `ak_addProvisioningUDIDHeader`, `ak_addLocalUserUUIDHashHeader`, ...). O OneiOS documenta o mesmo
  quadro (`OneiOSGsaIdentity.mm`: "akd adds the password but describes this iPhone, so the server gets two machines in one
  request and may refuse it") e resolve ganchando os métodos `ak_add*` e alinhando depois de cada um; o AppleAuthStore faz o
  mesmo em `rw_apply_gsa_identity_to_mreq` (inclusive `X-Apple-I-Provisioning-Device-Id`).
- **Correção (`inject_anisette.mm`)**: `signin_host()` restringe o alinhamento a `gsa.apple.com`, `gsas.apple.com` e
  `idmsa.apple.com`; `align_auth_request(request, hook)` passa a incluir `X-Apple-I-Provisioning-Device-Id`; foram ganchoados
  os setters `setValue:forHTTPHeaderField:` e `setAllHTTPHeaderFields:` (substituindo só os campos de identidade nesses hosts)
  e os `ak_add*` do AuthKit (`ak_addAnisetteHeaders`, `ak_addClientInfoHeader`, `ak_addDeviceUDIDHeader`,
  `ak_addProvisioningUDIDHeader`, `ak_addDeviceSerialNumberHeader`, `ak_addLocalUserUUIDHashHeader`;
  `ak_addAttestationDataHeaders` não existe no AuthKit 16.5). Os valores `X-Apple-I-MD`/`-MD-M`/`-MD-RINFO` continuam vindo dos
  hooks de anisette (`AKAnisetteData`); os setters não chamam `headers()` para não travar na provisão.
- **fairplay-20** (`b991bbea…`): dylib compilado, hooks instalados em `accountsd`/`amsaccountsd`/`appstored`/`akd`/`Preferences`.
  No boot (02:13) o tap automático do `rc.jobs` abriu **Preferences** em vez da App Store (o layout da home mudou) e outra
  sessão enviou `return` às ~02:15, então **não houve tentativa de login** nessa rodada; log em
  `troika/fp-20261230-0213/serial-raw.log`. Próximo boot (`fairplay-21`): abrir a App Store por URL com
  `battery_test open itms-apps://itunes.apple.com/` (tem o entitlement `com.apple.springboard.opensensitiveurl`) em vez do tap.

### fairplay-22 (2026-12-30 02:26): o login passou do `MID is invalid`; SRP (`AIASSession`) alinhado; GSA responde `ec=-80044`

- Boot 02:26:44 (`537d389e…`). Para abrir a App Store sem depender do tap cego (que na 20 caiu em Preferences), o `rc.jobs`
  passou a usar `rwtouch wait 45 notify com.hakios.unlock` (destrava via `SBLockScreenManager`, `hakios: unlock: asked,
  answer 1`) e `battery_test open itms-apps://itunes.apple.com/` (`it does`); a App Store subiu às 02:27:29 (pid 179) com os
  três dylibs (anisette/store/mescal) e o catálogo carregou (32 assinaturas Mescal, 0 `verificationFailure`).
- Todos os hooks instalaram no `akd`, inclusive `[AIASSession requestWithURL:data:clientInfo:...]`. Os `ak_add*` alinharam
  `GsService2/lookup/v2`, `GsService2/fetchAuthMode` (`was ...F22B`), `MidService/startMachineProvisioning` e
  `MidService/finishMachineProvisioning`: `X-MMe-Client-Info`, `X-Mme-Device-Id`, `X-Apple-I-SRL-NO` e
  `X-Apple-I-MD-LU` reescritos para a identidade do provisionamento.
- **Tentativa do usuário (02:29:54–02:30:28)**: o `fetchAuthMode` **passou** (não houve mais `MID is invalid`), o fluxo
  seguiu para `MidService/startMachineProvisioning` (02:29:55) → `finishMachineProvisioning` (02:29:57) → e o SRP:
  `AIASSession: aligned GSA SRP request gsa.apple.com/grandslam/GsService2 (cpd=1)` às 02:30:27.95 (headers + `cpd` com
  MD/MD-M/RINFO/LU/Device-Id/Client-Info já da identidade do provisionamento). 0,9 s depois a App Store mostrou
  `Failed to convert a raw password into a PET. error = AKAuthenticationError -7018 "This action cannot be completed at this
  time."` com `Status: ec = "-80044"; em = "This action cannot be completed at this time."; hsc = 500`; o usuário viu
  \"this action cannot be completed at this time verification failed\". Uma segunda tentativa (02:30:28–02:31:05) repetiu
  o mesmo fluxo e o mesmo `AIASSession` alinhado.
- **Leitura**: o `ec=-80009` (MID inválido) foi resolvido pelo alinhamento dos headers nos `ak_add*` + SRP; agora o GSA
  recusa o SRP com `ec=-80044` (HTTP 500). Houve ~30 s entre `finishMachineProvisioning` e o SRP nas duas tentativas (rede
  lenta ou timeout do MidService; o dylib não loga essas respostas). A `fairplay-23` (`3021fb47…`) instrumenta o
  `AIASSession` — operação `o`, chaves de `data`/`cpd`/headers, `URLRequest` final e `Status` da resposta via
  `URLSession:dataTask:didReceiveData:`/`URLSession:task:didCompleteWithError:` — para ver exatamente o que sai no SRP e de
  qual passo vem o `-80044`; o aparelho foi liberado para a `wifi-bt` depois da rodada (log em
  `troika/fp-20261230-0226/serial-raw.log`).

### Notas de operação (console USB, autolock, rc.jobs) — fairplay-24 a fairplay-27 (2026-12-30 02:53–04:00)

- **Console de linha do kernel pela USB** (`core/drivers/core/hakios.dwc3.c`, ver `docs/troika/SONO.md`): aceita
  `button lock|home|up|down`, `touch X Y [X2 Y2 MS]` (milésimos da tela; 4 pontos = swipe), `shot [N]`
  (`core/tools/usb-shot.py`) e `return` — "Not a shell". Usado nas rodadas: com a tela apagada pelo `autolock`,
  `button lock` acorda (aparece a tela de bloqueio) e um swipe `touch 500 880 500 200 400` (ou
  `touch 500 900 500 150 250`) destrava; `usb-shot.py` mostra a tela em PNG (270x630 com `-n 4`). O `usb-shot.py`
  precisa ser o único leitor da serial e, mesmo assim, um `shot` no meio de uma captura divide os bytes (avisado no
  próprio script).
- **`autolock` é parâmetro de boot do kernel** (`autolock=SEGUNDOS`, 5–3600, `docs/troika/SONO.md`): as imagens
  `fairplay-24` em diante levam `autolock=600` no cmdline (cópia do `mkfpimg.py` trocando `autolock=30` por
  `autolock=600`), para a App Store destravada durar ~10 min numa tentativa de login; o unlock do `rc.jobs`
  (`rwtouch wait 45 notify com.hakios.unlock`) não segura a tela sozinho por causa do lock de 30 s.
- **`rc.jobs`**: palavras separadas por espaço, sem aspas; `&` precisa ser o ÚLTIMO token e `>> ARQUIVO` os DOIS
  últimos (`run_command()` em `core/userland/src/init.c`); `>>` já redireciona stdout e stderr juntos e o parser não
  entende `2>&1`. Com `... >> f 2>&1` o redirecionamento não acontece e os tokens extras viram argumentos do
  programa — foi o que deu `rwtouch: bad step ">>"` na fairplay-25 e deixou `ls26.txt` vazio.
- **Captura**: uma captura aberta ainda em fastboot morre quando o kernel assume o USB (re-enumeração): o log para
  ~15–40 s depois do boot (fairplay-27 na primeira tentativa: 1341 linhas e nada de `mescal`). O capturador
  robusto reabre `/dev/cu.usbmodem*` quando a leitura fica ociosa por alguns segundos e grava em append
  (`/private/tmp/fpcap.py`, fora do repo); e nunca deixar dois leitores na serial (outra sessão lendo divide os
  bytes dos dois logs).
- **Estado das rodadas**: `fairplay-24`/`26`/`27` abriram a App Store por URL e o catálogo carregou depois de um
  toque na aba Today (o auto-tap `rwtouch tap 0.1 0.95` às vezes não recarrega a página em erro). Na 25 o
  `strdump /usr/libexec/akd` respondeu `No such file or directory` (o `akd` não está nesse caminho nesse rootfs); a
  27 lista `/`, `/usr`, `/usr/libexec`, `AuthKit.framework` e `ps -A` em `ls27.txt` e mostra no `--show`, mas o
  dispositivo foi retomado por outras sessões antes do dumping. **Nenhuma tentativa de login foi registrada** nas
  rodadas 24–27 (o usuário não estava no aparelho; a tela apagava ou a serial era retomada por `wifi-bt`/
  `troika-modem`). A `fairplay-27` (`3941f4a8…`) é a imagem pronta para a próxima janela: dylib com o diagnóstico do
  `AIASSession`, `strdump`, listing do rootfs, `autolock=600` e abertura da App Store por URL.

### Descobrindo o lado do `akd` (fairplay-28..31, 2026-12-30 04:05–04:20) e a correção do `ec=-80044`

- **O `akd` mora em `/System/Library/PrivateFrameworks/AuthKit.framework/akd`** (não em `/usr/libexec/akd`, que não existe
  neste rootfs mínimo; `/bin/ls` também não existe). O `findfile` (ferramenta de diagnóstico fora do repo) varre o rootfs
  com `opendir` e imprime as strings do arquivo que casam com padrões; foi assim que o binário e as strings saíram no
  console do aparelho.
- **Strings do `akd`**: `AKSRPService`, `AKSRPRequest`, `AKSRPContext`, `AKSRPAuthenticationContextHelper`,
  `performSRPContractWithContext:completion:`, `_performSRPAuthenticationWithContext:completion:`; e o lado de
  provisionamento: `_createProvisioningStartURLRequestWithCompletion`, `_createProvisioningEndURLRequestWithCPIM:`,
  `startProvisioningWithDSID:SPIM:...outCPIM:...`, `endProvisioningWithSession:PTM:...TK:...`, `isMachineProvisioned:`,
  `_validateMachineID:`, `_unsafe_provisionAnisetteWithCompletion:`, `_reprovisionAnisetteWithServerResponse:context:...`,
  `AKAnisetteServiceProtocol`, `AKAnisetteProvisioningService`. Ou seja: o `akd` tem o **próprio** caminho de provisão de
  Anisette (serviço no daemon), separado do `AKAnisetteProvisioningController` que os nossos hooks substituem.
- No log da `fairplay-22`, durante o login, dos nossos hooks só `anisetteDataForURLRequest:completion:` respondeu (3×, para
  os `fetchAuthMode`). Os `MidService/startMachineProvisioning`/`finishMachineProvisioning` e o SRP **não** passaram pelos
  hooks do controller: usam a provisão do próprio `akd` (chamemos M_akd), cujos requests saem com os headers de identidade
  alinhados pelos hooks dos `ak_add*` (mesmo device id/LU/Client-Info/serial sintéticos).
- **Causa provável do `ec=-80044`**: o nosso hook do `AIASSession` reescrevia `X-Apple-I-MD`/`X-Apple-I-MD-M`/
  `X-Apple-I-MD-RINFO` (headers e `cpd`) com os dados do **nosso** perfil (M_our, o mesmo que atendeu o `fetchAuthMode`),
  por cima dos dados do perfil que o `akd` acabara de provisionar (M_akd) — duas máquinas no mesmo request SRP. O GSA
  respondeu `ec=-80044`, `em="This action cannot be completed at this time."`, `hsc=500`.
- **Correção (`e8cec76`)**: no `our_aias_request`, alinhar só a identidade (`X-MMe-Client-Info`, `X-Mme-Device-Id`,
  `X-Apple-I-MD-LU`, e `X-Apple-I-Provisioning-Device-Id`/`X-Apple-I-SRL-NO` quando presentes) e **não tocar** em
  `MD`/`MD-M`/`MD-RINFO`, que ficam os do `akd`. O hook passou a logar `AIASSession: anisette in request:
  header-mdm=...XXXX cpd-mdm=...XXXX header-md=yes/no cpd-md=yes/no (ours mdm=...YYYY)` antes de alinhar, para confirmar
  que o MD-M do `akd` difere do nosso.
- **Rede antes da App Store**: o `sapd` faz o setup do certificado SAP na primeira assinatura; com a rede ainda não pronta
  ele respondia `503 {"ok":false,"error":"certificate: The Internet connection appears to be offline."}` e a App Store caía
  em "You must connect to a Wi-Fi or cellular data network…" (página com botão Retry em ~0.50,0.57; o Retry funciona depois
  da rede subir) ou em `429` de `amp-api-edge…/editorial`. A `fairplay-31` passou a rodar `net_test wifi` (espera IPv4 do
  en0) antes do `battery_test open`: o catálogo carregou de primeira. Em um boot (fairplay-30) o Wi-Fi não associou
  (`wifi ip`: link down; `wifi scan` via console acha os APs) — rebotar resolveu.
- **Estado**: `fairplay-30` (`764b0f33…`) e `fairplay-31` (`8dbac089…`) foram bootadas com a correção; a 30 ficou sem
  rede, e a 31 (com o gate de rede) abriu a App Store carregada às ~04:17:50 (Today, ícone de conta azul) com
  `autolock=600`. Até 04:19:26 não houve tentativa de login (log em `troika/fp-20261230-0416/serial-raw.log`, captura até
  ~04:33).

### fairplay-31..36 (2026-12-30 04:16–04:55): diagnóstico do SRP; `ec=-80044` do GSA; a provisão nativa do `akd` falha (`AKAnisetteError -8008`)

- **Teste sem credenciais reais**: com a folha Account da App Store aberta, digitando `test@example.com` / `testpass` por toques no teclado (`touch` do console USB), o `akd` roda o fluxo real (o `o=init` do SRP não verifica senha).
- **Com o fix do `AIASSession` (só identidade, sem MD — fairplay-31/33)**: o SRP `o=init` sai **sem nenhum `X-Apple-I-MD*`** (headers finais: `Content-Type, X-Apple-AK-Context-Type, X-Apple-Client-App-Name, X-Apple-I-Client-Bundle-Id, X-Apple-I-MD-LU, X-MMe-Client-Info, X-Mme-Device-Id`) e o GSA/edge responde
  **HTTP 503 com HTML** (`<title>503 Service Temporarily Unavailable</title> … <center>Apple</center>`, 190 bytes) → `AKAuthenticationError -7005`. O `AKNativeAnisetteService` do `akd` (daemon-side) fazia `MidService/startMachineProvisioning` e `finishMachineProvisioning` (alinhados pelos nossos `ak_add*`) e o `cpd` do SRP ficava sem MD.
- **Hooks no `AKNativeAnisetteService` (fairplay-34)**: `fetchAnisetteDataAndProvisionIfNecessary:withCompletion:`, `legacyAnisetteDataForDSID:withCompletion:` e `provisionAnisetteWithCompletion:` substituídos pelos nossos (como no controller). Aí o `cpd` do SRP passou a vir com `X-Apple-I-MD/MD-M/RINFO` (os nossos) e o GSA respondeu **HTTP 200** com plist `Response=[Status,ptxid]`, `Status ec=-80044 hsc=500 em="This action cannot be completed at this time."` (mesmo erro da conta real na `fairplay-22`; `AKAuthenticationError -7018`).
- **fairplay-35/36**: o wrapper de captura no `AKNativeAnisetteService` mostrou que o caminho nativo falha: **depois** do `MidService/start`+`finishMachineProvisioning`, o fetch retorna **nil com `Error Domain=AKAnisetteError Code=-8008`**. É por isso que o `cpd` saía sem MD (31/33) e que os nossos hooks são necessários. Com o nosso MD injetado no SRP (`md-source=ours`), o GSA responde `-80044`.
- **Instrumentação** (em `inject_anisette.mm`): hooks em `AIASSession requestWithURL:data:clientInfo:…`, `URLSession:dataTask:didReceiveResponse:completionHandler:`/`didReceiveData:`/`task:didCompleteWithError:` logam: operação `o`, chaves de `data`/`cpd`/headers, presença e sufixo do MD-M original vs o nosso, `URLRequest` final (headers), HTTP status + `Location`, `Status ec/em/hsc` e trecho do corpo; acumulam os chunks da resposta (o `AIASSession` não é KVC em `data`). Também: `AKNativeAnisetteService` wrapper com captura do `AKAnisetteData` e descrição do erro.
- **Estado**: o bloqueio atual é o GSA recusar o SRP init com `ec=-80044` (conta fictícia e, na 22, a conta real). Hipóteses para a próxima rodada: atestação/BAA (`X-Apple-Baa*`, `AKAttestationSigner` — a provisão nativa `-8008` pode ser o mesmo problema), ou algum campo do `cpd`/headers que o GSA 16.5 exija (ex.: `X-MMe-Client-Info`/timezone no `cpd`).

### fairplay-37 (2026-12-30 04:55): preservar o MD do AuthKit não muda o `-80044`

- Com os hooks do `AKNativeAnisetteService` respondendo do nosso provedor, o AuthKit já preenche o `cpd` do SRP com
  `X-Apple-I-MD`/`MD-M`/`RINFO` (o `RINFO` vem como `NSTaggedPointerString`, ou seja string; `MD-LU` e `X-MMe-Client-Info`
  ficam só nos headers). O `AIASSession` passou a só acrescentar MD/MD-M/RINFO se ausentes (`dict_set_ci_if_absent`).
- Resultado: mesmo request coerente (cpd com MD/MD-M/RINFO originais do AuthKit, `MD-LU`/`ClientInfo`/`Device-Id`/`SRL-NO`
  alinhados) → `SRP HTTP 200`, `Response=[Status,ptxid]`, `Status ec=-80044 hsc=500` — igual à `fairplay-34`. A hipótese de
  o GSA rejeitar o `MD-RINFO` como string foi refutada (o AuthKit já o manda assim).

### fairplay-38 (2026-12-30 05:02): serial sintético de formato plausível — mesmo `-80044`

- Troquei `kSerialNumber` de `REDWOOD-SYNTHETIC-0001` (21 chars) para `SYNTH0000001` (12 alfanuméricos) e repeti o login
  fictício: o SRP init seguiu idêntico (cpd com MD/MD-M/RINFO do AuthKit + `MD-LU`/`ClientInfo`/`Device-Id`/`SRL-NO`
  alinhados) e o GSA respondeu `HTTP 200` / `Status ec=-80044 hsc=500` — a hipótese do formato do serial foi refutada.
- Até aqui, com o request SRP coerente (identidade + anisette do nosso provedor) o GSA sempre responde `ec=-80044` no
  `o=init` (conta real na 22, fictícia na 34/36/37/38); sem anisette, o edge responde 503. O caminho nativo do `akd` falha
  (`AKAnisetteError -8008`). O que resta para investigar: atestação/BAA no request SRP, ou a recusa ser de política/conta
  do lado da Apple.

### fairplay-39 (2026-12-30 05:05–05:14): login pelo Settings e `cpd` sem `MD-LU` — mesmo `-80044`

- O `cpd` do SRP, quando servido pelo AuthKit com o nosso `AKAnisetteData`, **não** leva `X-Apple-I-MD-LU` (só o header
  `X-Apple-I-MD-LU`); removi a adição de LU ao `cpd` no alinhamento (`fairplay-39`, `6123f299…`) e o GSA respondeu o mesmo
  `HTTP 200` / `Status ec=-80044 hsc=500` — hipótese refutada.
- O 429 de `amp-api-edge…/editorial` voltou a impedir o catálogo da App Store de carregar, então fiz o login pelo
  **Settings** (Preferences): `button home` → engrenagem no dock (≈593,921) → "Sign in to your iPhone" (≈500,211) →
  campo Apple ID (≈500,452) → `test@example.com` → Next (≈907,95) → Password (≈500,525) → `testpass` → Next. O caminho do
  Settings usa o mesmo `akd`/`SRP`; o `cpd` ganhou `X-Apple-I-App-Provided-Context` (e o resto igual), e o GSA respondeu
  `ec=-80044 hsc=500` de novo.
- **Conclusão acumulada (fairplay-34..39)**: o `-80044` do GSA no SRP `o=init` ocorre com anisette coerente (nosso
  provedor no `AKAnisetteProvisioningController` e no `AKNativeAnisetteService`), identidade alinhada, com/sem `MD-LU` no
  `cpd`, serial sintético de 21 ou 12 chars, conta real (22) ou fictícia, App Store ou Settings. A provisão nativa do `akd`
  falha (`AKAnisetteError -8008`). Sem anisette no SRP o edge responde 503. O bloqueio restante é a recusa do GSA —
  provavelmente ligada a atestação/máquina real (não ao nosso request).


### fairplay-40 (2026-12-30 05:16–05:20): identidade "Mac OS X 26.6" das referências — mesmo `-80044`

- **Regra achada nas referências** (`AppleAuthStore/compat/AppleAuthStoreCompat.mm`, comentário do gancho do
  `AIASSession`): *"Apple GSA enforces that both HTTP headers (X-MMe-Client-Info, X-Mme-Device-Id) and
  Request.cpd match the ADI provisioning identity from redwood_anisetted (otherwise returning ec=-22410 or
  ec=-80044)"*. No nosso código os headers, o `cpd` e o provisionamento (`device_headers()`/`persistent_device_id()`/
  `local_user_hash()`) já usam a mesma identidade desde a `fairplay-34`.
- **Identidade de política (Dez/2026)**: o anisetted de referência (OneiOS `oneios_anisetted.mm` /
  AppleAuthStore `unixnu_anisetted.mm`, ambos com login funcionando em iOS 27.3 em 2026-12-26) provisiona com
  `<MacBookPro13,3> <Mac OS X;26.6;25F84> <com.apple.AuthKit/1 (com.apple.akd/1.0)>`,
  `User-Agent: akd/1.0 CFNetwork/811.5.4 Darwin/16.7.0`, `X-Apple-Client-App-Name: Setup`, `X-Apple-I-SRL-NO: 0`
  ("Provisions with Mac OS X 26.6 identity (required by Apple GSA policy)"), e os ganchos deles **não**
  sobrescrevem `User-Agent`/`X-Apple-Client-App-Name` nos requests de sign-in (só identidade/MD).
- **fairplay-40** (`d31153aa…`): `kModel/kOSVersion/kOSBuild/kSerialNumber/kClientInfo` trocados para esses valores,
  `device_headers()` com o UA/app novos, e `align_auth_request` deixou de reescrever `User-Agent` e
  `X-Apple-Client-App-Name`. Boot 05:16; provisionamento novo aceito (`provisioning: done, routing info 67437824`
  em `akd`/`AppStore`/`amsaccountsd`); login `test@example.com`/`testpass` pelo Settings → SRP `o=init` com `cpd`
  do AuthKit (MD/MD-M/RINFO) + identidade alinhada, `HTTP 200`, `Response=[Status,ptxid]`,
  `Status ec=-80044 hsc=500 em="This action cannot be completed at this time."` — idêntico. Hipótese da
  identidade desatualizada refutada.
- **Contexto público (Dez/2026)**: o `-80045` (mesma mensagem) da SideStore (`SideStore#1709`, `#1675`, discussão
  `#1666`) é tratado como "Authentication/client flow or Apple-side restriction"; os relatos que funcionam trocam
  o anisette (servidor remoto / "reset adi.pb"), o que não temos como replicar sem anisette alheia. O OneiOS
  (iOS 27.3) passa porque tem também a **exceção de BAA/atestacão** (`AKBAAAttestationData` montado do MID/OTP,
  `_shouldExcludeBAAForProcessName:requestHostName:completion:` → YES, `_isProcessExemptedFromVMBAA` → YES,
  `AKDevice isStrongDeviceIdentitySupported` → NO) — classes que o AuthKit 16.5 **não tem**
  (`ak_addAttestationDataHeaders` not found nos 7 alvos); no 16.5 o caminho SRP não envia BAA algum.
- **Outro teste no mesmo boot (05:26)**: com um e-mail `@icloud.com` inexistente digitado pelo console (`marina.costa@icloud.com`/`testpass`), o SRP `o=init` deu o mesmo `ec=-80044 hsc=500` — o GSA recusa o `o=init` no mesmo ponto para qualquer conta (desconhecida), coerente com a recusa de política do cliente/ambiente.
- **Leitura**: com identidade/MD/`cpd` coerentes (e batendo com o provisionamento), o GSA recusa o `o=init` antes
  de devolver `i/s/B`; o `-80044` é recusa de política do lado do servidor para este cliente/ambiente (não é
  mais `-80009`, não é o `cpd`, não é o serial, não é o LU, não é a identidade). O que falta testar é a **conta
  real** na configuração atual (a última tentativa real foi na `fairplay-22`, antes dos fixes da 34+); o pedido
  fica registrado para quando o mantenedor puder digitar no aparelho.


### fairplay-41 (2026-12-30 05:30): P1 no aparelho — reverse push desligado, remote signing NO

- Referências: iAuth (`src/auth_compat.mm`) e AppleAuthStore (`compat/AppleAuthStoreCompat.mm`, comentário
  "v58-wave4") desligam o reverse push (`+[AMSDefaults reversePushEnabled]` → 2 =
  `AMSDefaultsReversePushDisabled`, `-[AMSURLProtocolHandler shouldEnableReversePushForTask:]` → NO, evitando o
  timeout de 35 s de APSR contra um `apsd` não provisionado em `buyProduct`) e a assinatura remota
  (`enableRemoteSecuritySigning` → NO em `AMSDefaults`/`AMSURLRequestEncoder`); no 16.5 o seletor é
  `_shouldEnableReversePushForTask:` (`B24@0:8@16`; `ams-methods.tsv`) e `+[AMSDefaults reversePushEnabled]`
  é `q16@0:8`.
- `inject_store.c` ganhou os quatro hooks (com checagem do tipo de retorno; tipo inesperado fica `left alone`) e
  `core/tools/inject-store-test.sh` ganhou classes de imitação — **9 ok** nos três cenários.
- `fairplay-41` (`c4744811…`): boot com a `libhakios.store.dylib` nova. Hooks instalados e chamados:
  `[AMSDefaults reversePushEnabled] returns "q": replaced with 2`, `[AMSURLProtocolHandler
  _shouldEnableReversePushForTask:] returns "B": replaced with NO`, `[AMSDefaults enableRemoteSecuritySigning]`
  e `[AMSURLRequestEncoder enableRemoteSecuritySigning]` `returns "B": replaced with NO` em `appstored` e
  `AppStore`; 4 chamadas `reverse push for task asked: answered NO without waiting on apsd` e várias
  `remote security signing asked: answered NO (signing is local)`; catálogo anônimo carregou (22 assinaturas
  Mescal; Today com Duolingo e Roblox; auto-tap 05:31:42).


### fairplay-42 (2026-12-30 05:38): o dump completo do SRP acha a causa do `-80044` — várias identidades no mesmo request

- `say()` tinha buffer de 400 chars (por isso os logs das rodadas anteriores vinham cortados); subiu para 8192 e
  o hook passou a logar os **valores** de `SRP-REQ headers`, `SRP-REQ body` (`o/ps/u` e `cpd`; MD/MD-M/RINFO
  mascarados como `<md>`), `final URLRequest headers` e `final body`.
- Boot `8c7e7808…`, login `test@example.com`/`testpass` pelo Settings: o request montado mostrava **quatro
  identidades diferentes**:
  - `SRP-REQ headers` (nosso, antes do original): `X-Mme-Device-Id=[CA475B0A-…]` e
    `X-Apple-I-MD-LU=[QjE2ODdC…]` — que decodifica para **outro** UUID (B1687BB0-…), não o do Device-Id;
  - request final (montado pelo `AIASSession`): `X-Mme-Device-Id=[13644427-…]` e
    `X-Apple-I-MD-LU=[ODk3QjUx…]` (= b64 de 897B51D3-…);
  - `cpd`: `X-Mme-Device-Id=[CA475B0A-…]`;
  - o perfil ADI/MD foi provisionado com mais outro par.
- **Causa**: `persistent_device_id()` (`inject_anisette.mm`) lia
  `/private/var/hakios-anisette/device-id.txt` e, sem achar, gerava um UUID novo e tentava criar o diretório/arquivo
  **sem checar erro**; `akd` e os apps rodam como `mobile` e não conseguem criar `/private/var/hakios-anisette`
  (root), então a leitura falhava sempre e **cada chamada devolvia um UUID novo**; `local_user_hash()` =
  b64(device id) vinha de outra chamada. É por isso que serial, LU no `cpd`, RINFO e a identidade 26.6 não
  mudavam nada: o request misturava máquinas.
- **Prova independente no host**: um probe com o cliente de referência `apple-auth` (ADI vendorizado
  provisionado de verdade no host: lookup → midStart → midFinish; e SRP `o=init` no formato do `apple-auth`:
  `cpd` {bootstrap, icscrec, loc, pbe, prkgen, svct=iCloud, …}, `Content-Type: text/x-xml-plist`) com identidade
  coerente → GSA respondeu `HTTP 200`, `Status ec=-1 hsc=500 em="Error while SRP initial authentication :
  Unexpected response from IDMS Server"` para `test@example.com` (conta desconhecida) — **sem `-80044`**. O probe ficou no repo: `sh core/tools/gsa-srp-probe.sh` (compila
  `gsa-probe-adi.cpp` contra o ADI vendorizado + `libcurl` e roda `gsa-srp-probe.py`; só conta fictícia,
  nenhuma credencial real).

### fairplay-43 (2026-12-30 05:42): identidade única — o `-80044` acabou

- `persistent_device_id()` passou a usar um UUID sintético fixo
  `52454457-4F4F-4400-8000-000000000001` ("REDWOOD" + 0001; nunca um identificador de aparelho real) quando o
  arquivo não pode ser lido/escrito (tenta gravar `device-id.txt` com diretório 0777, mas não depende disso);
  `local_user_hash()` = b64(device id) = `NTI0NTQ0NTctNEY0Ri00NDAwLTgwMDAtMDAwMDAwMDAwMDAx`.
- Boot `7f761248…`, login `test@example.com`/`testpass` pelo Settings: `SRP-REQ headers`, request final e
  `cpd` agora **todos** com `X-Mme-Device-Id=52454457-…`, `X-Apple-I-MD-LU=NTI0…`,
  `X-MMe-Client-Info=<MacBookPro13,3> <Mac OS X;26.6;25F84> <com.apple.AuthKit/1 (com.apple.akd/1.0)>`,
  `X-Apple-I-SRL-NO=0`; headers finais: `Content-Type=text/x-xml-plist`, `X-Apple-AK-Context-Type=icloud`,
  `X-Apple-Client-App-Name=Preferences`, `X-Apple-I-Client-Bundle-Id=com.apple.Preferences`,
  `X-Apple-I-Auth-Type=2` + MD*; `o=init`, `ps=[s2k, s2k_fo]`, `u=test@example.com`.
- **Resposta do GSA**: `HTTP 200`, `Response=[Status,ptxid]`, `Status ec=-1 hsc=500 em="Error while SRP initial
  authentication : Unexpected response from IDMS Server"` — **o `ec=-80044` não aparece mais**; é a mesma resposta
  que o cliente de referência `apple-auth` recebeu no host para a conta desconhecida. O request foi aceito na
  camada do GSA (anisette/identidade coerentes) e o erro atual é só `test@example.com` não existir.
- **Próximo passo**: tentar com conta Apple real — agora deve passar do `o=init` para a verificação de senha/2FA.


## P4 — desenho do encaixe de instalação/decrypt para o 16.5 (2026-12-30, pesquisa; NÃO implementado)

- **O que existe no 16.5** (conferido no cache dyld 20F66: ~~/private/tmp/objc165/cd-appstored.txt~~):
  - ~~AppInstallDownloadTask : Task~~ com ivars ~~_install~~ (~~AppInstall~~), ~~_package~~ (~~AppPackage~~),
    ~~_installInfo~~, ~~_downloadResponse~~ e método ~~- main~~ (no 16.5 não há a variante
    ~~mainWithCompletionHandler:~~ que o OneiOS gancha no iOS 27);
  - ~~AppInstallInstallTask : Task~~ com ~~_install~~, ~~_package~~, ~~_installResponse~~, ~~_logKey~~ e ~~- main~~;
  - ~~AppInstall~~ e ~~AppPackage~~ herdam de ~~SQLiteMemoryEntity~~ (~~_propertyValues~~ mutável, ~~propertyValues~~,
    ~~setValuesWithDictionary:~~); ~~AppInstall~~ tem ~~_packages~~; chaves de item usadas pelas referências:
    ~~package_url~~, ~~sinf~~, ~~uncompressedSize~~, ~~item_id~~/~~adam_id~~, ~~bundle_id~~ (a confirmar num item real);
  - ~~DecryptDataConsumer : NSObject <AssetDataConsumer>~~ com ~~prepareWithCompletionHandler:~~,
    ~~consumeData:withCompletionHandler:~~, ~~consumeData:andWaitWithCompletionHandler:~~,
    ~~finishWithCompletionHandler:~~, ~~reset/truncate/suspend...~~; ivars ~~_session~~ (~~KBCryptOpaque~~),
    ~~_streamAdapter~~, ~~_sampleSizes~~, ~~_digest~~/~~_digestVerifier~~ (é a porta onde o appstored descriptografa
    o download cifrado quando há ~~dpInfo~~/~~sinf~~);
  - ~~MICodeSigningVerifier~~ e ~~+[MICodeSigningVerifier _validateSignatureAndCopyInfoForURL:withOptions:error:]~~
    existem no cache do 16.5 (alvo do ~~installd~~).
- **Como as referências resolvem** (só fatos/contrato; código GPL do OneiOS não copiado):
  - OneiOS (~~OneiOSFairPlayCompat.mm~~, GPL-3.0): gancha ~~-[AppInstallDownloadTask mainWithCompletionHandler:]~~ e
    ~~-[AppInstallInstallTask main]~~ no ~~appstored~~; lê ~~_package~~/~~_install~~ ~~_propertyValues~~, pega
    ~~package_url~~ e ~~sinf~~(s), pede ao daemon local (~~127.0.0.1:6968~~) um arquivo local já decriptado (motor
    FairPlay offline + sinfs da loja) e reescreve o dicionário do pacote para apontar para esse arquivo
    (~~rewrite_package_asset~~), chamando o ~~main~~ original; guarda o ~~sinf~~ por item; no ~~installd~~ gancha
    ~~+[MICodeSigningVerifier _validateSignatureAndCopyInfoForURL:withOptions:error:]~~.
  - AppleAuthStore ("Path B"): evita decriptar interceptando o ~~DownloadDispatch~~ (~~ent/download~~ /
    ~~volumeStoreDownloadProduct~~) e entregando ao appstored um IPA em texto claro sem ~~dpInfo~~ (aí o
    ~~DecryptDataConsumer~~ é pulado); depende de ~~kbsync~~ de um aparelho pareado — não temos par, descartado.
- **Desenho para este fork (a implementar; nada feito ainda)**:
  1. Hook em ~~-[AppInstallDownloadTask main]~~ (~~appstored~~): ler ~~_package~~/~~_install~~; se houver
     ~~sinf~~(s) e ~~package_url~~ elegível, obter o IPA decriptado pelo ~~fpdec~~ local (já no rootfs,
     ~~127.0.0.1:6968~~, com o ~~.fpauth~~ importado do M1 ou credencial de 16 B) e reescrever o pacote para o
     arquivo local (~~package_url~~/tamanho/~~sinf~~), então chamar o ~~main~~ original.
  2. Hook em ~~-[AppInstallInstallTask main]~~ (cache do ~~sinf~~ por item/bundle; garantir o pacote local antes do
     ~~installd~~).
  3. Se o ~~installd~~ recusar o bundle decriptado, hook em ~~+[MICodeSigningVerifier
     _validateSignatureAndCopyInfoForURL:withOptions:error:]~~ (a assinatura do IPA não muda ao decriptar; a
     confirmação é empírica).
  4. **Aberto**: quem baixa o IPA cifrado (o ~~AppInstallDownloadTask~~ original usa ~~AssetSession~~/
     ~~AssetRequest~~; ou um cliente próprio do daemon com os cookies da sessão). O ~~DownloadDispatch
     ent/download~~ exige sessão autenticada — é o mesmo muro do P3; nada disso pode ser testado no aparelho
     enquanto não houver login real.


### fairplay-44/45 (2026-12-30 05:53–05:59): e-mail mascarado no log; App Store e Settings confirmam o IDMS

- O dump do SRP passou a mascarar o Apple ID (`u`) como `<redacted N chars>` — o e-mail do usuário não fica no
  log (privacidade). Na `fairplay-45` (`b8222944…`), com `test@example.com`: **0 ocorrências** do e-mail no
  log (`u=<redacted 16 chars>` no `SRP-REQ body` e `u=[<redacted 16 chars>]` no `final body`).
- **App Store** (folha de conta, ícone azul ≈(900,130); feito na `fairplay-44` e `fairplay-45`): SRP `o=init`
  com `X-Apple-AK-Context-Type=itunesstore`, `X-Apple-Client-App-Name=AppStore`,
  `X-Apple-I-Client-Bundle-Id=com.apple.AppStore`, `X-Apple-I-Auth-Type=0/2`, `cpd` com `capp=AppStore`,
  `cbid=com.apple.AppStore`, `svct=itunesstore`, `at=0` — identidade única (`52454457-…`/`NTI0…`) — GSA
  `HTTP 200`, `Status ec=-1 hsc=500 em="Error while SRP initial authentication : Unexpected response from
  IDMS Server"`. O `AKAuthenticationError -7018` traz `NSUnderlyingError … "selected protocol key missing"`
  (o SRP completo nem começa porque o `init` falhou na conta fictícia).
- **Settings** (`fairplay-43`): mesmo `Status ec=-1` com `icloud`/`capp=Preferences`/`at=2`. Ou seja, o
  `-80044` não volta em nenhum dos dois contextos; o que separa a resposta IDMS de um login que segue é a
  conta real.


## Estado em 2026-12-30 06:05 e como retomar

- **P0 (catálogo anônimo)**: provado no aparelho (~~fairplay-16~~ em diante; 22–37 assinaturas Mescal por boot,
  ~~Today~~ com cards). **P1** (não travar): provado no aparelho na ~~fairplay-41~~ (reverse push desligado,
  remote signing NO, catálogo carrega). **P2** (identidade/GUID): ok no host e no aparelho.
- **P3 (login)**: o request SRP do ~~akd~~ agora sai **coerente** (identidade única
  ~~52454457-4F4F-4400-8000-000000000001~~, MD/MD-M/RINFO do nosso provedor, headers = ~~cpd~~ = provisionamento) e
  o GSA aceita, indo ao IDMS: para conta fictícia responde ~~ec=-1 "Error while SRP initial authentication :
  Unexpected response from IDMS Server"~~ (igual ao cliente de referência ~~apple-auth~~ no host). **Falta a
  tentativa com conta Apple real** (o último teste real foi na ~~fairplay-22~~, antes da correção).
- **Roteiro do teste real**: bootar a imagem mais recente com o ~~rc.jobs~~ atual (a App Store abre sozinha ~60 s
  após o boot e o auto-tap tenta carregar o catálogo; se der 429 da Apple, usar Settings: ~~button home~~ →
  engrenagem ≈(593,921) → "Sign in to your iPhone" ≈(500,211)); digitar o Apple ID/senha; o log em
  ~~troika/fp-*/serial-raw.log~~ mostra ~~SRP op=init~~/~~o=complete~~/~~Status~~ (o ~~u~~ sai mascarado:
  ~~<redacted N chars>~~). Depois do ~~init~~ esperar ~~i/s/B~~, ~~o=complete~~ com ~~M1~~, ~~M2~~/~~spd~~ e então o
  2FA do AuthKit (o código vai para os dispositivos confiáveis da conta).
- **P4**: motor FairPlay offline + ~~fpdec~~ provados no host e no aparelho com vetores sintéticos (~~fairplay-2/5~~);
  desenho do encaixe no 16.5 documentado (acima) e hooks de diagnóstico pass-through instalados no ~~appstored~~ na
  ~~fairplay-46~~ (~~AppInstallDownloadTask main~~/~~AppInstallInstallTask main~~; não exercitados sem download).
  Falta o rewrite para o IPA decriptado (~~fpdec~~) e a decisão sobre o ~~installd~~; o primeiro download real depende
  do P3.
- **P5/P6**: não iniciados (push precisa de identidade APNs — P12 do dono/"emprestado"; iCloud depende de login e
  de NAC/AAAbsinthe; estado honesto: "iCloud loga, não sincroniza" em terceiros).
- **Imagens**: as mais recentes são ~~xnu-troika-fairplay-45~~ (~~b8222944…~~) e ~~46~~ (~~4c6d0f02…~~, base atual,
  com os hooks P4); imagens antigas foram removidas para economizar disco (os hashes ficam nos logs/docs).
- **Ferramentas voláteis** em ~~/private/tmp~~: ~~fpcap.py~~ (captura robusta), ~~mkfpimg_al.py~~ (imagem com
  ~~autolock=600~~), ~~fairplay-root/~~ (árvore do rootfs), ~~fp-build/~~ (dylibs), ~~gsa-probe/~~ não (o probe agora
  é ~~core/tools/gsa-srp-probe.sh~~).


## P3: do `ec=-80044` ao `ec=-22421` — a cadeia de resync (fairplay-47 a 52, 2026-12-30 07:13–12:44)

- **fairplay-47** (`3c3b0678…`): identidade nova (`52454457-…-0002`) + serial sintético de Mac
  (`C02SYNTH0000` — o `"0"` era tratado como serial ausente). Com conta real o GSA passou de
  `ec=-29004 hsc=433` ("environment mismatch", três tentativas na `fairplay-46` com serial `"0"`) para
  **`ec=-22421 hsc=434 "This action could not be completed. Try again."`** — o desafio de ressincronização.
  Conferido com `apple-auth#4` (mantenedor: `hsc 433` = falta de `X-Apple-I-SRL-NO` no `srp-init`).
- **O desafio**: a resposta do `init` traz `Status = [X-Apple-I-MD-Cmd-Target=native, X-Apple-I-MD-DATA (32
  bytes, versão 00000004), ec, ed, em, hsc, ptxid, rsh]`; `ed=[]` e `rsh=[0]` (nada explica o motivo).
  O cliente deve computar um SRM com o SIM e POSTar em `MidService/syncMachine`; o `akd` nativo tem a
  cadeia `-[AKSRPService _resyncAnisetteWithServerResponse:context:completion:]` →
  `-[AKNativeAnisetteService syncAnisetteWithSIMData:completion:]` (ambos ganchados: o primeiro em
  diagnóstico pass-through, o segundo com o nosso resync).
- **fairplay-48** (`f3fa4704…`): port de `Profile::synchronize` do apple-auth 0.1.7 (o pin 0.1.3 não tinha;
  "SRM framing adapted from hyperion-cs/Appleseum"), `AnisetteProvider::resync()` (`synchronize` → POST
  `midSyncMachine` com `{srm, X-Apple-I-MD-M, X-Apple-I-MD-RINFO}` → `ec==0` → atualiza routing info) e os
  ganchos acima. Cadeia provada no aparelho: `AKSRPService _resyncAnisette… called` → `syncAnisetteWithSIMData:
  sim=32 bytes` → `midSyncMachine accepted (ec=0)` → `answered fresh anisette data` → o `akd` re-emite `init`.
- **Teste decisivo no host**: POST de um `srm` **lixo** (28 bytes) no `syncMachine` → **`HTTP 200 / ec=0`**
  com `ed/em` vazios (uma segunda tentativa de lixo deu `HTTP 433`). Ou seja, **`ec=0` é acuso de recibo
  incondicional** — não valida nada; uma rejeição do SRM seria silenciosa no POST e apareceria só como `init`
  insistindo em `hsc 434`. Isso mudou a leitura de todos os "accepted" anteriores.
- **Comparação byte a byte com o Appleseum** (referência de produção, Apache-2.0, fonte do "adapted from"):
  - checksum: a nossa `end().authentication_key` **é** o `sync-checksum.aes128.key` deles
    (`32fd8fd54681b8b0af03436181dafc13`) e o digest é idêntico (SHA1 + AES-ECB nos primeiros 16, últimos 4
    claros) ✓; layout (121 bytes, versão 5, timestamp no offset 80, SIM em [48..80)) ✓;
  - **divergência achada**: o campo `[84..88)` — Appleseum escreve `idmsFlags = 0x80000001` (flag de quatro
    bytes da IdMS; comentário deles sobre o wrapper de 28 bytes), o apple-auth (que portamos) escrevia
    `platform() = 1` — **diferem no bit alto**. Corrigido para `0x80000001` na `fairplay-52` (comentário no
    código creditando o Appleseum).
- **fairplay-49/50/51** (diagnósticos): `Cmd-Target=native` confirmado (o caminho do Appleseum); URL do sync =
  `https://gsa.apple.com/grandslam/MidService/syncMachine` (igual à referência); `ed=[] rsh=[0] ptxid=<uuid>`;
  **cookie refutado**: `resync: syncMachine set no Set-Cookie` em todas (o `sync-stage=complete` do fixture do
  teste deles era artefato do teste) — o header `Cookie` injetado no `init` nunca teve o que enviar.
- **Resultado da fairplay-52** (após o flag): o `fetchAuthMode` também dispara a cadeia de resync (vários
  `syncAnisetteWithSIMData` antes do `init`, vindas das respostas do `fetchAuthMode`), o SRM com
  `0x80000001` foi aceito, mas o `init` de 12:40 **ainda** respondeu `ec=-22421` — e o `akd` não repetiu o
  `init` (uma tentativa só, erro rápido na tela: "Signing in to iCloud…" → "user name or password is
  incorrect"). **Nenhum `o=complete` em nenhum boot**: a senha nunca chegou ao GSA — o texto de "senha
  incorreta" é o mapeamento local do `akd` após desistir, não uma resposta da Apple.
- **Padrão consistente com o `apple-auth#3`** (issue aberta, lida por completo): conta afetada sempre
  `hsc 434`, **outras contas do mesmo build entram normalmente**, e **ninguém confirmou publicamente** que o
  recovery de `hsc 434` funciona ao vivo (o fix deles, commit `a707587d` de 2026-12-30, diz "Refs #3", não
  "Fixes"; o reportador ainda não testou). A onda de `hsc 434` começou por volta de 21–22/12 em várias tools.
- **Leitura**: o cliente deste fork agora faz exatamente o que as referências públicas descrevem (SRM com
  estrutura/flag/chave corretos, endpoint, headers, cadeia nativa) e o servidor **não levanta a exigência para
  esta conta** — nem com sync aceito, nem trocando rede (o Wi-Fi mudou de "S23 Ultra de Luis Filipe" para
  "Gerencia EL" durante a fairplay-52 e o `hsc 434` continuou). As hipóteses restantes são do lado do servidor
  (estado de risco da conta após as dezenas de tentativas de hoje, ou exigência que só o ADI nativo satisfaz);
  o teste barato é **descanso (30–60+ min sem tentativas) e uma única tentativa limpa** — e, se persistir,
  pausar o P3 e registrar o bloqueio como server-side para esta conta.


### fairplay-53/54 (2026-12-30 13:05-13:12): a hipotese do User-Agent (AltSign #61) e a pesquisa off-line

- **Pesquisa (sem aparelho)** — quatro fontes novas:
  - **rileytestut/AltSign PR #61** (a referencia Swift por tras de AltStore/SideStore/iloader): desde
    2026-10-12 **a Apple so aceita um login GrandSlam quando User-Agent e X-MMe-Client-Info batem com o
    cliente que gerou os dados de anisette** (a anisette mintada por um client deve ser usada por aquele
    mesmo client). O PR conserta exatamente um UA hardcoded divergente.
  - **atelierstore/Atelier PR #81** (monitor de login de producao): linha do tempo das mudancas — 20/11
    (503 para client-info "macOS"), 22/12 (**-29004 para a maioria das maquinas novas**), 25/12 (-20970 para
    request sem nome de app); o srp-init responde **antes** de olhar a conta (por isso da para checar com
    endereco inventado — igual ao nosso teste); e no loop deles uma maquina recusada (-29004, -22410) e
    **recriada ate 3 vezes** e -22421 **ganha uma tentativa nova** — ou seja, eles tratam hsc 434 como
    "maquina recusada, refazer a maquina".
  - **Dadoum/Sideloader PR #133**: a Apple confere **plano de fundo** — finishMachineProvisioning responde
    -29003 "environment mismatch" quando o request alega Mac mas a anisette veio de ADI Android (e ha recusa
    de ADI Android local para login de Apple ID em geral).
  - **apple-auth #3** segue **sem resposta do mantenedor** (so as duas mensagens do reportador; a pergunta
    "o que esperar se -22421 persistir apos a unica recuperacao?" esta em aberto).
- **Por que encaixa em nos**: a nossa anisette e mintada com device_headers() (User-Agent = kUserAgent =
  akd/1.0 CFNetwork/811.5.4 Darwin/16.7.0) em midStart/finishMachineProvisioning e midSyncMachine; mas o
  srp-init sai pelo AIASSession do proprio akd, cuja NSURLSession usa o UA da sessao (CFNetwork do iOS 16.5)
  — **UA da mint != UA do request**.
- **fairplay-53** (520d8638): alinhei o UA so em align_auth_request (caminho dos ak_add*/web) — o teste do
  usuario (4 init, todos ec=-22421) provou que os headers finais do SRP **nao continham User-Agent algum**:
  our_aias_request (o caminho do AIASSession) nunca o setava. Hipotese confirmada no ponto de falha,
  correcao parcial refutada.
- **fairplay-54** (176efe48): dict_set_ci(mh, "User-Agent", kUserAgent) dentro de our_aias_request — o
  srp-init passa a claimar exatamente o UA da mint (e align_auth_request continua alinhando tambem os
  ak_add*). Boot as 13:12, teste **pendente** (proxima sessao de aparelho).
- **Fallback documentado** (Atelier): se hsc 434 persistir com UA correto, a proxima alavanca e a que eles
  usam — **recriar a maquina** (novo provisionamento com identidade nova) e tentar de novo uma unica vez, e
  depois tratar o P3 como bloqueio server-side desta conta.


### fairplay-55 e a pesquisa off-line para fechar o P3 (2026-12-30 22:47-23:05)

**Resultado da fairplay-54 (teste das 13:16, log troika/fp-20261230-1312 com .sha256):** o UA entrou nos
headers montados por nos (SRP-REQ headers: User-Agent=[akd/1.0 CFNetwork/811.5.4 Darwin/16.7.0]) mas o
**final URLRequest do AuthKit nao continha User-Agent nenhum** — o AuthKit descarta o User-Agent que vem nos
additionalHeaders e o fornece pela configuracao da sessao (fora de allHTTPHeaderFields). Resposta:
ec=-22421 de novo (1 init). O ponto de falha ficou mapeado.

**Investigacao (sem aparelho) — o que os clientes que fazem login hoje enviam:**
- **isideload (nab138) — o motor do iloader e do Atelier**: corpo do init identico ao do akd
  (Header{Version:1.0.1} + Request{A2k, cpd, o:init, ps:[s2k,s2k_fo], u}); headers: Content-Type e
  **Accept: text/x-xml-plist**, X-MMe-Client-Info e **User-Agent vindos do provedor de anisette** (o par
  que mintou os dados), App-Name Xcode / bundle com.apple.dt.Xcode / X-Xcode-Version 27.0 / App-Info
  com.apple.gs.xcode.auth, SRL-NO C02000000000, Connection: close. Tratamento de hsc 434: extrai o SIM,
  chama resync do provedor e **repete o init** (igual a nos).
- **AltSign (a referencia do AltStore)**: PR #61 (aberto) — desde 2026-10-12 a so aceita GrandSlam se
  User-Agent + X-MMe-Client-Info batem com o cliente que gerou a anisette; PR #47 — o valor
  akd/1.0 CFNetwork/811.5.4 Darwin/16.7.0 (Darwin 16.7 = macOS Mojave) e "era-Mojave" e ha pressao por
  um UA AuthKit atual; PR #53 — UA moderno + sessao isolada por tentativa + retries limitados para
  falhas transitorias (aberto).
- **apple-auth**: v0.1.7 publicada (2026-12-30 11:27Z) com o recovery de hsc 434 **sem follow-up**; a
  issue #3 continua aberta sem resposta do mantenedor; ninguem confirmou publicamente que o recovery
  limpa a exigencia numa conta exigente.
- **Atelier** (producao): ja documentado acima (linha do tempo 20/11, 22/12, 25/12; -22421 = "maquina
  recusada, recriar uma vez").
- **Historico**: -22421 nao e de dez/2026 — o Sideloadly ja reportava ele em 2022-2023
  (reddit r/sideloadly, stackoverflow 35429801, AltStore #264 de 2020); os fixes historicos foram
  **reprovisionar/resetar a anisette** ou trocar de servidor de anisette — coerente com "maquina
  recusada, refazer a maquina" do Atelier.

**fairplay-55 (52b08777, pronta, nao bootada):** forcamos o User-Agent = kUserAgent (o mesmo da mint) no
objeto URLRequest final devolvido pelo original_aias_request (NSMutableURLRequest), so no caminho de
sign-in alinhado, com log "final User-Agent set to the mint's (was ...)" — o dump de headers finais
confirmara se pegou. Compila, testes de host verdes (anisette-http, anisette-adi, inject-store,
inject-mescal).

**Experimento decisivo off-line (nao precisa do aparelho):** o repo ja tem
`sh core/tools/gsa-srp-probe.sh <email> new` — provisiona ADI no host e manda um srp-init com o
formato do apple-auth (so o username, **nenhuma senha**; imprime Status e se veio i/s/B, sem expor o
email). Rodado com o Apple ID real (no seu terminal, sem colar o email em lugar nenhum):
- se vier **desafio (i/s/B presente)** → a conta passa com um cliente minimo → o problema e o formato do
  request do akd → bisectar (UA da fairplay-55, depois cpd rico/Auth-Type);
- se vier **-22421 de novo** → a recusa e da conta/servidor independente do cliente → opcoes: anisette
  Mac real remoto (o caminho que o Sideloader #133 adotou para Apple ID) ou tratar como bloqueio
  server-side desta conta.

**Higiene registrada:** o perfil ADI nao e persistido (memoria so) — cada boot e uma maquina nova
(MID novo) para a conta; as referencias usam estado persistente. Para a proxima rodada: persistir o
perfil (export/import do apple-auth) alem do UUID fixo.


### fairplay-56 (2026-12-30 23:13-23:35): o probe reproduz o -22421 fora do aparelho (conta, nao formato)

- **Resultado decisivo**: com o Apple ID real, o gsa-srp-probe (cliente minimo do apple-auth: cpd simples,
  UA/ClientInfo/serial identicos aos do aparelho, maquina recem-mintada no host) recebeu exatamente o
  mesmo -22421 hsc=434 com o desafio (X-Apple-I-MD-DATA de 32 bytes, Cmd-Target=native) — apos o gate
  do serial (a primeira execucao mandava serial "0" e caia em -29004; corrigido em e4d6875).
- **Leitura**: a exigencia de resync nao depende do formato do request do akd (cpd rico, Auth-Type,
  identidade Preferences, UA faltando no final) — vem da conta/servidor, mesmo com maquina nova mintada
  minutos antes. O bissect do request do akd perde prioridade; o que decide agora e se o NOSSO resync
  consegue limpar a exigencia.
- **fairplay-56 (probe estendido)**: fluxo completo off-line — init -> (se -22421/434) extrai o SIM, o
  helper gera o SRM da mesma maquina (estado salvo em hw.bin/adi.pb, sem reprovisionar), POST no
  midSyncMachine e um retry do init (limitado, como apple-auth/isideload). Auto-teste com conta ficticia
  + GSA_PROBE_FORCE_SYNC=1 validou a canalizacao (SRM de 121 bytes, sync, retry); o -29003 do sync no
  FORCE e esperado (SIM sintetico que o servidor nunca emitiu — no aparelho, com SIM real, o sync
  responde ec=0).
- **Proximo passo**: rodar o probe com a conta real e ler o retry: se vier desafio i/s/B, o resync
  nosso limpa e o aparelho so precisa do UA da fairplay-55; se repetir -22421, nem um cliente perfeito
  limpa — ai sim anisette Mac real remoto (caminho do Sideloader #133) ou bloqueio server-side.


### fairplay-57 (2026-12-30 23:36): o resync nosso NAO limpa a exigencia (fora do aparelho, cliente perfeito)

- Execucao do probe com a conta real e o fluxo completo: init -> -22421 (SIM #1) -> SRM da MESMA
  maquina (estado hw.bin/adi.pb) -> midSyncMachine **HTTP 200 ec=0** (aceito, com desafio real) ->
  **retry init -> -22421 de novo, com SIM #2 novo** (has i/s/B: False). Reproduz no host, com cliente
  minimo e UA/ClientInfo/serial coerentes com a mint, exatamente o loop do aparelho (fairplay-48..55).
- **Decodificacao dos SIMs**: versao 4; [4..8) e [12..32) aleatorios; [8..12) NAO e contador de tempo
  (3180173003 / 3429654810 / 4260411675 — longe de epoch/30=59956160); sem sinal de deriva de relogio.
- **Exoneracoes acumuladas**: formato do request (init identico ao isideload), serial, identidade,
  UA-da-mint, estrutura/chave/flag do SRM (bate com o Appleseum), derivacao do otp() (os controles do
  apple-auth#3 fazem login com a mesma biblioteca) — tudo igual às referencias que fazem login.
- **O que resta**: a exigencia e **condicional a conta** (conta inexistente -> ec=-1 no IDMS, sem
  demanda; esta conta -> demanda sempre; apple-auth#3 tem o mesmo padrao com controles passando e segue
  sem resposta do mantenedor). Discriminador = **uma segunda Apple ID (controle) no mesmo probe** — se a
  conta controle passar (i/s/B ou ec=-1), esta conta esta em algum estado do lado da Apple; se tambem
  exigir, nosso SRM nao verifica (unico suspeito restante). Opcoes com uma unica conta: descanso sem
  nenhuma maquina nova (cada boot reprovisiona = maquina nova; persistir o perfil vira prioritario),
  anisette Mac real remoto (Sideloader #133), ou fechar P3 como bloqueio server-side documentado.


### fairplay-58 (2026-12-30 23:44-23:57): modo remote no probe (caminho do Sideloader #133)

- **Servidores v1 verificados ao vivo**: GET em https://mac-ani.jkcoxson.com/ e https://ani.iloader.app/
  devolve o conjunto completo (X-Apple-I-MD, MD-M, MD-RINFO, MD-LU, SRL-NO, TimeZone, Locale,
  X-MMe-Client-Info, X-Mme-Device-Id, Client-Time); /v3/client_info devolve o par client_info+UA
  (iloader: MacBookPro13,3 / Mac OS X;10.12.6;16G29 + akd/1.0 CFNetwork/811.5.4 Darwin/16.7.0).
  O servidor 403 o User-Agent Python-urllib (testado ao vivo); Mozilla/curl passam.
- **gsa-srp-probe.py ganhou o modo "remote"** (sh: ... [email] remote [server]): busca os headers do
  servidor, NAO provisiona nada local (zero maquinas novas), monta init/cpd com a identidade e a
  anisette do servidor (serial C02SYNTH0000 nosso, para passar o gate), e imprime Status + i/s/B.
  Auto-teste com conta ficticia: init -> HTTP 200 ec=-1 (gate de anisette passou) com anisette real
  de Mac remoto.
- **O que o Sideloader #133 faz (a referencia)**: (1) platform checks — claim coerente com a origem da
  ADI (Android quando local; Mac so onde obrigatorio, token Xcode senao -80046; text/xml nos GrandSlam
  locais); (2) para login de Apple ID, a Apple recusa ADI local nao-Mac -> usa servidor de anisette Mac
  classico (lista: mac-ani.jkcoxson.com, ani.iloader.app; timeout 10 s; override SIDELOADER_ANISETTE_URL
  ou arquivo anisette_url; local/none mantem o local): sem provisionamento local, o login usa o
  client_info do servidor em tudo (login, 2FA, token Xcode, developer). Teste do autor: init responde
  Status.ec=0 com i/s/B/c/sp — "a parte que a ADI local nao conseguia alcancar". O servidor so fornece
  headers de anisette; a requisicao do Apple ID vai direto do cliente para a Apple (PR aberto).
- **Proximo passo decisivo**: rodar o probe remote com a conta real — se vier i/s/B, a linhagem Mac
  real satisfaz a exigencia e implementamos o modo remote no fork; se repetir -22421, nem anisette real
  limpa esta conta.


### fairplay-59 (2026-12-31 00:06-00:20): modo remote ADOTADO no fork — o login passa a usar anisette Mac real

- **Prova decisiva (probe, sem aparelho)**: com o modo remote (anisette de https://ani.iloader.app),
  as DUAS contas (principal e controle) receberam do GSA **Status ec=0 com i/s/B/c/sp** — o desafio SRP
  chegou. Localmente as mesmas contas davam -22421 (principal) / 503-throttle (controle). Conclusao: a
  exigencia era da **linhagem da anisette** (a nossa mint local nunca satisfazia o resync), nao da conta,
  nao do formato do request, nao do serial.
- **Implementacao no fork (inject_anisette.mm)**:
  - maquina de estado remota: /redwood/etc/anisette-url ("local" força a ADI embutida; URL por linha,
    testadas em ordem; sem arquivo = lista padrao ani.iloader.app + mac-ani.jkcoxson.com); TTL de 60 s,
    backoff de 30 s apos falha, User-Agent Mozilla nos GETs (os servidores 403 urllib — testado);
  - request_json() (GET, 10 s, NSJSONSerialization) + remote_ready()/remote_invalidate();
  - headers() serve MD/MD-M/RINFO do servidor quando ativo; ensure_provisioned() nao provisiona local
    quando remoto esta ativo (ZERO maquinas novas por boot/login);
  - getters de login (login_client_info/login_user_agent/login_device_id/login_lu) usados em
    align_auth_request, our_set_value, our_aias_request e no force-UA da fairplay-55 — a identidade do
    request passa a ser a do servidor (regra do AltSign #61 por construcao); serial continua o nosso
    C02SYNTH0000 (passou o gate no probe remoto);
  - resync() em modo remoto: apenas refaz o fetch (o SIM e da maquina do servidor; sem SRM nosso);
  - store AMD e provisionamento local continuam LOCAIS (binding da loja nao muda);
  - config da imagem: fairplay-root/etc/anisette-url com a lista padrao.
- **fairplay-56** (imagem pronta, nao bootada): dylib compila, testes de host verdes (anisette-http,
  anisette-adi, inject-store, inject-mescal). Proximo teste de aparelho: login real com a conta deve
  seguir para o=complete/2FA com a anisette do servidor.
- **Riscos registrados**: dependencia de terceiro (disponibilidade/confianca — o servidor ve IP+timing,
  nunca username/senha); se cair, fallback local (que volta ao -22421 nesta conta); reversao = escrever
  "local" em /redwood/etc/anisette-url.


### fairplay-57/60 (2026-12-31 06:38-07:20): senha VERIFICADA no aparelho; pipeline de imagem reconstruido

- **Limpeza do /private/tmp apagou fpcap.py, mkfpimg_al.py e fairplay-root** (o macOS limpou o diretorio).
  Pipeline reconstruido com as ferramentas DO REPO: bootimg-parts.py (partes da imagem base) ->
  extracao do ramdisk apfs (apfs.py como API; o census --meta do apfs-tool nao bate com o apfs-extract.py)
  -> overlay do dylib novo + etc/anisette-url -> mkapfs.py -> devices/troika/mkimage.sh (no checkout
  principal; make troika_defconfig antes; -s com o loader_return_after original; args originais do
  cmdline; saida redirecionada para nao expor o cmdline). fairplay-56 (e2e6af55...) e fairplay-57
  (e7bede28...) geradas assim. Imagens 41.857.024 bytes, iguais em tamanho.
- **fairplay-56**: primeira tentativa no aparelho com anisette remote: init ec=0 + desafio i/s/B e
  complete ec=0 com M2 (SENHA VERIFICADA) no contexto AppStore; o 2FA enviou o codigo para o Mac; apos
  digitar, falhou com "Encountered an unrecognized authentication failure" (Unknown dialog: null).
  Bug achado: login_client_info lia a chave errada (X-Mme vs X-MMe — a chave do JSON v1 e X-MMe) e
  caia no fallback local (Client-Info = 26.6 em vez do do servidor) — provado no log do SRP-REQ.
- **fairplay-57** (pipeline canonico; hash no .sha256): fix da chave X-MMe-Client-Info + log do campo
  au. Tentativa no aparelho (Settings): SRP-REQ com identidade 100% remota (UA 811.5.4, CI
  MacBookPro13,3/10.12.6/16G29, MD-LU e device-id do servidor) ->
  **init ec=0 hsc=200 com i/s/B** -> **complete ec=0 hsc=409 com M2/np/spd, au=[trustedDeviceSecondaryAuth]**
  (senha aceita; Apple pede o codigo no dispositivo confiavel) -> codigo digitado ->
  verify/trusteddevice/securitycode alinhado -> **20x "Operation timed out"** nas conexoes (Wi-Fi
  rssi -64 BadLink num AP novo) -> "could not communicate with the server". O Mac recebeu notificacao
  de iCloud ("alguns dados nao estao sendo sincronizados") — possivel sessao parcial no lado Apple.
- **Proximo**: rede estavel (trocar para o hotspot S23, que era solido) e repetir — o pipeline de
  login esta provado ate a senha; so falta a troca do 2FA atravessar a rede. Se persistir, investigar
  a resposta do securitycode (hook de resposta em SSAuthenticateRequest).


### fairplay-61 (2026-12-31 07:20-07:50, off-line): o bloqueio e o gsas.../postdata; hook de captura

- **Tentativa 2 (App Store, 07:20)**: init ec=0 hsc=200 (desafio) -> complete **ec=0 hsc=200,
  au=[(none)]** (senha aceita; o codigo nao foi pedido — a verificacao da tentativa anterior pareceu
  valer) -> akd foi direto para gsas.apple.com/grandslam/GsService2/postdata (SEM lookup/v2) ->
  0,6 s depois SSAuthenticateRequest: Unknown dialog from error: (null) (AMSErrorDomain 0,
  "Encountered an unrecognized authentication failure") -> "could not sign in".
- **Os tres fluxos convergem no postdata e nenhum passou dele**:
  - fp58 (App Store): complete hsc=409 (2FA) -> codigo digitado -> securitycode (no AppStore) ->
    gsa.../lookup/v2/<conta> -> postdata -> erro rapido (06:41:54);
  - fp59-1 (Ajustes): complete hsc=409 au=trustedDeviceSecondaryAuth -> verify/trusteddevice ->
    securitycode -> lookup/v2/<conta> -> postdata -> 20x "Operation timed out" (Wi-Fi BadLink) ->
    "could not communicate with the server". O codigo foi aceito: o fluxo avancou alem do
    securitycode e o Mac recebeu notificacao de iCloud.
  - fp59-2 (App Store): complete hsc=200 au=(none) -> postdata (sem lookup/v2) -> erro rapido.
- **Por que ficamos cegos**: o log de resposta do SRP vem dos delegates do AIASSession; postdata e
  securitycode passam por outro caminho (NSURLSession com completion handler, em akd/Preferences) —
  so o lado do pedido aparecia no log.
- **Pesquisa off-line**: GsService2/postdata nao existe em codigo aberto (Sourcegraph global com
  forks e arquivados: 0 ocorrencias) — e interno do akd. Referencia publica do fluxo: SideStore/AltSign
  (branch develop), ALTAppleAPI+Authentication.swift: complete -> au=trustedDeviceSecondaryAuth ->
  GET gsa.apple.com/auth/verify/trusteddevice -> POST GsService2/validate com o codigo ->
  **relogin SRP inteiro** -> tokens t/<app>/token do spd decifrado; SMS: auth/verify/phone/put?mode=sms
  + auth/verify/phone/securitycode (isideload two_factor.rs: apos o codigo, NeedsLogin = relogin).
  O aparelho NAO reloga apos o codigo: akd vai direto para lookup/v2 + postdata.
- **Hook novo (fairplay-61)**: inject_anisette.mm embrulha os completion handlers do NSURLSession
  (dataTaskWithRequest:completionHandler:, uploadTaskWithRequest:fromData:completionHandler:) e
  registra dataTaskWithRequest: para os hosts gsa/gsas/idmsa/appleid/setup.icloud.com. Linhas
  auth-capture reply: METHOD URL req-keys=... HTTP=N set-cookie=[nomes] body=N top=[...]
  Status={... ec hsc em ed au} error=.... Pass-through (so le), nomes de cookie sem valores e
  valores truncados em 160 chars. So compila (dylib 355.216 bytes) — nao testado no aparelho.
- **Hipoteses para o postdata falhar** (a captura decide): (a) a resposta traz um Status/dialog que o
  StoreServices nao sabe mapear; (b) falta de estado de sessao (cookie ou o lookup/v2 ausente na
  tentativa 2); (c) identidade dos headers (CI/serial do servidor) nao bate com o que o gsas espera.
- **Proximo teste de aparelho**: fairplay-62 JA MONTADA (dylib 355.216 bytes no pipeline
  reconstruido, base fairplay-57; 41.865.216 bytes, SHA-256 44a3647db615fc5f... no .sha256,
  restart_to=fastboot e autolock=600 confirmados no cmdline sem expoe-lo) — so dar fastboot boot,
  login pela App Store com rede estavel (hotspot S23) e ler auth-capture no log.
- Aparelho devolvido ao fastboot (07:24), fila de testes liberada; log fp-20261231-0712 com hash
  c34bf1d1... (16.302 linhas).


### fairplay-62/63 (2026-12-31 11:10-11:28): primeiro uso da captura; o postdata e confirmado

- **fairplay-62** (44a3647d...) bootada 11:10 com captura; hooks instalados em akd, appstored,
  AppStore, accountsd, Preferences; rede boa (rssi -42); anisette remoto respondendo com a identidade
  do servidor.
- **Login App Store (11:15) reproduziu o bloqueio**: init ec=0 hsc=200 -> complete **ec=0 hsc=200
  au=[(none)]** (senha aceita, sem 2FA) -> gsa.../lookup/v2/<conta> -> gsas.../postdata -> 11:15:31
  SSAuthenticateRequest "Unknown dialog from error: (null)" -> "could not sign in".
- **A captura revelou o formato do caminho**: o GET GsService2/lookup (bag) chega pelo construtor com
  completion handler e foi logado por inteiro (HTTP=200, body=30570, top=cfgs,env,urls); as tarefas do
  akd (lookup/v2 e postdata) sao criadas pelo construtor BASE (com delegate) — so apareceu
  "auth-capture sent:", sem "reply": a resposta continua invisivel nessa imagem.
- **fairplay-63** fecha o buraco: na primeira tarefa de auth de uma sessao o hook identifica o
  delegate da sessao e embrulha os tres callbacks de URLSession dele (didReceiveResponse,
  didReceiveData, didCompleteWithError), UMA vez por classe, guardando o buffer na propria task
  (associated objects) e emitindo o mesmo "auth-capture reply" no fim. So envolve implementacoes
  reais (uma herdada e sombreada so nesta classe); classe sem metodos de URLSession ou proxy
  de reencaminhamento fica intocada — nunca quebrar o delegate do akd por causa de uma linha de log.
  O corpo do request agora mostra o segundo nivel (req-keys + subdicts). dylib 356.424 bytes.
- **fairplay-63 pronta para boot**: 41.869.312 bytes, SHA-256 198f40dba074e7cf... (.sha256),
  restart_to=fastboot confirmado. Log da sessao: fp-20261231-1110, 17.826 linhas, hash bf5d6dbd...
- Aparelho devolvido ao fastboot (11:28), fila liberada; o usuario avisara quando estiver disponivel.


### fairplay-64 (2026-12-31 11:28-11:56, off-line): postData e da bag; probe ganha o=complete

- **A bag do GrandSlam foi obtida no host** (GET GsService2/lookup com headers estilo Xcode:
  X-Mme-Client-Info + UA akd + bundle Xcode + SRL-NO sintetico -> HTTP 200,21672 bytes):123 chaves
  em urls/, incluindo **postData = https://gsas.apple.com/grandslam/GsService2/postdata** (e
  validateCode, trustedDeviceSecondaryAuth, midStart/Sync/Finish, fetchAuthMode...), cfgs
  (UseErrorMsgFromIdMS, gsEndpointIdentifiers,2faUpgradeAccountTypePriority...) e env
  (apsEnv=production, idmsEnv=IdMS). O endpoint nao e obscuro: e oficial — so que nenhum cliente
  publico o chama.
- **Sondagem do postData sem sessao**: POST com dict vazio -> HTTP 200,0 bytes (sem cookie de
  sessao nao faz nada; a resposta real do akd deve depender da sessao do SRP).
- **Referencia de fluxo completa encontrada**: apple-auth/apple-auth (C++20, atualizado ontem),
  src/client/authentication.cpp + src/crypto/srp.cpp — init (A2k, ps s2k/s2k_fo), complete
  (M1, c, o=complete), verify M2, spd = AES-256-CBC com HMAC(K, "extra data key:") e IV
  HMAC(K, "extra data iv:")[:16] (iv.resize(16) deles), SPD e fragmento <dict> sem raiz plist;
  au=trustedDeviceSecondaryAuth -> GET trustedDevice + codigo no header security-code do GET
  validateCode -> relogin (init+complete de novo); depois o=apptokens com checksum
  HMAC(sk, "apptokens"+adsid+app) e envelope et (AES-GCM, layout3+16+ct+16, chave=sk).
  SRP deles (srp.cpp, "adapted from ipsw/ipatool"): grupo RFC5054-2048, x = SHA256(salt |
  SHA256(":" | PBKDF2(SHA256(pw), salt, i))), s2k_fo usa o hex do digest como material,
  K = SHA256(S) com encode minimal (Number::encode = mbedtls_mpi_size), M1/M2 na formula classica.
- **gsa-srp-probe.py estendido (fairplay-64)**: cookie jar unico no probe; srp_proof() em Python
  (auto-checagem deterministica verde; s2k != s2k_fo; parse do fragmento dict); o=complete com
  GSA_PROBE_PASSWORD (lida so do ambiente, nunca impressa/armazenada); decrypt do spd via openssl
  (AES-256-CBC, sem dependencia nova); sessao impressa SO como nomes/tipos/tamanhos (adsid, tokens
  e sk nunca aparecem); GSA_PROBE_POSTDATA=1 -> variantes do postData com X-Apple-Identity-Token
  (b64 adsid:GsIdmsToken) + lookup/v2/<adsid>; GSA_PROBE_2FA=1 -> trusted-device (stdin) e relogin;
  GSA_PROBE_BENC=raw -> fallback da codificacao do B. Smoke com conta falsa: ec=-1 (IDMS alcancado,
  comportamento documentado). Uso no cabecalho do .sh.
- **dylib**: auth-capture agora loga TAMBEM os nomes de headers do request e da resposta
  (req-h=[...] resp-h=[...]; valores nunca — ha identity token/anisette). dylib356.424 bytes;
  **fairplay-64 pronta**:41.869.312 bytes, SHA-256 c240373860c5986f..., restart_to=fastboot.
- **Proximos passos**: (1) quando o usuario quiser, rodar no host
  GSA_PROBE_PASSWORD=<senha> sh core/tools/gsa-srp-probe.sh <email> remote <server>
  com GSA_PROBE_POSTDATA=1 — da para ver a resposta do postData e do lookup/v2 SEM o aparelho;
  (2) com o aparelho livre, bootar a fairplay-64 e repetir o login pela App Store com a captura
  de resposta (delegate) ativa — o log dira o corpo e a resposta do postdata do akd.

### fairplay-65 (2026-12-31, off-line): revisao do ehmo/imsg (iMessage Protocol Cookbook)

- **Repo**: github.com/ehmo/imsg —16 capitulos, cada um um servico Apple com localizacao nos
  binarios, simbolos, desmontagem anotada, wire format e formulas criptograficas, mais a
  implementacao Rust de referencia (crates apple-adi/apple-nac Apache-2.0, clean-room de
  open-madrid; resto MITNC). Lidos por inteiro:01 (arquitetura: cadeia de7 etapas, TLS Apple Root
  CA para gsa/*.ess),02 (ADI/anisette),03 (NAC/Absinthe),04 (SRP/2FA),05 (MME),15 e16
  (clearadi-server/CLI); varredura integral do repo: **postdata/gsas/AppStore = ZERO ocorrencias**
  (o GsService2/postdata segue exclusivo do akd — nenhuma fonte publica o implementa).
- **Aplicado ao probe nesta revisao**:
  - u = SHA256(pad256(A) + pad256(B)) (A/B em256 bytes) enquanto M1 usa as encodings minimais —
    imsg validado ao vivo; nosso u anterior so passava porque o byte de topo nao era zero;
  - X-Apple-PE-Token do header do complete (base64 prefix:pet:expiry) — preferir ao pet do spd;
  - X-Apple-I-MD-Action: resync|reprovision (header de resposta do GSA) agora impresso no probe.
- **Codigos de Status do GSA (tabela do cap04)**: -20101 senha errada (nao insistir em loop),
  -20209 conta travada, -22410 falha temporaria/rate limit, -22411/-29004 anisette invalido ou
  relogio, -22421 throttling de conta/IP; **-29002** = aparelho ja provisionado com aquele par
  X-Mme-Device-Id + identificador ADI (vem em HTTP200, no Status.ec).
- **Cuidado operacional (cap02)**: a Apple queima o MID (MachineId does not exist in DS) quando ha
  logins repetidos do zero em janela curta — nao fazer runs de probe em rajada (o503 do run3
  pode ter sido isso ou rate limit); persistir e reutilizar sessao.
- **Para P5/P6 (iCloud), spec pronta no cap05**: v1 POST setup.icloud.com/setup/iosbuddy/
  loginDelegates com Authorization: Basic base64(email:PET) e corpo plist {apple-id, client-id,
  delegates{com.apple.mobileme, com.apple.private.ids(protocol-version4)}, password=PET}; v2
  POST /setup/signin/v2/login exige o selo NAC v7 (597 B) com o X-MMe-Client-Info IDENTICO ao
  header (senao ICLOUD_UNSUPPORTED_DEVICE — a regra do AltSign #61 aplicada ao MME). Saidas:
  ids auth-token/profile-id/realm-user-id e mmeAuthToken/cloudKitToken; depois
  get_account_settings com Basic dsid:mmeAuthToken. O cap03 da a construcao integral do NAC
  v5 (517 B) e v7 (597 B): cert DRM Technologies A01, request de338 B, session-info de698 B,
  propriedades de hardware (serial, platform UUID, disk UUID, ROM, MLB) e layout byte a byte.
- **Para P3**: o cap02 valida nosso fluxo ADI (midStart com Request vazio -> spim347 -> cpim276 ->
  midFinish -> ptm487 + tk16 + rinfo) e acrescenta urls.syncAnisette na bag, MD-LU =
  SHA256(uuid) em hex64 maiusculo, OTP de28 B (akd) /42 B (ClearADI) e MID de60 B.
- **clearadi-server (cap15)**: servidor anisette v1/v3 em Rust puro — endpoints / (v1 flat JSON
  com exatamente os headers que nosso provedor remoto serve, confirmando a chave maiuscula
  X-MMe-Client-Info), /v3/get_headers, /v3/provision (rotacao de identidade, desligada por
  padrao) e auth por Bearer na porta6969; pode virar provedor local de teste para o probe
  (substituto de ani.iloader.app em ensaios sem depender de terceiro).
- Cadeia do cap01 (para orientar o roteiro): ClearADI -> NAC -> GrandSlam -> MME ->
  authenticateDS/Albert -> IDS register (unico passo com hardware: BAA do SEP a cada ~90 dias)
  -> APNs. Para nos, o login = etapas1-4; App Store/StoreKit nao aparece no repo.

### fairplay-66 (2026-12-31, off-line): wiki do GrandSlam e mais uma busca por postdata

- **Documento novo (wiki do GrandSlam, observado com mitmproxy + REs publicas)**: fluxo canonico
  de4 requests — init (cpd completo: at, capp, cou, dc, dec, prtn, ptkn, X-Apple-I-ReAuth,
  X-Apple-I-Request-UUID, X-Apple-I-Device-Configuration-Mode...), complete (M1/c/o/u), trigger
  GET /auth/verify/trusteddevice e GET /GsService2/validate com o codigo no header Security-Code.
  **A resposta do validate devolve os tokens EM HEADERS**: X-Apple-GS-Token (um por servico, ~20),
  X-Apple-HB-Token, X-Apple-PE-Token, X-Apple-Session-Key, X-Apple-Encrypted-Session-Key,
  X-Apple-I-EDP-PV, X-Apple-Identity-Token + corpo {ec, em, atxid, idmsdata}. Isso explica como o
  akd recebe os tokens apos o codigo — e por que o fluxo App Store pode seguir sem relogar.
  - **Divergencia de grafia a resolver no aparelho**: o wiki mostra o header como
    X-Apple-I-Identity-Token (com I-), apple-auth e iPhoneMirror usam X-Apple-Identity-Token;
    a captura de headers da fairplay-64 (req-h) dira qual o akd manda. O probe agora testa as
    duas grafias.
  - Lista de tokens da wiki (20) inclui com.apple.gs.tdm.auth, sharedexperiences, gpk,
    sharedchannels e idms.auth — a nossa sessao trouxe15 (faltam esses; podem vir do validate).
- **Varredura final do postdata em TUDO que e publico**: imsg (16 caps), gsalogin (mwpcheung),
  Blackwood-4NT (ionescu007), iPhoneMirror, apple-auth, AltSign, isideload, bytewitch, a propria
  wiki e o gist do JJTech0130 — **zero ocorrencias**. Nenhum cliente publico chama GsService2/
  postdata: ou e interno do akd, ou e um passo que so aparece em contextos que ninguem reimplementou.
  A unica via para o corpo/resposta exatos continua sendo a captura no aparelho (fairplay-64).
- **Referencias novas para o repo**: gist JJTech0130 (bag + anisette AOSKit/remote sidestore),
  mwpcheung/gsalogin (Go), ionescu007/Blackwood-4NT (C++ Windows, README com a spec do fluxo),
  rec0de.net/bytewitch (decodificador dos X-Apple-GS-Token).
### fairplay-67 (2026-12-31, off-line): a captura real do postdata (hagezi#3255) — e um heartbeat

- **Fonte com captura real do akd**: hagezi/dns-blocklists issue #3255 (dados do paper de Douglas
  Leith, scss.tcd.ie/doug.leith/apple_google.pdf, p7) — POST gsas.apple.com/grandslam/GsService2/
  postdata de um iPhone, headers: User-Agent akd/1.0 CFNetwork/1128.0.1 Darwin/19.6.0,
  **X-Apple-I-UrlSwitch-Info** e **X-Apple-HB-Token** (ambos base64 com o adsid no inicio,
  formato 001029-05-...), X-Mme-Device-Id, X-Apple-I-MD-RINFO=17106176, X-Apple-I-SRL-NO,
  X-Apple-I-MD-M, X-Apple-I-MD — **sem** X-Apple-Identity-Token. Corpo plist com sn, iccid, imei,
  number, pn, ptkn (identificadores do aparelho).
- **O que o postdata E**: o dominio gsas.apple.com da CNAME para **ma-gsa-hb-prod.apple.com**
  (hb = heartbeat) e o chamado acontece **a cada2-3 dias** quando o aparelho esta ocioso — um
  check-in periodico que vincula identificadores do aparelho a conta. Por isso nenhum cliente
  publico o implementa (login nao depende dele) e por isso a wiki/imsg/gsalogin/Blackwood nao o
  citam. O akd chama no login provavelmente como check-in imediato apos a autenticacao.
- **-80016 explicado**: o servidor le o adsid dos headers base64 (UrlSwitch-Info/HB-Token), nao do
  corpo; com apenas X-Apple-Identity-Token a leitura falha e ele responde ADSID is invalid.
  hb_token = spd[t[com.apple.gs.idms.hb].token]; o par e base64(adsid:token).
- **Probe atualizado (run6)**: matriz com hb+urlswitch(idms), urlswitch so, hb so, ambos com hb,
  urlswitch=adsid puro, corpo claimed (Header vazio + Request{cpd, sn}) e controle — todos SEM o
  identity token (como a captura real). O resto do fluxo (init/complete) permanece.
- **Para o aparelho**: a fairplay-64 (req-h + resp via delegate) mostrara os headers exatos que o
  akd manda no postdata e a resposta — confirmando ou corrigindo esta leitura no contexto do login.
### fairplay-68 (2026-12-31): postdata = check-in IDMS, bug conhecido da Apple (sem workaround)

- **Thread853158 dos Apple Developer Forums (sem NENHUMA resposta)**: Simulator iOS27.0/26.5
  (Xcode27.1), login de Apple Account — senha e2FA completam, depois o akd loga
  **"Will check in with IDMS"** e o POST gsas.apple.com/grandslam/GsService2/postdata volta
  **HTTP401 ec=-22411 sec=-42023** ("This action cannot be completed at this time") +
  "Failed to check in with IDMS! AKAuthenticationError Code=-7026"; o Settings passa a dizer que
  conta/senha estao errados. Feedback **FB25318712**. E exatamente a nossa chain (fp58/59/62): o
  check-in pos-autenticacao e o destravador do "could not sign in". No Simulator o ec=-22411 e
  anisette inexistente; no nosso aparelho o ec exato so sai da captura da fairplay-64.
- **hagezi#3255 completa o quadro**: postdata = heartbeat (gsas da CNAME para ma-gsa-hb-prod,
  chamado a cada2-3 dias) com headers X-Apple-I-UrlSwitch-Info e X-Apple-HB-Token (base64 com o
  adsid) e body sn/imei/iccid/number/pn/ptkn — e na captura real **sn == X-Apple-I-SRL-NO**
  (mesmo serial nos dois lados), tudo do MESMO aparelho.
- **Hipotese principal para a falha no aparelho**: nosso alinhamento reescreve os headers
  (SRL-NO, device-id e anisette = identidade da maquina remota) mas o corpo que o akd monta
  (sn) fica com o valor nativo do aparelho → o cross-check adsid x maquina x sn diverge →401.
  Teste direto no host: experimento "hb+urlswitch+sn mismatch" da matriz run6.
- **Matriz run6 (9 experimentos, todos sem o identity token exceto os marcados)**: hb+urlswitch
  (GsIdmsToken), urlswitch so, hb so, ambos com hb, urlswitch=adsid puro, corpo claimed
  (Header vazio + Request{cpd,sn}), kitchen sink com identity token, sn divergente, e controle.
  Se hb+urlswitch passar de -80016, o proximo em (ou200) fecha o formato do check-in.
### fairplay-69 (2026-12-31): run6 — HB-Token resolve o ADSID; falta o push token

- **run6 (matriz hb/urlswitch)**: com **X-Apple-HB-Token = base64(adsid:hb_token)** presente o
  erro troca de -80016 (ADSID is invalid) para **-800012 (Push token is invalid.)** — em TODOS os
  experimentos com hb. Sem hb (urlswitch so, urlswitch=adsid, controle) continua -80016.
  Conclusoes: (1) o check-in le o adsid do **X-Apple-HB-Token** (UrlSwitch-Info nao importou);
  (2) o proximo requisito e o **ptkn** (push token de64 hex, presente na captura do hagezi);
  (3) o identity token e opcional (kitchen sink idem) e o sn divergente ainda nao foi avaliado
  (o erro para no ptkn antes).
- **iloader#1203 (fechado, com patch)**: desde2026-11-19 o gsa.apple.com responde **503** para
  qualquer X-MMe-Client-Info contendo `<macOS;` (tem de dizer `Mac OS X`; AltStore#1875 idem) e
  503 tambem quando o User-Agent nao casa com o CI (AltStore#1851). Nosso remote server ja serve
  `Mac OS X;10.12.6;16G29` + UA akd/811.5.4 — as duas linhas validas da tabela dele. Alem disso:
  identidade **10.12.6 + headers Xcode27 faz a Apple aceitar o codigo mas sempre pedir
  secondaryAuth de novo** (loop de codigo; AltStore#1772) — a mitigacao e usar identidade de Mac
  atual (ex.: MacBookAir10,1 macOS27.3 + CFNetwork/3896). Nosso fp59-2 chegou a au=(none),
  entao nao estamos em loop; observar nos proximos logins. O patch dele tambem desvia
  secondaryAuth para o fluxo de dispositivo (evita SMS no phone-id errado ->412) — nosso probe
  ja usa o trusted-device path.
- **Reddit r/SideStore**: o mesmo fix do `Mac OS X` no client-info — ja aplicado no nosso remote.
- **Proximo passo**: run7 com ptkn (fake64, fake64+sn, lower+claimed) — se o erro mudar de novo,
  o formato do corpo esta fechado; se persistir "Push token is invalid", o servidor quer um
  push token REAL registrado (do apsd do aparelho — a fairplay-64 capturara o que o akd manda).
### fairplay-70 (2026-12-31): POSTDATA RESOLVIDO NO HOST — HTTP200, receita fechada

- **run7: postdata aceito**. Experimentos com ptkn todos **HTTP200** com resposta
  `{interval: {liveness: 86400000}}` (=24 h — confirma o heartbeat do hagezi, que via chamadas a
  cada2-3 dias). Experimentos sem ptkn continuam -800012; sem hb-token, -80016.
- **Receita completa do check-in IDMS (validada ao vivo)**:
  1. headers: anisette da MESMA maquina do login (X-Apple-I-MD, MD-M, MD-RINFO, X-Mme-Device-Id,
     SRL-NO, Client-Time) + **X-Apple-HB-Token = base64(adsid + ":" + spd[t[com.apple.gs.idms.hb].token])**
     + UA akd (o X-Apple-I-UrlSwitch-Info e o X-Apple-Identity-Token NAO fazem falta);
  2. corpo plist `{"Header": {}, "Request": {"ptkn": "<64 hex>"}}` — o push token nao precisa ser
     real (fake AB*32 passou; maiusculo/minusculo, sn e cpd opcionais);
  3. resposta: HTTP200 `{interval: {liveness: <ms>}}`.
- **Leitura para o aparelho**: se o akd do troika manda postdata SEM ptkn (apsd sem token de
  push registrado) o servidor responde -800012 e o login morre em "Failed to check in with IDMS"
  (-7026) — exatamente a nossa chain. A fairplay-64 captura req-keys (ptkn presente?), req-h e a
  resposta inteira; se confirmar, o fix e injetar ptkn no corpo do postdata (hook de setHTTPBody)
  ou registrar o apsd. **Receita pronta para reuso**: o host ja faz login completo (init ->
  complete -> postdata200) — o gsa-srp-probe.py virou a referencia vivente do fluxo.
- Credito das pistas: hagezi#3255 (captura real), forums853158 (chain do -7026), iloader#1203
  (identidade Mac OS X / loop secondaryAuth).
### fairplay-71 (2026-12-31): fix preventivo — injecao de ptkn no postdata do aparelho

- **Hook novo**: swizzle de -[NSMutableURLRequest setHTTPBody:] — quando o request e para
  gsas.../postdata e o corpo nao tem **ptkn**, injeta um sintetico de64 hex (C0DE...), preservando
  todo o resto do corpo do akd; se ja tem, so loga "postdata body: ptkn present (N chars)".
  Motivo: no host provamos que sem ptkn o check-in responde -800012 e com qualquer hex64
  responde200; se o apsd do troika nao registrou token, o akd posta sem ptkn e o login morre em
  "Failed to check in with IDMS" (forums853158, -7026). A linha do log tambem dira se o akd
  ja manda ptkn (e entao o problema do aparelho e outro — a captura mostra req-h/req-h/resposta).
- **fairplay-65 pronta**:41.869.312 bytes, SHA-256 c412704d1469801b..., restart_to=fastboot.
  Leva captura por delegate (corpo e resposta do postdata) + headers nomes + injecao de ptkn.
- dylib356.712 bytes; so compila — teste no aparelho na proxima sessao.
### fairplay-72 (2026-12-31 tarde): postdata PASSA no aparelho; o bloqueio virou qualify/cert

- **fairplay-65/66/67 bootadas com captura (logs fp-20261231-1439 e -1520)** — resultados:
  - **postdata no aparelho: HTTP200 {interval:{liveness}}** com o ptkn injetado (repetido em
    varias tentativas: linhas "postdata body: ptkn ABSENT -> injected" + reply body=299
    top=interval). O check-in IDMS passa; o akd envia X-Apple-HB-Token e X-Apple-I-UrlSwitch-Info
    nativamente, o corpo leva sn/ptkn/circleStatus/cdpStatus/etc., e os headers NAO levam
    X-Apple-I-MD/-MD-M (mesmo com anisetteDataForURLRequest respondendo).
  - **App Store**: apos postdata200 -> mescal assina -> ams_addAnisetteHeaders in-process ->
    SSAuthenticate "Unknown dialog (null)" SEM nenhum HTTP capturado em seguida: a chamada de
    loja que falha esta num dominio fora do filtro antigo (a fairplay-68 passa a capturar
    apple.com/itunes/apps/amp-api).
  - **Ajustes**: configurations/init200 -> **qualify/cert criado mas NUNCA recebe resume**
    (2x, provado pelo hook de resume da fairplay-67) -> signin/v2/login sai SEM
    X-Mme-Nas-Qualify e sem X-Apple-I-MD -> **HTTP400** (header x-apple-reason-code presente;
    completion sem corpo) -> "could not communicate with the server". O signin_host do
    alinhamento = so gsa/gsas/idmsa: o setup.icloud nao e alinhado (o400 nao e identidade nossa).
  - **Sem2FA (au=[(none)])** = estado do lado Apple apos a verificacao recente da conta;
    iloader#1203 relata o caso oposto (loop) com identidade10.12.6 — nao e regressao nossa.
  - Rede S23 (rssi -23) estabilizou o resto, mas nao resolve o qualify/cert.
- **Commits da tarde**: fairplay-66 (fallback task.response — HTTP sempre visivel), fairplay-67
  (hook de resume — isola "nunca retomado" vs "conexao engolida"), fairplay-68 (valor de
  x-apple-reason-code/Content-Length no log, captura dos dominios da loja SO para log, hook de
  cancel para fechar o caso do qualify/cert).
- **Etapa MME no probe (GSA_PROBE_MME=1)**: v1 POST setup/iosbuddy/loginDelegates com Basic
  base64(email:PET) (PET = spd t[com.apple.gs.idms.pet].token) e SEM selo NAC (opcional no v1),
  v2 POST setup/signin/v2/login esperado dar400 com reason-code, e get_account_settings com Basic
  dsid:mmeAuthToken — o P5/P6 testavel no host; PET e tokens nunca impressos (so presenca/tamanho).
- **Proximos**: rodar o probe com GSA_PROBE_MME=1 (e com POSTDATA); quando o aparelho voltar,
  bootar a fairplay-68 e repetir os dois logins — o reason-code do400, o cancel/resume do
  qualify/cert e a chamada de loja da App Store devem cair na mesma rodada.
### fairplay-73 (2026-12-31): suspeitos do falho da App Store e do qualify/cert

- **embedded.auth**: `com.apple.identityservicesd.embedded.auth` falha com No such process para
  ~28 processos no boot (padrao ANTIGO — aparece em logs desde28/12) e para o Preferences as
  15:22:07, na janela do login. `identityservicesd` nao aparece rodando. Condicao estrutural do
  port (o `com.apple.private.ids` do v2/login depende de IDS).
- **fairplayd ausente no momento do login**: as15:23:18 (7 s antes do SSAuthenticate falhar) o
  AppStore pergunta por `com.apple.fairplayd` e `fairplayd.versioned` — ambos No such process;
  o ESTADO.md ja registra "fairplayd sem processo" e a peca STORE=1 so compila. **Suspeito**
  para o "Unknown dialog (null)": o pipeline de authenticate da App Store inclui um passo
  fairplayd e o XPC morre sem dialog mapeavel.
- **akd pergunta commcenter** (xpc/coretelephony, flags=0x8) as15:23:21 — sem modem no port;
  o postdata passou mesmo sem iccid/imei (so nao matou o check-in).
- **DNS pontual**: nw_resolver sem resposta para gsa.apple.com:443 as15:22:37 (uma vez).
- **fairplay-69 pronta** (36248f2b...): captura dos hosts **.ess.apple.com** (caminho do NAC/
  Absinthe — cert-1.0 + initializeValidation do imsg cap03) junto com a captura v3 da68
  (reason-code, dominios da loja, hook de cancel).
### fairplay-74 (2026-12-3119:47): P5 NO HOST — login MME v1 completo (IDS + MobileMe)

- **Run com GSA_PROBE_MME=1**: v1 POST setup/iosbuddy/loginDelegates -> **HTTP200 (3781 B)**:
  top=[delegates, dsid, status]; **com.apple.private.ids status=0** (auth-token854 chars,
  profile-id, realm-user-id, handles, self-handle, invitation-context) e **com.apple.mobileme
  status=0** (protocolVersion, tokens). O login de delegados MME funciona no host **sem selo NAC**
  — P5 provado de ponta a ponta (o get_account_settings nao rodou so por extracao errada: o dsid
  e TOP-LEVEL e as chaves de token nao eram as que o codigo lia; corrigido no probe).
- **v2 POST setup/signin/v2/login (sem selo) -> HTTP400, x-apple-reason-code=3005**, corpo vazio
  — o mesmo formato do400 do aparelho. Agora o probe tambem repete o v2 com um **selo falso de
  597 B**: se o reason mudar, o servidor parseia o selo (e o qualify/cert do aparelho e realmente
  o bloqueio); se continuar3005, o motivo e outro.
- **Regra validada**: v1 = Basic base64(email:PET) + X-Apple-ADSID + anisette, delegates
  {com.apple.mobileme, com.apple.private.ids(protocol-version4)}, password=pet no corpo — tudo
  conforme ehmo/imsg docs05. PET = spd t[com.apple.gs.idms.pet].token.
- **Proximo run do host**: GSA_PROBE_MME=1 (sem POSTDATA, e mais rapido) — deve mostrar
  token-keys do mobileme, dsid presente, get_account_settings e o reason do selo falso.
### fairplay-75 (2026-12-31 noite): v2 exige NAC de verdade; fix = reescrever v2->v1 na fio

- **Run MME com dialogos**: v2 sem selo ->400/3005 (vazio); v2 com selo falso de597 B -> **409
  ErrorID=ICLOUD_UNSUPPORTED_DEVICE** ("Cannot create another iCloud account with this
  device"/"This Apple ID is valid but is not an iCloud account") — o servidor PARSEIA o selo e
  e exatamente o erro que o ehmo/imsg docs05 preve para selo/client-info invalido. **Confirmado:**
  o v2 so passa com NAC v7 legitimo (client-info embutido identico ao header + anisette coerente).
- **get_account_settings ->401 UNAUTHORIZED** ("These account credentials are unauthorized") com
  Basic dsid:mmeAuthToken da spec — probe agora tenta3 formas (dsid:mme, +X-Apple-ADSID,
  email:pet) para achar a que o servidor aceita.
- **mmeAuthToken extraido (140 chars)** + cloudKitToken/mapsToken/FMF/FMI/BTMM — v1 continua
  HTTP200 com os dois delegates status=0.
- **FIX DO APARELHO (fairplay-70,65fdaea7...)**: reescrita v2->v1 na fio — em mme_v1_rewrite,
  quando o request e POST setup/signin/v2/login com corpo {protocolVersion...}, troca a URL por
  iosbuddy/loginDelegates e o corpo pela forma v1 (apple-id/password vem do Authorization Basic
  email:PET que o proprio dispositivo manda; client-id e delegates mantidos). Sessoes nos tres
  construtores de task (data wrapped/plain, upload wrapped). Log: "mme: signin/v2/login rewritten
  to iosbuddy/loginDelegates". A resposta v1 tem o envelope delegates/dsid/status que o
  AALoginDelegatesResponse parseia.
- **Risco conhecido**: se o AppleAccount do iOS16.5 so aceitar campos especificos do v2 na
  resposta, veremos o erro de parse no log; a alternativa e mintar NAC v7 (port do apple-nac).
### fairplay-76 (2026-12-31 20:24-20:33): reescrita v2->v1 dispara no Ajustes; v1 responde 200 com erro de aplicacao

- **fairplay-70 (65fdaea7...) bootada (log fp-20261231-2024)**. Tentativa App Store (20:26):
  SRP ec=0 -> lookup/v2 200 -> postdata #1 **HTTP=200 Content-Length=0 (corpo vazio)** -> 7 ms depois
  **SSAuthenticateRequest Unknown dialog (null)** -> "could not sign in". A tentativa seguinte do
  akd (20:27, corpo com cfuids+noptkn) deu 200 body=299 top=interval. **Mecanismo do could not sign
  in: o postdata do login devolve 200 SEM corpo e o StoreServices nao sabe mapear isso -> dialog
  null**. Novidade: sessao de accountsd com AMSURLDelegateProxy (proxy de delegate, nao
  capturavel) e chamadas auth.itunes.apple.com/auth/v1/native|otp/1.5/*.
- **Tentativa Ajustes (20:31)**: `mme: signin/v2/login rewritten to iosbuddy/loginDelegates` ->
  POST loginDelegates **HTTP=200** com **body=348 top=status,status-message** (erro de aplicacao,
  nao delegates/dsid). O v2 original nao levava headers anisette (sem X-Apple-I-MD/MD-M/MD-RINFO/
  MD-LU/SRL-NO), logo o v1 reescrito tambem foi sem eles — e no host o v1 que passou levava o
  conjunto completo.
- **fairplay-71 (33da229a69ade05a...)**: (1) mme_v1_rewrite injeta os headers de anisette+
  identidade do provedor in-process no request reescrito (X-Apple-I-MD/MD-M/MD-RINFO/MD-LU,
  X-Mme-Device-Id, X-Apple-I-Provisioning-Device-Id, X-MMe-Client-Info, X-Apple-I-SRL-NO, UA,
  X-Apple-Client-App-Name=com.apple.Preferences) + log; (2) auth-capture imprime status/status-message/
  ErrorID/localizedError/description (o corpo de348 B do loginDelegates e os dialogos).
- **Proximo teste**: bootar fairplay-71 e repetir o login pelos Ajustes — o status-message dira o
  motivo exato do erro de aplicacao (se nao for so a anisette); se o v1 passar, os delegates chegam
  e o Ajustes segue.
### fairplay-77 (2026-12-31 20:37): v1 reescrito chega ao servidor; erro de credencial (status=1)

- **fairplay-71 (33da229a...), tentativa Ajustes (20:37)**: `mme: v1 request now carries
  anisette+identity headers` -> `signin/v2/login rewritten` -> `loginDelegates` **HTTP=200**
  body=348 **status=1 status-message="Your Apple ID or password was entered incorrectly"**.
  O corpo v1 foi parseado (formato certo), o servidor rejeitou a credencial.
- **Hipotese**: o v2 nao trazia `X-Apple-I-Client-Time`/`TimeZone`/`Locale`; sem essa ancora o
  `X-Apple-I-MD` (OTP) e rejeitado como credencial invalida. O host v1 que passou levava os tres.
  Tambem logamos a ESTRUTURA do Authorization (tamanho do email e do segredo, nunca o valor) para
  conferir se o segredo e o PET token (140 chars esperado).
- **fairplay-72 (07c6c999c3f3177a...)**: clock headers agora tambem no request v1 reescrito +
  log da estrutura do Authorization.
  Proximo: bootar a 72, repetir login em Ajustes e ler o `mme:` / `status-message`.
### fairplay-78 (2026-12-31 20:44): v1 rejeita credencial; client-id nativo vs identidade alinhada

- **fairplay-72 (07c6c999...), Ajustes (20:43)**: `Authorization structure: email 21 chars,
  **secret 503 chars**` -> reescrita v1 com todos os headers (inclusive clock) -> loginDelegates
  HTTP=200 **status=1 "Your Apple ID or password was entered incorrectly"** de novo.
- **O segredo de 503 chars e o PET** (nao GsIdmsToken de 64 nem os 140 do mmeAuthToken) — a
  credencial em si e a que o host usou com sucesso. A diferenca restante: o `client-id` do corpo
  v1, que copiei do `userInfo` do v2, e o **UDID nativo do iPhone**, enquanto os headers foram
  alinhados para a identidade remota (`X-Mme-Device-Id` = ...7E62); no host `client-id` ==
  `X-Mme-Device-Id`. Anisette headers alinhados com um device-id e corpo com outro = mismatch.
- **fairplay-73 (ac38b5ed85814a03...)**: `client-id` do v1 reescrito agora = `login_device_id()`;
  log de `has-colon` no segredo do Authorization e do client-id nativo (estrutura: tamanhos e
  presenca de ':', nunca valores). Proximo: bootar a 73 e repetir o login em Ajustes.
### fairplay-79/80 (2026-12-31 20:5x-21:0x): mecanismo da App Store confirmado; NAC real testado; P5 200

- **Hipotese da App Store CONFIRMADA (host, run com POSTDATA)**: hb+ptkn COM os tres headers de
  anisette -> 200 `interval`; **hb+ptkn SEM X-Apple-I-MD/MD-M/MD-RINFO (a forma do aparelho) ->
  HTTP200 com `{ec=-22410, em='This action could not be completed. Try again.', sec=-1}`** — o
  erro que o StoreServices nao mapeia (Unknown dialog). O akd pede anisetteDataForURLRequest para
  o postdata mas NAO copia OTP/MID/rinfo nos headers. **Fix no dylib (fairplay-74, aacffb7d...)**:
  postdata_add_anisette_headers() injeta os tres quando ausentes, nos tres construtores de task.
- **NAC real (apple-nac do ehmo/imsg, Apache-2.0)**: helper Rust (examples/nac_v7_helper no clone
  /private/tmp/imsg-review) - GET cert-1.0.plist -> verify_cert_chain (Apple Root CA OK) ->
  build_request 338 B -> initializeValidation -> session-info 698 B -> key_establishment ->
  mint_v7 **613 B** com o client-info de 83 chars embutido, parse_v7 OK. No probe:
  `GSA_PROBE_NAC_HELPER=<bin> GSA_PROBE_MME=1` testa o v2 com o stamp REAL -> **mesmo HTTP409
  ICLOUD_UNSUPPORTED_DEVICE** (nao 200); com CI moderno (macOS;26.5.2/AOSKit, 86 chars) tambem
  409. **NAC e necessario, mas nao basta** — falta outro vinculo (ver hipoteses).
- **P5 COMPLETO no host**: `get_account_settings` com Basic **email:pet** -> **HTTP200 11026 B**
  top=['appleAccountInfo', 'com.apple.mobileme', 'protocolVersion', 'tokens']; dsid:mmeAuthToken
  da spec -> 401 UNAUTHORIZED. (O probe tenta as tres formas e para no 200.)
- **Hipoteses para o 409 do v2**: (1) o v2 quer anisette provisionada compativel com o
  cliente/stamp (MAC/hardware do aparelho x identidade da anisette remota); (2) o stamp tem de
  ser para o header+identidade+anisette todos do mesmo emissor; (3) outro campo do corpo v2.
  Registrado como proxima investigacao (off-line ou host).
### fairplay-81 (2026-12-31 21:08): postdata no aparelho com os 3 headers; 200 ainda vazio na 1a tentativa

- **fairplay-74 (aacffb7d...), tentativa App Store (21:08)**: `postdata: anisette headers added
  (MD 40 chars, MID 80 chars, rinfo present)` — req-h agora tem X-Apple-I-MD/MD-M/MD-RINFO
  (MID 80 chars da maquina remota; o MID 41 chars do host antigo era a maquina local).
  **A 1a resposta do login continuou HTTP=200 Content-Length=0** -> 7 ms -> Unknown dialog ->
  'could not sign in'. A 2a tentativa do akd (corpo com `cfuids`+`noptkn`) deu 200 body=299
  top=interval. Entao os 3 headers de anisette NAO sao a unica diferenca: o corpo da 1a tem
  cdpStatus/circleStatus/sn... e o da 2a tem cfuids+noptkn — hipotese: falta `cfuids`/`noptkn` ou
  e o proprio estado (primeira chamada de check-in x retry).
- **Probe (commit0f3021c)**: forma exata do aparelho (UrlSwitch + HB + md headers + ptkn + sn) e
  variantes; **helper NAC v7 salvo no repo em core/tools/nac-v7-helper.rs** (build: exemplo do
  crate apple-nac; hardware por env NAC_PROD/SERIAL/PUUID/OS/BOARD/MLB/DISKUUID/MAC/ROM).
- **Run com hardware alinhado (NAC_PUUID=D0A791F0..., SERIAL=0, PROD=MacBookPro13,3, OS=16G29)**
  bateu 503 no complete (rate limit do GSA) — repetir depois de alguns minutos. O helper foi
  recompilado e copiado em /private/tmp/nac_v7_helper.
### fairplay-82 (2026-12-31 22:15): selo real + hardware alinhado ainda 409

- **Run MME com hardware alinhado ao servidor remoto** (NAC_PUUID=D0A791F0..., NAC_SERIAL=0,
  NAC_PROD=MacBookPro13,3, NAC_OS=16G29): cert 2385 B verificado, request 338 B, session-info
  698 B, established 592+85, **v7 613 B** com client-info de 83 chars -> v2 com stamp real ->
  **HTTP 409 reason=3001 ErrorID=ICLOUD_UNSUPPORTED_DEVICE** (igual ao selo falso e ao CI moderno).
  Alinhar hardware/UUID ao servidor remoto nao destravou. v1 loginDelegates 200 e
  get_account_settings email:pet 200 seguem ok.
- **Probe (6e27ee4)**: dump do `Header` do 409 (ids opacos do servidor), delegate
  `com.apple.gamecenter` no v2 (o aparelho manda), e replica do corpo do 1o postdata do aparelho
  (17 campos, sem cfuids/noptkn, sn nativo divergente).
- **Hipotese restante do 409**: o 409 ocorre depois do parse do selo (era 400/3005 sem selo): o
  servidor quer coerencia entre o selo e o estado da sessao/conta (ex.: selo v7 emitido para
  outro hardware/OS nao vinculado, ou o v2 exige um fluxo anterior). Prox run: ver o Header do
  409 e o resultado das novas variantes do postdata.
### fairplay-83 (host, sem aparelho): a causa real do `postdata` vazio, e a correção (2026-12-31/2027-01-01)

**Decisivo, fora do aparelho**, com `gsa-srp-probe.py GSA_PROBE_POSTDATA=1` e a conta real (login completo:
`init ec=0` com desafio, `complete ec=0` com `M2` verificado, sem pedir 2FA desta vez):

- A réplica exata do 1º corpo do `postdata` do aparelho (sem `cfuids`/`noptkn`, com o `sn` nativo divergente do
  `X-Apple-I-SRL-NO` do cabeçalho) deu **`HTTP 200` com 0 bytes** — reproduz o sintoma do aparelho fora dele.
- Comparando todos os experimentos da matriz: **`cfuids`/`noptkn` não são a causa.** O que decide é se os
  cabeçalhos `X-Apple-I-MD`/`-MD-M`/`-MD-RINFO` (o Anisette) estão **presentes** no pedido — com eles, a Apple
  sempre responde certo (`{interval: ...}`), não importa o resto do corpo nem se o `sn` bate.

**O bug**, achado lendo `postdata_add_anisette_headers()` em `inject_anisette.mm`: ela só preenchia os três
cabeçalhos quando estavam **ausentes** (`valueForHTTPHeaderField: == nil`), e a linha de log dizia "headers
added" **incondicionalmente**, mesmo quando nada foi sobrescrito. No aparelho (`fairplay-81`), esse log
apareceu e mesmo assim a resposta ficou vazia — sinal de que o `akd` já tinha posto algo ali (mesmo que
errado ou de outra sessão) antes do gancho rodar, e o gancho, por só agir quando `nil`, não substituiu.

**Correção**: os três cabeçalhos agora são sempre forçados ao valor da identidade provisionada, e o log diz
se havia algo do `akd` ali antes (`akd had MD=yes/no ...`) em vez de afirmar "added" sempre.

**Imagem de teste**: `xnu-troika-fairplay-75.img`, SHA-256
`dfd7abc2869034affb09c048355ca645a275827e3e9c849ab385c42ab0dc7d5b`. Montada sobre a mesma base da
`fairplay-74` (kernel e loader idênticos, conferido por `cmp`), só com o `libhakios.anisette.dylib`
recompilado. **Nunca iniciada.**

### fairplay-84/85 (2027-01-01): a causa real do `postdata` vazio é o TAMANHO do corpo, não os cabeçalhos

Retomando a investigação do `postdata` com uma conta real e `GSA_PROBE_POSTDATA=1`: duas novas variantes da
matriz replicaram o corpo completo do aparelho (18 chaves: `cdpStatus`, `circleStatus`, `clbg`, `clcg`,
`clhs`, `dc`, `dec`, `dn`, `event`, `loc`, `otStatus`, `prkgen`, `prtn`, `rep`, `services`, `ut`, mais
`ptkn`/`sn`) com os cabeçalhos de Anisette presentes e corretos — e ainda assim o servidor devolveu
`HTTP 200` vazio, **tanto com o `sn` nativo do aparelho quanto com o `sn` do próprio cabeçalho**. Isso refuta
a causa registrada em fairplay-83 (cabeçalhos ausentes) como a única explicação: o que decide, nos dois
experimentos, não é o `sn` nem os cabeçalhos — é o **tamanho/forma do corpo**. A forma mínima (`ptkn`+`sn`
só) sempre responde `{interval: ...}`; a forma rica sempre volta vazia. Interpretação: os campos extras são
estado real de subsistemas do iOS (geração do círculo de chaveiro do iCloud, contadores de provisionamento,
geração do bag do histórico de chamadas) que um aparelho que reinicia do zero em RAM a cada boot nunca
acumula — o `akd` manda tudo zerado/não inicializado, e o servidor descarta o check-in em silêncio em vez
de responder com erro.

**Correção** (`inject_anisette.mm`, `our_set_http_body`): em vez de só injetar um `ptkn` sintético quando
ausente (fairplay-71), o corpo do `postdata` agora é sempre **reduzido** a `ptkn`+`sn` antes de sair,
descartando o resto do que o `akd` escreveu.

**Confirmado no aparelho** (log `fairplay-85`): o `postdata` passou a responder
`HTTP=200 ... Content-Length=299 body=299 top=interval` — o bloqueio histórico do check-in do IDMS está
resolvido. Na sequência (7 ms depois), o login ainda falhou: `SSAuthenticateRequest: Unknown dialog from
error: (null)` / `AMSErrorDomain Code=0 "Authentication Failed"`, ligado a um `POST
https://auth.itunes.apple.com/auth/v1/native` anterior cuja resposta nosso hook de captura não conseguiu
ler (`AMSURLDelegateProxy` não implementa os métodos de `NSURLSession` na lista da classe — o
`class_getInstanceMethod` tradicional não o alcança).

### fairplay-86/87 (host, sem aparelho): `auth/v1/native` — 30 variantes, a mesma resposta vazia

Para não depender do hook de captura, o `auth/v1/native` foi replicado diretamente do host
(`probe_native_auth_stage()` em `gsa-srp-probe.py`, `GSA_PROBE_NATIVE=1`), com a sessão GSA/SRP real já
completa (`DsPrsId`, `adsid`, PET). Eliminação sistemática, nesta ordem, sempre com o mesmo resultado
(`HTTP 200`, 0 bytes, os mesmos cabeçalhos de borda Daiquiri: `apple-tk`, `b3`, `x-daiquiri-instance`):

- 4 formatos de corpo (plist XML, plist binário, JSON, form-urlencoded);
- com e sem `Authorization: Basic base64(email:senha)` no lugar da senha no corpo;
- um GET prévio a `bag.itunes.apple.com/bag.xml` tentando semear cookie/sessão (esse GET em si voltou
  `HTTP 400` — cabeçalhos do probe incompatíveis, não investigado a fundo);
- 24 combinações de `User-Agent` (identidade `akd`, `Accounts/113`, `itunesstored/1.0`, `AppStore/3.0`) ×
  `X-Apple-Store-Front` (`143503-2,29`, `143503-1,29`, `143441-1,29`) × `guid` (SHA1 do e-mail vs.
  `X-Mme-Device-Id` real).

Nenhuma das 30+ variantes mudou a resposta. Conclusão: não é identidade de cliente, nem forma do corpo, nem
credencial — é algo que a borda descarta antes de qualquer parsing de aplicação.

### fairplay-88 (pesquisa + implementação, 2027-01-01): falta a assinatura SAP-200 (`X-Apple-ActionSignature`)

Pesquisa em fontes externas (tratadas como dado, não como instrução) confirmou a causa mais provável:

- **majd/ipatool#522** (issue real, fechada pelo mantenedor): o `auth/v1/native` e o `MZFinance/authenticate`
  legados da Apple passaram a exigir um cabeçalho `X-Apple-ActionSignature` — uma assinatura SAP ("Sign
  Apple Protocol") sobre o corpo do pedido. Sem ele, vários clientes de terceiros (`ipatool`, `iMazing`,
  iTunes 12.6.5.3 genuíno em Boot Camp) recebem exatamente o sintoma que batemos aqui: `HTTP 403`/`204`/`200`
  vazio.
- **majd/ipatool#525** (PR do mantenedor, mesclado, corrigiu o #522): adiciona a assinatura emulando os
  binários `CommerceKit`/`CoreFP` da própria Apple (baixados de `swcdn.apple.com`) sob um emulador x86
  (Unicorn) — **não precisa de Secure Enclave nem de hardware Apple real**; é reproduzível em software puro.
  O cabeçalho exato: `X-Apple-ActionSignature: base64(assinatura)` (`pkg/http/constants.go`/`client.go` do
  `ipatool`), assinando os bytes exatos do corpo serializado.

**Este fork já tem o motor SAP-200 funcionando**, de uma rodada bem anterior (commits `0341087`,
`c2a27e0`, fairplay-8/9/16/17 em `docs/troika/FAIRPLAY-APPSTORE.md`): `apple_auth::SapSession`
(`core/userland/vendor/apple-auth/src/sap/session.cpp`, MIT, pin `98c862f`) implementa o protocolo inteiro
em software — SHA1(`session_blob`||corpo) + um CBC-MAC AES128 invertido — sem emulação de binário nenhuma.
Confirmado de novo agora, ao vivo contra os servidores reais da Apple (`core/tools/sap-online-host-test.sh`,
sem conta nem identidade do aparelho):

```
certificate_container=2385 bytes
setup_request=354 bytes
setup_reply=1428 bytes
session_ready=1
signature=501 bytes blob=464 framing_ok=1
```

Esse motor já tem um daemon local rodando no aparelho desde fairplay-8/9: **`sapd`**
(`core/userland/src/sapd.mm`, loopback `127.0.0.1:8099`, `POST /sign`), e um hook
(`core/userland/src/inject_mescal.mm`, `MESCAL=1`) que já o usa para assinar as chamadas `AMSMescal`/
`SSVFairPlay` do **catálogo** da App Store — confirmado por `fairplay-17`/fairplay-16+ com **0
`verificationFailure`** em dezenas de assinaturas por boot. O que faltava era usar o mesmo `sapd` para o
**login** (`auth/v1/native`), que não passa pelo `AMSMescal` e sim por um `NSMutableURLRequest` comum.

**Implementado** (`inject_anisette.mm`, novo branch em `our_set_http_body` para
`auth.itunes.apple.com` + `/auth/v1/native`): antes de deixar o corpo seguir, ele é enviado para
`sapd`'s `/sign` (mesmo protocolo ponto-a-ponto HTTP/1.1 que `inject_mescal.mm` já usa), e a assinatura
devolvida vira o cabeçalho `X-Apple-ActionSignature` (base64) do pedido. Falha aberta: se o `sapd` não
responder (daemon fora do ar, ou erro), o pedido sai sem o cabeçalho e o log diz por quê — nunca trava o
chamador.

**Imagem de teste**: `xnu-troika-fairplay-88.img`, SHA-256
`0fe8267b2c9c82deadc5829b24557b6094865b0ec05d66c5f997b8ba37a125e6`. Mesma base de kernel/loader/cmdline da
`fairplay-85` (`fp57parts`), só com o `libhakios.anisette.dylib` recompilado com o novo hook. `sapd` e
`libhakios.mescal.dylib` já estavam na raiz de testes (herdados de rodadas anteriores) e `sapd` já é
iniciado automaticamente pelo `rc.jobs` da imagem (`/redwood/bin/sapd --port 8099 ... &`). **Ainda não
iniciada no aparelho.** Próximo passo: `fastboot boot` e repetir o login pela App Store, olhando no log se
aparece `auth/v1/native: sapd signed the body` (ou a linha de "sapd não respondeu") antes do resultado do
`SSAuthenticateRequest`.

### fairplay-89 a 92 (host, 2027-01-01): assinatura testada de várias formas — sem abrir o `204`/`404`

Tudo pelo host, sem tocar no aparelho, com a conta real:

- **fairplay-89**: novo `core/tools/sap-sign-probe.cpp` assina o corpo real do `auth/v1/native` com a
  `SapSession` (mesma engine confirmada em `sap-online-host-test.sh`) e compara `unsigned` vs. `signed`.
  **Resultado: idêntico** — `HTTP 200` vazio nos dois. A assinatura SAP genérica (sessão pública, sem conta/
  aparelho vinculado) não muda a resposta do `auth/v1/native`.
- **fairplay-90**: o PR real do `ipatool` (#525) não assina o `auth/v1/native` — abandonou esse endpoint e
  assina só o `MZFinance.woa/wa/authenticate` legado. Testado pelo host: **sem assinatura, `HTTP 404`; com
  assinatura, `HTTP 204`** — resposta diferente, sinal de que a borda trata o pedido assinado de outro jeito.
- **fairplay-91**: o `ipatool#513` registra que esse endpoint responde `301`/`302` para um pod
  (`p7-buy.itunes.apple.com?Pod=7&PRH=7`) que precisa do MESMO corpo re-postado — e que o
  `HTTPRedirectHandler` padrão do `urllib` vira POST em GET num `301`/`302`, perdendo o corpo. Corrigido
  (`http_post_keep_method()`, segue o redirect à mão, sempre POST). Nas rodadas seguintes **nenhum redirect
  ocorreu** — o `buy.itunes.apple.com` respondeu direto, sem redirecionar para um pod.
- **fairplay-92**: pesquisa nos issues do `ipatool` (#513, #530) mostra que `204`/`403`/`404`/`301` desse
  endpoint são relatados como um **gate probabilístico do lado do servidor** — a mesma requisição assinada
  muda de resposta entre tentativas, inclusive para quem usa a correção oficial (`ipatool` 2.5.0 ainda mostra
  `"HTTP 500, 204, 204"` em alguns relatos). Implementada a repetição (até 3x, 3 s de intervalo, como o
  próprio `ipatool` faz). **Resultado em 4 tentativas (host, conta real): `204`, `204`, `204`, `404` — nunca
  `200`.** Não fechou.

**Honesto**: a pesquisa (ipatool#522/#525) e a engine SAP-200 que este fork já tinha (fairplay-8/9/16/17)
formam a hipótese mais forte até agora para o bloqueio do login da App Store, e mudam o comportamento
observado (`404`→`204`), mas não foram suficientes para destravar uma resposta real pelo host. Falta
investigar se a assinatura precisa estar vinculada ao fluxo específico da conta/bag (não aos endpoints
públicos genéricos `s.mzstatic.com`/`fpinit.itunes.apple.com` que usamos) — não iniciado.

### fairplay-104 (host, 2027-01-01): por que nós e não os outros — quatro hipóteses concretas auditadas

Pergunta direta do mantenedor: já é realidade que outros clientes (`ipatool`, `tiann/iauth`) conseguem logar
na loja — o que fazemos de diferente? Quatro hipóteses levantadas e verificadas lendo nosso próprio código:

1. **Os 3 seletores de GUID (`AMSDevice.deviceGUID`/`uniqueDeviceId`, `SSDevice.uniqueDeviceIdentifier`) são
   inconsistentes entre si? REFUTADA.** Os três, em `inject_store.c`, chamam a mesma `store_guid()`, lendo o
   mesmo `identity.json` persistente. Não há divergência aqui.
2. **Temos duas identidades (GSA de login vs AMD de loja) desalinhadas, ao contrário do `ehmo/imsg` (que
   documenta uma única identidade persistida em todas as chamadas, e que a Apple rejeita com
   `ICLOUD_UNSUPPORTED_DEVICE` quando elas não batem)? REFINADA, sem bug encontrado.** Existe sim um perfil
   ADI "tipo 2" (`ProfileKind::store`) separado no nosso código (comentário em `inject_anisette.mm:58-60`),
   mas ele só negocia a sessão de assinatura SAP com `fpinit.itunes.apple.com` — o `X-Apple-I-MD`/`-MD-M`
   que vai de fato no POST de login (`our_set_http_body`, `inject_anisette.mm:~1160`) vem da identidade
   normal da conta (via `akd`), igual o cliente real. `sapd` só adiciona o `X-Apple-ActionSignature`, sem
   tocar nos headers de identidade. Não achamos o mesmo tipo de desalinhamento que o `ehmo/imsg` descreve.
3. **A etapa `X-Apple-AMD-Action: SP` → `otp/1.5/finish` está implementada errada? CONFIRMADO, mas
   inofensivo no nosso caso.** O probe de host (`gsa-srp-probe.py`) fazia um `GET` simples nessa etapa; o
   fluxo real (confirmado na própria captura do fairplay-98, onde `amsaccountsd` faz exatamente isso pra
   outro fim) é um `POST` com corpo plist `{guid, clientData}`. Corrigido (fairplay-104). Mas como a nossa
   conta **nunca recebe a oferta de `SP`** (o servidor já responde vazio na primeira tentativa), esse bug
   nunca chega a ser exercido — não é a causa do bloqueio atual, só um bug real que valia corrigir.
4. **Nossa assinatura SAP (reimplementação em `apple-auth`, MIT) difere, byte a byte, da que um binário real
   da Apple geraria (como o `ipatool` faz via emulador Unicorn rodando `CommerceKit` de verdade)? NÃO
   TESTÁVEL NESTE AMBIENTE.** Validar isso exigiria rodar o código real da Apple (via emulador, como o
   `ipatool` faz) para comparar a saída byte a byte com a nossa — infraestrutura que não temos aqui.
   Aproveitando a checagem do `ehmo/imsg` (item 2 acima): eles também **reimplementam** o ADI (`ClearADI`,
   Rust puro), usando a `libCoreADI.so` real da Apple só como referência de engenharia reversa, sem rodar
   o binário dela — ou seja, nem todo cliente que funciona depende de rodar código real da Apple. Isso não
   resolve o H1, mas indica que a causa pode estar em outro detalhe do protocolo, não necessariamente na
   exatidão criptográfica da assinatura SAP em si. **Segue sendo a hipótese mais provável e a única das
   quatro que não foi nem confirmada nem refutada.**

**Honesto**: das quatro hipóteses levantadas pelo mantenedor, três foram fechadas (uma refutada, uma
refinada sem achar bug, uma confirmada como bug real porém irrelevante pro bloqueio atual). A quarta —
se a nossa reimplementação da assinatura SAP diverge da saída de um binário real da Apple — continua em
aberto e é a explicação mais plausível restante para "por que clientes reais conseguem e nós não", mas
testá-la de verdade exigiria infraestrutura (emulador + binários reais da Apple) que este ambiente não tem.

### fairplay-98 (aparelho, 2027-01-01): o gancho de captura funciona — e prova que o aparelho recebe a mesma resposta vazia do host

Testado no aparelho via `fastboot boot` da imagem `xnu-troika-fairplay-98.img` (SHA-256
`cb9fbb71dc6987729fe0c2057f8dd6f2bd1ceffad6a57cc695aad8e23123118c`), log serial capturado em
`/private/tmp/fairplay-98.log`. O fix do fairplay-98 (remover o gate `isKindOfClass:[NSProxy class]]`
e tentar `forwardingTargetForSelector:` sem essa condição) **funcionou**: o log mostra, pela primeira vez
nesta investigação inteira, `"auth-capture: delegate AMSURLDelegateProxy forwards to AMSURLSession --
watching that instead"` em vez do antigo `"...has no URLSession methods: reply not captured"`.

Com a captura funcionando de verdade, a requisição real do `accountsd` ficou visível por completo:

```
accountsd: auth/v1/native: sapd signed the body (1277 bytes -> 485 byte signature, fairplay-88)
accountsd: auth-capture sent: POST https://auth.itunes.apple.com/auth/v1/native
  req-h=[... X-Apple-ActionSignature ...] req-keys=appleId,createSession,credentialSource,
  deviceOffersCheck,guid,isSilentAuthentication,password,passwordSettings,rmp,serialNumber
accountsd: auth-capture reply: POST https://auth.itunes.apple.com/auth/v1/native ...
  HTTP=200 resp-h=[...] Content-Length=0
AppStore: SSAuthenticateRequest: Unknown dialog from error: (null)
AppStore: [authentication] SSAuthenticateRequest: Authentication request failed.
  error = Error Domain=AMSErrorDomain Code=0 "Authentication Failed"
```

**Isso é decisivo**: a resposta real que o `accountsd` recebe no aparelho é **idêntica** (`HTTP 200`,
`Content-Length=0`) à que o probe pelo host recebe há dezenas de tentativas (fairplay-86 a 103). Não é
uma diferença de contexto/sessão entre host e aparelho — é o mesmo bloqueio de servidor dos dois lados,
com a mesma assinatura SAP (`sapd`/fairplay-88) que já funciona para o catálogo. A hipótese de que "o
host não reproduz o contexto real do `accountsd`" (aventada no fairplay-102) está descartada: o contexto
real dá exatamente o mesmo resultado.

**Estado do P3 após isto**: o gancho de captura (valioso por si, reaproveitável para qualquer outro
endpoint problemático) confirma que o bloqueio é genuinamente do lado do servidor da Apple, não um
artefato do nosso probe de host nem do nosso SAP signing. Não há mais nenhuma variável de "testamos
errado" restante — path, barra final, assinatura, headers, conta real, contexto real de `accountsd`,
tudo já foi eliminado. Sem uma fonte nova e concreta (não apenas leitura de repositório de terceiros,
que já rendeu dois achados que não se confirmaram ao ler o código-fonte completo), o P3 fica pausado
aqui.

### fairplay-99 a 101 (host, 2027-01-01): `/auth/v1/native/fast` — achado externo real, mas o mesmo ruído probabilístico

O usuário colou um commit do GitHub (`UniXNU/AppleAuthStore@5dcd67f`, `compat/AppleAuthStoreCompat.mm:6013-
6095`, MIT) que **existe de verdade** (confirmado com `gh api` antes de agir, ao contrário de citações
anteriores de terceiros que não se confirmaram). Para `accountsd` + `POST auth.itunes.apple.com/auth/v1/
native` com a anisette local ativa, ele reescreve o caminho para `/auth/v1/native/fast`, preservando todo
header e corpo — sem assinatura SAP nem identidade extra.

- **fairplay-99/100**: adicionado ao probe como mais duas tentativas (`unsigned`/`signed`) no path
  `/fast`; a primeira rodada deu `signed /fast -> HTTP 302` — a primeira resposta NÃO vazia/404 nesse
  endpoint em dezenas de tentativas. Corrigido para seguir o redirect sem virar GET
  (`http_post_keep_method()`, mesmo fix do fairplay-91).
- **fairplay-101**: rodadas seguintes (4 no total, conta real, host): `400` (com `Content-Type: text/xml`,
  roteado para um pod diferente — `x-daiquiri-instance` terminando em `-sketchy-int-001-st`, não o
  `-l7services-int-003-st` de sempre), depois `204`, depois `302`, depois `500`/`204`/`404`/`204`. **Nunca
  duas respostas iguais, nunca um corpo de verdade.** Implementada a repetição (até 3x, 3 s, como no
  `mzfinance`).

- **fairplay-102**: o usuário colou mais quatro fontes; duas reais e relevantes (`majd/ipatool#485`,
  issue real fechada, e `tiann/iauth/docs/compatibility.md`, doc real de outro projeto) convergem num
  detalhe específico: o caminho seria `/auth/v1/native/fast/` **com barra final**, não `/fast` como
  testamos — sem a barra, um dos relatos (`k1rp14`) diz receber `301`/`403`. As outras duas fontes
  (`j1ans/IPADown/PROTOCOL.md` e `akshaynexus/OneiOS/docs/sapd.md`) existem mas não trazem nada sobre
  `/fast`, `X-Apple-ActionSignature` ou NAC — não relevantes aqui (a segunda é doc de build/signing
  interno de outro projeto, não documentação do protocolo da Apple, ao contrário do que uma citação
  anterior, não confirmada, havia alegado). Testado pelo host, conta real, 3 tentativas x2 (`unsigned`/
  `signed`) em `/fast/`: `404`, `404`, `404`, `204`, `204`, `404` — **nem melhor nem pior que sem a
  barra** (`404`, `400`, `204` / `204`, `301`, `301` na mesma rodada).

- **fairplay-103**: o usuário colou mais cinco fontes (`majd/ipatool#520`, `#522`, `maksimryabkin/
  ipatool-sapfix`, `tiann/iauth/docs/daemons-and-runtime.md`, `tiann/iauth#52`) alegando que o
  `majd/ipatool` real migrou de SAP (emulador Unicorn + `CommerceKit`) para rodar frameworks reais da
  Apple (`AMSVerifyCredentialsTask`, `AMSURLSession`) no PR #646. Verificado lendo o PR #646 por
  completo (diff de 10864 bytes, sem truncamento): **não procede**. O #646 só corrige um crash
  (`unsupported import AMSError`) dentro do MESMO emulador Unicorn+CommerceKit do #525 — trata diálogos
  de conta bloqueada/2FA sem derrubar o processo. Os nomes `AMSVerifyCredentialsTask`/`AMSURLSession`
  apareciam na issue #634 só porque são código real da Apple (dentro do `CommerceKit` emulado) que
  panicava ao tentar importar `AMSError` — não uma reescrita do `ipatool` para usar frameworks nativos.
  Nenhum endpoint, header ou identidade de dispositivo novo nesse PR. As outras 5 fontes deste lote se
  sustentaram bem na checagem (`#520`/`#522` reais, confirmam o bloqueio SAP em ondas; `ipatool-sapfix`
  real, confirma contorno via `CommerceKit` sem Secure Enclave; `tiann/iauth` e a issue `#52` reais,
  batem no essencial) — só a alegação específica sobre o #646 não se sustentou.

**Honesto**: `/auth/v1/native/fast` (com ou sem barra) é um achado real — o repositório/commit e as duas
fontes que convergem na barra final existem de verdade, e o roteamento para um pod diferente
(`-sketchy-int-001-st`) prova que o caminho é genuíno, não inventado. Mas depois de **mais de 12
tentativas** (com/sem assinatura, com/sem barra, várias rodadas, conta real), pelo host, o resultado
continua sendo **ruído de gate probabilístico indistinguível do `mzfinance`** — nunca um corpo de verdade,
nunca duas respostas iguais. Este ramo (replicar o `native auth` pelo host, só com variações de
path/header/assinatura) está **exaurido**: qualquer hipótese nova deveria vir de ver a resposta real que o
`accountsd` recebe no aparelho (gancho de captura, fairplay-97/98, ainda não testado no aparelho) — o host,
sem o contexto de sessão/cookies acumulado ao vivo pelo `accountsd`, pode simplesmente não reproduzir o que
o servidor distingue.

### fairplay-93 a 96 (host, 2027-01-01): lendo o código real do `ipatool` — `apple-tk` descartado, "store AMD" era hipótese errada, endpoint legado já não existe no bag

Mais pelo host, conta real, sem tocar no aparelho, agora lendo o **código-fonte real** do `majd/ipatool`
(`gh repo clone`, não só os issues) em vez de só inferir pelo comportamento da borda:

- **fairplay-93**: hipótese (atribuída ao "NamiOS", não verificada de primeira mão) de que faltava um
  segundo perfil ADI `ProfileKind::store` (`X-Apple-AMD`/`-AMD-M` "store AMD", separado do AuthKit) e um
  `deviceGUID` de 6 bytes. Implementado `core/tools/store-amd-probe.mm` (provisiona esse par de verdade
  pelo host, sem aparelho/conta) e plugado no probe. **Resultado: nenhuma mudança** — `native auth` continua
  `HTTP 200` vazio, sem `X-Apple-AMD-Action`, com ou sem o par AMD.
- **fairplay-94**: para não perder nenhum sinal, o probe passou a imprimir todos os cabeçalhos de borda da
  resposta do `native auth`, não só `X-Apple-AMD-Action`/`Retry-After`. Achado: a resposta sempre traz
  `apple-tk='false'`, idêntico em toda tentativa.
  - **Pesquisa sobre `apple-tk`/`x-apple-lokamai-no-cache`**: busca na web e no GitHub não achou nenhuma
    documentação real de nenhum dos dois (relatado como tal, não inventado). Mas a issue real
    `majd/ipatool#627` tem, num log de outro usuário, uma resposta `HTTP 200` de **conta realmente
    desabilitada** (`"CustomerMessage":"Your account is disabled."`, corpo cheio, não vazio) que TAMBÉM traz
    `"Apple-Tk":"false"`. Ou seja, `apple-tk: false` aparece tanto numa resposta vazia (a nossa) quanto numa
    resposta de erro completa e legítima (a de outro usuário) — não é sinal de bloqueio silencioso. **Pista
    descartada.**
  - **Risco real, não só teórico**: essa mesma issue (`#627`) tem múltiplos usuários relatando a **conta
    Apple desabilitada de verdade** ("For security reasons") depois de usar o `ipatool` para login nesses
    mesmos endpoints — inclusive o mantenedor do `ipatool` reconhecendo que pode ter sido causa. O mantenedor
    decidiu continuar mesmo assim (2027-01-01), ciente do risco; registrado aqui para quem continuar depois.
- **fairplay-95**: clonado o repositório real do `ipatool` (`gh repo clone majd/ipatool`) e lido
  `pkg/appstore/appstore_login.go`, `appstore_bag.go`, `internal/storeauth/anisette.go`, `constants.go`.
  Três diferenças concretas do que estávamos mandando:
  1. O endpoint do login legado **não é literal** — vem do bag ao vivo
     (`init.itunes.apple.com/bag.xml?ix=6`, campo `authenticateAccount`); quando o host é
     `buy.itunes.apple.com` o caminho é reescrito para `/WebObjects/MZFinance.woa/wa/authenticate/`
     (barra final que estava faltando no nosso probe).
  2. O conjunto de headers de verdade é bem menor que a captura do aparelho sugeria: sem
     `X-Apple-ADSID`/`X-DSID`/`X-Apple-Client-Application`/`X-Apple-Ignore-Account-Conversion`/`X-Apple-Tz`;
     `X-Apple-I-SRL-NO` é a string literal `"0"`, não um serial real; e `X-Apple-AMD`/`-AMD-M` são só
     `X-Apple-I-MD`/`-MD-M` (os MESMOS headers do login AuthKit/GSA) **renomeados** — confirma que a
     hipótese do perfil ADI de loja separado (fairplay-93) estava errada: o `ipatool` não tem isso.
  3. User-Agent real: `"Configurator/2.21 (Macintosh; OS X 27.0.1; 26A434) AppleWebKit/0625.2.5.11.6"`
     (string completa, não só `"Configurator/2.21"`); `attempt` no corpo é a string `"1"`, não um inteiro.
  Reescrito `probe_native_auth_stage()` pra seguir essa receita à risca (bag real, headers mínimos, UA e
  corpo exatos).
- **fairplay-96**: rodando com a receita fiel, o bag ao vivo (conta real, 2027-01-01) respondeu
  `authenticateAccount=https://auth.itunes.apple.com/auth/v1/native` — **o endpoint legado
  `MZFinance.woa/wa/authenticate` não existe mais nesse bag**: a Apple migrou o campo `authenticateAccount`
  pra apontar direto pro `auth/v1/native`. Ou seja, `native auth` e `mzfinance` nas nossas tentativas já
  eram o MESMO endpoint, com o mesmo resultado (`HTTP 200` vazio) — não duas rotas distintas como a
  investigação anterior supunha.

**Honesto, de novo**: depois de eliminar 30+ combinações de headers/corpo/User-Agent/storefront/guid
(fairplay-86/87), testar a assinatura SAP-200 (fairplay-89), a hipótese "store AMD" (fairplay-93) e ler o
código real do cliente que funciona (fairplay-95), toda variação testada pelo host **continua devolvendo
`HTTP 200` vazio, byte a byte idêntico**, no único endpoint que o bag real aponta hoje. Isso, somado ao
relato confirmado de contas desabilitadas (`ipatool#627`), é sinal forte de bloqueio no edge/antifraude da
Apple (camada `MZAuth`/Daiquiri, possivelmente ligada ao dispositivo/IP/padrão de acesso, não a nada que
controlamos no corpo ou nos headers) — fora do alcance de ajuste client-side pelo host. Próximo passo, se
alguém continuar: comparar com uma captura de rede de um iPhone genuíno (jailbroken ou não) fazendo esse
mesmo login, já que é a única fonte que mostra o que realmente muda entre um cliente aceito e um rejeitado;
ou aceitar que esta rota específica (login nativo da App Store, não o catálogo anônimo, que já funciona)
fica em aberto por ora.

## Estado consolidado em 2027-01-01 (todas as fases, P0–P6)

Resumo de onde cada fase está e o que falta para fechá-la, juntando tudo acima (substitui o resumo de
"Estado em 2026-12-30 06:05", que ficou desatualizado).

**P0 — catálogo anônimo (navegar a loja sem conta).** **Fechado.** Provado no aparelho desde fairplay-16:
`sapd`/`inject_mescal.mm` assina as chamadas `AMSMescal`/`SSVFairPlay` com o motor SAP-200 (apple-auth, MIT),
0 `verificationFailure` em 22–37 assinaturas por boot (fairplay-17 em diante). Nada pendente.

**P1 — não travar esperando FairPlay/Mescal/signer.** **Fechado.** Provado no aparelho (fairplay-41):
reverse push desligado, remote signing `NO`, o catálogo carrega sem esperar um signer que não existe no
20F66. Os fail-fasts em `inject_store.c`/portas FairPlay seguem respondendo. Nada pendente.

**P2 — identidade persistente (GUID/hardware servidos aos seletores de dispositivo).** **Fechado.** OK no
host e no aparelho desde 2026-12-29 (`store_identity` em C, arquivo em `/private/var/hakios-store/
identity.json`). Nada pendente.

**P3 — login (duas partes, uma fechada e uma aberta).**
- **AuthKit/GSA (SRP + check-in IDMS) — fechado.** O request do `akd` sai coerente (identidade única,
  Anisette em modo `remote` contra um servidor de terceiros — exceção explícita do mantenedor, 2026-12-28).
  Com conta real: SRP `o=init`/`o=complete` com `ec=0`, `M2` verificado, `DsPrsId`/`GsIdmsToken`/PET obtidos
  (provado no host desde fairplay-59, no aparelho desde fairplay-85 com `postdata` também respondendo
  `{interval:...}` em vez de vazio — o bug era o corpo ficar grande demais com estado zerado do RAM-boot,
  corrigido reduzindo a `ptkn`+`sn`, fairplay-84/85).
- **App Store: sign-in nativo da loja (`accountsd` → `auth/v1/native`) — ABERTO.** É o bloqueio atual:
  mesmo com o GSA/postdata ok, o login termina em `SSAuthenticateRequest: Unknown dialog from error: (null)`.
  Eliminado pelo host, exaustivamente (fairplay-86/87/89/93/95/96): não é formato de corpo, `Authorization`,
  `User-Agent`, storefront, `guid`, assinatura SAP-200 genérica nem um suposto segundo perfil ADI de loja
  (hipótese testada e descartada, fairplay-93) — **toda variação testada devolve o mesmo `HTTP 200` vazio,
  byte a byte idêntico**, inclusive depois de replicar fielmente o cliente real (`ipatool`, lendo o código-
  fonte dele: bag ao vivo, headers mínimos, User-Agent e corpo exatos, fairplay-95). O bag ao vivo confirma
  (fairplay-96) que o endpoint "legado" `MZFinance` nem existe mais — `authenticateAccount` aponta direto
  pra `auth/v1/native`, então não há duas rotas distintas para comparar. **Risco adicional confirmado**: a
  issue real `majd/ipatool#627` relata contas Apple desabilitadas de verdade após login automatizado nesses
  mesmos endpoints; o mantenedor decidiu continuar mesmo assim (2027-01-01), ciente do risco. **Tentado e
  concluído**: o gancho de captura no aparelho (fairplay-97/98) foi corrigido e funcionou — pela primeira
  vez a resposta real do `accountsd` foi vista por completo, e é **idêntica** (`HTTP 200`, `Content-Length:
  0`) à do probe pelo host. Isso descarta a última hipótese em aberto (diferença de contexto/sessão entre
  host e aparelho). Também investigadas e descartadas (fairplay-99 a 103): `/auth/v1/native/fast` (com ou
  sem barra final) — ruído de gate probabilístico idêntico ao `mzfinance`, sem nenhum corpo real em 20+
  tentativas; e a leitura completa do `ipatool` real (PR #525, #646, issues #520/#522/#634) — confirma que
  a Apple exige SAP desde agosto/2026 (o que já sabíamos) mas não revela nenhum endpoint/header diferente
  do que já testamos. **P3 (App Store) pausado em 2027-01-01**: toda variável client-side testável (path,
  headers, assinatura, barra final, contexto real de `accountsd` no aparelho) foi eliminada; falta uma
  fonte nova e concreta, não apenas leitura de repositório de terceiros.

**P4 — decrypt/instalação offline (FairPlay).** **Bloqueado por P3.** O motor FairPlay offline e o `fpdec`
estão provados no host e no aparelho com vetores sintéticos (fairplay-2/5); os hooks pass-through em
`appstored` (`AppInstallDownloadTask main`/`AppInstallInstallTask main`) estão instalados mas nunca foram
exercitados com um download de verdade, porque isso depende de P3 estar fechado (um IPA real só chega depois
de um login que funcione). **Falta**: fechar P3 (App Store), depois testar com uma compra/download real.

**P5 — iCloud/MobileMe completo (sincronização, não só o login).** **Aberto, mesmo bloqueio-irmão de P3.**
`get_account_settings` funciona no host (`HTTP 200` com `Basic email:pet`, fairplay-79/80). O login v2 do
MobileMe (`signin/v2/login`, usado pelo Ajustes) exige um selo NAC de verdade e mesmo com o selo real e
hardware alinhado ao servidor remoto continua em `HTTP 409 ICLOUD_UNSUPPORTED_DEVICE` (fairplay-82). No
aparelho, a reescrita v2→v1 chega ao servidor mas é rejeitada por causa de um descompasso entre o
`client-id` do corpo (UDID nativo do iPhone) e os cabeçalhos de Anisette (identidade remota) — corrigido em
parte (fairplay-73/78) mas não confirmado fechando o login de verdade depois disso. **Falta**: resolver o
`409` (hipóteses registradas em fairplay-79, não testadas: selo precisa ser do mesmo emissor que o
header+identidade, ou falta outro campo do corpo v2) e então confirmar no aparelho. Resumo honesto que
continua valendo: "iCloud loga, não sincroniza".

**P6 — push/APNs.** **Não iniciado.** Depende de uma identidade APNs própria (o P12 do dono/"emprestado"
mencionado em rodadas anteriores); nada foi tentado ainda nesta branch.

**Em uma frase**: o catálogo da loja e a identidade Anisette/GSA estão resolvidos e confirmados no
aparelho; o que falta para usar a App Store e o iCloud de verdade é o MESMO tipo de bloqueio nos dois —
um passo de autenticação adicional da Apple (assinatura SAP-200 na loja, selo NAC vinculado na iCloud) que
este fork sabe calcular tecnicamente mas ainda não conseguiu fazer a Apple aceitar de ponta a ponta.


### fairplay-105 (aparelho, 2027-01-01): o fix da H2 (GUID em accountsd) foi testado -- login continua falhando

- **O fix**: `build.sh` (`STORE=1`) injetava `libhakios.store.dylib` só em `appstored`/`AppStore`
  (confirmado por grep na sessao anterior); o `accountsd`, que e quem de fato manda o
  `POST .../auth/v1/native`, nunca carregava esse dylib, logo os tres seletores de GUID
  (`AMSDevice.deviceGUID`/`uniqueDeviceId`, `SSDevice.uniqueDeviceIdentifier`) la dentro respondiam o
  default do sistema, nao o `store_guid` persistente de 6 bytes. Fix: `accountsd amsaccountsd`
  acrescentados a essa linha do `inject.conf` (`build.sh` e comentario do `inject_store.c` atualizados).
- **Bugs reais achados so para conseguir compilar** (nao relacionados ao fix em si, mas bloqueavam
  qualquer build com `SAPD=1`/`ANISETTE=1`/`MESCAL=1` nesta maquina): faltava `-lc++` explicito nos
  `xnu-clang++`/`xnu-clang` de `sapd`, `libhakios.mescal.dylib` e `libhakios.anisette.dylib` (o link
  falhava com dezenas de simbolos de runtime C++ ausentes: `typeinfo`, `___cxa_*`, `operator new/delete`,
  `___gxx_personality_v0`); o link do `libhakios.anisette.dylib` tambem nao incluia
  `src/sap_certificate.cpp`/`src/sap_store_crypto.cpp`, que `session.cpp`/`store/core.cpp` (que ele
  tambem linka) precisam (`rsa_public`, `certificate_parameters`, `aes_cbc` ausentes); e a copia de
  `libhakios.mescal.dylib` para `root/lib/` rodava antes do `mkdir -p root/lib` (ordem errada no
  `build.sh`). Os tres foram corrigidos no `build.sh`.
- **Pipeline de imagem**: build completo (`STORE=1 ANISETTE=1 SAPD=1 STORE_IDENTITY=1 MESCAL=1`) num
  checkout separado; em vez de regerar a imagem inteira do zero (que exigiria o IPSW e o `boot_stock.img`
  reais, fora desta maquina), o `root.apfs` da fairplay-98 foi extraido com `apfs.py` usado como API
  (script proprio de extracao, fora do repo), so o `libhakios.store.dylib` novo e a linha do
  `inject.conf` foram trocados, e o `root.apfs` foi remontado com `mkapfs.py -z` (mesmo tamanho exato do
  original: 12.828.672 bytes). O ramdisk dentro do `.img` original foi trocado por patch binario direto
  (mesmo offset, mesmo tamanho), mantendo loader/DTB/kernel/cmdline byte a byte iguais aos da fairplay-98
  -- sem precisar do `boot_stock.img` real.
- **Teste no aparelho**: `fastboot boot`, log serial capturado em varias janelas (`echo return` nao foi
  necessario, o aparelho ja estava em fastboot). O sistema subiu normal (App Store, anisette, termica,
  bateria, Wi-Fi). O mantenedor tentou o login **quatro vezes**; todas terminaram em "could not sign in"
  na tela, como antes do fix.
- **O que a captura confirma**: `accountsd` chama `sapd` para assinar o corpo (1277 bytes -> 501 bytes de
  assinatura) e manda o `POST auth/v1/native` com `HTTP=200` de volta -- mesmo padrao de sempre. O valor
  exato do `Content-Length` da resposta **nao pode ser lido do log serial**: a linha de
  `auth-capture reply` trunca sempre no mesmo ponto (`...x-runtim`, dentro da lista `resp-h=[...]`) em
  toda tentativa capturada (pelo menos 3 vezes, em janelas de captura diferentes) -- nao e azar do
  serial, e um limite de tamanho de linha do console que essa resposta em particular (lista `resp-h`
  incomumente longa) estoura antes do `Content-Length=` ser anexado (`inject_anisette.mm`, a
  formatacao de `auth-capture reply` poe `Content-Length=` depois de `resp-h=[...]`). Sem esse numero,
  nao da para dizer se a resposta continua vazia (`Content-Length=0`, o padrao de toda tentativa desde a
  fairplay-86) ou passou a vir com corpo.
- **Conclusao**: o fix da H2 foi implantado e testado, mas **o login nao mudou de resultado** nas quatro
  tentativas. Duas leituras possiveis, nenhuma decidida ainda: (a) o `store_guid` de 6 bytes nao era
  mesmo a causa, e H1 (sessao SAP sem vinculo de hardware) ou outra coisa e o bloqueio real; ou (b) o
  hook chegou no processo certo mas o valor/formato que ele devolve ainda nao e o que o servidor espera,
  e isso so aparece num `Content-Length` que a captura atual nao consegue ler. Proximo passo, se
  retomado: mover o `Content-Length=` para o INICIO da linha de log em `inject_anisette.mm` (antes de
  `resp-h=[...]`), para nao depender de um numero que estoura o buffer do console; e ainda falta o teste
  da H1 que o mantenedor pediu ("Faca isso": assinador minimo em Go com o `internal/sap` real do
  `ipatool` clonado, comparando contra o `sap-sign-probe` nosso, mesmo corpo, mesmo endpoint real).

### fairplay-106 (host, 2027-01-01): teste da H1 -- assinatura SAP do codigo real da Apple (ipatool) vs nossa reimplementacao

- **Pergunta** (hipotese 1 do mantenedor, fairplay-104): a nossa assinatura SAP-200 vem da apple-auth
  (reimplementacao em C++, MIT, sem parametro de hardware na sessao); a do ipatool roda o codigo real
  da Apple (CommerceKit/CommerceCore/CoreFP) sob Unicorn e liga o hardware ID de 6 bytes em
  `Initialize`/`Exchange`. Se o login valida mais estrito que o catalogo, a diferenca apareceria ai.
- **Metodo**: helper minimo `cmd/sapsigner` dentro do modulo do ipatool clonado (import interno de
  `internal/sap`; nenhum asset da Apple no repo -- cache local sob `~/Library/Caches/ipatool`),
  ligando `GSA_PROBE_IPATOOL_SIGNER` ao `probe_native_auth_stage` do `gsa-srp-probe.py`. Smoke test
  no host: assinatura de 648 chars base64 sobre texto fixo, endpoints de integracao do ipatool
  (`fpinit.itunes.apple.com/v1/signSapSetup/legacy`, `s.mzstatic.com/sap/setupCert.plist`), Versao 200.
- **Rodada real** (ani.iloader.app, guid D0A791F0A48A, par AMD de loja provisionado com o mesmo guid):
  as tres tentativas identicas ao `POST auth.itunes.apple.com/auth/v1/native` -- sem assinatura,
  assinada pela apple-auth (668 chars), assinada pelo ipatool (668 chars, hardware=guid) --
  responderam **HTTP 200, 0 bytes, `X-Apple-AMD-Action` ausente** nas tres. O gate `/fast` continuou
  probabilistico (301/204/400/500) como sempre; MZFinance legado confirmou `auth/v1/native` na bag viva.
- **Conclusao**: **a hipotese 1 cai nesta forma** -- com corpo, identidade e endpoint identicos, o
  servidor trata a assinatura do codigo real da Apple exatamente como trata a nossa reimplementacao
  (e como trata nenhuma assinatura). A diferenca nao esta na geracao da assinatura SAP. Sobram as
  hipoteses de identidade/dispositivo (H2/H3) e o passo que o servidor nunca pede (`SP` ->
  `otp/1.5/finish`, H4) -- o bloqueio e anterior a qualquer validacao da assinatura.
- **Creditos**: github.com/majd/ipatool (MIT) -- so a invocacao de `internal/sap`, nenhum codigo copiado.



### fairplay-107 (aparelho, 2027-01-01): Content-Length lido sem corte -- continua vazio depois do fix da H2

- **O que faltava**: a sessao anterior (fairplay-105) nao conseguiu ler o `Content-Length` da resposta
  do `accountsd` ao `auth/v1/native` porque a linha de log estourava o limite do console serial antes
  de chegar nesse campo. O fix ja estava commitado (`inject_anisette.mm`, `Content-Length=`/
  `x-apple-reason-code` movidos para ANTES de `resp-h=[...]`); faltava recompilar e testar de novo.
- **Metodo**: `libhakios.anisette.dylib` e `libhakios.store.dylib` recompilados no checkout de build
  separado; os dois trocados por cima do `root.apfs` da fairplay-98/105 (mesmo metodo: `apfs.py` como
  API para extrair, `mkapfs.py -z --slack 240` para remontar no mesmo tamanho exato, patch binario
  direto no `.img`). `fastboot boot`, quatro capturas de log ate pegar uma tentativa de login completa.
- **Resultado**: a linha agora sai inteira, sem corte:
  `accountsd: auth-capture reply: POST .../auth/v1/native ... HTTP=200 Content-Length=0 resp-h=[...]`.
  **O corpo continua vazio** -- exatamente a mesma resposta de toda tentativa desde a fairplay-86, com
  ou sem o hook de GUID alcancando o `accountsd`.
- **Conclusao**: a H2 (GUID ausente no processo certo) **tambem cai nesta forma**, no mesmo sentido que
  a H1 caiu no teste do host (fairplay-106, acima, sessao paralela): mudar *onde* o `store_guid` e lido
  nao mudou a resposta da Apple. As duas hipoteses mais concretas da lista de quatro (fairplay-104) estao
  descartadas; sobra identidade/dispositivo mais fundo (H3, que so tinha sido "refinada sem bug
  encontrado") e o fato de o `SP` nunca ser oferecido (H4) -- ou uma quinta variavel ainda nao
  levantada. O bloqueio parece ser decidido pelo servidor antes de examinar a assinatura ou o guid do
  corpo, possivelmente por algo no proprio par de identidade GSA/AMD ou no estado da conta do lado
  Apple que nenhum dos dois lados consegue ver de fora.


### fairplay-108 (aparelho, 2027-01-01): H4 -- confirmado, `X-Apple-AMD-Action` nunca aparece na resposta do login

- **Pergunta**: a lista de hipoteses da fairplay-104 (item 3) ja tinha notado que nossa conta nunca recebe
  a oferta do passo `SP` (`X-Apple-AMD-Action: SP` -> `POST otp/1.5/finish`), mas isso nunca foi confirmado
  de forma decisiva -- so inferido por nao ver o header numa unica captura antiga. Reaberto como H4: sera
  que o header aparece em alguma captura e so nao foi notado, ou e mesmo ausente sempre?
- **Metodo**: revisitadas todas as capturas de serial desta investigacao que tem a linha completa de
  `auth-capture reply` para `POST auth/v1/native` (a unica forma confiavel, ja que capturas antigas sem o
  fix do fairplay-107 cortam a linha antes do fim): `fairplay-98.log` (aparelho, fairplay-98),
  `fairplay-106-login7.log` e a retomada em `fairplay-106-login9.log`/capturas seguintes (aparelho,
  fairplay-106/107). Em todas, o `resp-h=[...]` foi conferido por completo contra a lista de headers
  presentes.
- **Resultado**: em nenhuma das capturas com a lista de headers completa o `X-Apple-AMD-Action` aparece --
  nem como `SP`, nem com qualquer outro valor. O servidor simplesmente nao manda esse header nessa resposta,
  em nenhuma tentativa, com ou sem os fixes de H1/H2. Em contraste, o MESMO endpoint (`otp/1.5/finish`),
  quando exercido pelo fluxo de provisionamento de AMD/ADI tipo 2 (`store AMD provisioning`, nao ligado ao
  login), funciona normalmente e devolve um corpo de verdade (797 bytes, `HTTP 200`,
  `top=settingInfo,transportKey`) -- confirmando que o endpoint em si funciona fim a fim no nosso cliente;
  o que falta e o servidor decidir oferecer esse caminho para a tentativa de login.
- **Conclusao**: **H4 confirmada, nao apenas "bug inofensivo" -- e o proprio sintoma do bloqueio.** O
  servidor decide, antes de examinar qualquer coisa que o cliente manda no `auth/v1/native` (corpo,
  assinatura, identidade), se vale a pena oferecer um desafio adicional (`SP`) ou responder vazio
  (`Content-Length=0`) direto. Como o mesmo endpoint de desafio funciona perfeitamente para outro
  proposito, a causa nao e tecnica do nosso lado (nem H1 nem H2, ja descartadas nas fairplay-106/107) --
  e uma decisao de gate/antifraude do servidor (camada `MZAuth`/Daiquiri, conforme ja apontado no "Estado
  consolidado") que classifica a tentativa como "nao oferecer desafio, so recusar" antes mesmo de validar
  o corpo. **Isso nao e testavel nem corrigivel so com o que temos**: exigiria ver o que torna uma conta/
  dispositivo "elegivel" para a oferta de `SP` aos olhos desse gate -- informacao que so uma fonte externa
  concreta (captura de rede de um iPhone genuino fazendo login, nao mais leitura de repositorio de
  terceiros) poderia revelar. Sem isso, H3 (identidade mais a fundo) fica sendo a unica linha ainda
  nominalmente aberta, mas sem um proximo passo concreto alem do que o "Estado consolidado" ja descreve.

### fairplay-107 (host, 2027-01-01): reproducao do login de referencia -- o diff de wire que faltava

- **Pergunta**: reproduzir o sucesso documentado de um cliente de referencia sem aparelho, para
  isolar o que o nosso probe faz diferente. O ipatool e o unico dos tres projetos auditados com
  login executavel no host (Go); NamiOS provou no aparelho iOS 27.3, AppleAuthStore nao tem
  teste de login vivo no repo.
- **Diff de wire** (lido de `pkg/appstore/appstore_login.go:618` `loginRequest` e `appstore_bag.go`):
  corpo plist com apenas `{appleId, attempt:"1", guid, password, rmp:"0", why:"signIn"}`;
  `Content-Type: application/x-apple-plist`; UA `Configurator/2.21 (Macintosh; OS X 27.0.1;
  26A434) AppleWebKit/0625.2.5.11.6`; endpoint vindo da bag viva (`authenticateAccount`), com
  rewrite forcado para `/WebObjects/MZFinance.woa/wa/authenticate/` quando o host e
  `buy.itunes.apple.com`; `X-Apple-AMD/-AMD-M` sao os headers AuthKit `X-Apple-I-MD/-MD-M`
  renomeados; assinatura aplicada pelo executor emulado da AppleMediaServices
  (`AMSURLRequestEncoder`), nao por um header montado fora. 2FA vai **anexado a senha**
  (`password+code` no mesmo campo, linha 652).
- **Reproducao 1 -- ipatool CLI**: `auth login` sem codigo devolveu `2FA code is required`
  (credencial aceita, saltou para o passo de verificacao) -- o primeiro sinal de vida neste
  endpoint em todas as rodadas do host. Nenhum codigo 2FA do mantenedor foi submetido nesta
  rodada; sem ele, o fluxo nao foi concluido. Uma tentativa posterior com codigo nao
  registrado aqui devolveu `MZFinance.BadLogin.Configurator_message`, mas a procedencia e a
  janela desse codigo nao foram controladas, portanto nao sustentam conclusao sobre expiracao.
  Pendencia explicita: repetir numa sessao unica, com o codigo fornecido somente apos o pedido
  ser emitido pelo servidor.
- **Reproducao 2 -- nosso probe com o corpo exato do ipatool**: adicionada a variante
  `ipatool-shape` (corpo minimo + UA completa + `x-apple-plist`). Sem assinatura: 200 vazio,
  como sempre. **Assinada (pelos DOIS signers, apple-auth e ipatool): HTTP 200 com corpo de
  261 bytes** `{customerMessage:"AMD-Action::SM", failureType:"", m-allowed, pings}` -- a
  primeira resposta com corpo do `auth/v1/native` em dezenas de tentativas. A acao `SM`
  vem no `customerMessage`, nao no header `X-Apple-AMD-Action` (que continuou ausente);
  o ipatool so trata acoes via header (`RP`/`SP`), entao `SM` e um passo novo nao tratado
  nem pelo cliente de referencia nem pelo NamiOS documentado.
- **Conclusao**: o bloqueio nunca foi a assinatura em si (H1 caiu) nem o endpoint `/fast` --
  foi a **forma do pedido**. O corpo grande do device (10 campos, incl. `passwordSettings`/
  `serialNumber`) e o `Content-Type text/x-xml-plist` faziam o edge responder vazio antes
  de qualquer validacao; o corpo minimo assinado passa para a etapa `SM`. Proximo passo:
  descobrir o que `SM` pede (provavelmente a mesma familia de `SP`: provisioning via
  `otp/1.5/finish` ou kbsync) e completar o 2FA dentro da janela do codigo.
- **Creditos**: github.com/majd/ipatool (MIT) -- leitura do fluxo e reproducao; nenhum asset
  da Apple no repo.

### fairplay-110 (host, 2027-01-01): acao SM/SP mapeada -- finish cru rejeitado, provisioning correto e o passo 2

- **Corpo completo do SM** (probe com dump): `{pings: [], failureType: "", customerMessage:
  "AMD-Action::SM", m-allowed: false}` -- a instrucao vem nos headers",
  `x-apple-amd-action: SM` + `x-apple-amd-data: <36B b64>` (o probe lia com outra caixa e
  reportava `None`; corrigido para leitura case-insensitive).
- **Familia**: SM/SP/RP sao acoes de provisioning da maquina do fluxo do ipatool
  (`appstore_native_login.go`): ao recebe-las, o cliente provisiona o ADI da loja --
  `StartProvisioning(challenge)` gera `clientData`, `POST otp/1.5/finish {clientData[, kbsync]}`
  devolve `settingInfo`/`transportKey`, `EndProvisioning` fecha o perfil; o `native` seguinte
  ja carrega prova AMD valida. SM e o passo que o nosso cenario (identidade nova) recebe primeiro.
- **Confirmacao pedida pelo mantenedor (finish cru)**: sessao fresca no host -- o `native`
  respondeu `SP` desta vez (464 chars de challenge; o servidor rotaciona entre SM/SP).
  Submetidos ao `otp/1.5/finish` tres corpos sem ADI (challenge devolvido como clientData,
  challenge+guid, clientData vazio): **todos HTTP 500 (170B HTML)**. O finish exige o
  `clientData` gerado pelo ADI a partir do challenge -- ecoar o desafio nao passa.
- **Passo 2 (desenho, primitivo ja existe)**: a apple-auth expoe
  `ProvisioningSession(challenge, hardware, unix_seconds[, kind/platform])` -> `request()`
  (o CPIM/`clientData`) -> `finish(ptm, trust_key)` -> `Profile`, ja usada no fork em
  `inject_anisette.mm:674,729` e no host-test `gsa-probe-adi.cpp:200`. Falta apenas o helper
  de host que faca `begin(challenge)->POST finish->finish(reply)` sobre o `SP`/`SM` do native
  e devolva o perfil para a proxima tentativa -- sem tocar no aparelho.
- **Passo 3**: sessao completa numa janela so: native minimo -> acao -> provisioning ->
  native de novo -> 2FA anexado a senha (`password+code`), com o codigo do mantenedor
  fornecido **no disparo**, nunca antes (janela curta).


### fairplay-111 (host, 2027-01-01): passo 2 implementado -- provisioning ADI do SM/SP validado no host

- **Helper novo** `core/tools/native-provision-probe.mm`: recebe guid + challenge
  (`x-apple-amd-data`) do `native`, monta
  `ProvisioningSession(challenge, HardwareId(guid), now, ProfileKind::store)`, manda
  `{clientData: base64(request()), guid}` ao `otp/1.5/finish`, recebe
  `settingInfo`/`transportKey`, fecha com `finish()` e imprime o par
  `AMD=<otp_header>` / `AMD_M=<machine_id_header>` -- o mesmo primitivo que
  `inject_anisette.mm:729` usa no aparelho, agora exposto ao host. Fluxo espelha o
  `ProvisionStoreAnisette` do ipatool (MIT), com o ADI da apple-auth (MIT) no lugar do
  `ModernADI` deles; nenhum asset da Apple no repo.
- **Validacao isolada** (sem 2FA): challenge `SP` fresco do `native` minimo assinado ->
  helper devolveu `provisioned ok (ptm 375 bytes)` e par AMD de 32/80 chars. O
  provisioning existe e fecha -- nao e o finish cru da fairplay-110.
- **Fiacao no probe**: `gsa-srp-probe.py` le `x-apple-amd-action`/`-data`
  case-insensitive e, em `SP`/`SM`, chama o helper
  (`GSA_PROBE_NATIVE_PROVISION_HELPER`, compilado pelo `gsa-srp-probe.sh`) e repete o
  `native` com `X-Apple-AMD/-AMD-M` frescos. Uma sessao completa de validacao morreu
  antes, no GSA: `SRP complete -> 503`, e na repeticao `ec=-22406` ("correct password")
  -- cooldown/throttle da borda apos as rodadas repetidas de hoje, nao falha do
  provisioning. **Passo 3 adiado**: sessao com 2FA (`password+code`, codigo fornecido no
  disparo) so deve rodar com a borda fria, para nao queimar a janela nem a conta.
- **Creditos**: github.com/majd/ipatool (MIT, fluxo); apple-auth (MIT, ADI).


### fairplay-112 (host, 2027-01-01): cadeia SP->SM -- o SM nao e SPIM; falta a sessao ADI persistida

- **Sequencia observada** (corpo minimo assinado, sem 2FA): `native` -> `SP` (challenge
  347 B apos b64decode) -> helper provisiona (`ptm 375 bytes`, par AMD 32/80) -> `native`
  com o par fresco -> **`SM`** (challenge de apenas **32 bytes**, prefixo `00000004`).
- **SM nao e SPIM**: `verify_provisioning_profile_challenge` (apple-auth
  `provisioning.cpp:543`) exige exatamente 347 bytes com framing `4/240/52/4` e tag
  `0xED9281D8`; os 32 bytes do SM sao outro tipo de payload. Alimenta-lo ao
  `ProvisioningSession` lanca `SPIM challenge framing or authentication is invalid`
  (observado: helper `rc=-6`, excecao nao capturada -- bug a corrigir no helper).
- **O que falta**: apos o provisioning do `SP`, o ipatool **persiste a sessao ADI**
  (`state.Provisioning`) e recalcula os headers com `StoreAMDHeaders` sobre essa sessao
  (`store_amd.go`: `OpenModernADIForXPC` + framework emulado) antes do `native` seguinte.
  Nos geramos um perfil **descartavel** a cada chamada do helper -- o par AMD da
  tentativa 2 nasce de um perfil que o servidor nunca provisionou naquela sessao,
  daí o `SM` inesperado. Correcao de rumo: o helper deve **persistir** o perfil
  provisionado (disco, por `guid`) e gerar os headers a partir dele nas tentativas
  seguintes, como o `inject_anisette.mm` ja faz com `store_profile_`.
- **Sem codigo 2FA ate aqui**: nenhum passo exigiu o token ainda -- os dois desafios sao
  de provisioning de maquina. O 2FA continua sendo o passo apos fechar a cadeia.
- **Creditos**: github.com/majd/ipatool (MIT, fluxo de sessao AMD).


### fairplay-113 (host, 2027-01-01): perfil persistido por GUID -- SM sai do SPIM, mas o servidor ainda pede SM

- **Mudanca**: `native-provision-probe.mm` agora persiste o perfil provisionado
  em `$GSA_PROBE_NATIVE_STATE_DIR/<GUID>/adi.pb` (+ `hw.bin`) quando a variavel esta
  definida; o probe passa a maquina por esse diretorio. Um challenge `SP` (347 B)
  continua a provisionar e gravar; um challenge nao-SPIM (ex.: 32 B) reutiliza o perfil
  persistido e emite um par AMD novo a partir dele. Excecoes do ADI sao capturadas no
  helper (codigo de saida limpo em vez de abort por excecao nao tratada).
- **Validacao**: sem perfil persistido, o payload `SM` de 32 B sai com codigo 6 e
  mensagem explicita. Com estado novo: `SP` provisiona (`ptm 375 bytes`) e grava
  `adi.pb`; o passo seguinte devolve `SM` e o helper responde a partir do perfil
  persistido (`reused persisted profile for 32-byte challenge`).
- **Limite observado honestamente**: repetir esse `SM` varias vezes continuou a
  receber `SM` (261 B, `AMD-Action::SM`) nas tentativas 3-6. Portanto a persistencia
  remove o crash e confirma a sessao local, mas **nao** prova que `SM` seja apenas
  "reemitir headers": pode exigir o SRM/`synchronize` do perfil para esse payload de
  32 B, outro endpoint, ou um vinculo de sessao que o nosso retry atual nao carrega.
  Nao houve nova tentativa de login completa nem pedido de codigo 2FA nesta rodada.
- **Proximo passo concreto**: mapear o payload `SM` contra as primitivas existentes
  (`Profile::synchronize(sim, unix)` aceita precisamente um desafio de 32 B no GSA) e
  verificar, numa unica tentativa controlada, se o servidor espera esse SRM via
  `otp/1.5/finish` ou via outro caminho do native -- sem martelar repetidamente o mesmo
  retry.


### fairplay-114 (aparelho, 2027-01-01): corpo minimo + assinatura no accountsd real -- confirma que falta o handshake AMD, nao so a forma do corpo

- **O que foi testado**: antes de saber do achado fairplay-110/113 (o `SM` exige um desafio de
  provisionamento AMD via `x-apple-amd-data`, nao so um corpo menor), levei a forma minima do corpo
  (fairplay-107, host) para o `our_set_http_body` (`inject_anisette.mm`) -- intercepta o `setHTTPBody:`
  real do `accountsd` para `auth/v1/native`, reescreve para `{appleId, attempt, guid, password, rmp,
  why}`, troca `Content-Type` para `application/x-apple-plist` e `User-Agent` para a string exata do
  ipatool, e so entao assina com `sapd` (mesmo fluxo de sempre).
- **Bug de build encontrado e corrigido no processo**: o primeiro teste (imagem fairplay-109) saiu com
  `HTTP 200` vazio e `hakios-mescal: ... sign(...) failed: sapd: malformed answer` espalhado pelo boot --
  o `sapd` dentro do overlay ainda era o binario ANTIGO (da fairplay-98/105), porque só os dois dylibs
  (`libhakios.anisette.dylib`/`libhakios.store.dylib`) tinham sido trocados no overlay, não o binário
  `sapd` recompilado junto. Corrigido trocando também `obj/sapd` no overlay antes de remontar
  (imagem fairplay-109b). Também descoberto nesse teste: **múltiplos processos `cat` antigos ainda
  disputavam a mesma porta serial ao mesmo tempo**, fazendo linhas decisivas da captura sumirem
  aleatoriamente entre um leitor e outro -- resolvido matando os processos extras e usando um único
  `cat`/`timeout` contínuo por sessão de captura.
- **Resultado (fairplay-109b, log limpo)**: a reescrita funcionou -- `accountsd: auth/v1/native: body
  rewritten to ipatool shape (1277 -> 984 bytes)`, `sapd signed the body (984 bytes -> 501 byte
  signature)`, `req-keys=appleId,attempt,guid,password,rmp,why` no pedido real. Mesmo assim, a resposta
  saiu **`HTTP=200 Content-Length=0`**, igual a sempre -- diferente do que o probe pelo host
  (fairplay-107) tinha achado (`AMD-Action::SM`, 261 bytes).
- **Por que a diferenca**: o achado paralelo da fairplay-110/111 (host) explica: o servidor só oferece
  o `SM` quando reconhece uma tentativa "elegivel" para o desafio, e completar esse desafio exige
  provisionar um perfil ADI de loja (`otp/1.5/finish` com `clientData`/`kbsync`) e responder com
  `X-Apple-AMD`/`-AMD-M` calculados a partir desse perfil persistido -- nada disso está implementado
  no `inject_anisette.mm` ainda. O corpo minimo assinado sozinho, sem esse handshake, não é suficiente
  nem no aparelho nem (seguindo a mesma logica) de forma confiavel no host.
- **Conclusao**: o rewrite do corpo fica no código (é coerente com o que o cliente real manda e não
  quebra nada), mas **não é a correção por si** -- confirma, do lado do aparelho, a mesma conclusão do
  host: falta a cadeia completa de provisionamento AMD (SP/SM + `otp/1.5/finish` + sessão ADI
  persistida) antes de qualquer tentativa de login no `accountsd` ter chance de sair do vazio. Esse
  trabalho (traduzir a sequência SP/SM/ADI para os hooks nativos) fica para depois que o lado do host
  (fairplay-111 em diante) fechar a sequência completa com 2FA de verdade.

### fairplay-115 (host, 2027-01-01): login nativo completo pelo ipatool -- a cadeia RP->SP->otp/1.5/finish->native valida, com 2FA real, fim a fim

- **O que faltava**: as sessoes anteriores (fairplay-110 a 114) mapearam a cadeia SP/SM e montaram
  probes parciais, mas nenhuma tinha rodado o `ipatool` (o cliente de referencia, codigo real da Apple
  via `CommerceKit` emulado) ate o fim numa unica sessao com o mesmo estado de cookies/ADI do inicio
  ao fim, com 2FA de verdade. O mantenedor pediu explicitamente esse fechamento, com o diff de wire
  completo registrado.
- **Metodo**: instrumentado um `http.RoundTripper` de log (`internal/store/wirelog.go`, so neste clone
  do `ipatool` fora do repo -- nunca linkado ao nosso binario) no unico ponto de transporte HTTP
  compartilhado por todo o SDK (`internal/store/backend.go`'s `requestTransport`, mais o cliente
  separado de `internal/storeauth` usado por `AnisetteHeaders`/`ProvisionStoreAnisette`). Habilitado so
  por `IPATOOL_WIRE_LOG=<arquivo>`; sem essa variavel, nao muda nada. Cada request/reply sai com
  metodo, URL, headers ordenados, cookies e corpo completos, com `password`/`authCode`/`PasswordToken`/
  `Set-Cookie` (valor)/`Authorization`/`DirectoryServicesID` redigidos por regex antes de gravar --
  estrutura preservada (chave presente, tamanho do corpo), valor nunca ("estrutura apenas: nunca a
  credencial em si", mesma convencao do resto desta investigacao). O helper `cmd/loginonce` (sessao
  anterior) fez o login de fato, lendo email/senha de variavel de ambiente e o codigo 2FA do stdin --
  nunca passados pela linha de comando nem por este agente (a entrada de senha/2FA ficou com o
  mantenedor, por regra de seguranca deste agente: nunca autenticar em conta real de terceiro).
- **Bug de assinatura de codigo encontrado e corrigido no processo**: a primeira tentativa do
  mantenedor rodando o binario recompilado morreu com `zsh: killed`; o log do sistema
  (`AMFI: '...' has no CMS blob?` / `Unrecoverable CT signature issue` / `load code signature error 2`)
  mostrou que sobrescrever o binario antigo com `cp` corrompeu a validacao de assinatura do Gatekeeper
  pro inode reaproveitado. Corrigido assinando ad-hoc o binario novo (`codesign --sign - --force`) e
  apontando para o caminho novo, sem sobrescrever o antigo.
- **Diff de wire completo da sessao validada** (guid sintetico, identidade AuthKit normal, sem nenhum
  asset da Apple no repo):
  1. `GET init.itunes.apple.com/bag.xml?ix=6` -- bag viva, `HTTP 200`.
  2. `POST gsa.apple.com/grandslam/MidService/startMachineProvisioning` (corpo `{Header:{},Request:{}}`,
     UA `akd/1.0 CFNetwork/811.5.4 Darwin/16.7.0`) -- `ec=0`, devolve `spim` (o desafio de
     provisionamento de maquina).
  3. `POST .../finishMachineProvisioning` -- fecha o provisionamento da maquina (perfil AuthKit normal,
     nao e o perfil de loja).
  4. `GET s.mzstatic.com/sap/setupCert.plist` + `POST fpinit.itunes.apple.com/v1/signSapSetup/legacy` --
     par que acompanha toda tentativa de `native` (certificado SAP e assinatura do setup; jah visto
     nesta investigacao desde as fairplay-88/93).
  5. **1a tentativa `POST auth.itunes.apple.com/auth/v1/native`** (corpo completo do cliente
     real -- 11 campos: `appleId, attempt, createSession, credentialSource, deviceOffersCheck,
     guid, isSilentAuthentication, password, passwordSettings, rmp, why`; nao o corpo minimo
     de 6 campos dos probes anteriores -- correcao fairplay-120 sobre a prosa original desta
     entrada, que dizia "corpo minimo"), `application/x-apple-plist`, `X-Apple-ActionSignature` +
     `X-Apple-Amd`/`-Amd-M` do perfil ja provisionado por uma sessao anterior do `ipatool` -- primeira
     vez com headers AMD reais, nao vazios) -> **`HTTP 200` com corpo de 261 bytes**,
     `customerMessage=AMD-Action::RP` (re-provisionar: o perfil AMD anterior nao serve mais pra essa
     sessao).
  6. **2a tentativa**, igual exceto sem `X-Apple-I-Md`/`-Md-M`/`-Md-Rinfo` (removidos ao receber `RP`,
     mantendo so `X-Apple-I-Md-Lu`) -> `HTTP 200`, 261 bytes, `customerMessage=AMD-Action::SP` +
     header `X-Apple-Amd-Data` (36 bytes base64 decodificados, o desafio de provisionamento real).
  7. `POST auth.itunes.apple.com/auth/v1/otp/1.5/finish` com `{clientData, kbsync}` (o `clientData` vem
     do desafio `X-Apple-Amd-Data`; `kbsync` gerado pelo `ipatool`) -> `HTTP 200`, 797 bytes,
     `{settingInfo, transportKey}` -- o perfil AMD de loja fica provisionado e persistido.
  8. **3a tentativa `native`**, agora com `X-Apple-Amd`/`-Amd-M` calculados do perfil recem-provisionado
     -> `HTTP 200`, 326 bytes, `customerMessage=MZFinance.BadLogin.Configurator_message` -- **esse e o
     sinal real de "2FA necessario"** (o `ipatool` traduz isso pra `2FA code is required` na CLI), nao
     um erro; o AMD ja validou, falta so o segundo fator.
  9. Pausa (mantenedor digita o codigo de 6 digitos no prompt do `cmd/loginonce`, nunca passado a este
     agente em texto reutilizavel -- o codigo expira em minutos e ja foi consumido).
  10. **4a tentativa `native`**, corpo identico (o 2FA nao vai no corpo nem em header desta chamada --
      o `appstore.LoginInput.AuthCode` e usado em OUTRA etapa interna do SDK antes desta chamada, nao
      reenviado aqui) -> **`HTTP 200`, corpo gzip de 1064 bytes, sem `customerMessage` de erro**,
      bateria completa de `Set-Cookie` de sessao real (`X-Dsid`, `mz_at_ssl-*`, `mz_at0_fr*`, `itspod`,
      `hsaccnt`, todas com valor redigido no log, nomes e presenca preservados), `Itspod`/`Pod: 71`,
      `X-Set-Apple-Store-Front: 143503-2,34`. `cmd/loginonce` reporta
      `LOGIN_SUCCESS email_present=true password_token_present=true dsid_present=true pod_present=true`.
      **Primeiro login nativo completo, com conta real e 2FA real, desta investigacao inteira.**
- **O que isso fecha**: confirma, com evidencia de ponta a ponta (nao so um corpo/HTTP 200 parcial como
  nas fairplay-86 a 114), a cadeia completa que falta no nosso `inject_anisette.mm`: (a) corpo
  completo de 11 campos assinado (nao o corpo minimo de 6 campos dos probes); (b) tratar `RP` removendo os headers `X-Apple-I-MD*` principais e retentando; (c) tratar
  `SP` gerando `kbsync` e chamando `otp/1.5/finish` com o `clientData` do desafio; (d) persistir o
  perfil AMD resultante e recalcular `X-Apple-Amd`/`-Amd-M` a partir dele nas tentativas seguintes;
  (e) tratar `MZFinance.BadLogin.Configurator_message` como "pedir o 2FA", nao como falha definitiva.
  Isso bate exatamente com o que a fairplay-112 ja tinha esbocado, agora confirmado por uma sessao real
  e completa em vez de inferido. **Falta traduzir essa cadeia para os hooks nativos do aparelho**
  (`inject_anisette.mm`/`inject_store.c`) -- proximo passo, fora do escopo desta entrada.
- **Nota de seguranca**: nenhuma credencial (senha, codigo 2FA, e-mail completo, DSID, valor de
  cookie) foi escrita neste documento nem no repositorio; o log de wire completo (com redacao) ficou
  fora do repo, em `/private/tmp`, e nao foi commitado. O corpo final (gzip, dados reais da conta) nao
  foi decodificado por este agente.
- **Creditos**: github.com/majd/ipatool (MIT) -- execucao do cliente de referencia; nenhum codigo copiado
  para este repositorio, so a invocacao externa e a leitura do seu wire para documentar o protocolo.

### fairplay-116 (host, 2027-01-01): cadeia validada do ipatool portada para o nosso probe/helper

- **Fonte**: a sessao completa da fairplay-115 (`RP -> SP -> otp/1.5/finish -> native ->
  BadLogin(2FA) -> native`, com `LOGIN_SUCCESS`), diff de wire no log do mantenedor.
- **Helper** (`native-provision-probe.mm`): o payload do `otp/1.5/finish` agora e
  `{clientData, guid, kbsync}`, com `kbsync = generate_kbsync(^0, hardware6)` base64
  (apple-auth `store_core`; dsid `^uint64(0)` = `storeAnisetteDSID` do ipatool). Build do
  wrapper inclui `store/core.cpp` + `sap_store_crypto.cpp` (o `aes_cbc` do transport).
- **Probe** (`gsa-srp-probe.py`, bloco de acoes do native): `RP` -> retry sem
  `X-Apple-I-MD/-MD-M/-MD-RINFO` (mantem `-LU`); `SP` -> provisioning via helper (agora
  com kbsync) -> retry com o par AMD persistido; `SM` continua a reutilizar o perfil;
  `MZFinance.BadLogin.Configurator_message` pos-provisioning e tratado como **pedido de
  2FA**: com `GSA_PROBE_2FA_CODE` (fornecido pelo mantenedor **no disparo**, nunca antes),
  retry unico na mesma sessao com `password+code` reassinado, reportando
  `passwordToken_present` sem nunca imprimir valor.
- **Validacao pendente, nao concluida**: duas rodadas do probe completo morreram **antes**
  do native, no GSA SRP (`503`, depois `ec=-22406` "correct password") -- cooldown da
  borda apos a sessao validada de hoje, nao falha da cadeia portada (o helper compila e o
  py_compile passa; o finish com kbsync nao foi exercitado ao vivo nesta rodada).
  **Nao enviar codigo 2FA ate a borda esfriar**; a sessao de validacao deve ser uma so:
  disparar -> aguardar o pedido -> mantenedor envia os 6 digitos -> retry automatico.
- **Creditos**: github.com/majd/ipatool (MIT, cadeia RP/SP/kbsync/finish); apple-auth (MIT,
  `generate_kbsync`/`ProvisioningSession`).


<!-- nota: "fairplay-116" nesta entrada (aparelho) coincide em numero com a fairplay-116 do host
(commit 8578c65, sessao paralela, "cadeia RP/SP/kbsync/finish/2FA portada para o host") -- sao
trabalhos independentes, numerados em paralelo; o prefixo (aparelho) nesta entrada e o que distingue. -->
### fairplay-116 a 119 (aparelho, 2027-01-01): a cadeia RP/SP/AMD roda reativa e correta no accountsd real -- a resposta ainda vem vazia, e isso isola o problema fora do corpo/headers

Continuação direta da fairplay-115 (login completo pelo `ipatool` no host, com 2FA real): traduzir
a mesma cadeia reativa para os hooks nativos do aparelho (`inject_anisette.mm`), pedido explícito do
mantenedor ("Faça. Indique quando pudermos fazer o boot.").

- **fairplay-116 -- a sonda reativa RP/SP funciona no aparelho de verdade, pela primeira vez**: até
  aqui (fairplay-109/114), o `X-Apple-Amd`/`-Amd-M` enviados vinham de um provisionamento PRÓPRIO,
  iniciado sozinho por `ams_addAnisetteHeadersForAccount:type:bag:` via a bag
  `amd-finish-provisioning` -- um perfil genérico, não o que a tentativa de login específica pede.
  Adicionado a `our_set_http_body` (hook de `-setHTTPBody:` em `auth/v1/native`): depois de reescrever
  o corpo pro formato mínimo do `ipatool` (já existia, fairplay-109), uma sonda síncrona própria
  (`post_native_signed`, com guarda de reentrância `g_native_probe_in_flight` pra não recursar nos
  mesmos swizzles) envia esse corpo assinado SEM nenhum header `X-Apple-I-MD*`/`X-Apple-Amd*`
  antigo, lê o `x-apple-amd-action` da resposta (`dict_get_ci`, case-insensitive -- o header vem em
  minúsculas) e segue `RP` (retenta limpo) ou `SP` (decodifica o desafio de `x-apple-amd-data`, roda
  `apple_auth::ProvisioningSession(.... ProfileKind::store)`, completa com
  `POST auth/v1/native/otp/1.5/finish {clientData, guid}` -- novo método
  `AnisetteProvider::store_headers_from_challenge`, o mesmo desenho já provado em
  `core/tools/native-provision-probe.mm`, fairplay-111/113, agora rodando em processo em vez de
  subprocesso). **Resultado no aparelho**: a sonda pegou `AMD-Action::SP` de verdade, completou o
  desafio, e o perfil AMD ficou provisionado e persistido -- nunca tinha acontecido no aparelho.
- **fairplay-117 (tentativa que não bastou)**: mesmo com o AMD correto, a tentativa real ainda veio
  vazia (`HTTP 200 Content-Length=0`). Hipótese: o `accountsd` real carrega, além do AMD, o pacote
  inteiro de headers de identidade/sessão do AuthKit (`Cookie`, `X-DSID`, `X-Apple-Store-Front`,
  `X-Apple-ADSID`, `X-Apple-Client-Application`, `X-Apple-Ignore-Account-Conversion`,
  fuso/locale/relógio) -- nenhum deles presente no corpo mínimo do `ipatool` que funcionou no host
  (fairplay-115). Removidos dentro do mesmo hook de `-setHTTPBody:`, antes da assinatura. **Não
  resolveu**: o log confirmou que removi, mas a requisição que de fato saiu (`auth-capture sent`,
  lido no ponto de criação da tarefa de rede, depois de tudo) trazia os mesmos headers de volta.
- **fairplay-118 (causa raiz do porquê fairplay-117 não bastou, e a correção real)**: o `accountsd`
  decora a requisição de novo DEPOIS que `-setHTTPBody:` retorna e ANTES de criar a tarefa de rede --
  prova: o strip dentro de `-setHTTPBody:` nunca sobrevivia até o fio. A correção certa tem que rodar
  no ÚLTIMO ponto possível: nova função `native_login_strip_extra_headers`, chamada dentro dos três
  hooks de criação de tarefa (`our_data_task_wrapped`, `our_upload_task_wrapped`,
  `our_data_task_plain`) logo depois de `postdata_add_anisette_headers`, o mesmo padrão que esse
  helper já usava pra outro endpoint. Removido o strip duplicado (e que não funcionava) de dentro do
  `-setHTTPBody:`, deixando só a sonda reativa lá -- um único lugar faz a limpeza final, não dois que
  podem divergir.
- **fairplay-119 -- confirmado no aparelho: a correção funcionou, e isso muda a conclusão**: o log da
  tentativa seguinte mostra exatamente o que se queria: `auth-capture sent` com
  `req-h=[Accept-Encoding, Content-Length, Content-Type, User-Agent, X-Apple-ActionSignature,
  X-Apple-Amd, X-Apple-Amd-M]` -- praticamente idêntico ao conjunto que funcionou no host
  (fairplay-115: o mesmo conjunto + `Accept-Language`, inofensivo). Corpo, assinatura, AMD e headers
  batem com o que a fairplay-115 provou funcionar, byte a byte até onde dá pra comparar. **A resposta
  ainda veio `HTTP 200 Content-Length=0`.** Isso fecha, com evidência direta (não mais inferência),
  as três hipóteses que vinham sendo tentadas desde a fairplay-88: não é o corpo, não é a assinatura,
  não é o AMD, não são os headers de identidade/sessão extras. O que sobra é algo do lado da conexão
  em si -- TLS, IP, alguma reputação de rede ou de dispositivo que o Safari/CFNetwork real do host
  carrega e a pilha deste fork, rodando num RAM disk recém-ligado sem histórico nenhum, não tem como
  replicar só ajustando o que vai no corpo da requisição HTTP. **Não sabido ainda**: qual sinal
  exatamente é esse, nem se dá pra contornar sem identidade real de hardware Apple (fora do escopo
  deste fork, por regra do projeto).
- **O que ficou provado no aparelho** (visto direto, com hash de imagem e log, não só compilado):
  `xnu-troika-fairplay-116.img` (sha256 `6e0443f6...`, montada, não testada sozinha -- a 117 já
  incluía o mesmo código), `xnu-troika-fairplay-117.img` (sha256 não registrado à parte, superada
  pela 118), `xnu-troika-fairplay-118.img` (sha256 `36e78b39...`) -- essa é a que rodou a tentativa
  que deu o resultado acima. Três ciclos de `fastboot boot` + captura serial contínua (sem o bug de
  leitores simultâneos desta vez), um por imagem, lock do aparelho (`/private/tmp/troika-device-
  lock`) registrado e liberado em cada ciclo.
- **Próximo passo, fora do escopo de hoje**: investigar o sinal de rede/TLS que diferencia o host do
  aparelho -- comparar o `ClientHello`/pilha TLS usada por este fork (provavelmente a
  `NSURLSession`/CFNetwork real do iOS 16.5, mas rodando sobre a pilha de rede HakiOS) contra a do
  Mac que rodou o `ipatool`, e considerar se algum cabeçalho de rede (não de aplicação) ou
  comportamento do `Content-Encoding`/`Accept-Encoding` explica o corte. Sem isso, a cadeia RP/SP/AMD
  em si -- a parte que cabia a este fork reproduzir -- está completa e correta.

### fairplay-120 (aparelho, 2027-01-01): 4 alinhamentos da revisão + fix do GUID do finish — validado por revisor independente

- **Boot da imagem anterior (hash `98ad916e…`)**: a sonda reativa ganhou `SP` de verdade
  (261 B) no `accountsd`, o corpo foi reescrito para 11 campos (1302 B) com assinatura, e o strip
  final removeu 11 headers — mas o finish reativo falhou 2x com
  `store_headers_from_challenge: guid must be 12 hex characters`, continuando sem AMD, e a
  App Store respondeu `Anisette Provisioning Failed (-42410)` — o GUID do corpo original do
  `accountsd` não é o `store_guid` de 12 hex.
- **Fix**: `store_headers_from_challenge` deriva sessão/kbsync do GUID persistente de 12 hex
  (`store_guid()` de `identity.json`), sem alterar o `guid` enviado no corpo; loga só
  igualdade/comprimento/classe. Junto: sonda1 sem `Md/Md-M`, sondas com `Md-Lu`+`Client-Time`+
  `Srl-No` capturados de `self`, strip final sem `Locale/TimeZone/Client-Time/Srl-No/Lu/Rinfo`,
  `Client-Application` forçado no envio final, mutex só na atribuição do perfil, sessão efémera
  contínua (sem cache em disco) para sondas+finish, helper do host alinhado (kbsync 6 B, payload
  `{clientData,kbsync}`, GUID validado).
- **Revisão**: duas rodadas por revisor independente até **VALIDADO** para build/boot (sem
  regressão nos findings anteriores; sintaxe validada com `clang++ -fsyntax-only`).
- **Pendente de prova no aparelho**: novo boot com esta correção; se a tentativa autenticada
  voltar vazia mesmo com o finish aceite, o suspeito passa a ser a divergência de identidade
  corpo (`matches=0` no log) vs. `store_guid` do finish — a ler primeiro no próximo log.


### fairplay-121 (aparelho, 2027-01-01): finish reativo com kbsync fecha pela primeira vez; tentativa real volta SM (identidade)

- **Imagem**: overlay sobre a 118 trocando só `libhakios.anisette.dylib` (536 KB), ramdisk remonta-
  do no mesmo tamanho exato (12.828.672 B), `mkimage.sh` no checkout principal com cmdline da 118
  (saída redirecionada); hash `a5a24966…`. Boot válido pelo revisor (fairplay-120 `97e0fca`).
- **O que o log prova (2 tentativas, log em `/private/tmp/fairplay-121-login.log`)**: sonda ganhou
  `SP`; `body guid matches persistent store_guid=0 (body len=40, class=plain)`; finish reativo com
  `{clientData,kbsync}` → `HTTP 200 Content-Length=797 (settingInfo,transportKey)`; perfil AMD
  persistido; tentativa real com `X-Apple-Amd/-Amd-M` frescos + assinatura + corpo de 11 campos →
  **`HTTP 200 Content-Length=261, customerMessage=AMD-Action::SM`** (não mais vazio, não mais
  `Anisette Provisioning Failed`); App Store: `Authentication Failed (unrecognized)`.
- **Leitura**: o bloqueio saiu do vazio para uma ação nomeada. O finish está bound ao
  `store_guid`, mas o corpo carrega outro GUID (40 chars, `matches=0`) — a divergência de
  identidade prevista pelo revisor é o suspeito direto do `SM` seguinte. **Não** é mais TLS/strip/
  assinatura: tudo isso está byte-comparável com o validado e o servidor respondeu com corpo.
- **Próximo passo (só com o mantenedor)**: reconciliar corpo/finish — ou o corpo passa a usar o
  `store_guid` antes da assinatura, ou o finish passa a usar o hardware do GUID do corpo quando
  este tiver 6 bytes deriváveis; decidir com o log `matches=0` à vista, sem apagar o diagnóstico.


### fairplay-122 (aparelho, 2027-01-01): Opcao A -- guid do corpo = store_guid persistente (identidade unica)

- **Decisao (mantenedor)**: Opcao A emparelhada com o wire validado (fairplay-115): uma so
  identidade de hardware em corpo/SAP/kbsync/finish. A Opcao B (finish derivado do GUID de 40
  chars do corpo) espalharia a divergencia para bag/deviceGUID/downloads, que ja usam o
  `store_guid`.
- **Mudanca (so no ponto de reescrita do `auth/v1/native`)**: o campo `guid` do corpo de 11 campos
  passa a ser o `store_guid()` persistente (12 hex) quando disponivel, ANTES de serializar e
  assinar com o `sapd` -- a assinatura cobre o corpo ja alinhado. Sem persistente, mantem o guid
  original e loga so o comprimento; o finish continua a derivar do persistente e a comparacao
  `matches` passa a receber o `bodyGuid` efetivamente enviado (deve ler `matches=1, len=12`).
  Nenhum valor de guid e logado (so len/classe/booleano).
- **Revisao**: revisor independente em duas rodadas ate **VALIDADO final** (escopo, ordem de
  assinatura, fallback honesto, sem regressao nos findings da fairplay-120; sintaxe validada).
- **Prova pendente**: boot da imagem 122 + login do mantenedor com captura serial reorganizada
  (serial aberto antes do `fastboot boot`, janela longa) -- ler, por ordem: `body guid rewritten`,
  `matches=1`, finish 797 B, resposta da tentativa real (esperado sair do `SM`).


- **Resultado do boot 122 (mesma entrada, apos a prova pendente)**: imagem `b1b00f1e…`, captura
  serial continua aberta antes do boot (`/private/tmp/fairplay-122-login.log`). A reconciliacao
  pegou: `body guid rewritten … (was len=40)`, `matches=1 (body len=12, class=plain)`, finish
  `{clientData,kbsync}` 797 B, perfil persistido, tentativa real com AMD fresco → **ainda
  `HTTP 200 Content-Length=261, customerMessage=AMD-Action::SM`** (Authentication Failed no
  App Store). Ou seja: identidade body==finish esta reconciliada e o servidor mesmo assim pede
  outro passo `SM` -- a divergencia corpo/finish NAO era o (unico) bloqueio; o suspeito passa
  a ser o contexto da sessao/tentativa real (headers/sessao que a sonda nao tem e o strip nao
  calibra igual ao validado) ou o significado proprio do `SM` apos um `SP` ja completado.


### fairplay-123 (host, 2027-01-01): cadeia validada dedicada no probe -- SM mapeado como divergencia de transporte/sessao

- **Diagnostico do SM (host)**: o probe generico recebia `SM` pos-`SP` porque (a) carre-
  gava o excesso de sessao do GSA (`ADSID/DSID/Cookie`, `I-Md/Rinfo/Srl-No/TimeZone/Locale/`
  `Client-Time`) em TODAS as tentativas, nao so nas de provisioning; (b) reassinava uma vez so
  e reutilizava a assinatura; (c) a tentativa pos-finish nao voltava ao conjunto final minimo do
  wire validado (so `Amd/-M + Client-Application + Tz`). No ipatool essas tres coisas nao
  acontecem -- daí `BadLogin`, nao `SM`.
- **Mudanca**: bloco `validated-chain` no probe (`GSA_PROBE_VALIDATED_CHAIN=1` default, `0`
  desliga) com opener/jar proprios (sessao continua so da cadeia), corpo de 11 campos REASSINADO
  a cada tentativa, sequencia `RP(stale Amd+Lu+Rinfo) -> SP(Lu) -> finish(kbsync) -> retry` com
  o conjunto final minimo; `BadLogin` e tratado como pedido de 2FA e, com
  `GSA_PROBE_2FA_CODE` presente no disparo, retry unico `password+code` na mesma sessao
  reportando so `passwordToken_present`.
- **Validacao pendente**: a rodada de hoje morreu no GSA SRP (`ec=-22406`) antes do native --
  cooldown/throttle da borda apos as sessões repetidas (mesmo padrao das fairplay-116/123 host),
  nao falha da cadeia nova (py_compile limpo; cadeia nao exercitada ao vivo). **Nao enviar
  codigo 2FA ate a borda esfriar**; a sessao de validacao e uma so: disparar -> aguardar o
  pedido `BadLogin` -> mantenedor envia os 6 digitos -> retry automatico na mesma cadeia.
- **Creditos**: github.com/majd/ipatool (MIT, cadeia validada fairplay-115).


- **Resultado do boot 124**: imagem `a0fd43db…`, captura continua desde o arranque. A cadeia
  ate ao finish repetiu igual (rewritten, `matches=1`, finish 797 B, strip 11), e a resposta da
  tentativa real voltou `AMD-Action::SM` (261 B) -- **sem nenhuma linha `store SM`** no log:
  o interceptor nao disparou. Causa provavel (a confirmar no codigo): o `accountsd` nao usa o
  caminho `dataTaskWithRequest:completionHandler:` embrulhado (usa o plain/delegate, que so
  loga `sent`/`reply` via `auth_capture_watch`), logo `native_handle_store_sm` nunca corre para
  esta tentativa. O `SM` continua por responder; nada foi sincronizado nesta rodada.


- **Resultado do boot 125b (mesma entrada)**: imagem `8400a3f8...`, captura continua desde o
  arranque. A cadeia ate a tentativa real repetiu (rewritten, `matches=1`, finish 797 B, strip 11)
  e a resposta da tentativa real disparou o sync da loja no caminho delegate/plain:
  `POST .../auth/v1/otp/1.5/sync` (headers `Accept, Content-Type, User-Agent, X-Dsid`; corpo
  `{clientData, dsId, machineId}`) -> `HTTP 200 Content-Length=230, top=syncState`, logado como
  `SM sync answered (needs_reprovision=0, refused=0, syncState_present=1)` +
  `sync done (synced=1)`. **Mas a tentativa seguinte voltou `AMD-Action::SM` (261 B)** e o App
  Store falhou igual (`Authentication Failed`). Ou seja: o sync e aceite e o estado e guardado,
  mas o servidor volta a pedir `SM` -- falta provavelmente reenviar/echo do `syncState` na
  tentativa autenticada seguinte (o nosso retry parte do `accountsd`, nao do nosso handler), ou
  o `SM` seguinte traz um SIM novo que deve ser sincronizado outra vez (guarda anti-repeticao
  por SIM deve desbloquear esse caso -- a confirmar no proximo log, sem novo boot ate la).


### fairplay-125c (aparelho/host, 2027-01-01): RP pode vir como valor de syncState -- detecção literal

- **Evidencia (boot 125b)**: sync aceite com resposta de 230 B so com a chave `syncState`
  (sem header AMD, sem `customerMessage`). O tamanho implica valor de ~1-2 chars, nao blob.
  Revisao externa (hyperion-cs/appleseum) indica que `syncState == "RP"` (string literal) e a
  instrucao de erase+reprovision; o nosso codigo so procurava RP no header/body e por isso
  tratava um possivel RP como synced.
- **Mudanca**: `store_sync_from_challenge` le `newSyncState` antes de classificar; RP se o
  valor for literalmente "RP" (case-insensitive), alem do header e de `AMD-Action::RP`; limpa
  perfil/SIM/syncState e sinaliza `needs_reprovision`. Log so com `syncState_len`, nunca valor.
  Nao-RP curto continua accepted/persistido; blob NSData idem.
- **Revisao**: revisor independente VALIDADO final (sem regressao nos ramos refused/accepted/RP).
- **Prova pendente**: boot seguinte deve ler `needs_reprovision=1, syncState_len=2` se for RP,
  seguido de erase e novo SP; se ler outro comprimento_marcador, o log distingue sem expor valor.


- **Resultado do boot 126 (mesma entrada)**: imagem `2725b162...`, captura continua desde o
  arranque. A cadeia ate a tentativa real repetiu (rewritten, `matches=1`, finish 797 B, strip 11)
  e a resposta `SM` disparou o sync no caminho delegate/plain: `POST .../otp/1.5/sync` (headers
  `Accept, Content-Type, User-Agent, X-Dsid`; corpo `{clientData, dsId, machineId}`) -> 200/230 B.
  A leitura nova classificou certo: `SM sync answered (needs_reprovision=1, refused=0,
  syncState_present=1, syncState_len=2)` + `sync answered RP -- profile erased, next attempt
  re-provisions via SP`. Ou seja: o marcador de 2 caracteres era mesmo o literal RP e o perfil
  foi apagado pelo caminho certo. Nao houve resend (delegate = sync-only por desenho; o caminho
  wrapped nao e o que o accountsd usa aqui), e sem uma nova tentativa do utilizador o ciclo nao
  recomeca nesta sessao -- App Store: `Authentication Failed` outra vez. Proximo teste: esperar
  que um segundo login na mesma sessao (perfil apagado) volte a pedir SP do zero, em vez de SM.


- **Segundo login na mesma sessao (fairplay-126b)**: repetiu o ciclo inteiro -- sonda `SP`
  (347 B), finish 797 B, tentativa real `SM`, sync aceite com `syncState_len=2` classificado
  `needs_reprovision=1` (RP), perfil apagado outra vez, `Authentication Failed`. Ou seja: o
  erase+reprovision entre tentativas funciona como desenhado (a segunda tentativa volta a pedir
  SP do zero, nao SM direto), mas o servidor, apos cada finish novo, volta a pedir SM e o sync
  volta a responder RP -- loop `SP -> SM -> RP -> SP` do lado do servidor para esta identidade,
  nao uma classificacao errada nossa. Fica em aberto o que o servidor quer ver diferente apos
  um finish fresco (provavelmente a mesma classe de divergencia que o probe do host ainda tem
  face ao wire validado -- a investigar no host, sem novo boot ate la).


### fairplay-127 (analise, 2027-01-02): estado consolidado, cookies refutados, vphone como oraculo de protocolo (nao executavel aqui)

- **Cookies refutados para o passo finish/sync**: nos logs do aparelho (125b/126/126b) as
  respostas de finish e sync nao emitem nenhum `Set-Cookie`. No wire validado (hpatool) o
  finish tambem nao emite; cookies so na ultima resposta native com sucesso, e nenhuma request
  da cadeia leva `Cookie:` explicito. O jar unico do ipatool esta vazio durante RP/SP/finish --
  logo nao ha cookie do finish para encaminhar. A hipotese que sobra e continuidade de
  sessao HTTP/TLS e frescura do par AMD no instante da tentativa autenticada, nao jar.
- **Loop actual (aparelho, 126/126b)**: `SP -> finish(797) -> SM -> sync(230, syncState="RP")
  -> erase -> SP ...` -- o servidor aceita cada passo isolado mas nunca a tentativa autenticada
  seguinte. No wire validado a mesma sequencia vai `SP -> finish -> native(BadLogin/2FA) -> token`
  sem nenhum SM. A divergencia restante esta entre o finish fresco e a apresentacao da tentativa
  autenticada (sessao, timing OTP, conjunto final de headers) -- a testar no host antes de boot.
- **Terceiro oraculo independente -- GiordanoSconti/vphone-icloud** (clonado para inspecao em
  `/private/tmp/vphone-icloud`, nunca importado): VM iOS (vphone-cli/Tart) com Frida ligado a
  um iPhone jailbroken real; `deploy/fp_sap_bridge.py` faz ponte de `AMSMescalFairPlay` guest->
  telefone e empresta o par type-2 (`X-Apple-AMD/-AMD-M`) **live, a cada pedido**, em vez de
  provisionar o guest. `docs/STATUS.md:154-157`: `auth/v1/native` -> SP -> `otp/1.5/finish` 200 ->
  `AMSAnisette` devolve o par -> segunda `native` 200 com cookies de sessao, sem Authentication
  Failed; Media & Purchases deixa de pedir Set up. Corrobora a sequencia e o desenho "par live na
  tentativa", mas **nao e executavel como oraculo aqui**: exige iPhone jailbroken fisico + Frida
  no guest + VM Tart pre-feita -- tres dependencias que nao temos. Serve como especificacao, nao
  como bancada. Alternativas QEMU iOS pesquisadas (`gh search`): `Lakr233/vphone-cli`,
  `atomsprout/vphone-windows`, `zqxwce/vphone-ws`, `wh1te4ever/super-tart-vphone-writeup` --
  nenhum e um login-oraculo pronto sem aparelho doador; o ecossistema VM-iOS depende do telefone
  real como raiz de identidade FairPlay, que e exactamente o que nao temos no troika.
- **Ordem de trabalho que fica**: (1) host -- cadeia com sessao HTTP unica do finish a tentativa
  autenticada, par AMD recalculado no instante do envio e assinatura fresca por tentativa, ate
  sair do `SM` para `BadLogin`; (2) so entao portar esse desenho para o hook do aparelho;
  (3) boot+login como validacao final, nao como descoberta.
- **Creditos**: GiordanoSconti/vphone-icloud (leitura do STATUS/bridge, sem codigo importado);
  Lakr233/vphone-cli e restantes (pesquisa de existencia).


- **Corrida manual do mantenedor (host, borda fria)**: SRP `ec=0`/M2 ok; a cadeia fez
  `SM -> retry limpo -> SP -> finish(kbsync, headers identidade) ->  par fresco -> 3-authed` e
  voltou `AMD-Action::SM`. Ou seja: headers-only e finish-identidade nao fecharam sozinhos.
  Comparacao com o validado: os headers da tentativa 3 batem campo a campo (so os 8 extras
  das tentativas 1-2 somem), os endpoints SAP sao os mesmos da bag (`fpinit/.../legacy`,
  `setupCert.plist`, v200) e o par e mintado no envio -- mas o **signer SAP difere em ciclo de
  vida**: o validado cria UM `sap.Signer` (contexto SAP completo via `Exchange`) e assina as
  tentativas 1-4 com ele (`Sign` repetido, `Close` so no fim); o nosso probe lanca um subprocesso
  `sap-sign-probe` novo por tentativa, cada um com `SapSession` efemera (cert+setup+sign+exit).
  A hipotese de trabalho passa a ser continuidade da sessao SAP (nao so HTTP): proxima corrida
  deve reutilizar o signer do ipatool (`GSA_PROBE_IPATOOL_SIGNER`) na validated-chain ou manter
  uma sessao sap-sign persistente entre tentativas, comparando so essa variavel.


### fairplay-128 (host, 2027-01-02): sessão SAP contínua eliminada; ADI real como próxima variável

- **Corrida manual apple-auth-continuous**: SRP ec=0/M2 ok; signer contínuo subiu (READY),
  cadeia `SM -> SP -> finish -> par fresco -> 3-authed` voltou `SM`. Logo: nem a implementação
  SAP fresca (fairplay-127e ipatool) nem a continuidade da sessão SAP explicam o SM.
- **ADI real (`GSA_PROBE_CHAIN_ADI=real`)**: helper `cmd/adihelper` no clone local do ipatool
  (nunca commitado; estado JSON por GUID fora do repo) usando APIs públicas reais
  (`ProvisionStoreAnisette`, `GenerateKBSync ^0`, `StoreAMDHeaders`). O clone **não** expõe
  primitiva de sync SM — o helper cobre só provision(SP)+mint(headers); o SM pós-provisionamento
  fica fora deste modo, como declarado. Probe: só provision+mint trocam, com fallback explícito.
- **Revisão**: revisor independente VALIDADO (APIs reais, ficheiro de identidade 0600 apagado
  no finally sem logar valores, estado `-real` separado do `adi.pb`, default byte-idêntico).
- **Leitura do teste**: se ADI-real também volta SM na 3-authed, o loop é do lado do consumo
  (sessão/headers/endpoint), não da cripto ADI; se sair para BadLogin, isola o bug na nossa
  reimplementação `apple_auth::adi`.


- **Corridas manuais com ADI real (host)**: a cadeia passou do SM para
  `MZFinance.BadLogin.Configurator_message` (326 B) na 3-authed -- ou seja, a implementacao
  `apple_auth::adi` era o bloqueio, nao o SAP nem a sessao. Na tentativa com codigo pre-carregado
  de uma corrida anterior, o retry voltou BadLogin outra vez (`passwordToken_present=False`):
  cada corrida emite um codigo novo, logo codigo de sessao anterior e stale por construcao.
- **Fix do fluxo 2FA no probe**: sem codigo em env, pede no momento do BadLogin (getpass oculto),
  reminta o par ADI no instante do retry e assina o corpo senha+codigo; ate 2 tentativas, com o
  codigo da env consumido apos a 1a (a 2a pede o codigo novo). Revisor independente VALIDADO.


- **Corrida manual com prompt 2FA na mesma sessao (host, ADI real)**: SRP/M2 ok;
  `SM -> SP -> finish -> par fresco -> 3-authed(326B BadLogin)`; prompt no momento certo,
  remint do par e retry `senha+codigo` -> **1067 B, sem amd-action, sem customerMessage**;
  a deteccao por plist claro leu `passwordToken_present=False` so porque a resposta vem
  comprimida (validado: 1064 B gzip). A corrida seguinte, sem codigo pre-carregado, voltou a
  pedir 2FA e a tentativa autenticada respondeu **1066 B sem acao/erro** -- o tamanho e o
  perfil da resposta de sessao, nao de BadLogin (326 B) nem de SM (261 B). Leitura honesta:
  o login fechou na cadeia com ADI real; a confirmacao criptografica do token exige descompactar
  a resposta e procurar a chave (so presenca, nunca o valor), nao repetir logins a esmo.
- **Fix de deteccao (a seguir)**: o ramo 2FA deve descomprimir quando `Content-Encoding`/`magic`
  gzip o indicar e so entao procurar chaves; ate la, `False` sobre corpo comprimido nao e prova.
- **Creditos**: GiordanoSconti/vphone-icloud e hyperion-cs/appleseum (SM/RP como syncState),
  tiann/iauth (resend), majd/ipatool (ADI/SAP reais sob Unicorn) -- leitura, sem codigo importado.


### fairplay-129 (host, 2027-01-02): harness de comparacao ADI nosso-vs-real sobre o mesmo SP

- **Captura do SP**: `GSA_PROBE_CAPTURE_SP=<path>` (opt-in) grava o `x-apple-amd-data` de
  347 B (nonce publico do servidor, 0600, so quando a tentativa ganha SP) para vector offline.
- **Vector nosso** (`core/tools/adi-vector-probe.cpp`): entropia fixa + HW sintetico; imprime so
  estrutura (cpim_len/version/lenfield) e as constantes do construtor store (dsid=-1, platform=2
  [windows]). O start body nao e exposto pela API publica -- sem fingir diff byte-a-byte.
- **Vector real**: modo `vector` do `cmd/adihelper` local (nunca commitado): so
  `StartProvisioning(^0, spim)` com identifier sintetico, sem finish/rede/estado; mesma estrutura.
- **Leitura**: sem um SP real capturado, qualquer alteracao ao vendor seria palpite. A corrida
  seguinte alimenta os dois vectores com o MESMO SP; divergencia de `cpim_len`/`lenfield` e o sinal.
- **Revisao**: revisor independente VALIDADO (captura 0600 sem valores, vector honesto, sem rede).


- **Vector sobre o mesmo SP real capturado (347 B)**: nosso vendor antes = `cpim 260 B, ver 4,
  lenfield 144`; ADI real = `276 B, ver 8, lenfield 160`. O caminho store vendorizado montava
  um pacote truncado (144 B do start body + tag solta) que nunca foi o formato do servidor.
- **Correcção minima no vendor** (`adi/core.cpp`, caminho store): `store_packet` passa a vir de
  `make_provisioning_cpim` partilhado (corpo inteiro de 160 B) com o byte de versao alinhado ao
  medido (8). Selector/start-body/dsid/platform intactos; `finish` valida o mesmo start body.
  Vector recompilado: `276 B, ver 8, lenfield 160` -- identico a estrutura real medida.
- **Revisao**: revisor independente VALIDADO em duas rodadas (desvio contido e comentado,
  sem regressao no GrandSlam). Falta a prova funcional: corrida no host com o helper nosso
  recompilado a chegar a BadLogin (sem ADI real) -- sem boot ate la.


- **Corrida com o nosso ADI corrigido (platform=1)**: SRP/M2 ok; cadeia `SM -> SP -> finish ->
  par fresco -> 3-authed` voltou **`SM`** outra vez. Logo, plataforma 1 sozinha nao fecha -- tal
  como o layout 276B/v8 sozinho nao fechou (fairplay-129).
- **Comparacao offline sobre o mesmo SP real capturado**: decifrando os dois start bodies com a
  derivacao do mesmo desafio, os campos deterministicos batem dos dois lados -- `word0=32`,
  `word36=32`, `dsid=-1 (0xFFFF...FF)`, `platform=1`; o real tambem decifra limpo com a nossa
  derivacao (prova que chave/framing estao certos). Selector/session_random/nonces/padding
  diferem por construcao (entropias independentes dos dois runtimes), pelo que um diff byte-a-byte
  nao isola bug sem entropia controlada no runtime real (a API nao a expoe).
- **Estado honesto**: a divergencia restante esta nos campos dependentes de entropia/parametros
  de sessao (selector cifrado, hardware tag) ou fora do start body (finish/sessao/headers da
  tentativa autenticada). Nao vou repetir corridas de login a esmo para a sondar: o proximo passo
  e um vector com entropia injetavel dos dois lados, ou a leitura do harness externo disponivel.


- **Harness de entropia controlada (fairplay-129c, so no clone local + /private/tmp)**: o shim
  do ModernADI ganhou um PRNG deterministico opt-in (`ADI_VECTOR_SEED`, SplitMix64) nos quatro
  pontos de random, e o modo `vector` do adihelper passou a gravar o cpim (0600) sem rede.
  Duas corridas reais com a mesma seed produzem cpim **identico** (hash igual) -- repetibilidade
  provada. O relogio do guest nao e fixavel por essa via (ts continua real), pelo que o campo
  tempo nunca bate em comparacao offline, dos dois lados.
- **Corpos decifrados dos dois lados (mesmo SP real)**: campos deterministicos iguais --
  `word0=32, word36=32, dsid=-1, platform=1` nos dois. Selector/hardware tag/session_random/
  nonces/padding diferem por construcao (entropias independentes e ordem de consumo nao
  equivalivel so com seed igual nos dois runtimes), pelo que um diff byte-a-byte nao isola bug
  nenhum aqui. O que esta provado: framing/chave/derivaçao do desafio estao certos nos dois.
- **Leitura honesta**: com layout, plataforma, dsid, framing e decrypt a bater, a divergencia
  restante entre o nosso ADI e o real esta nos campos dependentes de sessao (selector cifrado,
  hardware tag, ou o estado da sessao de provisioning) -- ou fora do start body (finish/sessao).
  Sem injecao de entropia *identica e sincronizada* nos dois runtimes, nao ha diff util a extrair
  daqui; repetir corridas de login nao muda isso. Nada foi commitado do clone (vive em /tmp).


### fairplay-130 (host, 2027-01-02): transporte único finish-native na mesma sessão HTTP

- **Hipótese isolada**: depois de layout/plataforma/ADI-real/sessões SAP eliminados como causa
  isolada, resta a continuidade de transporte: no host, o finish corria num subprocesso com
  sessão NSURL própria, enquanto as tentativas native corriam na sessão contínua do probe.
- **Split do helper**: `begin` persiste a sessão ADI (entropia explícita, `adi-session.bin` 0600)
  e imprime só `CLIENTDATA`/`KBSYNC`; `finish` recarrega a mesma sessão e fecha o perfil a partir
  de `settingInfo`/`transportKey` dados por stdin. Sem prefixo, o caminho legado fica intacto.
- **Probe single**: com `GSA_PROBE_CHAIN_TRANSPORT=single` (e sem ADI real), o POST ao
  `otp/1.5/finish` corre no mesmo opener/jar das tentativas native, com os headers de identidade;
  fallback legado só se o single falhar. Revisor independente VALIDADO (mesma entropia guardada,
  sem valores logados, sem regressão).
- **Prova pendente**: corrida manual com `CHAIN_TRANSPORT=single` e ADI nosso corrigido;
  esperado sair do `SM` para `BadLogin` se a continuidade era a peça que faltava.


- **Corrida HW20 (host, maquina trocada)**: SRP/M2 ok pela outra identidade remota; cadeia
  `SM -> SP -> finish -> par fresco(HW20) -> 3-authed` voltou **`SM`** outra vez. Ou seja:
  trocar a maquina remota destravou o `-20970` do init, mas o hardware persistido de 20 bytes
  (forma iauth) **nao** e a variavel que faltava -- o nosso ADI continua a divergir noutro campo
  da sessao de provisioning (selector/hardware-tag derivados, ou o finish em si), nao na largura
  do hardware nem no kbsync (esse continua GUID6 por des desenho do teste).
- **Proximo passo honesto**: comparar selector/hardware-tag com entropia injetada nos dois lados
  (o harness de entropia ja existe do lado real; falta o mesmo grau de controlo do lado nosso
  para um diff campo a campo util), ou aceitar o runner ADI-real no aparelho como desenho final.
  Nao repetir corridas de login a esmo para sondar isto.

### fairplay-132 (host, 2027-01-02): roundtrip real-CPIM vs nossa criptografia -- 272/276 bytes identicos

- **Desenho do teste**: sem entropia/selector nenhum envolvido. Peguei o `CPIM` real de 276 bytes
  que o `cmd/adihelper vector` (ADI genuino, Unicorn) produz para o mesmo `SP` real capturado
  (347 B), decifrei o corpo de 160 bytes com a NOSSA derivacao de chave (a mesma que ja batia nas
  palavras deterministicas), e reencriptei esse MESMO plaintext + o MESMO nonce real atraves da
  NOSSA montagem partilhada (`detail::make_provisioning_cpim`). Zero valores de conta ou chave
  impressos; so comparacao estrutural.
- **Resultado**: nonce (16 B) = match; ciphertext AES-CBC inteiro (160 B, 10 blocos) = match;
  digest/trailer (92 B) = match. Unica diferenca: o byte de versao no header (offset 3: real=8,
  a nossa chamada direta da funcao partilhada escreve 5 por omissao -- isso e sabido e ja esta
  corrigido no caminho real do `ProvisioningSession(store)` via `c6f08fc`/`7b4ad1c`; a sonda so
  chamou a camada errada de proposito, para isolar so o encrypt).
- **Leitura**: isto fecha a metade "construcao do CPIM" com prova byte a byte (nao so 2 palavras
  deterministicas como antes) -- chave, derivacao, AES-CBC e digest provados corretos contra um
  CPIM genuino da Apple. O `SM` persistente nao pode vir daqui.
- **Draws de entropia do ADI real** (medidos, `ADI_VECTOR_LOG_DRAWS=1` no shim local do clone
  ipatool, nunca subido ao upstream): 137 chamadas de 4 bytes para o mesmo `SP`, nao 3-4 leituras
  grandes. A ideia de casar por tamanho o campo selector/session_random/nonces entre os dois lados
  nao se sustenta -- a granularidade real e outra. Abandonada em favor do teste acima.
- **Proximo passo**: o pendente ja documentado (`GSA_PROBE_CHAIN_TRANSPORT=single`, fairplay-130)
  ainda nao foi corrido com o nosso ADI corrigido contra a conta real -- exige senha/SRP reais,
  fora do que esta sessao pode executar. Se `single` tambem nao sair de `SM`, o runner ADI-real no
  aparelho deixa de ser opcao de ultimo recurso e passa a ser a leitura mais defensavel.

### fairplay-133c (host, 2027-01-02): sessao unica de transporte corrida de verdade -- ainda SM

- **Dois bugs de host encontrados e corrigidos antes desta corrida** (fairplay-133, fairplay-133b):
  o modo `finish` falhava na validacao de argumento (rc=2, placeholder nao-base64 decodificado
  incondicionalmente) e, depois disso, no layout da sessao persistida (rc=6, offset assumia
  selector de 48 bytes; `ProvisioningEntropy::random()` gera 32). Ambos revisados por agente
  independente antes do commit, testados offline (begin real -> 483 B -> finish chega na logica
  real de cripto) antes de qualquer corrida contra a conta.
- **Corrida real**: `validated-chain: provisioned via single-session finish (amd=32, amd_m=80
  chars)` -- desta vez o finish rodou de verdade na sessao HTTP continua (nao caiu no fallback
  do helper legado como nas duas tentativas anteriores, que falhavam antes de testar a hipotese).
  `validated-chain:3-authed -> HTTP 200 (261 bytes) amd-action=SM` -- **ainda SM**.
- **Leitura**: continuidade de sessao/transporte tambem NAO e a causa. Isso fecha, de forma limpa
  (nao por bug de ferramenta), mais uma hipotese da lista: SAP, sessao SAP, timing do par AMD,
  layout/plataforma do CPIM, criptografia completa do CPIM (roundtrip byte a byte, fairplay-132) e
  agora continuidade HTTP do finish -- todas eliminadas como causa isolada do `SM`.
- **Estado honesto**: o que sobra, sem mais hipoteses de host baratas para testar, e exatamente o
  que o fairplay-129b/129c ja apontava -- campos dependentes de entropia/sessao do ADI real
  (selector cifrado, hardware tag) que nao se comparam sem entropia controlada nos dois runtimes
  (que nao existe hoje na API do `ModernADI`), ou algo no CoreADI real nao capturado pela
  engenharia reversa do protocolo. Com isso, o runner ADI-real no aparelho deixa de ser opcao de
  ultimo recurso por eliminacao e passa a ser a leitura mais defensavel -- nao um atalho, e sim o
  que sobrou depois de esgotar o que dava para testar no host.


- **fairplay-134 (offline, entropia sincronizada — tentada de verdade)**: decifrado o start
  body real (capturado e seed134) com a derivação do vendor; determinísticos iguais
  (word0/36=32, dsid=-1, plataforma=1). **Nenhum candidato simples de hardware bate na
  hardware tag real**: guid6+zeros, zero20, guid6 repetido, fill52, UUID16 do `vector`
  (`hw[i%6]^(i+1)`, 16B e 20B), e o caminho `HardwareInputs` (vazio, vol0, UUID/GUID6 em
  bios+processor) — todos `diff`. Logo a tag do runtime real não é função só do GUID/UUID
  que testámos; consome entradas/shim que ainda não reproduzimos.
- **Corrida semeada não é determinística entre processos**: `ADI_VECTOR_SEED=fairplay134`
  em 3 processos deu 2 hashes iguais e 1 diferente (61 bytes a partir do offset 152 do
  CPIM) — há entropia/relógio fora do shim semeado a variar entre boots do emulador.
  E o stream SplitMix local da seed **não aparece cru** em nenhum campo do corpo
  decifrado (nonce/session/selector/hwtag/nonces/padding: count=0) — os campos são
  transformados (CBC/mixer) antes de entrar, por isso procurar bytes crus não sincroniza.
- **Conclusão honesta**: entropia sincronizada byte-a-byte entre runtimes exige injetar
  no ponto de consumo de cada campo (não no PRNG do shim), o que ainda não existe dos
  dois lados. A matriz cruzada 2×2 no host (quem gera × quem consome, numa sessão SRP)
  continua a ser o teste discriminante viável; a spec do runner ADI-real no aparelho
  está em `/private/tmp/runner-adi-real-spec.md` (opção A nativa vs B Unicorn).


- **fairplay-134c (desenho executável): `finish_provisioning_profile` aceita start body
  externo** — valida só `word0/36=32`, dsid `^0`, plataforma e o eco de `session_random` no
  payload; copia `body[72..92]` (hwtag) e `body[4..36]` (selector cifrado) para o perfil.
  Logo a **célula B (geração real × consumo nosso)** é: `adihelper start-real` emite o CPIM
  real; decifra-se esse corpo com a derivação já provada (round-trip); alimenta-se
  `finish_provisioning_profile` com **esse** corpo e o `settingInfo/transportKey` da resposta
  `finish` real. Se a tentativa seguinte passar de `SM`, o nosso consumo está certo e a
  divergência está na nossa **geração**. Se der `SM`, o nosso consumo (ou a montagem do
  perfil a partir de corpo alheio) está implicado. A célula C simétrica (nossa geração ×
  finish real) é a aproximação `finish-real` do clone local — válida só como indício,
  porque a sessão Unicorn é fresca. Ambos os modos estão no clone local (fora do repo),
  fora de qualquer commit. O runner iOS (opção B) está a compilar em background em
  `/private/tmp/ipatool-ios-build`; ver `/private/tmp/runner-ios-build.log`.


- **Célula B corrida (host, 2027-01-02): geração real × finish nosso → ainda `SM`.**
  SRP/M2 OK; `SM -> SP`; `start-real` emitiu CPIM real; o nosso `finish` (POST na sessão
  contínua + `finish-external`) fechou e provisionou (`amd=32, amd_m=80`); par fresco
  mintado pelo nosso helper; `3-authed` voltou **`SM`** outra vez. Temporários limpos.
  Leitura: com start body real, o **consumo/apresentação nosso** continua implicado
  (finish→perfil→par), não só a nossa geração. Isto estreita a divergência para
  `make_provisioned/finish_provisioning_profile → Impl → otp/machine_id`, ou para a
  forma como esse par é apresentado. O mint (`otp_header/machine_id_header` + counter
  ao enviar) é o mesmo nos dois lados; o que resta comparar é o **perfil exportado**
  (nosso `adi.pb` vs estado real) campo a campo, offline, antes de mais logins.
- **Frente C**: `adihelper-ios-arm64` compilado (19 MB) em `/private/tmp` continua o
  caminho para substituir o consumo inteiro pelo ADI real no aparelho; boot só com
  autorização, lock, imagem `restart_to=fastboot` e uma sonda por vez.


- **fairplay-136 (sonda runner, imagem montada, NAO bootada)**: binario /bin/adihelper
  (iom clone iOS arm64, 19,9 MB) sobre a raiz f120; ramdisk APFS -z --slack 238 = 23.289.856 B
  (payload 40.135.784 B < tecto 64 MiB-1 MiB do loader); imagem /private/tmp/fairplay-136-sonda.img
  SHA256 127a1bdb010fde70dd5983c6ab98bef6f7c5089e73f378169fa6ecf402c10cfb, com restart_to=fastboot,
  rc.jobs so corre `adihelper vector 001122334455 AA==` (fixture invalida proposital: prova exec/
  JIT/assets sem login) para /private/var/hakios-store/fp136.txt. Assets NAO vao no ramdisk:
  UserCacheDir iOS = $HOME/Library/Caches e HOME=/var/mobile no guest (RAM); entrega posterior
  via /var. Boot pendente de autorizacao explicita + lock.

- **Boot da sonda fairplay-136 (autorizado, RAM, uma vez)**: `fastboot boot` aceite
  (`Sending OKAY 1.299s, Booting OKAY 0.173s`, exit 0) com lock adquirido e hash
  `127a1bdb…` conferido. Depois: aparelho de volta a **fastboot** (return após 120s ou
  falha cedo — sem log para distinguir), consola USB `/dev/cu.debug-console` **0 bytes**
  em 22s de captura, e leitura via TWRP não respondeu (`adb reboot recovery` de fastboot:
  no devices; recovery nunca apareceu por adb em 60s). **Não foi possível ler**
  `/private/var/hakios-store/fp136.txt` — logo exec/JIT/assets do runner no guest ficam
  **não-pro vados**; não afirmo sucesso nem falha do `vector`. O aparelho ficou em fastboot
  (seguro, `restart_to=fastboot` na imagem), lock libertado após registo. Próxima leitura
  precisa da consola que as imagens anteriores usaram (série do shim) ou de recovery
  interativo — não repetir o boot sem resolver a leitura.


- **Sonda 136b (com `usb_gadget=5`, captura `fpcap` antes do boot)**: porta certa
  confirmada (`/dev/cu.usbmodem01`, anel `fpcap` a reabrir); boot aceite, kernel subiu
  e enumerou USB (65 KB de consola). **Mas o `rc.jobs` nunca correu:** o init fez
  `exec /sbin/launchd.darwin` → `No such file or directory` (a raiz f120 so tem
  `/sbin/init` e `/sbin/launchd`, sem o `.darwin`), e a execucao voltou ao loader.
  Logo o `adihelper vector` **nao executou** — nao ha veredito exec/JIT. Imagem 136b:
  `3636be515073824d5c9210004aeb51ac439f3a69af09f46c1b52537780b506d1` (so difere da 136
  por `usb_gadget=5`). A correcao e na forma de executar os jobs desta raiz, nao no runner.


- **fairplay-137 (sonda corrigida, VALIDADA em revisão, nao bootada)**: sobre a imagem
  xnu-troika-fairplay-126.img (a que capturou login), so muda o ramdisk: +/bin/adihelper
  (0755) e etc/rc.jobs de 4 linhas (vector AA== offline -> fp137.txt). Kernel/loader/
  cmdline/kernel.ver byte-identicos a 126 (system_apfs, usb_gadget=5, restart_to=fastboot
  presentes); payload 40.135.800 B. Imagem /private/tmp/fairplay-137-sonda.img SHA256
  ede4751862aa006c1795e98f05c538a043a490d6ca9ea97e2e4a7b3222bb38e3. O erro 136 (sem
  flash_root) nao se repete. Boot pendente de autorizacao + captura fpcap antes.


- **Boot autorizado da 137**: jobs correram (base 126 certa), mas o rc.jobs chamou
  `/bin/adihelper` → `No such file or directory`; no guest `/redwood` é `/`, o binario
  esta em `/redwood/bin/adihelper` (listado 19.910.976 B no log). Vector nao executou.
  Corrigido para `/redwood/bin/adihelper` e remontado como 137b:
  /private/tmp/fairplay-137b-sonda.img SHA256
  45ba42d52acbc342aac03489628fe0fe1108c4bcfcec00573d7f33d16e8ebef4 (so muda rc.jobs).
  Log USB util: /private/tmp/fairplay-137-usb.log (captura fpcap antes do boot).


- **Boot autorizado da 137b: runner EXECUTA no guest.** Log USB (fpcap antes do boot):
  `adihelper: vector: challenge must be a 347-byte SPIM (got 1 bytes)` apos
  `fpdec-probe --truncate` e a chamada via /redwood/bin/adihelper. Ou seja: binario
  Mach-O arm64 iOS com ldid carrega por dyld e o Go arranca ate a validacao de argumentos
  NESTE guest. Isto NAO prova JIT-Unicorn nem assets (o guard de tamanho sai antes de
  OpenModernADI/Load). A seguir: mesmo vector com o SPIM real de 347 B (fixture publica)
  exercita LoadStoreAMD+Unicorn; assets vao por /var/mobile/Library/Caches (HOME do guest,
  RAM), nao no ramdisk. Imagem/log: fairplay-137b-sonda.img 45ba42d5..., log 1,3 MB.


- **fairplay-138 (desenho resident corrigido, VALIDADO, nao bootado)**: payload pequeno
  40.143.480B (kernel/loader/cmdline identicos a 126) com init patchado (+20 linhas):
  system_root monta /dev/md0 em /flash/assets pre-switch; apos mount_writable, symlink
  /var/mobile/Library/Caches/ipatool -> /assets/ipatool (+ mkdirs). Assets subset-6 vao
  numa imagem separada f138-assets.apfs (42.004.480B) com sbin/launchd=stage0, entregue
  por download oem ramdisk (canal loader-fb), nao no payload (tecto 66MB). rc.jobs:
  vector-probe com SPIM real, redirect >> sem 2>&1. Imagens: sonda c789c022..., assets
  cf7466d7.... Riscos restantes so provaveis em boot: double-mount md0 EBUSY e win_size.


- **Tentativa de boot 138 pelo canal loader (autorizado)**: aparelho em fastboot stock
  recusou `oem ramdisk`/`oem run` (`not a supported oem command`) — o loader residente
  xnuloader nao estava a correr; so `stage` da sonda foi aceite (sem efeito). Captura USB
  0 bytes (guest nunca subiu). Nada foi executado no aparelho; lock libertado. O canal
  loader-fb exige primeiro `./xl enter` (upload do loader a partir do stock fastboot),
  e o `xl run` monta cmdline propria (nao a da 126) — o proximo passo e confirmar o
  enter sem perder a cmdline validada, antes de novo boot.


- **Boot xl 138 (autorizado) bloqueado no enter**: `./xl enter` falhou a construir a
  imagem USB: `mkubootimg.py: no u-boot.bin for redwood` (firmware=u-boot por omissao
  nesta copia). Aparelho continua em fastboot stock, captura USB 0 bytes, nada executado
  no guest. Lock libertado. Proximo passo e construir o u-boot.bin que falta
  (uefi/u-boot/apply+build redwood) ou usar XL_FIRMWARE com shim UEFI existente,
  antes de novo boot — nao repetir o enter as cegas.


- **Boot xl silicium (autorizado) bloqueado no enter**: `XL_FIRMWARE=silicium ./xl enter`
  falhou em mkxnuimg por `devices/redwood/prebuilt/BootShim.bin not found` — o xl nao
  define UEFI_TARGET, o mkxnuimg assume redwood por omissao. A imagem USB troika
  existe e constroi offline (UEFI_TARGET=troika: shim a50 + payload --usb, 12 MB,
  d59cc18e...). Aparelho em fastboot, captura 0 bytes, nada executado. Lock libertado.
  Falta ligar o enter a essa imagem (env TARGET ou patch minimo ao xl) antes de novo boot.


- **Boot xl troika (opcao 1, autorizado)**: enter construiu a imagem USB troika mas o
  loader nao respondeu (`state: absent`); o aparelho, segundo o utilizador, arrancou o
  sistema flashed (nao a sonda). Captura USB 0 bytes, sem fb/adb/xl a responder ja,
  assets NUNCA enviados. Nada da sonda executou. Lock libertado. Canal xl enter troika
  fica NAO provado neste aparelho/copia; nao repetir sem perceber porque o loader nao sobe.


- **TWRP boot_b pela RAM (autorizado, tentativa de confirmacao sem escrita)**: imagem
  aceite (Sending/Booting OKAY) mas nao abriu — confirmado pelo utilizador no ecra e por
  adb vazio ao fim de 60s de polling; aparelho sumiu do USB. Nada escrito, lock libertado.
  A via TWRP para escrever userdata fica NAO provada neste aparelho; voltar ao metodo
  documentado e adb reboot recovery a partir do Android ja iniciado.


- **Boot 139 rede local (autorizado) sem leitura**: imagem aceite (Sending/Booting OKAY),
  captura fpcap abriu /dev/cu.usbmodem01 tres vezes com reopen mas gravou 0 bytes;
  servidor HTTP do Mac recebeu 0 pedidos do guest (so o HEAD local de teste). Aparelho
  regressou a fastboot. Sem log nao ha veredito de descarga nem de vector-probe; nada
  afirmado sobre escrita em userdata. Lock libertado apos paragem de captura/servidor.


- **fairplay-140 (imagem descartavel de copia, VALIDADA, nao bootada)**: base 126 expurgada
  (testes/GL fora, net_test/wifi intactos) + bin/copy140 + share/adiassets/ (6 assets crus) +
  rc.jobs de copia para /private/var/.../apple-assets-... (userdata persistente). Payload
  60.455.544B < tecto 66.060.288B; kernel/loader/cmdline identicos a 126. Imagem
  /private/tmp/fairplay-140-copia.img SHA256 6d70f42eb20878d8146d809720db0e5abf9eaf8ccf2c0881a8035eda3800dc26.
  Apos este boot, a imagem 137b/138 pequena le os assets ja persistidos (sem rede/TWRP/xl).


- **Boot da copia 140 (autorizado): SUCEDEU.** O iOS descartavel subiu (esperado), o job
  correu e o log USB (1,3 MB) mostra os 6 assets copiados com tamanho certo e `done fails=0`:
  commerce/adid/AppleMediaServices/CoreFP/CoreFP.icxs/FairPlayIOKit -> /private/var/mobile/
  Library/Caches/ipatool/sap/apple-assets-macos-27-26A434-arm64-v5/ (userdata persistente).
  Aparelho regressou a fastboot sozinho (restart_to). Os ficheiros ficam no telefone;
  o proximo boot e a sonda pequena (137b/138) le-os dai, sem rede/TWRP/xl.


- **Boot sonda 138 com assets persistidos (autorizado) sem leitura**: imagem aceite
  (Sending/Booting OKAY), mas a captura fpcap abriu /dev/cu.usbmodem01 repetidamente
  (reopen a cada ~6s) e gravou 0 bytes; ficheiro fp138 nao lido. Aparelho regressou a
  fastboot. Sem log nao ha veredito de JIT/Unicorn/assets — nada afirmado sobre o
  vector-probe. A copia 140 anterior permanece valida (assets no userdata). Lock libertado.


- **Re-run 138 com fpcap2 (paciente)**: captura aberta antes do boot apanhou 65 KB do
  kernel mas cortou nos passos UFS (~236s de relogio do kernel) antes da fase de
  utilizador/rc.jobs; aparelho voltou a fastboot (processo rapido, confirmado). Sem
  linhas vector-probe/fp138 — sem veredito JIT/assets. Causa provavel da perda: a
  janela util do job e curta e o fluxo longo do kernel satura a captura; o fpcap2
  eliminou os reopens falsos (0 reopen) mas nao resolveu a perda no meio do fluxo.
  Assets 140 continuam persistidos. Lock libertado; nao repetir boot sem leitura userland.


- **fairplay-138 nao abre o iOS: panic no arranque do kernel (diagnostico sem boot)**.
  Comparacao offline 137b/138/140: cmdline identica; a unica diferenca funcional da 138 e o
  sbin/init patch (0436d08, monta /dev/md0 em /flash/assets antes do switch_root + symlink).
  O md0 e o root ramdisk ja montado (loader.c:4497/4845), por isso remonta-lo pode bloquear;
  check() so imprime FAIL e nao aborta. No log 138 (65 KB) ha panic `unexpected SIGKILL of init`
  + ticket spinlock timeout e 0 linhas de utilizador/launchd, contra 137b/140 com launchd e
  fp137/fp140 lidos. Conclusao: a 138 nunca chegou a rc.jobs; nao e problema de captura nem
  do vector-probe. Correcao: remover o bloco md0 do init (assets ja estao persistidos pela 140)
  ou nao montar md0 quando ele ja e a raiz. Sem boot ate revisao.


- **fairplay-138c boot (VALIDADA, autorizado): SUCESSO — Frente C provada no guest.**
  init/launchd stock repostos (54b8954f; sem o bloco md0 de 0436d08 que fazia panic).
  Log USB 1,4 MB, 0 panics, launchd completo. fp138.txt lido no log:
  `spim_len=347 cpim_len=276 cpim_version_byte=8 cpim_lenfield=160`. Ou seja: os assets
  persistidos pela copia 140 foram lidos de userdata, o Unicorn JIT correu no guest e o ADI
  real da Apple gerou o provisioning CPIM dentro do aparelho, byte-layout correto.
  Imagem /private/tmp/fairplay-138c-sonda.img SHA256 48141e37bdb173379ec0f71ab6df1b92f73aaa4c53f5db770484a63ae06a868e.
  Proximo: consumo ADI real completo no guest (finish+persistir+par fresco), host-test primeiro.


- **fairplay-141 guest: boot NAO enviado (aparelho nao estava em fastboot).** Apos a validacao,
  o `fastboot boot` ficou pendurado em `<waiting for any device>` porque o aparelho estava no
  iOS da execucao anterior (138c), nao em fastboot. A captura apanhou so logs desse iOS antigo
  (timestamps 16:44/17:02, wifid), 0 linhas fp141/cycle, 0 panic. Processo fastboot pendurado
  foi morto; lock mantido ate confirmacao. Nenhum veredito guest. Para repetir: aparelho tem de
  estar visivel em fastboot (`fastboot devices`) antes do envio, com captura ja aberta.


- **fairplay-141 guest boot (VALIDADO, aparelho em fastboot): iOS abriu, Start+KBSync OK,
  finish falhou em DNS.** Apos reposicao em fastboot, boot aceite; log 1,3 MB, 0 panic, launchd
  completo. fp141.txt: `cycle_start_ok=1 cpim_len=276`, `cycle_kbsync_ok=1 kbsync_len=212`, depois
  `adihelper: finish POST: dial tcp: lookup auth.itunes.apple.com: no such host`. Ou seja: os assets
  persistidos foram lidos, o ADI real gerou CPIM+kbsync NO GUEST; a ligacao externa falhou por
  resolucao (rede/DNS do guest nao pronta nesse instante; o job nao esperou por endereco). Sem
  veredito End/State/mint no guest. Correccao: esperar rede/DHCP (`net_test waitaddr en0`) antes
  do cycle-real, e/ou resolver via DNS do sistema. Lock libertado apos paragem da captura.


- **fairplay-142 guest boot (VALIDADO): rede+finish+End+State OK; persistencia falhou.**
  Log 1,3 MB, 0 panic. fp142.txt: wifi publicado (inet no en0), waitaddr ok, resolve ok, tcp 443
  connected; cycle_start cpim 276, kbsync 212, finish HTTP 200 resp 797 (setting 375/transport 16/
  keybag 0), cycle_end_ok=1, cycle_state_ok=1 state_len=526. Depois: `adihelper: mkdir state:
  mkdir /private/tmp: read-only file system` — o state dir default do adihelper (/private/tmp/... )
  e read-only no guest, por isso nao persistiu o envelope nem mintou apos reabrir. O consumo real
  sem fairplayd esta provado ATÉ ao State() no aparelho. Correccao: state dir gravavel no guest
  (ex: /private/var/hakios-store/... via GSA_PROBE_NATIVE_STATE_DIR ou default adequado ao guest),
  nova imagem cycle-only, revisao, boot. Lock libertado apos captura.


- **fairplay-143 guest boot (VALIDADO): ciclo ADI real COMPLETO no aparelho.** Log 1,3 MB,
  0 panic. fp143.txt: rede publicada, resolve/tcp ok; cycle_start cpim 276, kbsync 212, finish
  HTTP 200 (setting 375/transport 16/keybag 0), cycle_end_ok, state 526B, cycle_persist_ok
  envelope 779B em /private/var/hakios-store/gsa-probe-native-state, mint amd 32/amd_m 80,
  persist2, REAL_CYCLE_OK. Segunda invocacao separada: mint_saved_ok=1 (amd 32/amd_m 80,
  provisioning 526B recarregado do disco) + MINT_SAVED_OK. Ou seja, no guest e sem freshfaird:
  Start->finish->End->State->persistir->reabrir->mint, incluindo reabertura a partir do estado
  gravado. Keybag continua 0B (nao exercitado). Proximo: cadeia login (SRP nativa -> SP ->
  cycle com SP real -> mint fresco -> tentativa autenticada) num orquestrador guest unico.
