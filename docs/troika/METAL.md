# Metal no troika: estado (2026-12-28)

**Nada de Metal rodou no troika.** O que está aqui só compila. Falta o driver Vulkan da Mali (abaixo).

## O caminho

Aplicativo → Metal (plug-in `HakiosMetal.bundle`) → `libmetal2vulkan.dylib` ([metal2vulkan](https://github.com/steelbrain/metal2vulkan)
em `720ef1ce`) → Vulkan **PanVk** (Mesa) → Mali-G72. O `core/` já tem esse caminho para outro aparelho (`METAL=vk`,
[metal-plan.md](../../core/docs/metal-plan.md)); [`metal-wip/`](../../metal-wip/README.md) é a versão mais nova, testada
no Galaxy S9+ pelo autor dela.

## O que falta: o PanVk

O `libhakios.vk.dylib` para a Mali **não está neste repositório**. O `metal-wip/native-vulkan/` traz só as peças de
apoio (memória, sincronização, IOSurface) e os testes; as mudanças no Mesa e a configuração do build ficaram fora da
publicação. O `core/tools/mk-mesa.sh` compila só o OpenGL ES (Panfrost), e o PanVk do Mesa fixado é Vulkan 1.0 na
Mali-G72 ([metal-plan.md](../../core/docs/metal-plan.md)), abaixo do 1.2 que o runtime pede. Sem isso, não há teste
no aparelho: é a próxima tarefa, e é grande.

Outro ponto a resolver depois: o `userland/build.sh` diz que `METAL=vk` e `GL=1` não cabem juntos nos
64 MB que o loader leva, e a tela do troika usa o `GL=1`.

## Compilar (macOS)

Biblioteca com o patch do `metal-wip` (ele substitui os patches do AdrenoMetal e os de `core/tools/metal/m2v/`),
com o `rustup` da máquina e um toolchain que tenha o alvo `aarch64-apple-ios`:

    cd core
    M2V_WIP=1 HAKIOS_RUST=system RUST_VERSION=1.98.0 tools/metal/mk-metal2vulkan.sh ios

Sem o componente Metal Toolchain do Xcode a biblioteca compila, mas sem os shaders do autoteste e sem o
`m2v_test.metallib`.

| Peça | Resultado |
|---|---|
| `metal2vulkan-wip.patch` sobre `720ef1ce` | aplica limpo nos três crates (os dois arquivos de `docs/` ficam fora do checkout) |
| `metal-wip/frontend/*.mm` | compila (SDK do Xcode, avisos de API obsoleta); usa só funções `nmb_*` que a ponte de `core/` tem |
| Manutenção de cache em bloco no kernel (seletor `0x7b`) | compila no kernel do `troika_defconfig`; nada no userland chama ainda |

A manutenção de cache serve para o PanVk importar um IOSurface com cache: uma chamada limpa o intervalo inteiro, em
vez de uma por linha (163 ms para 12 MiB na medida do autor do `metal-wip`). O rascunho não compilava porque usava um
membro `fTask` que o cliente não tinha.

## Patches de tradução vindos do trabalho com Adreno

Testados com `git apply --check` sobre o `metal2vulkan` já com o patch do `metal-wip`. Vieram do UniXNU (série
`patches/metal2vulkan`, sobre outra revisão do `metal2vulkan`, `555b13d5`) e do OneiOS. **Nenhum foi incluído nem
compilado.**

| Patch | Aplica? | Depende da GPU? |
|---|---|---|
| `0040-rate-map-buffer-reflection` | sim | não (reflexão do AIR) |
| `0041-opaque-indirect-pointer-reflection` | sim | não (reflexão) |
| `0042-identity-texture-swizzle` | sim | não (formatos) |
| `90102-blob-constant-gep-pointers` (OneiOS) | sim | não na regra; foi feito para um defeito visto na Adreno |
| `0023-dont-care-store-switch` | sim | chave de diagnóstico, escrita para o Turnip |
| `0015-unattached-color-reads` | não (conflita) | não; portar se um shader pedir |
| `m2v-compile-deadline` | não | não; é pequeno de refazer |
| `0012`, `0013`, `0019`, `0020`, `0027` a `0031`, `0033`, `0038`, `m2v-idle-memory`, `m2v-spare-command-pools` | não | memória e desempenho; não dependem da GPU em princípio (não conferido um a um) |
| `0011`, `0017`, `0021`, `0024`, `0036`, `0037`, `90101`, `90110` | não | ajustados ao Turnip/Adreno |
