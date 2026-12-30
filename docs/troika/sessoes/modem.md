# Modem (chamadas, SMS, dados)

Regras comuns: [README.md](README.md).

**Branch:** `claude/troika-modem` (**novo**: criar a partir da `main`, se ainda não existir).

**Ler antes:** [ROTEIRO.md](../ROTEIRO.md), [REFERENCIAS.md](../REFERENCIAS.md), [SYSTEMCHECK.md](../SYSTEMCHECK.md).

## Onde está (2026-12-29)

**Etapas 1, 1b e 1c só-leitura e etapa 2 (carga/check) rodadas no aparelho em 2026-12-29; o mundo seguro aceitou a imagem.** O levantamento completo está em
[MODEM.md](../MODEM.md): o CP é o Shannon S337AP, a interface é Samsung SIPC (não QMI), o GPL do troika tem
`modem_if`/`mcu_ipc`, e o upstream do S9 tem um driver `shannon` que serve de base mas precisa de adaptação
(PMU/SMC, memória, canais e boot do 9610). O link do troika é o legado de 4 MB com cabeçalho EXYNOS de 12
bytes (`0xABCD`), **não** o SIPC5/SBD do S9; os `attrs=0x82`/`ipc_version=50` do device tree são inertes no
driver GPL. No iOS, o CommCenter (iPhone10,3/D22AP, baseband Mav17) não sobe sem os serviços IOKit
`AppleBasebandPCI` e `AppleIPAppender`; o caminho já provado no S9 é `pdp_ip0` + daemon no `configd` + injeção
na barra. A etapa 1 (`troika_pm=5`) viu `RESET_SEQUENCER_STATUS=0`, `CP_STAT=0x1` e mailbox/`wakeup_stat`
zerados: o ABL não liga o CP nem escreve `AP2CP_CFG`. A etapa 1b (`troika_pm=6`) achou `TOC` e `MEM`
(`dram=0x7900000`, `ext=0x1100000`, `count=3`) em `0xF0000000`: o ABL pré-carrega TOC/BOOT. A etapa 1c
(`troika_pm=8`) confirmou TOC/BOOT carregados e **MAIN/VSS/NV em `0xffffffff`** (não carregados).
A etapa 2 (`troika_pm=9`) copiou BOOT/MAIN/VSS de `modem_b` (CRC conferindo), zerou NV, ligou o domínio do CP
(`RESET_SEQUENCER_STATUS=5`) e o check seguro modo 0 devolveu **0 (aceito)**; o CP não foi iniciado.
A etapa 3 (`troika_pm=10`) repetiu a carga, escreveu `AP2CP_CFG=1` e viu o CP em `status=1`, mas sem
`PHONE_START` em 15 s. O estado do AP foi ajustado; o `cp3d` leu o log do `BOOT` (`S337AP_EVT0 ... Mode=0 ...
Unknown`): com o mapa zerado o bootloader não salta ao MAIN porque `*(0x82001004) != 0`. A desmontagem mostrou
o protocolo de download: com magic `0xBDBD` o `BOOT` lê quadros `0xABCD` da fila crua e o estágio 4 (`0xA400`)
faz o salto para `0x40010000`. **O `troika_pm=11` (magic `0xBDBD` + quadro `0xA400`) foi testado e funcionou
(`cp3e`):** o CP mandou `PHONE_START` (`0xC8`), o driver respondeu `INIT_END` (`0xC2`) e o FMT RX já recebeu um
quadro `0xABCD` (`len=20, ch=0xF5`). O `cp3f`/`cp3g` decodificaram o FMT: o payload é uma mensagem **RCM**
(`RCM_IND_HEADER` de 8 bytes com `type=2`, `msg_id`, `len`; pedido/resposta de 12 bytes com `type`, `msg_id`,
`len`, `token`, `cause`), e o `libsitril.so` do aparelho deu o mapa `SIT_*` (ex.: `0x0800 SET_RADIO_POWER`,
`0x0801 GET_RADIO_POWER`, `0x0200 GET_SIM_STATUS`, `0x0210 SIM_STATUS_CHANGED`). **O AP já liga o rádio:**
`SIT_GET_RADIO_POWER` respondeu estado 3, `SIT_SET_RADIO_POWER` (ON) foi aceito (`cause=0`) e o CP passou a
indicar `RADIO_STATE_CHANGED` (2), `NTW_STATE_CHANGED`, `MCC` e `SIGNAL_STRENGTH`.
**Estado do SIM:** os testes `cp3g`–`cp3j` rodaram **sem chip** (slot 1 vazio) e o CP devolvia `0x0b`
(`RCM_E_SIM_ABSENT`) em `SET_UICC`/`GET_SLOT_STATUS`/`GET_IMSI`. O mantenedor colocou **um chip no slot 1**
(slot 2 vazio); no `cp3k` o `SET_UICC_SUBSCRIPTION` foi aceito, `GET_SIM_STATUS` veio com 142 B úteis,
`GET_ATR` trouxe o ATR USIM (`3b 9f 96 80 1f c7 80 31 e0 73 fe 21 15 57 4a 33 0e 3f 33 35`), `GET_SLOT_STATUS`
veio com 143 B e `GET_IMSI` respondeu (IMSI redigido no log, não registrar). O `cp3l`/`cp3m`/`cp3n` já configuram a rede (`SET_PREFERRED_NTW_TYPE` 0x070a=9, `SET_NTW_MODE_AUTO` 0x0704, `SET_PS_SERVICE` 0x0710=1, `SET_DUAL_NTW_AND_PS_TYPE` 0x072b) e consultam CS/PS/operador (72405). O registro foi decodificado: voz `state=3` (`REG_DENIED`), PS `0`, RAT 3 (UMTS), TAC `0x75e1`, cell `0x00ab2dba`; o SIM não está bloqueado por PIN. A etapa 2 agora lê `nv_normal.bin`/`nv_protected.bin` do EFS somente leitura (só tamanho/CRC no log); no `cp3p` o EFS foi lido, o operador passou a 72402, mas o registro continua `REG_DENIED` — o IMSI é de MCC/MNC 72411 (provável chip de outra operadora/roaming negado). O `cp3q` mostrou que `ActivationStatus=1` zera a rede (0 mantém). `cp3r`/`cp3s`/`cp3t` (logs 2026-12-29): operador 72411 (home), RAT 3 (UMTS), CS `REG_DENIED` e PS 0 em todos os polls; `GET_AVAILABLE_NETWORKS` voltou vazia (com RAT 0 e 3); as seleções manuais 72411 e 72402 foram aceitas (cause 0) mas não mudaram o estado; `GET_IMEI` deu 15 dígitos ASCII válidos (só estatísticas no log); PIN1 desabilitado. Sem SIM ausente, sem PIN e com IMEI válido, a conclusão provisória é que a rede recusa este SIM (barrado/inativo do lado da operadora) — testar outro chip ativo quando houver. O `cp3u` (imagem `c82c8f50…`, sem teste) testa LTE-only (preferred type 4) e manda attach APN + setup data call + get data call list. Em seguida foi criado o driver `TROIKA_MODEM` (`drivers/modem/hakios.troika_modem.c`, `troika_modem=1`): o `troika_pm.c` exporta `hakios_troika_cp_bringup()` (etapa 2 + handshake até INIT_END) e o driver implementa anéis FMT/RAW circulares com wrap, IRQ do mailbox (SPI 40 → GIC INTID 72; `mif_pdata` é a SPI 75), motor RCM com tokens/timeout, cliente SIT (rádio, SIM, IMSI/IMEI só forma, rede, CS/PS/operador/sinal) e sysctls `kern.hakios.cellular_*` (o `inject_sb.c` já lê para as barras). Compilou e **foi testado no aparelho** (`modem1`, log 2026-12-30): CP subiu, IRQ SPI 40 (INTID 72) anexada, SIM lido (130 B, PIN1 desabilitado, ATR USIM 33 B), IMSI/IMEI só forma, rede configurada, polls de 5 s com CS 3 (`REG_DENIED`), PS 0, RAT 3 (UMTS), LAC `0xcbd1`, cell `0x2dc8b6b`, operador 72402 → "TIM"; sem quadros ruins/timeouts; sinal ainda 0 dBm/0 barras. O `modem2` (`717f03d2…`, `troika_modem=2`) mostrou que o `sit_say` com `vprintf` não sai no console cru — só no replay do `loader_return` (~94 s) —; o `sit_say` passou a usar `vsnprintf`+`printf` e depois ganhou o `loader_log_line(line)` que o `say` do `troika_pm` chama antes do `printf` — é isso que faz a linha sair no console cru na hora. A imagem `modem5` (`2eb018a6…`, `troika_modem=1`) foi testada: log ao vivo, **71→107 acertos de IRQ**, 61→77 quadros FMT/0 ruins, attach APN aceito, `SETUP_DATA_CALL` cause 0 com 239 B mas `GET_DATA_CALL_LIST` = `00` (sem PDP sem registro), operador 72411 (Vivo), LAC `0x9d55`, cell `0x175c329`, sinal `flags 0x1` com ASU 12 (−89 dBm, 3 barras). O `modem6` (`450d8ebc…`) confirmou o sinal (ASU 9 → −95 dBm, 3 barras) e o `cp3u` (LTE-only tipo 4) mostrou que o modem perde o serviço (CS/PS 0, RAT 6, `00000#`); auto 9 é o que acampa em UMTS. O `modem7` (`9c4fc7d4…`) pôs ciclo de rádio OFF→SIM→ON, diagnósticos e Luhn do IMEI: IMEI válido, `GET_NTW_MODE=0` (auto), preferido 9, PS 1, capability `88a20200`, band `0100000000000000`, duplex `0303`, `SET_NTW_MODE_AUTO` cause 2 (`GENERIC_FAILURE`) — e o registro **continua `REG_DENIED`** (CS 3/PS 0, TIM 72402), mesmo com o SIM Vivo válido (confirmado pelo usuário). Hipótese: SIM lido com `appState=1` (DETECTED) em vez de READY=5; `modem8` (`d1a3d252…`) mostrou que com UICC=0 o `appState=1` persiste (não vira 5) e acampou em Claro 72405 (LAC `0x75e1`, cell `0x00ab2dba`, −89..−93 dBm/3 barras), ainda `REG_DENIED`; `modem9-u1/u2` (`c97beb1e…`/`4e9ef6b9…`) mostraram que UICC=1 ou skip fazem `appState=5` mas o rádio não acampa → **0 ativa a assinatura**. `modem10-r9/r4` (`b1c96d5c…`/`ac004a61…`) mandam tipo preferido/PS/dual/attach APN antes do rádio ON, sem `0x704`, com `troika_modem_rat=9|4`: com 9 continua `REG_DENIED` (CS 3, TIM 72402, −95..−97 dBm); com 4 (LTE-only) não acampa (CS 0, RAT 6, `00000`). `modem11` (`3c0eaf82…`) testado: READY(5)→`SET_UICC(0)`→appState 1, rádio ON, ainda `REG_DENIED` (TIM 72402, −97 dBm); `modem11-r1` (`9e3d0744…`, preferido 1) fica em RAT 3/CS 3 (GET devolveu 0); `modem12` (`0dc94bff…`, SIM power OFF→ON cause 0) acampa em Claro 72405 mas segue CS 3/PS 0; `modem13` foi interrompido por outra sessão no console; `modem14-plmn` (`11c92949…`) revelou que `troika_modem_plmn=72411` foi parseado como número (PLMN inválido, cause 0x2) — o manual Vivo nunca foi testado de verdade; IMEISV = 17 dígitos (16 não-zero). `modem15-vivo` (`6c91465a…`) enviou manual `72411`/RAT 0 correto mas, 3 s após o rádio ON, o CP deu **`GENERIC_FAILURE`** e acampou em Claro 72405 (CS 3/PS 0); IMEISV 17 dígitos/16 não-zero. `modem16-vivo` (`8ef37f25…`, testado, log `2026-12-30-modem16vivo-console.log`) mandou a seleção manual **depois do 1º poll** (já acampado em Claro): `SET_NTW_MODE_MANUAL (72411, RAT 0)` deu **cause 0x2 (`GENERIC_FAILURE`)**, CS 3/PS 0, 87 frames/0 ruins/34 indicações/96 IRQ. O getter `GetRejectCause` do `libsitril` mostra que `data[1]` do `0x700` é **0** — não há causa de rejeição da rede; o CP recusa internamente (SIM inválido/`StartFullService=false`). Descoberto o **RAW RX/CPLOG**: o anel RAW (`ipc_map[8]`/`[9]`, `+0x200000`) usa o mesmo cabeçalho EXYNOS de 12 B e o canal **0x51 (`EXYNOS_CH_ID_CPLOG`, `umts_dm0`)** traz o log `DBT` do CP (tabela com `[SIT_0_NET] IMEI Certi OK/fail, start type %d`, `SIM IMSI Invalid`, etc.); o driver drena o RAW (`raw_pump_rx`), valida `sync/len`, conta os quadros e mostra os primeiros 12 payloads CPLOG (até 1 KB, hex + runs ASCII). O `modem17-raw` (02:46) travou no 1º CPLOG por um estouro de pilha nosso (`text[97]` para até 160 B), corrigido; e mostrou que o CP já manda CPLOG **sem** start nosso. Implementados também `SIT_SET_AP_SYSTEM_TIME` (`0x0949`, payload de 6 B `[ano-1900, mês 0..11, dia, hora, min, seg]` de `BuildSetApSystemTime`, usando `clock_get_calendar_microtime` UTC antes do rádio ON; hipótese: relógio do CP fazendo o certificado de IMEI falhar) e poll do `appState` pós-`SET_UICC` (8×300 ms). Imagens `modem19-raw` (`097bae8a…`), `-u2` (`29558ff1…`, skip) e `-u1` (`ac67a836…`): compiladas, **sem teste** — fairplay e wifi-bt mantiveram a serial ocupada; um runner automático espera 60 s de silêncio para rodar u0 e u2. **`ActivationStatus` testado em 07:33–07:38 (autorizado pelo usuário):** `modem26-raw` (uicc=1) e `-u2` (skip) **não acamparam** (CS 0/PS 0/RAT 0/sinal 0, 23 indicações; `SET_AP_SYSTEM_TIME` cause 0x16 `RCM_E_UNDEFINED_CMD`, `appState` 5 READY). `modem27-raw-u1` (uicc=1 sem time) idem; `modem27-raw-u0` (uicc=0 sem time) acampou: CS 3/PS 0, RAT 3, Claro 72405, LAC 0x75e1, cell 0xab76ac, −85 dBm 4 barras, `appState` 1, 87 frames/0 ruins/30 ind/78 IRQ; `modem28-raw` (uicc=0 com time) idem (cause 0x16, 88/0/30/79). Conclusão: `ActivationStatus=1` desliga o camp; 0 é o único que acampa e não é a causa do “SIM inválido”; o default voltou a 0. O RAW RX só trouxe 3 quadros e nenhum CPLOG: o CP só manda CPLOG quando o AP inicia sessão SDM (`dmd`/umts_dm0). Logs salvos em docs/troika/logs/2026-12-30-modem26/27/28*. Em 05:15 foi adiantado o caminho de dados: `hakios.troika_cell.c` (en1 + ARP/DHCP adaptado do `hakios.cell.c`) e transporte RAW PDP no `hakios.troika_modem.c` (RX dos canais 1..10 entregue a `hakios_troika_cell_receive`; `hakios_troika_data_transmit` monta o quadro EXYNOS no `raw_tx`). O `en1` só é criado quando o parse do `GET_DATA_CALL_LIST` ativar a sessão (ainda não implementado); até lá fica inerte. O kernel compila/linka `hakios.troika_cell.o`; `boot-args` ganhou `troika_cell_trace` (653 args). Imagens `modem22-raw` (`43426075…`) e `-u2` (`18b95efe…`) incluem o reject cause de CS/PS no poll e estão na fila do runner.

