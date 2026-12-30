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

## Modem (Shannon)
- O [upstream Scion](https://github.com/Scion-Project/hackios-xnu-kernel) já tem driver `shannon` para o CP do
  Galaxy S9 (Exynos 9810), com dados no iOS 16.5: [starlte-cellular.md](https://github.com/Scion-Project/hackios-xnu-kernel/blob/main/docs/devices/starlte-cellular.md),
  [MODEM-IOS.md](https://github.com/Scion-Project/hackios-xnu-kernel/blob/main/docs/ios27/MODEM-IOS.md) e
  `drivers/modem/shannon/` (MIT-0). Serve de base de protocolo e estágios, não como cópia direta: o troika usa
  Shannon S337AP, PMU/SMC próprios do 9610, outra memória e outros canais. O estudo do troika está em
  [MODEM.md](MODEM.md).
- `sipc_fmt_hdr` (payload do FMT): o [Flock-You-Android, docs/shannon-modem-diagnostic-implementation.md](https://github.com/MaxwellDPS/Flock-You-Android/blob/1e32a5da438771e75e94de5e5959b6ed6e7e3ebf/docs/shannon-modem-diagnostic-implementation.md)
  descreve o cabeçalho SIPC (`u16 len; u8 msg_seq; u8 ack_seq; u8 main_cmd; u8 sub_cmd; u8 cmd_type`; 7 bytes)
  e os grupos de comando (NET/SEC/MISC/SMS/CALL/GPRS); o [ztOS, modem_prj.h](https://github.com/Zerone-Laboratories/ztOS/blob/ce4640d8f379dc6021f3aa0ea062ce1128717af5/modem/zrn-modem/modem_prj.h)
  traz o mesmo `struct __packed sipc_fmt_hdr`. São referências para decodificar o payload do primeiro quadro
  FMT que o CP mandou (`len=20, ch=0xF5`); os valores numéricos de `main_cmd`/`sub_cmd` do S337AP ainda não
  estão confirmados.
- [manoedinata/libsamsung-ipc, branch `shannon-lte-data`](https://github.com/manoedinata/libsamsung-ipc/tree/shannon-lte-data)
  (GPLv2, base do Replicant; commit `bba6a0d`): traz `struct ipc_fmt_header` de 7 bytes (`u16 length; u8 mseq;
  u8 aseq; u8 group; u8 index; u8 type`) e os grupos SIPC4 usados no FMT (`PWR=0x01`, `CALL=0x02`, `SMS=0x04`,
  `SEC=0x05`, `NET=0x08`, `SND=0x09`, `MISC=0x0A`, `SS=0x0C`, `GPRS=0x0D`, ...), com os layouts das mensagens
  em `include/`. O commit descreve o modem Shannon LTE do Galaxy J4 (Exynos 7570): o perfil `herolte` sobe o
  modem, registra voz/SMS e aceita o PDP antigo; para dados faltam `IPC_NET_SERVICE_DOMAIN_CONFIG` ("CS and
  PS") e `IPC_GPRS_LTE_ATTACH_APN_INFO` (`0x0D14`). É o catálogo de comandos/estruturas para o RIL do AP.
- [rebehzat/samsung-s310-cbd-replacement](https://github.com/rebehzat/samsung-s310-cbd-replacement): `cbd`
  open-source para Shannon S310 (Galaxy J7); referência para o daemon de boot/`cbd` (ainda não analisado).
- `libsitril.so` (SIT RIL do troika; origem `vendor/samsung_slsi/telephony/exynos-ril/sitril`, extraído de
  `vendor.img` do firmware stock — firmware **não** vai para o git): define o protocolo **RCM** sobre o FMT
  (`struct RCM_HEADER` de 12 bytes para pedido/resposta, `RCM_IND_HEADER` de 8 bytes para indicação), o mapa
  `rcmMsgToString` com os IDs `SIT_*` e os builders de cada pedido (ex.: `BuildRadioPower` → `0x0800`,
  `BuildSimGetStatus` → `0x0200`). É a fonte das mensagens usadas em [MODEM.md](MODEM.md); o protocolo foi
  confirmado no aparelho em `cp3g`.
