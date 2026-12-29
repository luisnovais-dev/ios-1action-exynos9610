# Vibração e lanterna

Regras comuns: [README.md](README.md).

**Branch:** `claude/troika-vibracao`, worktree `.claude/worktrees/troika-vibracao`.

**Ler antes:** [PERIFERICOS.md](../PERIFERICOS.md), [SYSTEMCHECK.md](../SYSTEMCHECK.md),
[VIBRACAO-LANTERNA-TESTES.md](../VIBRACAO-LANTERNA-TESTES.md).

## Onde está (2026-12-29)

Branch e worktree criados a partir da `main` (`85851ca`). Nada testado no aparelho ainda: os drivers de vibração
(AW8695) e lanterna (S2MU106) estão na `main`, mas só compilados. As imagens `perif-vibra` e `perif-lanterna`
(hashes conferidos) nunca foram iniciadas; no iOS os haptics não vibram. A imagem de nível 3 para o iOS foi montada
(ver [VIBRACAO-LANTERNA-TESTES.md](../VIBRACAO-LANTERNA-TESTES.md)) e aguarda autorização para teste.

## Próximos passos

Seguir o roteiro de [VIBRACAO-LANTERNA-TESTES.md](../VIBRACAO-LANTERNA-TESTES.md), nesta ordem: vibração nível 2,
lanterna nível 2 e os dois juntos no iOS (nível 3). Depois: resultados, logs anonimizados e documentação em dia.

## Atenção

O código atual veio do branch `claude/wizardly-mendeleev-d4885b` e já está na `main`. Uma sessão por vez no aparelho:
conferir `fastboot devices` e que ninguém lê `/dev/cu.usbmodem*` antes de cada teste; nada de teste sem autorização.

## Prompt para abrir a sessão

```text
Tópico: Vibração e lanterna, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/vibracao.md e siga-os:
branch claude/troika-vibracao, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
