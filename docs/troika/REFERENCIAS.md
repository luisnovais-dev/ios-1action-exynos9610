# Referências de outros ports e o que aproveitar no troika

Anotado em 2026-12-27 a partir da documentação dos projetos; nada testado no nosso aparelho. São outros chips:
aproveita-se o método, não endereços nem drivers. Ao copiar código, dar o crédito (e conferir a licença).

| Projeto | Aparelho | Licença vista |
|---|---|---|
| [orhunnx/ios-a5xelte](https://github.com/orhunnx/ios-a5xelte) | Galaxy A5 2016, Exynos 7580 | MIT |
| [wardevsa/ios-a5xelte, herolte](https://github.com/wardevsa/ios-a5xelte/tree/herolte) | Galaxy S7, Exynos 8890 | nenhum arquivo de licença visto |
| [egemengunel/ios-a5xelte](https://github.com/egemengunel/ios-a5xelte) | Galaxy Note FE, Exynos 8890 | nenhum arquivo de licença visto |

## Boot (A5 e S7)
- Sonda sem XNU antes de tudo (feita: `tools/troika-probe`). No S7, os endereços reais diferiam dos declarados no DT.
- Tela parada não prova falha: no A5 a escrita no framebuffer não chegava ao painel. Deixar marcas na RAM.
- Log persistente no fim da `userdata`, lido pelo recovery, sobrevive a reinício forçado.
- Etapas: sonda, XNU com um núcleo, armazenamento somente leitura, escrita limitada, depois tela e toque.
- Eles usam HFS+ na `userdata`; nossa base usa APFS em `system`. Alternativa se 3 GB apertarem.

## Estabilidade (Note FE)
- Tensão abaixo da tabela de fábrica derrubou processos; o valor varia por chip. Ler as tabelas do aparelho no TWRP
  antes de subir o clock da CPU ou da GPU.
- Watchdog de segurança para voltar ao recovery quando o sistema trava. Lá, o reinício pelo watchdog perdia o destino
  (INFORM2/3 zerados); foi preciso detectar isso no boot seguinte e refazer o SWRESET com recovery. Copiar a ideia
  quando começarem os testes do XNU. No troika: [VOLTA.md](VOLTA.md).

## Mais adiante
- Vários apps falhavam por permissões (TCC, entitlements) e por serviços que o `launchd` relançava sem parar.
- A memória do modem pode virar RAM para o iOS: arriscado e, lá, ainda não testado.
- Há uma investigação de Bluetooth com áudio (`docs/gracerlte-community.md`); o nosso chip é outro.

## Wi-Fi, Bluetooth e AirDrop (2026-12-29)

Referências consultadas por leitura nesta sessão. Agradecimentos aos autores dos projetos abaixo; nada foi copiado sem
crédito no código ou nesta página.

| Projeto | O que foi usado ou inspirado | Licença vista |
|---|---|---|
| [Scion-Project/scion-kernel](https://github.com/Scion-Project/scion-kernel) | `tools/ios27/wifi/63-wifi-netservice.sh`: o serviço Wi-Fi (en0, DHCP, IPv6 automático, proxy padrão) em `preferences.plist` e a chave `__VERSION__` (20191120) do SCPreferences (o script a define ao criar do zero; agora também no template e em volumes mantidos), adaptado em `build.sh`, `net_test.m` e `rc.launchd` (o `Model` padrão `N104AP` do script, do iPhone XR dele, foi trocado para `DEVICE_MODEL`, `D22AP` no troika); `drivers/wifi/hakios.apple80211.c` e suas notas de `RSSI_BOUNDS`, `COUNTRY_CODE`/ruído, e a ideia de responder os pedidos que o `wifid` repete | script com SPDX MIT-0; kernel HakiOS em duas licenças por diretório (`LICENSES.md`) |
| [apple-oss-distributions/configd](https://github.com/apple-oss-distributions/configd) | `Plugins/PreferencesMonitor/prefsmon.c` (compara `Model` com `_SC_hw_model()`/`hw.model`; se diferente, chama `savePastConfiguration()`), `SystemConfiguration.fproj/SCNetworkConfigurationPrivate.c` (`needsUpdate()` lê `__VERSION__` como número e trata ausência/inválido como versão 0; `__SCNetworkConfigurationSaveModel()` copia `NetworkServices`/`Sets`/etc. e os remove das preferências), `SCPreferencesInternal.h`/`SCP.c` (caminho e chave de versão): consultados só para diagnosticar o `configd`; nada copiado | APSL 2.0 (ver `APPLE_LICENSE`) |
| [Angelpro09xd/ios-sapphire](https://github.com/Angelpro09xd/ios-sapphire) | `xnu/patches/0297-sapphire-wlan-rssi-bounds.patch` (RSSI_BOUNDS: `-95/-20/-85`); `0323-sapphire-ionetworkstack.patch` explica o `MiniIONetworkStack`; `0157`/`0158` já estavam no `hakios.wlan.cpp` (crédito no próprio arquivo). `CREDITS.md` credita o HackiOS | patches de kernel derivados do HackiOS, APSL 2.0 (ver `CREDITS.md`) |
| [xiongnemo/hakios-alioth](https://github.com/xiongnemo/hakios-alioth) | `devices/redmi-k40/overlays/xnu/files/bsd/dev/hakios.apple80211.c`: tratamento de `COUNTRY_CODE` (51) e anotações de WPA3/802.1X que orientam o que falta; `docs/alioth/wifi-settings.md` descreve o alvo de Wi-Fi nos Ajustes | HakiOS, duas licenças por diretório (APSL/MIT, ver `LICENSE`/`LICENSE.APSL`) |
| [oosexgang/hakios-xnu-kernel](https://github.com/oosexgang/hakios-xnu-kernel) (HackiOS) | origem do `MiniIONetworkStack.cpp` que já está no nosso XNU e do caminho de registry que o `configd` procura | APSL 2.0; userland MIT (conforme créditos do ios-sapphire) |
| [melvincarroz/ios-hyper](https://github.com/melvincarroz/ios-hyper) | `Documentation/bluetooth.md`, `drivers/board/awdl*.c`, `awdl_apple80211.c`, `drivers/iokit/BoardAWDL.cpp`, `components/wifi/inject_wifid.c`: ganchos de AWDL/AirDrop, do bit 32 em `CARD_CAPABILITIES`, do controlador LE (anúncios/escuta) e do bloqueio de auto-join do `wifid` pelo Wallet; documentados em `sessoes/airdrop.md` e `sessoes/bluetooth.md`. Também `drivers/board/bt_hci.h` e `bt_host.c` (`bt_command_complete`/`bt_answer_here`, `bt_rewrite`; quirks `BT_Q_LE_COMMANDS`/`BT_Q_VENDOR_EVENTS`/`BT_Q_LEGACY_LE`/`BT_Q_QCA_LE`): resposta local do `0x2007` (0 dBm; o `bluetoothd` reinicia quando ele falha), do `0x204a` (16, para o controlador não recusar o scan LE legado), de `0x2024`/`0x2031`/`0x2074`/`0x207d` (`BT_Q_QCA_LE`), de todos os vendor commands OGF `0x3f` com os dados e o primeiro byte que os parsers leem, os bits LE 4.0–4.2 na resposta `0x1002` (`BT_Q_LE_COMMANDS`) e o descarte de eventos vendor `0xff` (`BT_Q_VENDOR_EVENTS`) — adaptado em `drivers/wifi/hakios.scsc.c` (`bt_host_command`/`scsc_bt_events`) nas bt4–bt7 | AWDL sob BSD-2-Clause-Patent (OneiOS/brunostjohn; ver `NOTICE.md`); `bt_host.c`/`bt_hci.h` sob APSL 2.0, conforme o próprio `NOTICE.md` |
| [LineageOS/android_kernel_motorola_exynos9610](https://github.com/LineageOS/android_kernel_motorola_exynos9610) (branch `lineage-20`) | driver SCSC/SLSI do Exynos 9610 (espelho do kernel Motorola): `fapi.h`, `mlme.h`, `mlme.c`, `mgt.c`, `cfg80211_ops.c`, `ioctl.c`, `sap_ma.c`, `mlme_nan.c` — consultados em 2026-12-30 para o estudo de AWDL/AirDrop em `sessoes/airdrop.md`: `MLME_REGISTER_ACTION_FRAME_REQ`/`MLME_SEND_FRAME_REQ`/`MLME_RECEIVED_FRAME_IND`, `MLME_SET_CHANNEL_REQ`/NOA/CTWINDOW, VIF monitor (`FAPI_VIFTYPE_MONITOR`) e comandos NAN (`MLME_NAN_*`/NDP); nada copiado | GPL-2.0 (Samsung/Linux) |
| [frxncyyy/ios-denniz](https://github.com/frxncyyy/ios-denniz) (branch `nord2-port-20261116`, peça 0721) e o port MediaTek do HakiOS (`hakios-mt6768`: `redwood_btsk.c`, `redwood_mtkbt_skel.c`) | origem, segundo os créditos do `ios-hyper` (`drivers/board/bt_hci.h`/`bt_host.c` e `NOTICE.md`), do que o `bluetoothd` abre e pergunta ao controlador e do que seus parsers leem nas respostas; a ideia de responder localmente os comandos que o controlador não suporta chegou ao nosso bridge por meio do hyper, com crédito no comentário do código | APSL 2.0 (peças de kernel; créditos próprios no `LICENSES-AND-CREDITS.md` do ios-denniz) |
| [superboyyy/hakios-arm64e-dada](https://github.com/superboyyy/hakios-arm64e-dada) e o port do iOS 16.5 no popsicle | comportamento observado do `bluetoothd` usado como referência pelo hyper: a lista de comandos LE recusados (`0x2007`, `0x2024`, `0x2031`, `0x2074`, `0x207d`), os dados esperados após o status dos vendor commands (inclusive `0xfe3b`/`0xfe47` e o primeiro byte de `0xfce9`/`0xfd23`) e a falta de bytes que fazia o `bluetoothd` abortar; referência para as respostas locais da bt4, nada do código copiado | APSL 2.0 e MIT por patch, conforme o `NOTICE.md` do hyper |
| [akshaynexus/OneiOS](https://github.com/akshaynexus/OneiOS) e [brunostjohn/ios-on-switch-lmao](https://github.com/brunostjohn/ios-on-switch-lmao) | implementação AWDL de referência usada pelo ios-hyper (`drivers/net/awdl`, BSD-2-Clause-Patent) | BSD-2-Clause-Patent |
| [Scion-Project/hakios-starlte](https://github.com/Scion-Project/hakios-starlte) | `WIFI.md`: observação de que o `configd` cria o serviço de rede do `en0` em ~6 s quando os objetos de registry estão certos; serviu de contraste para o nosso `net_test wifi` | ver `LICENSING.md` do projeto |
| [vizPilot/kernel_motorola_exynos9610](https://github.com/vizPilot/kernel_motorola_exynos9610) e [prashantpaddune/android_kernel_samsung_a50dd](https://github.com/prashantpaddune/android_kernel_samsung_a50dd) | código-fonte do driver SCSC/SLSI da Samsung consultado só para conferir o formato do protocolo: descritor de canal de varredura (frequência em meio-MHz + byte de `FAPI_SCANPOLICY_PASSIVE`), `MLME_SET_COUNTRY_REQ` (7 octetos por regra) e o layout do `BHCS` (`include/scsc/api/bhcs.h`: LAP/UAP/NAP do endereço BT); também `drivers/misc/samsung/scsc_bt/scsc_bluez.c`, `scsc_bt_module.c` e `scsc_bt_hci.h` (interface H4/virtual tty para o BlueZ, sem sequência própria de init LE) — só consulta, nada copiado | kernel GPL; usado como referência de protocolo |
| `investigacao/wifi` (`docs/troika/WIFI-MELHORIAS.md`) | causa do WEP, ordem dos testes, tabela regulatória brasileira de 5 GHz e bytes das regras; Anatel Ato 14.448/2017 e wireless-regdb citados lá | documento interno do fork |
| [OpenIntelWireless/itlwm](https://github.com/OpenIntelWireless/itlwm) | `include/Airport/apple80211_ioctl.h` e `apple80211_var.h` (bits `APPLE80211_MODE_*`, estruturas `apple80211_phymode_data`, `apple80211_nss_data`, `apple80211_rate_data`, `apple80211_mcs_data`) e `AirportItlwm/AirportSTAIOCTL.cpp` (`getPHY_MODE`, `getNSS`, `getRATE`, `getMCS`): usados para conferir o formato das respostas `PHY_MODE` (14) e `NSS` (353) em `drivers/wifi/hakios.apple80211.c`; nada do código do kernel foi copiado | GPL-2.0 |
| [retropineaple/ForbiddenItlwm](https://github.com/retropineaple/ForbiddenItlwm) | `ForbiddenItlwm/AirportVenturaIOCTL.cpp`: confirmação de que `APPLE80211_IOC_NSS` (353) chega com buffer zerado de 8 bytes em versões recentes; serviu para aceitar o pedido pelo `req_val` (iOS 16.5) e pela estrutura de 8 bytes quando há sala; nada copiado | GPL-2.0 |

Em 2026-12-30, o estudo de viabilidade de AWDL em `sessoes/airdrop.md` leu o `README.md`, `drivers/board/awdl0.c`,
`bt_hci.h` (quirks `BT_Q_ADV_ADDR`/`BT_Q_LE_SCAN`) e `bt_host.c` do `ios-hyper` e o driver SCSC/SLSI do Exynos 9610 acima;
agradecemos aos autores. O firmware `mx140.bin` de fábrica foi consultado só por `strings` (NAN), sem cópia.

Também agradecemos ao mantenedor pelas observações do sétimo teste e pelos arquivos de referência locais. O trabalho
desta sessão foi só de leitura nessas fontes; os testes no aparelho continuam dependendo de liberação expressa.

## Watchdog de hardware e 8º núcleo (2026-12-30)

Referências consultadas por leitura para [WATCHDOG.md](WATCHDOG.md). Agradecemos aos autores dos projetos
abaixo. Nada foi copiado nesta sessão, e a licença foi conferida arquivo a arquivo antes de qualquer
reaproveitamento futuro.

| Projeto | O que foi usado ou inspirado | Licença vista |
|---|---|---|
| [LineageOS/android_kernel_motorola_exynos9610](https://github.com/LineageOS/android_kernel_motorola_exynos9610) | `arch/arm64/boot/dts/exynos/exynos9610.dtsi`: `watchdog_cl0@10050000` como `samsung,exynos7-wdt`, SPI 232, e `watchdog_cl1@10060000` como `samsung,exynos8-wdt`, SPI 233, com `use_multistage_wdt` no cluster 1. `drivers/watchdog/s3c2410_wdt.c`: `drv_data_exynos7` com bit 23, `drv_data_exynos8` com bit 24, `RST_STAT` em `+0x404` e a semântica de `DISABLE_WDT` e `MASK_WDT_RESET_REQUEST`. Só fatos de hardware, sem copiar código | device tree GPL-2.0, driver GPL-2.0 ou posterior, pelos cabeçalhos dos arquivos |
| [torvalds/linux](https://github.com/torvalds/linux) | `drivers/watchdog/s3c2410_wdt.c`: registradores `WTCON`, `WTDAT`, `WTCNT` e `WTCLRINT`, variantes por SoC e o sono salvando `WTCON` e `WTDAT`, mascarando o reset e restaurando na volta. Só fatos e método, sem copiar código | `SPDX-License-Identifier: GPL-2.0-or-later` no arquivo |
| [Scion-Project/scion-kernel](https://github.com/Scion-Project/scion-kernel) e [Scion-Project/scion-starlte](https://github.com/Scion-Project/scion-starlte) | `xnuloader/wdt_exynos.c`: armar no loader, limpar o bit nos dois registradores do PMU, alimentar enquanto vigia e o registro de que o reset pelo watchdog apaga o motivo no S9. `xnuloader/smp.c`: entrega tardia do núcleo do loader, com o kernel alimentando o watchdog depois dela. Desenho a inspirar e adaptar com crédito, ainda não copiado | `LICENSE` por diretório: loader MIT, o que estende o XNU em APSL 2.0 |
| [SheroAbi/galaxy-s9plus-mainline-linux](https://github.com/SheroAbi/galaxy-s9plus-mainline-linux) | `src/mainline-dts/exynos9810-star2lte.dts`: origem dos fatos do 9810 que o Scion cita, onde os compatibles dos clusters são invertidos em relação ao 9610 | `SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause` no arquivo |
| Série do Exynos 7885 na lista do kernel, de Paul Menzel e David Virag | Prova no aparelho de que o bit segue o compatible, com reset e `RST_STAT` marcando o motivo, em https://lore.kernel.org/linux-devicetree/20261204174814.453359-4-pmenzel@molgen.mpg.de/ | licença do arquivo alterado, GPL-2.0-or-later; ainda patch, não mainline |

Os cabeçalhos do bootloader do 9610 que também trazem base, bit e deslocamentos têm aviso proprietário da
Samsung, então nada deles foi copiado nem reproduzido, e os mesmos fatos foram conferidos na fonte GPL do
kernel acima. Agradecemos ao trabalho de manutenção do driver `s3c2410_wdt` no Linux, às árvores Android
que publicaram o mapa do 9610 e ao HakiOS e ao Scion pelo desenho da entrega do núcleo.

## Sono, watchdog no sono e fluidez (2026-12-31)

Referências consultadas por leitura nesta sessão, antes de codar a pausa do watchdog no sono e a leitura junta da
thread de desenho. Agradecemos aos autores dos projetos abaixo. Nada foi copiado: o que entrou no troika foi método,
com código próprio, e a licença foi conferida arquivo a arquivo.

| Projeto | O que foi usado ou inspirado | Licença vista |
|---|---|---|
| [malthiscode/ios-b1lte](https://github.com/malthiscode/ios-b1lte) (Galaxy S10, Exynos 9820) | Sono de sistema demonstrado no aparelho: secundários por `CPU_OFF`, boot em `WFI` acordando a cada 50 ms, retomada por `CPU_ON`; os custos escondidos, gravação do volume de dados antes de dormir e blocos que ninguém desliga; profiler de PC por processo com thread principal isolada e contadores PMU | `NOTICE.md`: kernel e drivers APSL 2.0; `tools/` e documentação própria MIT |
| [Scion-Project/scion-kernel](https://github.com/Scion-Project/scion-kernel) e [Scion-Project/xnu](https://github.com/Scion-Project/xnu) (Galaxy S9, Exynos 9810) | Idle profundo desenhado com modo seco, um núcleo por vez e contadores de retorno; suspend-to-idle com breadcrumb persistente e `RST_STAT`; no sono, o watchdog de hardware é alimentado no próprio laço de espera em vez de pausado, porque sono acima do prazo resetava; cena de fluidez com temperatura inicial, pid do `backboardd` conferido e comparação contra o desvio entre execuções | `LICENSE`: mudanças no XNU e `drivers/` APSL 2.0, ferramentas e documentação MIT; cabeçalhos novos de energia com SPDX MIT-0, tratados como APSL até confirmação |
| [jesvi-eulah/Jesvi-iOS](https://github.com/jesvi-eulah/Jesvi-iOS) (Galaxy S20, Exynos 990) | `CPU_SUSPEND` em idle com estado `0x10000`, sequência de PMU antes da chamada, timer local MCT para acordar o núcleo desligado e contadores por núcleo | `LICENSE`: `xnu/files/` APSL 2.0; ferramentas e documentação MIT |
| [UniXNU/ArmCpu](https://github.com/UniXNU/ArmCpu) | Política pura de idle testada no host: residência mínima, backoff após idles curtos, desarme após erros e recusa de power-down durante rendezvous do depurador | BSD-2-Clause-Patent no `LICENSE` e nos cabeçalhos |
| Kernel Android do Exynos 9610 ([FreshROMs/android_kernel_samsung_exynos9610_mint](https://github.com/FreshROMs/android_kernel_samsung_exynos9610_mint)) | Fatos de hardware: estado c2 com `arm,psci-suspend-param = <0x0010000>`, residência mínima de 750 µs nos A53 e 2.000 µs nos A73, tabela de PMU própria do 9610 diferente da dos 9810, 9820 e 990, e o suspend do `s3c2410_wdt.c` salvando `WTCON`/`WTDAT` e restaurando na volta | GPLv2 no `COPYING` e nos cabeçalhos: só fatos, sem copiar código |

Não foi encontrado port XNU público de aparelho Exynos 9610 ou 9611 com sono, idle profundo ou watchdog em sono
implementados, nem medição pública de ganho de bateria do sono do S10 ou do idle dos outros. A sequência de PMU dos
Exynos 9810, 9820 e 990 não transfere para o 9610, cuja tabela é outra, e o sono do S10 prova retomada sem fechar a
conta de energia, que é o que a medição de consumo em [SONO-NUCLEOS.md](SONO-NUCLEOS.md) precisa fechar aqui.
