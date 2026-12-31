# Entrega por fase: FairPlay, App Store, login e iCloud (troika, 2026-12-29)

Formato pedido pelo mantenedor: para cada fase, o critério de pronto copiado da fila, a investigação
(repositórios consultados, achados, créditos), a decisão (reaproveitar / adaptar / implementar do zero),
o artefato que comprova o critério, o status honesto (provado aqui / relato de terceiros / desenho no papel)
e a próxima fase. Detalhe de fundo e fontes em [FAIRPLAY-APPSTORE.md](FAIRPLAY-APPSTORE.md).

**Aviso de estado:** escrito em 2026-12-29, antes de o mantenedor liberar o aparelho. Desde 2026-12-29 à noite o
troika foi usado em rodadas numeradas (`fairplay-1` a `fairplay-41`; log e hashes em
[FAIRPLAY-APPSTORE.md](FAIRPLAY-APPSTORE.md)); onde cada fase tem prova de host e/ou de aparelho está dito no
próprio status de cada uma, com a data. Nenhuma credencial real (o `.fpauth` do M1 do mantenedor, a credencial de
iPhone ou o `enrollment.snapshot`) foi lida, copiada ou listada; nenhum binário da Apple entrou no repositório.

## P0 — Enxergar o catálogo sem login real

**Critério de pronto (copiado):** App Store lista o catálogo (apps, metadados, preços) sem Apple ID real logado;
catálogo renderiza a partir do ambiente hospedado; nenhum login real é exigido; log ou captura verificável.

