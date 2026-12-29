# Metal

Regras comuns: [README.md](README.md).

**Branch:** `claude/metal`, worktree `.claude/worktrees/metal`.

**Ler antes:** [METAL.md](../METAL.md), [SYSTEMCHECK.md](../SYSTEMCHECK.md), [../../metal-wip/README.md](../../../metal-wip/README.md).

## Onde está (2026-12-29, fim do dia de trabalho)

Tudo no branch `claude/metal`, **fora da `main`**; o `METAL.md` e os logs atuais estão lá
(`git show origin/claude/metal:docs/troika/METAL.md`).

- **Funciona, visto no aparelho** (`metal=1`): o `m2v_test` passa inteiro na Mali-G72 (autoteste, três kernels, um
  triângulo); a API Metal cria o dispositivo `"Mali-G72"`, buffers, a biblioteca de shaders do sistema e cópias
  pela GPU. Dois defeitos foram corrigidos para isso: o PanVk não enumerava a GPU e travava sozinho ao fechar uma
  cerca (`hakios-native-sync.c`).
- **Não funciona:** com `metal=2` o SpringBoard e o `mediaserverd` morrem em ciclo com `OS_REASON_GUARD`
  (`0xa000000100000000`), e a tela fica preta. CoreImage sobre Metal desenha preto.
- **Não se sabe:** a chamada que causa a violação de guarda. O iOS não grava relatório de queda neste port.
- **Em andamento, só compila:** o patch `1527-vm-guard-stack-dump.patch` faz o kernel escrever a pilha em
  `vm_map_guard_exception` (prefixo `hakios-guard:`); a imagem `xnu-troika-metal-guard1.img` (`e2f4d628…`,
  sobre a `metal-apps2`, com `metal=2`) está pronta, mas **não foi testada no aparelho** (sem aparelho no
  `fastboot` nem porta USB na última tentativa).

## Próximos passos

1. Testar a imagem `metal-guard1` (`metal=2`, pela RAM) e ler a pilha `hakios-guard:` para achar a biblioteca que
   chama a liberação com buraco.
2. Corrigir a queda; depois rodar as abas Metal, Pixels e Scene do System Check.
3. CoreImage preto.
4. Juntar na `main` só quando o mantenedor pedir.

## Prompt para abrir a sessão

```text
Tópico: Metal, no fork github.com/luisnovais-dev/ios-a50-exynos9610 (iOS 16.5 no Motorola One Action).
Atualize a main, leia docs/troika/sessoes/README.md e docs/troika/sessoes/metal.md e siga-os:
branch claude/metal, commit e push conforme avança, logs anonimizados, documentação em dia.
O estado atual está no branch claude/metal: faça git fetch, entre na worktree, traga a origin/main e leia o METAL.md de lá.
Aparelho: teste só pela RAM; não grave partição sem eu pedir; confira que nenhuma outra sessão usa o celular.
Antes de mexer, diga-me em poucas frases onde o tópico parou e qual o primeiro passo.
```
