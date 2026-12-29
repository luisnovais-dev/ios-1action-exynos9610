# GPS e localização

Regras comuns: [README.md](README.md).

**Branch:** `claude/troika-modem` (**novo**: criar a partir da `main`, se ainda não existir).

**Ler antes:** [ROTEIRO.md](../ROTEIRO.md), [SYSTEMCHECK.md](../SYSTEMCHECK.md).

## Onde está (2026-12-29)

Nada feito. No iOS, os serviços de localização estão desligados.

## Próximos passos

Descobrir onde está o GNSS deste SoC e como o fabricante fala com ele; ligar os serviços de localização. Localização por Wi-Fi pode vir antes do satélite.

## Atenção

Usa o branch do modem (criá-lo se ainda não existir); não rodar em paralelo com o modem. Não commitar coordenadas.

## Prompt para abrir a sessão

```text
Tópico: GPS e localização, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/gps.md e siga-os:
branch claude/troika-modem, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
