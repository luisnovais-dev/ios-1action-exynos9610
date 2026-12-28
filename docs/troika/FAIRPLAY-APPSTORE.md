# FairPlay, login, App Store e iCloud: investigação

Estado em 2026-12-28. **Decisão do mantenedor: FairPlay, login, App Store e iCloud estão no escopo**,
como parte do objetivo de aparelho utilizável. Fora do escopo é o método de contornar o FairPlay ou de
apresentar o aparelho aos servidores da Apple com chaves ou identidade copiadas de outro equipamento
([ROTEIRO.md](ROTEIRO.md)).

Este documento é investigação, não implementação. Ele separa o que um projeto afirma, o que foi relatado
no aparelho e o que só existe em código. Nada aqui foi testado no troika.

## As camadas, separadas

Os relatos dos outros ports misturam cinco coisas diferentes. Para o troika, elas são metas separadas,
nesta ordem de dificuldade:

1. **Catálogo** da App Store navegável, sem Apple ID. Exige requisições assinadas, não exige conta.
2. **Login** com Apple ID, que exige códigos de dispositivo aceitos pelos servidores da Apple.
3. **Download e instalação** de aplicativos, que exigem sessão de loja válida.
4. **FairPlay**: abrir aplicativo protegido, que exige chave de descriptografia ligada a um enrollment.
5. **iCloud**, que por sua vez são três coisas: login, sincronização e push.

Acima disso ficam ativação, SEP e keybag. Nenhum port para Android tem Secure Enclave Apple, portanto
nenhum tem keybag protegido por UID de hardware nem atestação genuína de aparelho Apple. O que existe é
ativação local, keybag simples e keystore substituto. Apple Pay, Wallet e serviços que exigem aparelho
Apple atestado continuam fora de alcance técnico, mesmo que o login um dia funcione.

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
do XNU/HakiOS em APSL 2.0, e o restante arquivo a arquivo. Reaproveitar exige conferir cada arquivo. As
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
a autorização `.fpauth` de um Mac Apple Silicon, dizendo com todas as letras que um Android não gera as
chaves de autorização da conta sozinho.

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

1. **Pré-requisitos no aparelho.** Sem Wi-Fi estável dentro do iOS, `/var` persistente e relógio correto,
   nem o diagnóstico do S9+ se reproduz de forma confiável. Assinaturas e sessões são sensíveis a hora
   errada e a estado que some a cada boot. Hoje, na `main`, Wi-Fi no iOS não foi testado e o `/var` está na
   RAM; fora da `main`, a varredura passiva passou e o `/var` persistente foi visto no aparelho.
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
pessoa, mas também não é o aparelho se apresentando como o que ele é. Antes de qualquer implementação, o
mantenedor precisa decidir, com os riscos ditos:

- se aceita esse método, com Apple ID reserva e risco de conta assumido;
- se aceita só até onde der sem ele, por exemplo catálogo sem login, ou login sem FairPlay;
- e o que nunca entra no repositório público: nenhuma credencial, enrollment ou identidade, de quem quer
  que seja, coerente com a regra que já vale para o fork.

Enquanto essa decisão não existir, o trabalho nesta frente é só diagnóstico e leitura.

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

## Como reaproveitar sem copiar

Decisão do mantenedor, 2026-12-28: inspirar-se nos projetos existentes e fazer similar, mas não igual,
referenciando para manter os créditos. Na prática, isso é o mesmo método já usado no driver de toque:
aproveitam-se os fatos e a arquitetura, não a expressão do código alheio.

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
