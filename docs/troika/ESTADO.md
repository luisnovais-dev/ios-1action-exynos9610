# Estado no aparelho (2026-12-28)

O que já se faz no Motorola One Action (troika) e o que falta. O sistema do iOS está em `system_b` e a imagem completa em
`boot_b`, com o `vbmeta_b` de verificação desativada; testes novos vão pela RAM (`fastboot boot`) antes de gravar. Detalhes e logs: [IOS-BOOT.md](IOS-BOOT.md).

## Já funciona (visto no aparelho)

| O quê | Observação |
|---|---|
| iOS 16.5 até a tela inicial, 7 núcleos | `SpringBoard` em 13 a 21 s; 38 s com 1 núcleo |
| Tela pela GPU (Mesa/Panfrost, `mali=9 mali_troika=1`) ou por software | 260 MHz por padrão; clock variável com `mali_gov=1` visto até 1053 MHz ([resultados](GPU-RESULTADOS.md)) |
| Toque físico (`himax=1`, imagem `ios3-7n-toque`) | o usuário confirmou; 48 toques no log aos 345 s. Precisão e multitoque não avaliados |
| Abrir os Ajustes, rolar e voltar ao início | feito com os comandos da USB |
| Imagem no `boot_b` | `completa-6-gl` (OpenGL ES nos apps), desde 2026-12-29; houve um bootloop na primeira gravação, sem causa conhecida ([IMAGEM-COMPLETA.md](IMAGEM-COMPLETA.md)) |
| Início pela partição `boot_b` | visto no aparelho, com a imagem completada a 64 MB ([IMAGEM-COMPLETA.md](IMAGEM-COMPLETA.md#gravação-no-boot_b)) |
| Ligar do zero, sem cabo, pelo `boot_b` | o mantenedor confirmou ([IMAGEM-COMPLETA.md](IMAGEM-COMPLETA.md#gravação-no-boot_b)) |
| Aplicativo novo em `/Applications` com `/var` persistente | o System Check apareceu na tela inicial ([IMAGEM-COMPLETA.md](IMAGEM-COMPLETA.md#aplicativo-novo-não-aparecia-e-o-instalador-de-ipa)) |
| Vídeo (`AVPlayer`) | o vídeo de teste do System Check tocou ([SYSTEMCHECK.md](SYSTEMCHECK.md)) |
| IPA Installer (do port do K40) | registrado, ícone na tela inicial, o app abre; iniciado também pelo `boot_b` |
| Nível da bateria no iOS | `s2mu106=1`; não comparado com o Android |
| Tecla power | acorda a tela; segurar 6 s encerra a execução |
| Log, captura de tela, toque simulado e reinício pela USB | [IOS-BOOT.md](IOS-BOOT.md#controlar-o-ios-pela-usb-sem-toque-físico) |
| UFS (leitura e autoteste de escrita), temperatura, início do chip Wi-Fi | também fora do iOS ([DRIVERS.md](DRIVERS.md)) |
| `/var` persistente em `userdata` | dado de um boot presente no seguinte; corte no meio de escrita não testado ([INSTALACAO.md](INSTALACAO.md#privatevar-persistente)) |
| Controle de brilho do iOS | `lcd_bl=3`; o usuário viu a tela escurecer e clarear ([BRILHO-RESULTADOS.md](BRILHO-RESULTADOS.md)) |
| Power apaga o painel e bloqueio automático | `hx83112a=2 autolock=30` ([SONO.md](SONO.md)) |
| Wi-Fi 2,4 GHz no iOS (`scsc=6 wifi=1`) | conectou pelos Ajustes a uma rede WPA2 e o Safari abriu uma página ([WIFI-BT.md](WIFI-BT.md#sétimo-teste-scsc6-no-ios)) |

## Pendente

| O quê | Situação |
|---|---|
| Ícone de carregando | cabo lido no aparelho; tirar e recolocar funcionou na segunda tentativa; ícone com o cabo fora não visto ([CARGA.md](CARGA.md)) |
| Instalar um IPA e abrir o app | não testado; envio de IPA pelo computador desligado |
| OpenGL ES nos aplicativos | **funciona em parte** (2026-12-29): contextos ES1/ES2/ES3, texturas e shaders de app; o desenho **aparece na tela** (visto pelo mantenedor, 2026-12-29); System Check 60 PASS, 8 FAIL, 11 SKIP e 5 crashes (SceneKit e SpriteKit); faltam GLKit, sharegroup, FBO de ES1, MSAA de ES2 e PVRTC/DXT ([SYSTEMCHECK.md](SYSTEMCHECK.md)) |
| Vibração | não vibra pelo System Check ([SYSTEMCHECK.md](SYSTEMCHECK.md)) |
| Ícone do IPA Installer | aparece em branco (o app não traz ícone) |
| Metal | **no branch `claude/metal`, fora da `main`** (2026-12-29): o dispositivo, cálculos e desenho fora da tela funcionam em programa de teste; nos aplicativos derruba a tela inicial ([sessoes/metal.md](sessoes/metal.md)) |
| GPU: uso longo e fluidez | o clock variável funciona até 1053 MHz (`mali_gov=1`, [resultados](GPU-RESULTADOS.md)); o gargalo visto é a CPU |
| Bluetooth no iOS; acertos do Wi-Fi nos Ajustes | a busca BLE funciona fora do iOS; no iOS não testado. Os Ajustes mostram WPA2 como WEP e sem IP ([WIFI-BT.md](WIFI-BT.md)) |
| Áudio, vibração, lanterna | drivers com imagens prontas, não testadas; impressão digital sem driver |
| Sensores e câmeras | drivers novos, **só compilados**: [SENSORES.md](SENSORES.md) (`tsens=`), [CAMERAS.md](CAMERAS.md) (`tcam=`) |
| Carga e USB-PD | o kernel não controla a carga |
| Sono com núcleos desligados (`syssleep=1`) e consumo | **carecem de teste**: só compilado, sem imagem; consumo não medido ([SONO.md](SONO.md)) |
| Temperatura da bateria | **não é lida nem vigiada**; adiada ([CARGA.md](CARGA.md#pendência-temperatura-da-bateria-adiada)). Não deixar carregando sem alguém por perto |
| Parada por temperatura (85 °C) | nunca exercitada |
| Clock da CPU por carga (`troika_cpu=4`) | visto no iOS até 2314/1950, poucos minutos ([CPU.md](CPU.md)) |
| 4 GB de RAM | `ram_banks=1` funciona com o `hello` (3606 MiB) e o iOS chegou à tela inicial com ele (3602 MiB, uns 7 min); uso longo e GPU não testados ([RAM.md](RAM.md)) |
| 8 núcleos no iOS | imagem antiga pronta, não iniciada |
| Modem | última etapa; estudo e etapas 1/1b/1c só-leitura feitos ([MODEM.md](MODEM.md)): o ABL deixa o CP desligado (`RESET_SEQUENCER_STATUS=0`), TOC/BOOT em `0xF0000000`, MAIN/VSS/NV em `0xffffffff`; **etapa 2 vista no aparelho**: BOOT/MAIN/VSS copiados de `modem_b` com CRC, domínio ligado e **check seguro aceito (0)**; **etapa 3 vencida (`troika_pm=11`)**: magic `0xBDBD` + quadro `0xA400` → CP saltou ao MAIN, mandou `PHONE_START` (`0xC8`), o driver respondeu `INIT_END` (`0xC2`); **link aberto e protocolo RCM/SIT decodificado**: o AP liga o rádio (`SIT_SET_RADIO_POWER` = `0x0800`) e o CP responde/indica `RADIO_STATE_CHANGED`, `NTW_STATE_CHANGED`, `MCC`, `SIGNAL_STRENGTH`; **SIM no slot 1 (slot 2 vazio)**: `cp3k` ligou o SIM (`0x024c`), `SET_UICC_SUBSCRIPTION` (`0x0249`) aceito, `GET_SIM_STATUS` com 142 B úteis, `GET_ATR` (USIM `3b9f96...`), `GET_SLOT_STATUS` (143 B) e `GET_IMSI` lido (não registrar dígitos); antes, sem chip, o CP devolvia `0x0b RCM_E_SIM_ABSENT`; rede configurada (`SET_PREFERRED_NTW_TYPE`/`SET_NTW_MODE_AUTO`/`SET_PS_SERVICE`/`SET_DUAL_NTW_AND_PS_TYPE` aceitos; `GET_OPERATOR` = 72405), registro medido em voz `state=3` (RIL `REG_DENIED`) e PS `state=0` (RAT 3/UMTS, TAC `0x75e1`, cell `0x00ab2dba`; PIN1 desabilitado); hipótese: NV zerado. **`cp3p`: a etapa 2 leu `nv_normal.bin`/`nv_protected.bin` do EFS (somente leitura, CRC no log) e o operador passou a 72402, mas o registro continua `REG_DENIED`; o IMSI é de MCC/MNC 72411 (provável chip de outra operadora/roaming negado)**. `cp3q` com ActivationStatus=1 zerou a rede (0 mantém). **`cp3r`/`cp3s`/`cp3t`: operador 72411 (home do IMSI), RAT 3 (UMTS), CS `REG_DENIED`, PS 0, mesmo após `GET_AVAILABLE_NETWORKS` (vazia com RAT 0 e 3) e seleção manual 72411/72402 aceitas; PIN1 desabilitado, ATR/IMSI lidos e IMEI válido (15 dígitos) → a rede recusa este SIM (provável barramento/lado da operadora)**. `cp3u` (imagem `c82c8f50…`, sem teste) testa LTE-only (preferred type 4) e já manda `SET_INITIAL_ATTACH_APN` + `SETUP_DATA_CALL` + `GET_DATA_CALL_LIST`. **Driver `TROIKA_MODEM` (`drivers/modem/hakios.troika_modem.c`, `troika_modem=1`, imagem `xnu-troika-modem1.img` `ce894497…`) TESTADO no aparelho**: CP subiu pelo `hakios_troika_cp_bringup()`, IRQ do mailbox SPI 40 (INTID 72) anexada, SIM 130 B (PIN1 desabilitado, ATR USIM, IMSI/IMEI só forma), rede configurada, polls de 5 s com CS 3 (`REG_DENIED`), PS 0, RAT 3, LAC `0xcbd1`, cell `0x2dc8b6b`, operador 72402 (TIM); sinal ainda 0 dBm/0 barras. `modem5` (imagem `2eb018a6…`, log ao vivo com `loader_log_line`): 61→77 quadros FMT, 0 ruins, 29 indicações, **71→107 acertos de IRQ**; `SET_INITIAL_ATTACH_APN` aceito (cause 0), `SETUP_DATA_CALL` respondeu cause 0 com 239 B (`ff ff 01 00…`) mas `GET_DATA_CALL_LIST` = `00` (PDP não ativa sem registro); operador 72411 (Vivo), LAC `0x9d55`, cell `0x175c329`; sinal `flags 0x1`, ASU 12 → −89 dBm/3 barras. `modem6` (`450d8ebc…`) confirmou o sinal: ASU 9 → −95 dBm/3 barras. `cp3u` (LTE-only tipo 4) perde o serviço (CS/PS 0, RAT 6, `00000#`); auto 9 é o que acampa em UMTS. `modem7` (`9c4fc7d4…`): IMEI Luhn OK, `GET_NTW_MODE=0` (auto), `GET_PREFERRED_NTW_TYPE=9`, `GET_PS_SERVICE=1`, `GET_RADIO_CAPABILITY=88a20200`, `GET_BAND_MODE=0100000000000000`, `GET_DUPLEX_MODE=0303`, `SET_NTW_MODE_AUTO` cause 2 (`GENERIC_FAILURE`), ciclo de rádio OFF→SIM→ON não mudou `REG_DENIED` (CS 3/PS 0, TIM 72402); hipótese atual: SIM lido com `appState=1` (DETECTED) em vez de READY=5. `modem8` (`d1a3d252…`): com UICC=0, `appState=1` persiste (13 leituras), acampa em Claro 72405 (LAC `0x75e1`, cell `0x00ab2dba`, −89..−93 dBm/3 barras) e segue `REG_DENIED`; `modem9-u1` (`c97beb1e…`) e `-u2` (`4e9ef6b9…`) mostraram que **UICC=1 ou skip dão `appState=5` mas o rádio não acampa** (CS/PS 0, RAT 0, sinal 0) → **0 é o valor que ativa a assinatura**. `modem10-r9/r4` (`b1c96d5c…`/`ac004a61…`, sem teste): configura tipo preferido/PS/dual/attach APN **antes** do rádio ON e não manda `0x704` (`GENERIC_FAILURE`); `troika_modem_rat` escolhe 9 (auto) ou 4 (LTE-only). `modem10-r9` (`b1c96d5c…`): config antes do rádio ON, sem `0x704` — ainda CS 3/PS 0/TIM 72402, −95..−97 dBm; `modem10-r4` (LTE-only) não acampa (CS 0, RAT 6, `00000`). `modem11` (`3c0eaf82…`): READY(5)→`SET_UICC(0)`→appState 1, rádio ON, ainda CS 3/PS 0 (TIM 72402, −97 dBm); `modem11-r1` (`9e3d0744…`, preferido 1) continua em RAT 3/CS 3 (GET devolveu 0); `modem12` (`0dc94bff…`, SIM power OFF→ON ambos cause 0) acampou em Claro 72405 (LAC `0x75e1`, cell `0xab2dba`, −85/−87 dBm) mas segue CS 3/PS 0; `modem13` foi interrompido por outra sessão no console; `modem14-plmn` (`11c92949…`) mostrou que o PLMN manual `72411` foi parseado como número (`0x11adb` → PLMN inválido, cause 0x2) — nunca testamos manual Vivo de verdade; IMEISV = 17 dígitos (16 não-zero). `modem15-vivo` (`6c91465a…`) enviou manual `72411`/RAT 0 correto, mas 3 s após o rádio ON o CP devolveu **`GENERIC_FAILURE`** (provavelmente ainda buscando) e acampou em Claro 72405 (LAC `0x75e1`, cell `0x00abc9fa`, −87 dBm/3 barras), CS 3/PS 0; IMEISV 17 dígitos/16 não-zero. **`modem16-vivo`** (`8ef37f25…`, testado, log `2026-12-30-modem16vivo-console.log`) mandou a seleção manual **depois do 1º poll** (já acampado em Claro): `SET_NTW_MODE_MANUAL (72411, RAT 0)` respondeu **cause 0x2 (`GENERIC_FAILURE`)**; CS 3/PS 0, 87 frames/0 ruins/96 IRQ. O getter `GetRejectCause` do `libsitril` mostra que `data[1]` do `0x700` (reject cause) é **0** — não é rejeição da rede, e sim o CP recusando internamente (SIM inválido/`StartFullService=false`). Descoberto o **RAW RX/CPLOG**: o anel RAW usa o mesmo cabeçalho EXYNOS e o canal **0x51 (`EXYNOS_CH_ID_CPLOG`, `umts_dm0`)** traz o log `DBT` do CP (onde estão `IMEI Certi OK/fail`, `SIM IMSI Invalid`, *start type*); o driver agora drena o RAW, valida e mostra até 12 payloads CPLOG (o 1º teste, `modem17-raw`, travou por um estouro de pilha nosso no 1º CPLOG — corrigido; o CP já manda CPLOG sem start). Também implementados `SIT_SET_AP_SYSTEM_TIME` (`0x0949`, 6 B `[ano-1900, mês, dia, hora, min, seg]` antes do rádio ON — hipótese de relógio errado fazendo o certificado de IMEI falhar) e poll do `appState` pós-assinatura. Imagens `modem19-raw` (`097bae8a…`), `-u2` (`29558ff1…`, skip) e `-u1` (`ac67a836…`): compiladas, **sem teste** (fairplay e wifi-bt mantiveram a serial ocupada). **Causa provável encontrada offline:** o `SetUiccHandler` loga Slot/AppIndex/SubscriptionType/**ActivationStatus** e `BuildSetUicc` manda só o último; no IRadio 1.0 `UiccSubActStatus` é **DEACTIVATE=0, ACTIVATE=1**. O driver mandava 0 por padrão — por isso `appState` 5→1, SIM “inválido”, camp em qualquer PLMN, reject cause 0 e manual `GENERIC_FAILURE`; os testes antigos com 1 (`cp3q`, `modem9-u1`) usaram o fluxo velho. Default agora **1 (ACTIVATE)**; imagens `modem21-raw` (`a3c25995…`, com CPLOG/filtro de palavras-chave + `SET_AP_SYSTEM_TIME` + poll pós-assinatura) e `-u2` (`23f776d4…`, skip) compiladas, **teste pendente** (fairplay/wifi-bt ocuparam a serial). Ainda faltam RAW/dados (`pdp_ip0`), SMS/chamadas, o 2º SIM e o daemon/configd |
| Margens da tela | o furo da câmera cobre o relógio |

Logs do iOS: [sem GPU](logs/2026-12-28-ios5-7nucleos-usb.log), [com GPU](logs/2026-12-28-ios6-gpu-usb.log),
[com toque](logs/2026-12-28-ios7-toque-usb.log).

**Cuidados:** segurar o power por 6 s já deixou o aparelho em bootloop e trocou o slot para o `a`
(`fastboot set_active b` resolve). Para reiniciar, prefira `echo return > /dev/ttyACM0` ou volume para baixo + power.

A `main` juntou em 2026-12-28 o trabalho dos branches e gerou a primeira imagem com o conjunto validado
([IMAGEM-COMPLETA.md](IMAGEM-COMPLETA.md)). O Metal entrou depois dela, sem teste.
Os logs `ios1` a `ios7` foram recuperados do desktop.

## Continuar pelo MacBook

1. Atualize o clone: `git pull` na `main`.
2. Kernel e imagens `hello` se compilam no Mac ([BOOT.md](BOOT.md)). **As imagens do iOS que rodaram foram geradas no Linux
   x86-64** ([IMAGENS.md](IMAGENS.md); desde 2026-12-28 também [no macOS](IMAGENS.md#no-macos), sem boot no aparelho); copie as prontas pela rede local. Elas têm o `ref_fnv` do aparelho: não publicar.
3. Boot: `fastboot getvar current-slot` (deve ser `b`) e `fastboot boot xnu-troika-....img`.
4. No Mac a porta é `/dev/cu.usbmodem*`: `cat /dev/cu.usbmodem*` para o log, `echo return > /dev/cu.usbmodem*` para
   reiniciar, e `python3 core/tools/usb-shot.py -n 3 -o tela.png` para capturar a tela.

### Testado no Mac (2026-12-28)

Num MacBook (M1), com a `xnu-troika-ios3-7n-toque.img` (SHA-256 `696ab801…`, [IMAGENS.md](IMAGENS.md)) por
`fastboot boot`, slot `b` ([trecho do log](logs/2026-12-28-mac-usb.log)):

| O quê | Resultado |
|---|---|
| Porta serial | `/dev/cu.usbmodem01`, cerca de 5 s depois do `fastboot boot` |
| Log (`cat` na porta, depois `echo log`) | funcionou |
| `usb-shot.py -n 3` | funcionou (360×840) |
| Captura aos ~90 s | toda preta; depois de um `touch` simulado, a tela inicial (provável tela apagada, não conferido) |
| `touch 614 710` (ícone Settings) | os Ajustes **não** apareceram na captura seguinte; não repetido |
| `echo return` | de volta ao fastboot em 7 s, slot `b` |

A tela física não foi observada neste teste. As imagens vieram do computador Linux por `rsync` sobre Tailscale e o
`shasum -a 256 -c SHA256SUMS` deu OK nos 16 arquivos.
