# Modem (chamadas, SMS, dados)

Regras comuns: [README.md](README.md).

**Branch:** `claude/troika-modem` (**novo**: criar a partir da `main`, se ainda não existir).

**Ler antes:** [ROTEIRO.md](../ROTEIRO.md), [REFERENCIAS.md](../REFERENCIAS.md), [SYSTEMCHECK.md](../SYSTEMCHECK.md).

## Onde está (2026-12-29)

**Estudo inicial feito; nada rodado no aparelho para o modem.** O levantamento completo está em
[MODEM.md](../MODEM.md): o CP é o Shannon S337AP, a interface é Samsung SIPC (não QMI), o GPL do troika tem
`modem_if`/`mcu_ipc`, e o upstream do S9 tem um driver `shannon` que serve de base mas precisa de adaptação
(PMU/SMC, memória, canais e boot do 9610). O link do troika é o legado de 4 MB com cabeçalho EXYNOS de 12
bytes (`0xABCD`), **não** o SIPC5/SBD do S9; os `attrs=0x82`/`ipc_version=50` do device tree são inertes no
driver GPL. No iOS, o CommCenter (iPhone10,3/D22AP, baseband Mav17) não sobe sem os serviços IOKit
`AppleBasebandPCI` e `AppleIPAppender`; o caminho já provado no S9 é `pdp_ip0` + daemon no `configd` + injeção
na barra.

## Próximos passos

1. **Etapa 1 no aparelho (só leitura)**: já implementada como `troika_pm=5` em
   `core/drivers/core/hakios.troika_pm.c`; lê PMU (`0x11860000`) e mailbox (`0x11920000`), sem SMC, sem
   `AP2CP_CFG` e sem ler a memória do CP. Falta compilar e rodar; ver [MODEM.md](../MODEM.md).
2. Com o resultado, implementar em XNU o link legado do GPL do troika (mapa de 4 MB, filas FMT/RAW, quadros
   EXYNOS de 12 bytes, canais do DTS) e adaptar do `shannon` do S9 só o molde de estágios/SMC/PMU do 9610,
   `modem_a`/`modem_b`, TOC com `NV_NORM`/`NV_PROT` e CRC com cauda, e boot sem UEFI.
3. Depois: rede/registro, dados (`pdp_ip0`), daemon no `configd` e barras; SMS, chamadas e CommCenter só
   depois de dados, e com decisão do mantenedor.

## Atenção

Nunca gravar `efs`, `modem` nem partições de identidade ou calibração. Não registrar IMEI, ICCID ou número.

## Prompt para abrir a sessão

```text
Tópico: Modem (chamadas, SMS, dados), no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/modem.md e siga-os:
branch claude/troika-modem, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