## Próximos passos (estado em 2026-12-30 10:50)

O driver `TROIKA_MODEM` sobe o CP, opera o link FMT/RAW com IRQ, lê SIM/IMSI/IMEI/sinal, configura a rede,
drena o RAW RX (CPLOG/DM e PDP 1..10), tem o caminho de dados en1/ARP/DHCP provisório compilado (inerte até o
parse da sessão), o envio de SMS por `troika_modem_sms=<PDU hex>` e **a sessão SDM/CPLOG funcionando**
(`troika_modem_sdm=1`): o CP responde `CONTROL_START_RESPONSE` e manda DBT contínuo; um decodificador offline
(`/tmp/dbt_decode.py`) resolve os ponteiros DBT contra o `modem_b.img` e lê o log PSS do CP. **O bloqueio é o
registro: sempre CS 3 (`REG_DENIED`, reject cause 0) / PS 0**, mesmo acampando em células reais e com o SIM
Vivo válido.

**Últimos achados (SDM/DBT, `modem37-sdm`, 192 frames DBT decodificados; ainda do início do log, frames 25–243):**
- `[SIT_1_INFO] [ETC] SGC(0x101) NURCV(0), SP(0x401:SP_LATIN), FCI(BRA23), IMEI Certi(2)` — **IMEI Certi = 2
  (fail)** no stack 1;
