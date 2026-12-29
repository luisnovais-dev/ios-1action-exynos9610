# Som (alto-falante e fone)

Regras comuns: [README.md](README.md).

**Branch:** `claude/wizardly-mendeleev-d4885b`, worktree `.claude/worktrees/wizardly-mendeleev-d4885b`.

**Ler antes:** [PERIFERICOS.md](../PERIFERICOS.md).

## Onde está (2026-12-29)

Drivers compilados. Em 2026-12-28 a `xnu-troika-perif-audio.img` (`troika_snd=2`) rodou pela RAM e **nenhum chip
respondeu**: CS35L41 leu `0xffffffff` e CS47L35 `0xffff` ([log](../logs/2026-12-28-perif-audio.log),
[PERIFERICOS.md](../PERIFERICOS.md#resultados)). O driver agora lê o LDO42 (0x63 do S2MPU09) e, com
`troika_snd=3 troika_pm_write=1`, o liga a 1,8 V se estiver desligado, antes de sondar; essa segunda imagem
(`perif-audio2`) ainda não foi iniciada.

## Próximos passos

Testar a imagem `perif-audio2` pela RAM (`troika_snd=3 troika_pm=2 troika_pm_write=1`), respeitando os limites de
segurança do PERIFERICOS.md; produzir som; expor o dispositivo ao iOS (`HakiosAudio.driver`).

## Atenção

Divide o branch com o microfone: não rodar em paralelo. Volume sempre baixo nos testes.
O passo 3 escreve no PMIC (LDO42); só roda com `troika_pm_write=1`.

## Prompt para abrir a sessão

```text
Tópico: Som (alto-falante e fone), no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/som.md e siga-os:
branch claude/wizardly-mendeleev-d4885b, commit e push conforme avança, logs anonimizados, documentação em dia.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
