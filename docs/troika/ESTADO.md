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
| App Store | com Wi-Fi, "Cannot Connect"; `fairplayd` sem processo; peça (`STORE=1`) só compilada ([FAIRPLAY-SESSAO.md](FAIRPLAY-SESSAO.md)) |
| Ícone de carregando | cabo lido no aparelho; tirar e recolocar funcionou na segunda tentativa; ícone com o cabo fora não visto ([CARGA.md](CARGA.md)) |
| Instalar um IPA e abrir o app | não testado; envio de IPA pelo computador desligado |
| OpenGL ES nos aplicativos | **funciona em parte** (2026-12-30): contextos ES1/ES2/ES3, texturas, shaders de app e desenho na tela (visto pelo mantenedor em 2026-12-29). Com a imagem local `glmetal8` (`metal=2`, kernel fix7) o GPU Check fez **69 PASS, 5 FAIL, 10 SKIP e 0 CRASHED** em 84 testes; os crashes do SceneKit (`gles2`, `.snapshot`, `.default`) e as falhas de GLKit/sharegroup acabaram (os 5 `glkit.*`, `ctx.sharegroup`, `scenekit.gles2`/`.snapshot`/`.default` passam). Faltam `es1.fbo.d24s8`, `coreimage.software`/`default` (Metal/CoreImage: precisa de `MTLFunctionStitching` no frontend) e `spritekit.view`/`.texture` (Metal/CoreImage); `es2.screen.msaa`, PVRTC/DXT e os FBOs ES1 são pulados por extensões ausentes no Mesa/Panfrost ([SYSTEMCHECK.md](SYSTEMCHECK.md), [GPU-RESULTADOS.md](GPU-RESULTADOS.md)) |
| Vibração | não vibra pelo System Check ([SYSTEMCHECK.md](SYSTEMCHECK.md)); fora do iOS, o AW8695 respondeu `ID 0x95` e o toque de 200 ms parou no log em 2026-12-31, sem confirmação de toque sentido ([PERIFERICOS.md](PERIFERICOS.md)) |
| Ícone do IPA Installer | aparece em branco (o app não traz ícone) |
| Metal | **em `main`** (merge de `claude/metal`, 2026-12-29): com `metal=2` o sistema sobe estável (0 `hakios-guard`, 0 `MESA: error: mmap`), a tela inicial é desenhada e o System Check vê o dispositivo. Em 2026-12-30 a sessão de GPU acrescentou `presentDrawable:afterMinimumDuration:` e `logs` ao frontend: `scenekit.default` (Metal) deixou de crashar e passou no GPU Check (31 updates/s), que fechou **69 PASS, 5 FAIL, 10 SKIP, 0 CRASHED** em 84 testes. A aba Metal na `glmetal8` **não fechou `done`**: 4 execuções caíram em `MPSCore`/MPS e a 5ª chegou a `metal.mem.room` PASS (2,91 s; 2524 MB) e ainda rodava; `metal.perf.control` PASS 2,34 ms, `arrays` FAIL 920,49 ms e `toon` FAIL 42,97 ms (aparelho quente, 69–71 °C, 1053 MHz; não foi medição a frio) e **não houve reinício** do aparelho. Seguem abertos CoreImage/SpriteKit por Metal (`MTLFunctionStitching` ausente: `ci_stdlib`/`ci_filters` e `descriptor.functions[0] does not conform to MTLFunction`), o pipeline nil do SceneKit Metal (`metal.scenekit` branco), crashes do MPS, PVRTC/ClipDistance/FramebufferFetch/StageStoresAndAtomics/intrínsecos AIR, `A1BGR5Unorm`, indiretos/restart/occlusion e Pixels/Scene/Effects/Flutter ([sessoes/metal.md](sessoes/metal.md), [METAL.md](METAL.md)) |
| GPU: uso longo e fluidez | o clock variável funciona até 1053 MHz (`mali_gov=1`, [resultados](GPU-RESULTADOS.md)); o gargalo visto é a CPU |
| Bluetooth no iOS | `bt2` (2026-12-29): `bluetoothd` como `mobile`, `BlueTool` com a dylib e H4 conectam (endereço de fábrica em `local-mac-address`), mas `0x2007`/`0x200b` davam `status 0xc` e o `bluetoothd` saía com `exit(1)`. **`bt7` testada no aparelho em 2026-12-30:** o `bluetoothd` completou o init HCI (`LE bits set`; `0x2007`/`0x204a`/`0x2024`/`0x2031` locais), `0x200b`/`0x200c` responderam status 0, o scan LE iniciou e completou, uma conexão ACL foi estabelecida (status 0) e o `return` voltou ao fastboot sem panic. Falta pareamento pela UI dos Ajustes, áudio e coexistência longa. ([WIFI-BT.md](WIFI-BT.md#teste-da-bt7-no-aparelho-2026-12-30), [log](logs/2026-12-30-bluetooth-bt7-ios.log), [REFERENCIAS.md](REFERENCIAS.md#wi-fi-bluetooth-e-airdrop-2026-12-29)) |
| Ajustes do Wi-Fi | v24 mostrou IP/máscara/roteador em branco e `Configure Proxy` "Manual" no fallback DHCP; a v29 publicou o IP no serviço semeado e o `configd` o configurou sozinho (visto no serial), mas a tela ainda não foi capturada para confirmar detalhes/proxy/lista de 5 GHz. Ver [o teste](WIFI-BT.md#décimo-segundo-teste-v29-no-aparelho-2026-12-30) |
| Áudio, vibração, lanterna | níveis 1 e 2 rodaram no aparelho em 2026-12-31, sessão sem o mantenedor: vibração `ID 0x95`, toque de 200 ms e parada no log; lanterna com seis registradores lidos e acender/apagar escritos no log; sonda de áudio nível 1 passou, a de nível 2 leu IDs todos em `0xff` e o reteste provou a causa: LDO42 desligado (`reads 2c: NOT on`, campo já em 1,8 V); com o trilho ligado a 1,8 V só durante a sonda e devolvido ao estado encontrado, o CS47L35 respondeu `ID 0x6360` e o CS35L41 seguiu com OTP não concluído e `ID 0`; causa provável do que resta, por leitura e sem prova no aparelho, é o SCLK nominal de 50 MHz contra o teto de 9,6 MHz do device tree do fabricante, com a correção do divisor só compilando até o próximo boot. Toque sentido, LED aceso e nível 3 no iOS não sabidos ([PERIFERICOS.md](PERIFERICOS.md), [fila e resultado](VIBRACAO-LANTERNA-TESTES.md#resultado-da-sessão-de-2026-12-31)); impressão digital sem driver |
| Sensores e câmeras | drivers novos, **só compilados**: [SENSORES.md](SENSORES.md) (`tsens=`), [CAMERAS.md](CAMERAS.md) (`tcam=`) |
| Carga e USB-PD | o kernel não controla a carga |
| Sono com núcleos desligados (`syssleep=1`) e consumo | **carecem de teste**: só compilado, sem imagem; consumo não medido ([SONO.md](SONO.md)) |
| Temperatura da bateria | **não é lida nem vigiada**; adiada ([CARGA.md](CARGA.md#pendência-temperatura-da-bateria-adiada)). Não deixar carregando sem alguém por perto |
| Parada por temperatura (85 °C) | nunca exercitada |
| Clock da CPU por carga (`troika_cpu=4`) | visto no iOS até 2314/1950, poucos minutos ([CPU.md](CPU.md)) |
| 4 GB de RAM | `ram_banks=1` funciona com o `hello` (3606 MiB) e o iOS chegou à tela inicial com ele (3602 MiB, uns 7 min); uso longo e GPU não testados ([RAM.md](RAM.md)) |
| 8 núcleos no iOS | imagem antiga pronta, não iniciada |
| Modem | última etapa |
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
