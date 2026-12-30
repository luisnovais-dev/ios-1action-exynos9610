# iosstore-fairplay — motor FairPlay offline vendorizado

Subconjunto do [WindySha/iOSStore](https://github.com/WindySha/iOSStore) no commit fixado
`9883225cbacb7af257477d009eaa2ef1dda2abba` (2026-12-21, licenca MIT — `LICENSE` preservada), o mesmo pin
usado pelo iAuth e pelo OneiOS. Nada foi modificado, exceto a adaptação mínima de compatibilidade descrita abaixo; os avisos de terceiros (`THIRD_PARTY_NOTICES.md`) e os
vetores publicos de teste (`app/src/main/cpp/tests/data/fairplay/*.json`) vieram junto.

## O que entrou

- `app/src/main/cpp/core/**` — primitivas e utilitarios (AES/SHA/MD5/zip/JSON/plist/fs...), usados pelo FairPlay;
- `app/src/main/cpp/fairplay/**` e `fairplay/current/**` — derivacao de work key de `.fpauth` (`IPATFPA1`) ou
  credencial de 16 B de iPhone, derivacao de chave por pagina (`SUPF`), descriptografia de imagens `cryptid=1`
  e auditoria de `LC_CODE_SIGNATURE`;
- `app/src/main/cpp/tests/fairplay/**`, `tests/test.h`, `tests/test_main.cpp` e `tests/data/fairplay/*.json` —
  testes de host e vetores sinteticos publicos.

## O que NAO entrou

- o cliente HTTP, o login, a parte SAP/ADI/Unicorn (que demanda libunicorn GPLv2), o minter GPL-3.0
  (`libiosstore_mint.so`) e qualquer binario da Apple;
- o `fpauth-cli` Rust (exportador de Mac); a exportacao continua sendo feita pela ferramenta do mantenedor.

## Licenca e creditos

MIT (`LICENSE`). Origem e avisos: `THIRD_PARTY_NOTICES.md` (ipatool-rs, ipatool, UnfairPlay, ipadecrypt;
`fairplay-decrypt` so aparece nos helpers GPL que NAO foram vendorizados). Este fork apenas usa o motor como
biblioteca; nada da Apple e empacotado e o IPA de entrada nunca e modificado (`fairplay_ipa.cpp` escreve em
arquivo novo).

## Como testar no host (sem aparelho, sem Unicorn)

    sh core/tools/fairplay-engine-test.sh

Compila `core/*.cpp` + `fairplay/*.cpp` + `fairplay/current/*.cpp` + `tests/fairplay/*.cpp` com o clang++ do
host e roda os testes. Resultado registrado em 2026-12-29: **65 passed, 0 failed**; os testes E2E com IPA real
ficam em `skipped: FairPlay sample not present` porque nao ha credencial nem IPA real nesta maquina.

## Creditos (sem copia de codigo GPL)

Fatos de mecanismo e formato vieram de: WindySha/iOSStore (MIT), everettjf/ipatool-rs (MIT),
DrWhax/unfairplay (MIT), londek/ipadecrypt (MIT), Melvin (melvincarroz/ios-hyper, sem licenca unica; apenas
referencia de comportamento), tiann/iauth e akshaynexus/OneiOS (GPL-3.0; nenhuma linha copiada — o contrato HTTP
e a arquitetura do daemon de loopback foram reescritos do zero).

## Adaptacao minima para iOS 16.5 (unico arquivo alterado)

`core/plist.cpp`: `std::from_chars` de ponto flutuante so existe a partir do iOS 26; o alvo do troika e
`arm64-apple-ios16.5`. Sob `__IPHONE_OS_VERSION_MIN_REQUIRED < 260000`, o parse usa `strtod_l` em locale C
(a gramatica ja validada antes) e mantem o ramo de overflow/underflow. Nada mais dos fontes vendorizados
foi tocado; a suite de host continua 65/65 e o alvo `arm64-apple-ios16.5` compila os 43 `.cpp` de
`core/`, `fairplay/` e `fairplay/current/` (só compilacao, sem link nem teste em aparelho).
