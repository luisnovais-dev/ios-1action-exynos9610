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
quadro `0xABCD` (`len=20, ch=0xF5`). Falta decodificar os quadros e responder ao handshake do link.

## Próximos passos

1. **Teste 2a**: o caminho de leitura do TOC pelo UFS foi exercitado na etapa 2 (TOC lido de `modem_b`, UFS
   read-only, `ufs_native_ref_fnv` com `0x`); o `troika_pm=7` isolado não rodou.
2. **Link**: imagem pendente `xnu-troika-pm11.img` (SHA-256 `746370db…`, ainda sem teste) com dump hex dos
   quadros FMT/RAW e registro periódico de mailbox/interrupções. Decodificar o payload do primeiro quadro
   (`ch=0xF5`, `len=20`, candidato a `sipc_fmt_hdr`) e responder ao handshake SIPC4/FMT. Depois implementar o
   link legado do GPL do troika em XNU (mapa de 4 MB, filas FMT/RAW, quadros EXYNOS de 12 bytes, canais do
   DTS), adaptando do `shannon` do S9 só o molde de estágios/SMC/PMU do 9610, `modem_a`/`modem_b`, TOC com
   `NV_NORM`/`NV_PROT` e CRC com cauda, e boot sem UEFI. Ver [MODEM.md](../MODEM.md).
3. Depois: registrar no `configd` e dados (`pdp_ip0`); SMS, chamadas e CommCenter só com decisão do mantenedor.

## Atenção

Nunca gravar `efs`, `modem` nem partições de identidade ou calibração. Não registrar IMEI, ICCID ou número.

## Prompt para abrir a sessão

```text
Tópico: Modem (chamadas, SMS, dados), no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/modem.md e siga-os:
branch claude/troika-modem, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
