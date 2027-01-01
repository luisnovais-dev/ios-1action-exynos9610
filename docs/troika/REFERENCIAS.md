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

## Áudio, vibração e lanterna (2026-12-31)

Revisão off-line dos três drivers de [PERIFERICOS.md](PERIFERICOS.md) antes do primeiro teste no aparelho.
Agradecemos aos autores dos projetos abaixo; nada foi copiado: os drivers deste fork leem fatos (endereços,
registradores, sequências e tempos) e são escritos aqui, sob a licença de `core/drivers/` (APSL 2.0, ver
`core/LICENSE`). As licenças foram conferidas no cabeçalho de cada arquivo consultado, não só na do projeto.

| Projeto | O que foi consultado | Licença vista no arquivo |
|---|---|---|
| [vizPilot/kernel_motorola_exynos9610](https://github.com/vizPilot/kernel_motorola_exynos9610) (branch `twelve`, commit `87c931b454c2a17a46a9ed8885aeb3ed5e4d9e3e`) | `drivers/misc/aw8695_haptic/aw8695.c`, `aw8695.h`, `aw8695_reg.h`, `aw8695_config.h`: modo contínuo (DATCTRL, CONT_CTRL, BEMF_NUM, GO), motor compilado LRA_0832 (F0 235 Hz, TD `0x73`), retries do ID; `arch/arm64/boot/dts/exynos/exynos9610-troika-motor.dtsi`: nível 112 do device tree. `drivers/leds/leds-s2mu106.c` e `include/linux/leds-s2mu106.h`: modo SYS/AUTO do `FLED_CTRL0`, máscara de corrente `0x1f`, 10 mA por passo a partir de 10 mA. `sound/soc/codecs/cs35l41.c`/`cs35l41.h`/`cs35l41-spi.c`: ID `0x35a40`, espera do boot OTP (até 100 ms), formato SPI; `sound/soc/codecs/cs47l35.c`: o codec da família Madera | `aw8695.c`: GPL-2.0-or-later (AWINIC); `leds-s2mu106.c` e o cabeçalho: GPL-2.0 (Samsung); `cs35l41.c` e `cs47l35.c`: GPL-2.0 (Cirrus Logic) |
| Linux mainline, `drivers/mfd/madera-core.c` (blob `2f74a8c`, em `2b6e56b`) | ID de silício do CS47L35 (`0x6360`), janela de boot do codec (poll de 25 ms) e reset mínimo de 2 ms | SPDX GPL-2.0-only (Cirrus Logic) |
| [vizPilot/kernel_motorola_exynos9610](https://github.com/vizPilot/kernel_motorola_exynos9610) (branch `twelve`, commit `87c931b454c2a17a46a9ed8885aeb3ed5e4d9e3e`), segunda leitura em 2026-12-31 | `arch/arm64/boot/dts/exynos/exynos9609-robusta2_common.dtsi`: LDO42 alimenta `VA` do CS35L41 e `AVDD`/`DBVDD1`/`DBVDD2`/`CPVDD1` do CS47L35, `VP`/`SPKVDD` são o `V_SYS` fixo, faixa do LDO42 de 0,8 a 1,95 V com `regulator-always-on`; `drivers/mfd/madera-core.c`: alimentações ligadas antes de soltar o reset, com 10 ms de espera neste PMIC; `sound/soc/codecs/cs35l41.c`: idem no amplificador; `drivers/regulator/s2mpu09-regulator.c` e `include/linux/mfd/samsung/s2mpu09-regulator.h`: LDO42 é o registrador `0x63`, `[7:6]` ligado, `[5:0]` tensão a 0,7 V + 25 mV por passo | device tree, Madera, CS35L41, regulador e cabeçalho: GPL-2.0 nos cabeçalhos lidos |
| [vizPilot/kernel_motorola_exynos9610](https://github.com/vizPilot/kernel_motorola_exynos9610) (branch `twelve`, commit `87c931b454c2a17a46a9ed8885aeb3ed5e4d9e3e`), terceira leitura em 2026-12-31 | `arch/arm64/boot/dts/exynos/exynos9609-robusta2_common.dtsi`: tetos de SPI de 9,6 MHz (CS35L41) e 11 MHz (CS47L35), `VP`/`SPKVDD` no `V_SYS` fixo de 4,2 V sempre ligado, reset gpg3-3 e `spi-feedback-delay` 1; `exynos9610.dtsi` e `exynos9610-pinctrl.dtsi`: `spi_6`/`spi_9`, FIFOs de 64/256 e pinos gpp2-0..3 e gpc1-4..7 na função 2; `sound/soc/codecs/cs35l41.c` e `cs35l41.h`: sequência alimentações, reset de 2 ms, espera de 2 ms, OTP polled por até 100 ms, endereços e bit do OTP, ID `0x35a40` e os 4 MHz da leitura do OTP; `drivers/soc/samsung/cal-if/exynos9610/cmucal-sfr.c`: offsets dos divisores do SPI0/SPI2 na CMU_PERI | device tree, CS35L41, cabeçalho e tabela CAL: GPL-2.0 nos cabeçalhos lidos |
| Este fork, ports irmãos Exynos | A50: `core/drivers/haptic/hakios.gpio_vib.c` (o `/dev/hakios-haptic` por amostras, `ACTIVE_US`, teto de 2 s com descanso) e o ABOX/TFA9872 do áudio; S9: `core/drivers/camera/hakios.s2mpb02_torch.c` (o `/dev/hakios-torch`, nível 0 a 1000, corte por temperatura) e `hakios.cs47l93.c`/`hakios.max98512.c` como base futura do codec/amplificador | `core/drivers/`: APSL 2.0 (ver `core/LICENSE`) |
| [LineageOS/android_kernel_motorola_exynos9610](https://github.com/LineageOS/android_kernel_motorola_exynos9610) (branch `lineage-20`, commit `5b75715`) | só o remoto e a branch foram conferidos nesta sessão; os arquivos lidos foram os do `vizPilot` acima, que é o kernel citado em [PERIFERICOS.md](PERIFERICOS.md) | kernel GPL; nada lido nem copiado aqui |

O que a leitura mudou está em [PERIFERICOS.md](PERIFERICOS.md): a corrida do `i2c1_ready`, o modo SYS da
lanterna, o F0 do motor compilado e as esperas da sonda de áudio. Nada disto foi visto no aparelho; a fila de
testes está em [VIBRACAO-LANTERNA-TESTES.md](VIBRACAO-LANTERNA-TESTES.md).
