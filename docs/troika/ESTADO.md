# Estado no aparelho (2027-01-01)

O que já se faz no Motorola One Action (troika) e o que falta. O sistema do iOS está em `system_b` e a imagem completa em
`boot_b`, com o `vbmeta_b` de verificação desativada; testes novos vão pela RAM (`fastboot boot`) antes de gravar. Detalhes e logs: [IOS-BOOT.md](IOS-BOOT.md).

## Frentes abertas (conferido em 2027-01-01)

A `main` **não** tem todo o trabalho: boa parte do que foi visto no aparelho em 2026-12-31 ainda está só nas branches abaixo.
"Conflita" é o resultado de um merge simulado com a `main` em `4a32882`, sem compilar nada. A consolidação do Metal já está na `main` (PR #2).

Números do Metal, por base: `glmetal42` (106/22/8/1 em 137, aba Metal) é a base consolidada na `main`, e é a que o README cita. `glmetal43` (107/21/1/8) é a última com log filtrado na branch, e `glmetal44` é o teste de 2027-01-01 que mostrou o sprite sem escrita.

| Frente | Branch | Visto no aparelho | Falta | Merge |
|---|---|---|---|---|
| Metal | `investigacao/metal-nativo` | `glmetal43`: aba Metal `done` 107/21/1/8 (PASS/FAIL/crash/pulados), aba GPU 70/4/0/10; CoreImage e SceneKit desenham | `metal.spritekit` (aba Metal) nunca passou; `spritekit.texture` (aba GPU) passou magenta em várias imagens, de forma intermitente. Na `glmetal44` o sprite não escreveu nada no alvo. Gates 4 e 5 não começaram | limpo (a branch já tem a `main`) |
| FairPlay e App Store | `investigacao/fairplay-appstore` | catálogo anônimo abre; senha aceita pela Apple; `postdata` responde (`fairplay-85`) | login da loja falha (`auth/v1/native` vazio); `fairplay-88`, com assinatura SAP-200, não iniciada; iCloud recusado (409) | limpo |
| Modem | `claude/troika-modem` | CP no ar, SIM e sinal lidos, acampa em célula real | **nunca registrou** (CS 3/PS 0): sem dados, SMS nem chamadas; `modem88` e a linha de base com o kernel novo pendentes | conflita |
| Watchdog e 8 núcleos | `investigacao/watchdog-hardware` (contida na de CPU) | iOS com 8 núcleos, 302 s de tela acesa e 171 s apagada, sem reset | `launchd` morto resetando; sono combinado | conflita |
| CPU sustentada | `investigacao/cpu-sustentada-estresse` | 20 min de carga nos 8 núcleos a 1898/1638 e a 2314/1950 MHz, pico de 82 °C | consumo sem cabo | conflita |
| Sono e fluidez | `investigacao/sono-fluidez-cpu` | só o pré-voo: parou em 45,0 °C de partida | sono nunca exercitado; cena de fluidez; curva térmica nova só compila | conflita |
| Tela sem esticar | `investigacao/tela-base-inferior` | `fb_aspect=2`: faixa preta no topo e relógio inteiro | toque nos cantos, paisagem, uso longo | limpo |
| Áudio, vibração e lanterna | `investigacao/audio-vibracao-lanterna` | codec CS47L35 responde com o LDO42 ligado; AW8695 responde | nenhum som; CS35L41 em zero (`audio5` pronta); vibração sentida e LED aceso não confirmados | limpo |
| Wi-Fi, Bluetooth e AirDrop | `claude/wifi-bt` | `bt20`: Wi-Fi com HTTP 200, página de Wi-Fi sem congelar, 809 relatórios LE | lista de Bluetooth vazia e nome `(null)`; sem pareamento nem áudio; `wifip2pd` morre no sandbox e o AirDrop não anuncia | limpo |
| Medidor da bateria | `investigacao/bateria-medidor` | só o TWRP: 86 a 87 %, fora da faixa do teste | comparação com o iOS; temperatura da célula | limpo |
| Cabo, saúde e armazenamento | `investigacao/cabo-bateria-armazenamento` | nada | `cabo-a` pronta, não iniciada | limpo |
| Sensores e digital | `investigacao/sensores-impressao-digital` | nada | `tsens1` a `tsens3` prontas, não iniciadas; digital só tem desenho | limpo |
| Câmeras | sem trabalho além da `main` | nada | só compilam | n/a |

Superadas, com um commit fora da `main` cada: `claude/carga-s2mu106` (pela do medidor), `claude/troika-vibracao` e
`claude/wizardly-mendeleev-d4885b` (pela de áudio). `claude/frosty-lamport-aa05a5`, `docs/fairplay-coerencia` e
`investigacao/wifi` têm só documentação ainda não juntada. Não apagar sem conferir.

## Já funciona (visto no aparelho)

| O quê | Observação |
|---|---|
| iOS 16.5 até a tela inicial, 7 núcleos | `SpringBoard` em 13 a 21 s; 38 s com 1 núcleo |
| Tela pela GPU (Mesa/Panfrost, `mali=9 mali_troika=1`) ou por software | 260 MHz por padrão; clock variável com `mali_gov=1` visto até 1053 MHz ([resultados](GPU-RESULTADOS.md)) |
| Toque físico (`himax=1`, imagem `ios3-7n-toque`) | o usuário confirmou; 48 toques no log aos 345 s. Precisão e multitoque não avaliados |
| Abrir os Ajustes, rolar e voltar ao início | feito com os comandos da USB |
| 8 núcleos no iOS | visto em 2026-12-31 com o watchdog de hardware no lugar do loader vigiando; **fora da `main`** (`investigacao/watchdog-hardware`). O `boot_b` continua com 7 |
| Catálogo da App Store sem conta | abre desde a `fairplay-16`, com o `sapd` local, só nas imagens de teste ([FAIRPLAY-APPSTORE.md](FAIRPLAY-APPSTORE.md)) |
| Imagem no `boot_b` | `completa-6-gl` (OpenGL ES nos apps), desde 2026-12-29; houve um bootloop na primeira gravação, sem causa conhecida ([IMAGEM-COMPLETA.md](IMAGEM-COMPLETA.md)) |
| Imagem completa de 2026-12-30 (só pela RAM, nada gravado) | `completa-7b-vk`: a receita de 30/12 (Wi-Fi/BT com `scsc=8`, AirDrop/AWDL, `metal=2` com o plugin de Vulkan e o ramdisk do FairPlay). No boot pela RAM: SpringBoard e `WallpaperKit.CollectionsPoster` **sem crash**, toque `builtin` com 43 toques entregues, GL, Wi-Fi, Bluetooth e `fairplayd.H2` no ar. Antes, com o plugin Metal simples, a `completa-7` fez o SpringBoard cair em ciclo ([IMAGEM-COMPLETA.md](IMAGEM-COMPLETA.md#receita-atual-2026-12-30)) |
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
| Wi-Fi no iOS (`scsc=6 wifi=1`) | **v29 (2026-12-30):** o `configd` configurou o serviço semeado de en0 e o IP foi publicado nele; `wifi ip` com endereço/máscara `255.255.255.0`/gateway, `wifi stat` sem drops, DNS e `wifi tcp example.com` com **HTTP 200**; `return` ao fastboot sem panic (o resumo `apple80211` foi cortado pelo reset). Em v24, 2,4 e 5 GHz conectaram em WPA2 com ping/DNS/HTTP 200 e `PHY_MODE`/`NSS` (`-3903` zerado). Falta a captura dos Ajustes (IP/máscara/roteador/proxy e lista de 5 GHz sem toggle). Ver [WIFI-BT.md](WIFI-BT.md#décimo-segundo-teste-v29-no-aparelho-2026-12-30) |

## Pendente

| O quê | Situação |
|---|---|
| Login na App Store e iCloud | o catálogo abre sem conta, mas **nenhum login completou**. A Apple aceita a senha (`fairplay-60`) e o `postdata` responde (`fairplay-85`); a loja para no `auth/v1/native`, que volta vazio. A `fairplay-88`, que assina esse pedido (SAP-200), não foi iniciada. O login do iCloud é recusado com 409, reproduzido no computador (`fairplay-82`). Instalar e abrir app da loja: só desenho ([FAIRPLAY-APPSTORE.md](FAIRPLAY-APPSTORE.md); registro mais novo na branch `investigacao/fairplay-appstore`) |
| Ícone de carregando | cabo lido no aparelho; tirar e recolocar funcionou na segunda tentativa; ícone com o cabo fora não visto ([CARGA.md](CARGA.md)) |
| Instalar um IPA e abrir o app | não testado; envio de IPA pelo computador desligado |
| OpenGL ES nos aplicativos | **funciona em parte**: contextos ES1/ES2/ES3, texturas, shaders de app e desenho na tela. Aba GPU do System Check na `glmetal42`: **70 PASS, 4 FAIL, 0 crash, 10 pulados** em 84; CoreImage, SceneKit e `spritekit.texture` passam. Os pulados são extensões ausentes no Mesa/Panfrost ([SYSTEMCHECK.md](SYSTEMCHECK.md), [METAL-PRE-GATE4.md](METAL-PRE-GATE4.md)) |
| Vibração | não vibra pelo System Check ([SYSTEMCHECK.md](SYSTEMCHECK.md)); fora do iOS o AW8695 respondeu em 2026-12-31, sem ninguém para sentir o toque |
| Ícone do IPA Installer | aparece em branco (o app não traz ícone) |
| Metal | com `metal=2` o sistema fica estável e CoreImage e SceneKit desenham. `glmetal42`, a última consolidada na `main`: aba Metal `done` com **106 PASS, 22 FAIL, 1 crash, 8 pulados** em 137; o crash é o `mps.scale`. Falta o `metal.spritekit` ([METAL-PRE-GATE4.md](METAL-PRE-GATE4.md)). O caminho nativo, sem tradução (Gates 4 e 5), não começou |
| GPU: uso longo e fluidez | o clock variável funciona até 1053 MHz (`mali_gov=1`, [resultados](GPU-RESULTADOS.md)); o gargalo visto é a CPU |
| Bluetooth no iOS | init HCI, scan LE e uma conexão ACL vistos ([WIFI-BT.md](WIFI-BT.md)). Na `bt20` (2026-12-31) 809 relatórios LE chegaram ao `bluetoothd`, mas a lista dos Ajustes ficou vazia, com nome `(null)` e inquiry clássico sem resultado. Nunca pareou; sem áudio |
| AirDrop | não anuncia: o `wifip2pd` morre no `Sandbox check failed` a cada início (21 vezes num boot da `bt20`) |
| Ajustes do Wi-Fi | na `bt20` a página abriu sem congelar, com a rede conectada e outras listadas; a causa do congelamento anterior (`bt17`) não é conhecida. Detalhes (máscara, roteador, proxy) não conferidos na tela desde a v29 |
| Áudio, vibração, lanterna | **nenhum som**. Em 2026-12-31, com o LDO42 ligado, o codec CS47L35 respondeu (`0x6360`) e o amplificador CS35L41 não; causa provável, o relógio do SPI, com correção na imagem `audio5`, não iniciada. Lanterna: escritas vistas no log, LED não confirmado. Tudo na branch `investigacao/audio-vibracao-lanterna`. Impressão digital sem driver |
| Sensores e câmeras | drivers **só compilados**: [SENSORES.md](SENSORES.md) (`tsens=`, três imagens prontas e não iniciadas), [CAMERAS.md](CAMERAS.md) (`tcam=`) |
| Carga e USB-PD | o kernel não controla a carga |
| Sono com núcleos desligados (`syssleep=1`) e consumo | imagens prontas; a sessão de 2026-12-31 parou no pré-voo (45,0 °C, o limite era abaixo de 45) e **o sono nunca foi exercitado**; consumo não medido ([SONO.md](SONO.md)) |
| Temperatura da bateria | **não é lida nem vigiada**: o código do termistor (`s2mu106_adc=1`, `investigacao/bateria-medidor`) não rodou no aparelho. Não deixar carregando sem alguém por perto |
| Parada por temperatura (85 °C) | nunca exercitada; nos testes de carga o pico foi 82 °C |
| Clock da CPU por carga (`troika_cpu=4`) | 20 min de carga nos 8 núcleos sem parada nem reset: 1898/1638 MHz se sustenta; 2314/1950 MHz só em rajada (A73 no topo 2 a 3% do tempo), e é o teto preferido pelo mantenedor. Está em `investigacao/cpu-sustentada-estresse`; base em [CPU.md](CPU.md) |
| 4 GB de RAM | `ram_banks=1` funciona com o `hello` (3606 MiB) e o iOS chegou à tela inicial com ele (3602 MiB, uns 7 min); uso longo e GPU não testados ([RAM.md](RAM.md)) |
| Modem | **não registra na rede**. O CP sobe, lê SIM e sinal e acampa em célula real, mas fica em CS 3/PS 0 em todos os testes até o `modem87`; causa desconhecida. Sem dados, SMS, chamadas nem GPS. Está em `claude/troika-modem` |
| Margens da tela | resolvido na branch `investigacao/tela-base-inferior` (`fb_aspect=2`), visto no aparelho; **na `main` e no `boot_b` o furo ainda cobre o relógio** |

Logs do iOS: [sem GPU](logs/2026-12-28-ios5-7nucleos-usb.log), [com GPU](logs/2026-12-28-ios6-gpu-usb.log),
[com toque](logs/2026-12-28-ios7-toque-usb.log).

**Cuidados:** segurar o power por 6 s já deixou o aparelho em bootloop e trocou o slot para o `a`
(`fastboot set_active b` resolve). Para reiniciar, prefira `echo return > /dev/ttyACM0` ou volume para baixo + power.

A `main` juntou em 2026-12-28 o trabalho dos branches e gerou a primeira imagem com o conjunto validado
([IMAGEM-COMPLETA.md](IMAGEM-COMPLETA.md)). O Metal entrou depois e já foi visto no aparelho.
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