- `[SIT_0_NET] PLMN : HEX=FF-FF-FF is invalid`, `[SIT_0_NET] OPERATOR : PLMN=0 0 0 0 0 0`,
  `NS_NETWORK_REGISTRATION_GET_RSP (Reg Status=0x1, REJ Cause=0x0)`, `EMM Status is = 1`,
  `[SIT_0_RCM] [RSP][SIT_GET_UPLMN] ... ERR(GENERIC_FAILURE(2))`, `Total Preferred PLMN count: 0`;
- `[SIT_0_INFO] [SIM] SimStatus(1), LockType(0), Pin1Status(2:DISABLED), Pin2Status(1:ENABLED)`;
  `SIT(0) LOGGING START`, `CurrentRadioState(2), CurrentNetworkState(2:STARTED)`.
- **Falta capturar e decodificar os DBT depois do rádio ON** (o log relevante — attach/`MM_*`/`GMM`/
  `SIM INVALID`/`StartFullService` — deve vir depois dos frames 243; o `modem37` só capturou 192 DBT de ~90 s).

**Já descartado:** `ActivationStatus=1`/skip não acampa (0 é o único que acampa, e não é a causa do “SIM
inválido”); `SET_AP_SYSTEM_TIME` (0x16 `RCM_E_UNDEFINED_CMD`, inofensivo); READY antes do `SET_UICC`, ciclo de
energia do SIM, ciclo de rádio, config antes do rádio, tipos preferidos 9/4/1, `SET_PS_SERVICE`, attach APN,
slot mapping (0x16), seleção manual 72411 antes/depois do camp (`GENERIC_FAILURE`), PDP.

