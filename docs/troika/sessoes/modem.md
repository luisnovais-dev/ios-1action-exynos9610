# Modem (chamadas, SMS, dados)

Regras comuns: [README.md](README.md).

**Branch:** `claude/troika-modem` (**novo**: criar a partir da `main`, se ainda não existir).

**Ler antes:** [ROTEIRO.md](../ROTEIRO.md), [REFERENCIAS.md](../REFERENCIAS.md), [SYSTEMCHECK.md](../SYSTEMCHECK.md).

## Onde está (2026-12-29)

Nada feito. O mantenedor pôs o modem como etapa tardia.

## Próximos passos

Estudo primeiro: como o CP do Exynos 9610 é carregado e falado (o fabricante usa interface própria, não QMI), e o que o CommCenter espera. Depois rede, SMS, chamadas e dados.

## Atenção

Nunca gravar `efs`, `modem` nem partições de identidade ou calibração. Não registrar IMEI, ICCID ou número.

## Prompt para abrir a sessão

```text
Tópico: Modem (chamadas, SMS, dados), no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/modem.md e siga-os:
branch claude/troika-modem, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