**Investigação.** Catálogo anônimo é alcançável por (i) storefront respondido a AMS/ACAccount, (ii) conta local
sintética, (iii) AMS não travar em FairPlay, (iv) Mescal/SAP local e (v) HTTP/3 e cookies domados; o caminho mais
completo é o do [ios-hyper](https://github.com/melvincarroz/ios-hyper) (`49d6b60`, sem licença única;
`components/apple-id/src/inject_store.c`), com [tiann/iauth](https://github.com/tiann/iauth) (`9e2a1e3`, GPL-3.0) e
[NamiOS](https://github.com/DenialOfGravity/NamiOS) (`1728c52`, MIT) usando `sapd`/`namisapd` local. Só o ios-hyper
tem relato concreto de catálogo anônimo; iAuth e NamiOS chegaram a login/loja com signer local. Nenhum port
iOS 16.5 registrou catálogo anônimo funcionando. Fonte primária do troika continua a sessão do upstream em
`core/docs/ru/notes.md` (bag 200, `fairplayd.H2` morrendo 26 vezes, conteúdo nunca pedido).

**Decisão:** adaptar (sem copiar GPL). Seletores conferidos no próprio cache dyld 20F66 (não em doc de terceiros).
Implementados em `core/userland/src/inject_store.c` os ganchos de storefront/conta/bag:
`-[ACAccount ams_storefrontForMediaType:]`, `-[AMSBagActiveAccountProvider bagStorefrontForAccountMediaType:]`,
`-[AMSBagFixedAccountProvider bagStorefrontForAccountMediaType:]`, `-[AMSBagNetworkDataSource cachedStorefront]`,
`-[ACAccountStore _ams_localiTunesAccountForAccountMediaType:updateStorefront:]`,
`-[ACAccountStore _updateStorefrontInLocalAccount:]` (responde `+[AMSBinaryPromise promiseWithSuccess]`),
além dos três anteriores. Os fatos de onde a AMS chama vieram de leitura de iAuth/ios-hyper, creditados no
cabeçalho do arquivo e em [SOURCES.md](../../SOURCES.md); os corpos C são escritos de novo aqui.

**Artefato:** código em `core/userland/src/inject_store.c` (compila para `arm64-apple-ios16.5`, só compilação);
teste de host `core/tools/inject-store-test.sh` com classes de imitação — **8 seletores, `appstored: ok`,
`AppStore: ok`, `other: ok`**. A seleção de strings confirmada no cache 20F66 está registrada em
[FAIRPLAY-APPSTORE.md](FAIRPLAY-APPSTORE.md).

**Status honesto (atualizado 2026-12-30):** **provado no aparelho** — com o signer Mescal/SAP local (`sapd`), o
Store AMD, os ganchos de storefront e a rede do Wi-Fi funcionando, o catálogo anônimo da App Store abriu na
`fairplay-16` (37+ assinaturas Mescal, 0 `verificationFailure`/401) e segue abrindo nas rodadas seguintes
(`fairplay-22..41`, 22–37 assinaturas, Today com cards; screenshots no histórico). Restam 429 ocasionais de
seções de editorial (rate limit da Apple, não bloqueio). P0 **concluído no aparelho**.

## P1 — Não travar esperando o daemon de assinatura

**Critério de pronto (copiado):** o fluxo não bloqueia indefinidamente esperando `sapd`; `sapd` responde ou há
fallback documentado; nenhum bloqueio indefinido observável.

**Investigação.** Padrão vencedor nos projetos: short-circuit de XPC de `com.apple.fairplayd*`/`fpsd*`;
responders imediatos a `AMSFairPlayContext`/`AMSKeybag`/`SSVFairPlay*`; `reversePushEnabled=2`; signer local com
timeout curto e fail-closed (iAuth `function_hooks.mm` e `auth_compat.mm`, GPL-3.0, não copiados; OneiOS
`docs/sapd.md`; AppleAuthStore PRs). No troika, o `fairplayd.H2` presente sai com `exit(0)` (~10 ms) e o
`appstored`/`AppStore` ficam pendurados em promessas AMS; o log de 08:30 mostrou `_sharedComponentFairPlayDeviceType`
substituído e chamado, e o erro antigo -45061 removido.

**Decisão:** adaptar. O gancho de tipo de dispositivo já existe; o que falta é responder curto-circuitando as
portas XPC do FairPlay e os textos de erro imediatos. Seletores conferidos no cache 16.5:
`fairplayContextIDWithError:`, `fairplayContextWithError:`, `AMSFairPlayContext`, `AMSKeybag`, `AMSMescalFairPlay`
e `reversePushEnabled` existem no 20F66; `_AMSFairPlayGetDeviceType` **não** (0 ocorrências), o nome da versão
é `AMSFairPlayGetDeviceType` (string de log) e `_sharedComponentFairPlayDeviceType` é o seletor de instância.

**Artefato:** `inject_store.c` ganhou as portas `AMSFairPlayContext fairplayContextIDWithError:`,
`fairplayContextWithError:`, `AMSKeybag fairplayContextWithError:` e `fairplayContextIDWithError:` que devolvem
`nil`/`0` imediatamente (sem esperar o XPC do `fairplayd.H2`), com guarda de tipo de retorno;
`sh core/tools/inject-store-test.sh` cobre as portas (`appstored: ok`, `AppStore: ok`, `other: ok`) e
`inject_store.c` compila para `arm64-apple-ios16.5`. Em 2026-12-30 (P1, `fairplay-41`, `c4744811…`) entraram
também os hooks de reverse push / assinatura remota, seguindo iAuth e AppleAuthStore:
`+[AMSDefaults reversePushEnabled]` → 2 (`AMSDefaultsReversePushDisabled`), `-[AMSURLProtocolHandler
_shouldEnableReversePushForTask:]` → NO (sem esperar o APSR/`apsd`, que este rootfs não provisiona),
`+[AMSDefaults enableRemoteSecuritySigning]` e `-[AMSURLRequestEncoder enableRemoteSecuritySigning]` → NO
(assinatura local via `sapd`); o teste ganhou classes de imitação e checa os quatro (9 ok). No aparelho, na
`fairplay-41`, os quatro instalam e são chamados em `appstored`/`AppStore` (`reverse push for task asked:
answered NO without waiting on apsd`, `remote security signing asked: answered NO`), e o catálogo anônimo
carregou (22 assinaturas Mescal, Today com cards) sem espera de APSR; os três `not found after 30 s` são
seletores que o 16.5 não tem (já registrado).

**Status honesto:** **provado no host** que as portas respondem rápido e preservam o original fora dos
alvos; **provado no aparelho** (`fairplay-41`) que os hooks de reverse push/assinatura remota instalam e
respondem em `appstored`/`AppStore` reais e que o catálogo anônimo carrega sem espera de APSR. O fluxo em
que o `fairplayd`/reverse push realmente aparecem (compra/login) não foi exercitado porque depende do P3. P1
**concluído no escopo do P0 (catálogo anônimo)**, não no fluxo autenticado.

## P2 — Identidade alinhada

**Critério de pronto (copiado):** servir a identidade sintética persistente onde hoje se lê a inventada pelo
loader; identidade consistente entre reboots; verificável por leitura de arquivo/estado.

**Investigação.** `core/tools/store-identity.py` já cria, em diretório privado 0700 e arquivo 0600, `identity.json`
com `device_uuid`, `store_guid` de 12 hex, `presentation: mac` e camadas provisionadas (testado no host). A lição
do AppleAuthStore PR #13 (JeremyGeeker, 2026-12-29, iPadOS 27) foi alinhar `AMSDevice.deviceGUID`,
`uniqueDeviceId` e `SSDevice.uniqueDeviceIdentifier` ao `store_guid` (HTTP 500 → 200 no `buyProduct`).

**Decisão:** adaptar. `inject_store.c` agora substitui `+[AMSDevice deviceGUID]`, `+[AMSDevice uniqueDeviceId]` e
`-[SSDevice uniqueDeviceIdentifier]` e devolve o `store_guid` de `identity.json` (em `/private/var/hakios-store/
identity.json`; `HAKIOS_STORE_IDENTITY` sobrescreve o caminho só para o teste de host); sem arquivo, preserva o
comportamento original; o GUID nunca é impresso inteiro.

**Artefato:** código no `inject_store.c` (compila para `arm64-apple-ios16.5`); **`core/userland/src/store_identity.c`**
(o userland não tem Python), gêmeo em C do `store-identity.py`, com `--ensure` idempotente para o boot,
`--init` que recusa sobrescrever, `--show` só com sufixo do GUID e `--mark LAYER`, gravando
`/private/var/hakios-store/identity.json` (0700/0600) — compila para `arm64-apple-ios16.5`; `build.sh` ganhou
`STORE_IDENTITY=1` (copia para `root/bin/store_identity`, ainda sem linha no `rc.jobs`). Teste de host
`sh core/tools/store-identity-c-test.sh` (**ok**) e prova cruzada: `sh core/tools/inject-store-test.sh`
agora roda três cenários — identity.json gerado pelo `store_identity.c` / JSON no formato antigo / arquivo
ausente — **9 ok** (`appstored`, `AppStore`, `other` em cada um); os três seletores recebem o GUID do
arquivo quando ele existe. Também foi corrigido o `provenance-check` para aceitar os `.strings` em texto
puro do instalador (vieram da `main`, MIT) — antes falhava em 3 arquivos herdados.

**Status honesto:** **provado no host** que o `store_identity` gera o arquivo no formato lido pelos ganchos e
que os três seletores devolvem o GUID em `appstored`/`AppStore`; **não provado no aparelho**: o arquivo ainda
não é criado no `/var` do troika no boot (falta linha/ordem no `rc.jobs` ou no `init`), a consistência entre
reboots não foi testada e a `provenance-check` agora passa com 0 problemas. P2 **parcial**.

## P3 — Login com Apple ID

**Critério de pronto (copiado):** login completa com conta reserva; conta aparece nos Ajustes; App Store reconhece
o dono; log verificável.

**Investigação.** iAuth (`9e2a1e3`, GPL-3.0) tem login real via AuthKit/SRP com Anisette/ADI/NAC locais e se
apresenta como Mac (`Mac14,2`/macOS 26.6), com fallback Configurator; OneiOS `docs/sapd.md` (SAP-200/`sapd`),
NamiOS `namisapd` nativo; ios-hyper faz 2FA pela página da Apple e usa Anisette próprio. Hooks de sign-out
conhecidos (iAuth/OneiOS: `AAUISignOutFlowControllerDelegate`, `AAUIDeviceLocatorService`, `ACDAccountNotifier`
etc.) mudam entre iOS 27 e 16.5 e precisam ser revalidados no 20F66. iAuth issues #16/#30/#31/#37: callback de
`AIDAServiceOwnersManager` sem timeout, 2FA indo para "MacBook", ausência de token APNs e conta bloqueada após
repetição. `sapd` assina, não descriptografa. Créditos nos relatórios e no `SOURCES.md`.

**Decisão:** adaptar o conceito (fail-fast, Anisette local já vendorizado em `apple-auth`, apresentação Mac) e
**implementar do zero** o que for GPL; nada de copiar `auth_compat.mm`/`function_hooks.mm`. O `sapd` próprio
depende de um motor que rode CoreFP/AppleAccount; no troika ainda não existe.

**Artefato:** `inject_anisette.mm` + `inject_anisette_crypto.cpp` + `apple-auth` ADI vendorizado (compilados
em `arm64-apple-ios16.5`; o teste de host `anisette-adi-host-test.sh` exercita o provisionamento com challenge
inventado e a rejeição esperada). O login real **não foi implementado**; os hooks de sign-in/sign-out e o `sapd`
seguem como trabalho de aparelho/porta.

**Status honesto:** **provado no host** só que o módulo ADI e a criptografia ligam e executam a validação;
**relato de terceiros** para login nas outras gerações; **não provado no troika**. P3 **não está concluído**. Atualização 2026-12-30 (fairplay-18..40): o login chegou ao SRP `o=init` do `akd` (provisionamento Anisette
próprio aceito, identidade/MD/`cpd` alinhados ao provisionamento — regra do GSA confirmada nas referências), e o GSA
sempre responde `Status ec=-80044` ("This action cannot be completed at this time.", `AKAuthenticationError -7018`) no
`o=init`, com conta real (`fairplay-22`) e fictícia (`fairplay-34..40`), App Store ou Settings; sem anisette o edge devolve
503. A provisão nativa do `akd` retorna `AKAnisetteError -8008`. Resta uma tentativa com a conta real na configuração
atual; a hipótese de atestação (BAA) não é testável no AuthKit 16.5, que não tem essas classes. **Atualização
2026-12-30 05:44 (fairplay-42/43): a causa do `-80044` foi achada e corrigida** — `persistent_device_id()`
devolvia um UUID novo a cada chamada (o diretório de estado não era criável pelos processos `mobile`), então um
mesmo request SRP misturava várias identidades (headers, `cpd`, provisionamento ADI); com um UUID sintético fixo
(`52454457-4F4F-4400-8000-000000000001`, ver FAIRPLAY-APPSTORE.md) o request ficou coerente e o GSA passou a responder `ec=-1
"Error while SRP initial authentication : Unexpected response from IDMS Server"` para `test@example.com` — o
mesmo resultado do cliente de referência `apple-auth` no host para uma conta inexistente (confirmado nos dois
contextos: Settings `icloud` e App Store `itunesstore`; o e-mail do `u` agora é mascarado no log). Falta a
tentativa com conta real na configuração atual.

## P4 — Autorização importada do M1

**Critério de pronto (copiado):** work key derivada; app cifrado decripta e abre; IPA de entrada inalterado;
nenhum binário da Apple empacotado; log/artefato verificável.

**Investigação.** O motor FairPlay offline da [WindySha/iOSStore](https://github.com/WindySha/iOSStore) no pin
`9883225cbacb7af257477d009eaa2ef1dda2abba` (MIT) deriva work key de `.fpauth` `IPATFPA1` ou credencial de 16 B,
deriva chave por página (`SUPF`, 4096 B) e descriptografa imagens `cryptid=1` com auditoria de
`LC_CODE_SIGNATURE`; IPA de entrada inalterado. `IPATFPA1` = magic + hardware de 6 B + contagem 1–2 + bancos
`u32 LE` tamanho + `SC Info.sidb`. Credencial de iPhone: 16 B; AES-128-CBC sobre `schi.priv` com chave
`credential XOR 0x30` e IV `MD5(name || iviv[0:16])`; work key em `+0x18`. iAuth/OneiOS têm daemon de loopback
`:6968` e hooks de instalação (GPL-3.0; só o contrato HTTP foi usado como especificação). ios-hyper usa
`enrollment.snapshot` exportado do Mac e `unfairplay`/`redwood_fpdec`.

**Decisão:** adaptar/reaproveitar o motor MIT (vendorizado em `core/userland/vendor/iosstore-fairplay/` com
`LICENSE`, `THIRD_PARTY_NOTICES.md`, vetores públicos e README); implementar do zero o daemon `fpdec`
(`core/userland/src/fpdec.cpp`) e o script de teste; não copiar GPL, Unicorn, minter GPL nem binário Apple.

**Artefato:**
- `core/tools/fairplay-engine-test.sh`: **65 passed, 0 failed** no host (os E2E com IPA real ficam `skipped:`
  sem amostra/credencial);
- `core/tools/fairplay-fpdec-host-test.sh`: **3 passed, 0 failed** — `.fpauth` sintético (`IPATFPA1`) com
  import/status, `decrypt` de IPA sintético com `plaintext_verified=true` e `cryptid=0`, IPA de entrada
  inalterado, credencial de 16 B, `erase`, rejeição de tamanho errado e a superfície HTTP em `127.0.0.1:6968`;
- compila e linka para `arm64-apple-ios16.5` (`fpdec` de ~1 MB, só compilação, nunca executado no aparelho);
- `build.sh` ganhou `FPDEC=1` (instala `/redwood/bin/fpdec`; não é iniciado automaticamente).
- `fpdec` ganhou `GET /v1/fairplay/verified?sha256=<hex>` com registro privado 0600 e TTL de 15 min
  (`verified.json`, limpo no `erase`), gravado só quando `plaintext_verified=true`; o teste de host cobre o
  registro e o endpoint (`3 passed, 0 failed`).

**Status honesto (atualizado 2026-12-30):** **provado no host** que o motor e o daemon funcionam com vetores
sintéticos e que o IPA de entrada fica intacto; **provado no aparelho** (`fairplay-2` e `fairplay-5`, logs em
FAIRPLAY-APPSTORE.md) que o `fpdec` compilado para `arm64-apple-ios16.5` roda, importa um `.fpauth` sintético
(`IPATFPA1`), descriptografa um IPA sintético com `plaintext_verified=true` (`output_sha256 8b2a7615…`) e que o
loopback responde (`/v1/fairplay/verified`, `/import`, `/erase`, status). **Não provado**: nada com credencial
real, nenhum `.fpauth` do M1 manipulado (ele continua fora do git/tela/conversa), nenhum app real da App Store; os
hooks de instalação que redirecionam `appstored`/`installd` ao `fpdec` ainda não existem (o desenho para o 16.5
está em FAIRPLAY-APPSTORE.md: `AppInstallDownloadTask -main`, `AppInstallInstallTask -main`,
`DecryptDataConsumer`, `MICodeSigningVerifier`), então o caminho de instalação não foi ligado ponta a ponta; o `fairplayd.H2` real continua saindo com `exit(0)`. O critério "app
cifrado decripta e abre" não foi satisfeito em aparelho e **não é afirmado**; P4 **parcial** (motor e daemon
provados em host e em aparelho com vetores sintéticos; falta o encaixe de instalação e uma credencial real).

## P5 — Push (somente se `apsd` sem token virar o muro)

**Critério de pronto (copiado):** token APNs obtido ou identidade APNs importada funcional; push entrega mudança;
ou, se importado, documentar que é "push emprestado, não próprio".

**Investigação (aprof. 2026-12-30).** Só o AppleAuthStore tem implementação de `apsd` standalone: identidade
APNs em P12 (`/private/var/db/unixnu-auth/apns_identity.p12` + `.pass`; fallback em
`/private/var/mobile/Library/ApplePushService/`) carregada com `SecPKCS12Import`; o `apsd` conecta direto em
`courier.push.apple.com:5223`; o token fica em `/private/var/db/unixnu-auth/apns_token.txt` (64–128 hex) e é
injetado no gancho `-[AKAppleIDPushHelperService publicAPSTokenString]`; `_publicAPSToken` ganha fast-nil
quando não há token (evita esperar 30 s); e `_shouldProcessPushMessage:withAccount:` suprime o push de código 2FA
(command 100) porque em hardware não-SEP `+[AKAppleIDCodeGenerator generateLoginCode:]` (`com.apple.adid`,
`ADIGenerateOTPCode`) sempre falha -45017 → -8004 — o 2FA fica nos dispositivos confiáveis/SMS. O P12 **não é
gerado no aparelho**: `scripts/macos_apns_mint.m` + `mint_macos_apns_identity.sh` (SIP-disabled macOS) injetam um
`apsd` privado do macOS com keychain efêmera, tornam o RSA-1024 extraível e chamam
`-[APSCertificateProvisioner generateClientIdentity]` (assinador de ativação FairPlay + `albert.apple.com`) para
cunhar um certificado de push novo. ios-hyper usa o P12 do Mac do dono; iAuth não gera token (issue #37) e só evita o
stall de registro APNs; OneiOS/NamiOS não têm; nenhum repo mostra push de app de terceiro funcionando. Identidade
APNs local no aparelho é só desenho no papel (não há como cunhar sem macOS/ativação).

**Decisão:** adiar; nada implementado. Quando o `apsd` sem token virar muro, o caminho é P12 cunhado num macOS
("push emprestado, não próprio") ou a ideia local sem prova. Para o 2FA do P3: sem APNs no aparelho não vem o push
"aprovar neste aparelho" (command 100), mas o código enviado aos dispositivos confiáveis do usuário é digitado na
tela normalmente.

**Artefato:** nenhum (registro de beco sem saída nesta rodada).

**Status honesto:** **relato de terceiros** com dependência externa; **não provado**; P5 **não iniciado**.

## P6 — Sincronização iCloud

**Critério de pronto (copiado):** Fotos, Notas, Contatos, Drive, Chaves sincronizando; conduzir investigação e
verificar como avançar para além do que já existe publicamente.

**Investigação (aprof. 2026-12-30).** Depois do login AuthKit, a troca do token iCloud acontece em
`setup.icloud.com/setup/signin/v2/login` e exige o header Absinthe/NAC `X-MMe-Nas-Qualify` (iAuth
`docs/compatibility.md`: sem ele a Apple devolve HTTP 400); o NAC sai do handshake
`setup.icloud.com/setup/qualify/{cert,session}` (NACInit → `X-MMe-Nas-Session` → session-info →
NACKeyEstablishment; no OneiOS re-estabelecido a cada 9 min). Implementações: OneiOS roda o **AOSKit x86-64** (OS X
10.9, "whitebox NAC") no Unicorn com `absinthe_nac.c` (MPL-2.0, de UniXNU/AppleAuthStore) e expõe `POST /nac/sign`
no `sapd`; AppleAuthStore tem o relé `macos_nac_relay.m` (`AAAbsintheSigner` do macOS por loopback) e/ou engine
no aparelho; iAuth faz o qualify em Unicorn ARM64 e alega login iCloud standalone (`POST /setup/signin/v2/login`
→ 200, 28 477 bytes) e cita o stall de 180 s de registro APNs no Settings; OneiOS ainda precisou ganchar
`AAURLSessionContext`/`AKAppleIDSession`/`AAResponse`/`AAAbsintheSigner` para nomear a máquina do provedor e
assinar via `sapd`, e viu HTTP 409 `ICLOUD_UNSUPPORTED_DEVICE` numa conta sem iCloud. Sync: só o NamiOS alega
(Fotos, sem log no repo); iAuth diz "iCloud Drive not working yet"; ios-hyper "Notes/Photos sync not there yet".
No nosso fork o `sapd` só tem SAP/Mescal (sem motor NAC); o cache do 16.5 tem `AOSKit` arm64 (extraído em
`/private/tmp/objc165/ex/AOSKit`), um possível ponto de partida para um assinador NAC — não tentado. Requer o P3
(login) antes.

**Decisão:** adiar; não prometer. Estado honesto: "iCloud loga, iCloud não sincroniza".

**Artefato:** nenhum.

**Status honesto:** **relato de terceiros** (um projeto, sem log) e desenho; **não provado**; P6 **não iniciado**.

## Fila de próximos passos (dependências)

1. **Diagnóstico de dados (destrava P0):** quando o mantenedor liberar o aparelho, um boot com a mesma imagem e
   A/B de AP/canal (canal 1/outro AP), `wifi names`, `wifi dns`, `wifi ping`, `wifi tcp`, `wifi stat`; se preciso
   um único build sem HT (não copiar IE 45, `UnifiHtActivated=0`). O achado já provado no log de 08:30 é o TX
   `MA_UNITDATA` falhando (`RETRY_LIMIT`/`TX_LIFETIME`), não IP/UDP/checksum.
2. **P1:** implementar o fail-fast dos XPC do FairPlay/`reversePushEnabled=2` (seletores confirmados no cache) e
   testar no aparelho sem travar.
3. **P2 aparelho:** criar o `identity.json` no `/var` privado do troika e coletar leitura consistente entre
   reboots.
4. **P3:** `sapd`/Mescal local + hooks de sign-in/sign-out (seletores revalidados no 20F66) + login com conta
   reserva; recusa não se repete.
5. **P4 aparelho:** após P3, imagem com `FPDEC=1` e os hooks de instalação; importar o `.fpauth`/credencial uma
   única vez (autorização específica; nunca no git) e provar app cifrado abrindo.
6. **P5/P6:** só depois; push emprestado e sync seguem sem prova pública robusta.

## Créditos desta entrega

`WindySha/iOSStore` (MIT, pin `9883225`), `tiann/iauth` (GPL-3.0, só fatos/contrato, sem código),
`melvincarroz/ios-hyper` (sem licença única, só fatos/seletores), `UniXNU/AppleAuthStore` (MPL-2.0; PR #13 de
JeremyGeeker), `DenialOfGravity/NamiOS` (MIT), `apple-auth/apple-auth` (MIT, já vendorizado),
`vizPilot/kernel_motorola_exynos9610` (GPL-2.0, só leitura do driver de fábrica). Lista completa em
[SOURCES.md](../../SOURCES.md) e em [FAIRPLAY-APPSTORE.md](FAIRPLAY-APPSTORE.md).

## Atualização de 2026-12-30 (madrugada): P3 — `sapd`/Mescal local, Anisette com rede

- **Anisette**: a causa do SIGSEGV em `amsaccountsd`/`appstored` era o `inject_anisette.mm` compilado sem `-fobjc-arc`
  (use-after-free do `NSError` no completion handler do `NSURLSession`); corrigido e confirmado no host
  (`core/tools/anisette-http-host-test.sh`) e no aparelho (fairplay-3: 0 SIGSEGV/SIGABRT). O GSA passou a responder o
  `lookup` e o `midStartProvisioning` (com `spim` em Base64, agora decodificado); na **fairplay-5** (com a rede) o
  provisionamento **completou**: `provisioning: done, routing info 50660608` e headers `answered in-process` em
  `amsaccountsd` e `AppStore`. Cabeçalhos alinhados ao cliente do apple-auth (`User-Agent`, `X-Apple-Client-App-Name`,
  `X-Apple-I-MD-LU`).
- **P3 signer**: o iOS 16.5 não tem `sapd`; o Mescal/SAP vive no `AppleMediaServices` (`AMSMescal*`, `SSVFairPlaySAP*`).
  Foram vendorizados os `src/sap/**` e `src/store/**` do `apple-auth` (MIT, pin `98c862f`) com `sap_certificate.cpp` e
  `sap_store_crypto.cpp` próprios (sem MbedTLS; `aes_cbc` via CommonCrypto), escrito o daemon `core/userland/src/sapd.mm`
  (`SAPD=1`, `127.0.0.1:8099`, `/health`, `/readyz`, `POST /sign` e `/v1/mescal-sign`, `/kbsync` e `/kbsync.bin` 212 B,
  `/sap-reset`, `/identity`) e os hooks `core/userland/src/inject_mescal.mm` (`MESCAL=1`, 11 métodos do 20F66 → `sapd`).
- **Provas de host**: `sap-engine-host-test.sh` (cadeia sintética + RSA + request 354 B), `sap-online-host-test.sh`
  (certificado real 2385 B, setup 1428 B, assinatura 501 B/blob 464), `sapd-host-test.sh` (rotas + sign online + KBSYNC
  212 B), `inject-mescal-test.sh` (11 hooks + fail-closed). Nada disso é teste no aparelho.
- **`dt:1` no UA** (`inject_store.c`) e **Store AMD** (`X-Apple-AMD`/`-AMD-M`: `ProvisioningSession(ProfileKind::store)` +
  `amd-finish-provisioning`, validado online no host por `core/tools/store-amd-host-test.sh`, que achou o `transportKey`/
  `settingInfo` no topo do plist) e **`signatureUsingRequest:` híbrido** (original do AMS primeiro, fallback do corpo).
- **No aparelho (2026-12-30 01:34, fairplay-16): o catálogo anônimo da App Store ABRIU.** `store AMD provisioning: done` em
  `AppStore`/`amsaccountsd`; headers `(MD+AMD)`; 37+ assinaturas Mescal da App Store (20× `amp-api-edge.apps.apple.com/v1/
  catalog/br/apps`, editorial, recomendações, `auth/v1/otp`, jetpack); **0 `verificationFailure`/401/Token error** (antes
  401 em toda tentativa); `/health` hits 36; KBSYNC 200/212; 0 SIGSEGV. Restam 6× `429` de rate limit em seções de
  editorial e a conta (login). **P0 provado no aparelho**; **P1** ok; **P2** ok (GUID lido no appstored); **P4** com
  `fpdec`/`verified`/KBSYNC no aparelho, falta app real/hooks de instalação; **P3** (login SRP/GrandSlam, 2FA, sign-in) e
  **P5/P6** inalterados. Qual mudança destravou o 401 (Store AMD vs híbrido) não foi isolada — a 16 tem as duas.
- **P3 — primeira tentativa de login (fairplay-17, 01:43)**: a folha de login da App Store abriu (`Apple ID Password`); o
  `akd` (com `libhakios.anisette`) chamou os hooks novos e **provisionou o Anisette** (`midStartProvisioning` →
  `provisioning: done, routing info 67437824` → `anisetteDataForURLRequest:completion: answered in-process`), mas o AuthKit
  chamou em seguida **`eraseWithCompletion:`** e o `akd` morreu com **SIGBUS** logo após o nosso hook (2×: `akd [90]`
  01:44:59, `akd [210]` 01:45:09). A App Store perdeu o `akd` (`Failed to convert a raw password into a PET`,
  `NSCocoaErrorDomain 4099`; `Failed to update the account by prompting the user for their password`) e pediu a senha de
  novo — **nenhum SRP chegou à Apple**.
- **Correção**: `eraseWithCompletion:` deixou de ser ganchoado (original fica; comentário no `inject_anisette.mm`). A
  `fairplay-18` (`83fd30ad…`) leva o dylib corrigido; o boot para a segunda tentativa ficou pendente porque a sessão
  `wifi-bt` pegou a serial logo em seguida (01:48/01:49). `fairplay-17` também confirmou o catálogo (34 assinaturas Mescal
  da App Store, 0 `verificationFailure`).
- **P3 — segunda tentativa (fairplay-18, 01:53)**: sem o hook de erase o `akd` **não crashou mais** (provisionou
  `routing info 50660608`, respondeu `anisetteDataForURLRequest:completion:` 3×); a App Store mostrou `AKAuthenticationError
  -7018 "MID is invalid."` e o GSA respondeu `ec=-80009, em="MID is invalid.", hsc=200`. Causa provável: o request do
  PET/GSA do `akd` levava a identidade do iPhone (Client-Info/Device-Id/MD-LU) enquanto o perfil ADI foi provisionado com a
  identidade sintética Mac de `device_headers()`.
- **P3 — terceira tentativa (fairplay-19, 02:01)**: o `fetchAuthMode` **foi alinhado** (`aligned device identity (was ...dd9e)`,
  `routing info 67437824`) e mesmo assim voltou `ec=-80009 "MID is invalid."` 34 s depois. O AuthKit reescreve os headers de
  identidade **depois** do hook de anisette (`NSMutableURLRequest (AuthKit)` `ak_addAnisetteHeaders`/`ak_addClientInfoHeader`/
  `ak_addDeviceUDIDHeader`/`ak_addProvisioningUDIDHeader`/`ak_addLocalUserUUIDHashHeader`). **Correção**: `inject_anisette.mm`
  ganhou hooks nesses `ak_add*` (e em `setValue:forHTTPHeaderField:`/`setAllHTTPHeaderFields:`) que reaplicam a identidade do
  provisionamento só em `gsa.apple.com`/`gsas.apple.com`/`idmsa.apple.com`, incluindo `X-Apple-I-Provisioning-Device-Id` — o
  mesmo desenho de OneiOS (`OneiOSGsaIdentity.mm`) e AppleAuthStore (`rw_apply_gsa_identity_to_mreq`).
- **P3 — quarta tentativa (fairplay-22, 02:29)**: a App Store foi aberta por URL (`rwtouch notify com.hakios.unlock` +
  `battery_test open itms-apps://itunes.apple.com/`; o tap cego da 20 tinha caído em Preferences). Com os hooks dos `ak_add*`
  + `AIASSession` (alinhando `clientInfo`, `additionalHeaders` e `cpd` com MD/MD-M/RINFO/LU/Device-Id/Client-Info), o
  `fetchAuthMode` **passou** e o fluxo seguiu `fetchAuthMode` → `MidService/startMachineProvisioning` →
  `finishMachineProvisioning` → SRP (`AIASSession: aligned GSA SRP request gsa.apple.com/grandslam/GsService2 (cpd=1)`). O
  GSA então respondeu `ec=-80044`, `em="This action cannot be completed at this time."`, `hsc=500` (tela: "verification
  failed") 0,9 s depois do SRP — o `MID is invalid` (-80009) acabou.
- **P3 — causa do `-80044` (fairplay-28..31, 04:05–04:20)**: o `akd` está em
  `/System/Library/PrivateFrameworks/AuthKit.framework/akd` e tem o **próprio** caminho de provisão de Anisette
  (`AKSRPService`, `AKNativeAnisetteService`, `_createProvisioningStartURLRequestWithCompletion`/
  `_createProvisioningEndURLRequestWithCPIM:`, `_validateMachineID:`, `_unsafe_provisionAnisetteWithCompletion:`).
- **P3 — diagnóstico do SRP (fairplay-31..36, 04:16–04:55)**: testando com um Apple ID fictício (o `o=init` não verifica
  senha): com o `AIASSession` alinhando só identidade, o SRP sai sem nenhum `X-Apple-I-MD*` e o edge responde **HTTP 503
  HTML** (`AKAuthenticationError -7005`). Ganchando o `AKNativeAnisetteService` para responder do nosso provedor, o
  `cpd` do SRP passa a levar `X-Apple-I-MD/MD-M/RINFO` nossos e o GSA responde **HTTP 200** com `Status ec=-80044 hsc=500
  em="This action cannot be completed at this time."` (`AKAuthenticationError -7018`; o mesmo da conta real na 22). O
  wrapper mostrou que o fetch nativo do `akd` devolve **nil com `AKAnisetteError -8008`** depois de
  `MidService/start`+`finishMachineProvisioning` — a provisão nativa falha, por isso os hooks são necessários.
  **Bloqueio atual**: o GSA recusa o SRP init com `ec=-80044`; próximas hipóteses: atestação/BAA ou campo do `cpd`/headers.
  Também nesta fase: `net_test wifi` antes de abrir a App Store, `autolock=600`, `findfile`/`strdump` (fora do repo) e os
  hooks de diagnóstico do `AIASSession` (op, chaves, `URLRequest` final, HTTP status/`Location`, `Status` da resposta).