**Pendências, em ordem:**
1. **Registro (bloqueio duro):** capturar os DBT do pós-rádio ON (> frame 243) e decodificar; achar
   `IMEI Certi`, `StartFullService`, `GMM SIM is considered INVALID`, `MM_*`/`NS_*` de attach/reject. Com o
   `IMEI Certi(2)` já visto, investigar o certificado de IMEI/NV (`verify_imei_signature`/`verify_imei_certificate`,
   itens `CAL.Common.IMEI_CERT_ENC/SIGN`, `CAL.Common.Imei`, `SECURE CHECK` modo 0) e testar `troika_modem_time=1`
   com DBT ligado. Depois, o que o RIL faz que não fazemos (`SET_RADIO_CAPABILITY` 0x0719, `SET_UPLMN` 0x0714,
   `SET_DS_NTW_TYPE` 0x0716, `SET_BAND_MODE` 0x0708, etc.) e o *start type*.
2. **iOS (portado offline, falta testar no aparelho):**
   - `telephonyd` (substituto do CommCenter) + `telephonyd_sim.h/_data.h/_watch.h` + plist: já no repo,
     compila (`Mach-O arm64 101.800 B`); falta boot de teste com o job no root e `baseband=1` no loader
     (implementado no `xnuloader`, `loader.efi` recompilado) e conferir SpringBoard/Settings.
   - **`pdp_ip0` do Scion (`cell_pdp`) + `scion-celld` (configd): NÃO portados** (o subagente caiu e não deixou
     arquivos). O `en1`/ARP/DHCP atual é provisório.
   - Sysctls que o `telephonyd` lê ainda **não publicados** no driver: `cellular_sim`, `cellular_roaming`,
     `cellular_plmn`, `cellular_operator` no formato `"MCC MNC nome"` (`cellular_data_on`/`cellular_bytes`).
