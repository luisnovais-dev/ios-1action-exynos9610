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
- **Causa, achada em 2026-12-29:** o PanVk mapeia o BO em IOKit (`hakios_drm_map`/`IOConnectMapMemory64`) e
  desmapeia por `os_munmap` → `hakios_native_munmap` → `munmap`. O IOKit devolve o mesmo mapeamento para o
  mesmo BO; dois caminhos o liberam e o segundo `munmap` encontra buraco: no log de diagnóstico,
  `unmap-ok 0x1007fc000-0x100800000` seguido de `guard ... gap 0x1007fc000`. **Ainda não corrigido.**
- **Kernel, visto no aparelho:** o patch `1527-vm-guard-stack-dump.patch` escreve `hakios-guard:` com intervalo,
  pid, gap, `pc`, `lr`, `sp`, `fp` e até 24 quadros com o trecho mapeado de cada um. Por exemplo:
  `pid 45 [mediaserverd] gap 0x1008f4000`, `lr` em `panvk_FreeMemory+0x64`, quadros de `libmetal2vulkan`
  (`coherence::free_memory` → `device::prime` → `Device::assemble` → `nmb_device_open`) e do plug-in
  `HakiosMetal`. Logs: [guard8](logs/2026-12-29-metal-guard-usb.log),
  [diagnóstico](logs/2026-12-29-metal-guard-diag-usb.log).

## Próximos passos

1. Corrigir o desmapeamento do PanVk/`hakios-drm`: parear o mapa de IOKit com `IOConnectUnmapMemory64`
   (`hakios_drm_unmap`) ou rastrear os mapeamentos com contagem no `hakios_native_munmap`; testar `metal=2` de
   novo.
2. Depois da queda corrigida, rodar as abas Metal, Pixels e Scene do System Check.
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