3. **Dados:** implementar o parse do `GET_DATA_CALL_LIST` (`u8 count` + itens; 132/234/239/246 B; 239 B =
   `dc_type=3`; parser `0x1b6750`) → chamar `hakios_troika_cell_session()`; testar `pdp_ip0`/en1 + RAW TX do PDP
   (`hakios_troika_data_transmit`). O kit `sit_data_probe`/`sit_data_poll` já despeja o response inteiro.
4. **SMS/chamadas:** testar `troika_modem_sms=<PDU hex>`, decodificar `SIT_IND_NEW_SMS` (`0x010c`)/status report
   (`0x010d`), `SIT_DIAL` (`BuildDial`, 91 B), `SIT_ANSWER` (`0x4`), `SIT_HANGUP` (`0x8`, 8 B), indicações
   `0x9`/`0xa`.
5. **2º SIM** (FMT1 `0xF6`/SIT_1), **driver final** (watchdog/flow control/wrap/erros, teste em boot iOS
   completo com `inject_sb.c`) e isolamento SIM/HLR noutro aparelho.
6. CommCenter/shim continua fora até decisão do mantenedor (o `inject_sb.c` lê `cellular_*`).
7. Fila do aparelho compartilhada com fairplay e wifi-bt (esperar 60 s sem leitor/fairplay); imagens recentes:
   `modem37-sdm` (`d14d1609…`), `modem36-sdm` (`f6143ea5…`), `modem35-sdm` (`243f4906…`), `modem34-sdm`
   (`1c173a44…`), `modem33-sdm` (`045e7198…`), `modem27-raw-u0` (`5ecb78bb…`, uicc 0 sem time). O kernel atual
   tem default uicc=0, time off, SMS, data probe pós-registro, SDM start + DBT dump e TRACE_ITEM_SELECT.

## Atenção

Nunca gravar `efs`, `modem` nem partições de identidade ou calibração. Não registrar IMEI, ICCID ou número.

## Prompt para abrir a sessão

```text
Tópico: Modem (chamadas, SMS, dados), no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/modem.md e siga-os:
branch claude/troika-modem, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
