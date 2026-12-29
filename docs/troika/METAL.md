# Metal no troika: estado (2026-12-29)

**Estado em 2026-12-29:** com `metal=1`, o `m2v_test` passa na Mali-G72 e a API Metal cria o dispositivo; com
`metal=2`, o SpringBoard e o `mediaserverd` entram em ciclo com `OS_REASON_GUARD` (causa achada, ainda não
corrigida; ver "Pilha pelo kernel" abaixo).

## O caminho

Aplicativo → Metal (plug-in `HakiosMetal.bundle`) → `libmetal2vulkan.dylib` ([metal2vulkan](https://github.com/steelbrain/metal2vulkan)
em `720ef1ce`) → Vulkan **PanVk** (Mesa) → Mali-G72. O `core/` já tem esse caminho para outro aparelho (`METAL=vk`,
[metal-plan.md](../../core/docs/metal-plan.md)); [`metal-wip/`](../../metal-wip/README.md) é a versão mais nova, testada
no Galaxy S9+ pelo autor dela.

## O driver Vulkan (PanVk)

`core/tools/mk-panvk.sh` compila o `libhakios.vk.dylib` para iOS: o PanVk do Mesa 25.0.7 (o mesmo que o
`mk-mesa.sh` fixa) sobre o libdrm do HakiosMali (`core/tools/mesa/hakios-drm`), com o nó de render virtual e os
sync objects do [`metal-wip`](../../metal-wip/README.md), que entram só nesta build (`HAKIOS_NATIVE_SYNC`). As
mudanças no Mesa estão em `core/tools/mesa/panvk/`. **O driver acha a GPU; o `m2v_test` passou no aparelho**
(rodadas de 2026-12-29 abaixo).

Duas coisas que o driver faz aqui e o Mesa não faz:

- não pede `PAN_I_WANT_A_BROKEN_VULKAN_DRIVER` na Mali v6 (o Mesa não considera o PanVk testado nela);
- anuncia Vulkan 1.2, porque o `metal2vulkan` recusa menos que isso. **Não é conforme** (o Mesa diz 1.0 na v6): o
  que o runtime usar do 1.2 e o PanVk não tiver vai aparecer como falha no aparelho.

Os pontos de entrada que o PanVk não implementa ficam indefinidos (no Mach-O, `-undefined dynamic_lookup`); o script
confere que nada além deles ficou.

## Teste no aparelho

**Primeira rodada** (2026-12-28, `fastboot boot`, imagem `1a03b7e9…`): o kernel subiu a Mali (9 de 9 passos), o
iOS carregou o plug-in no `metal_test` e o `m2v_test` rodou, mas os dois terminaram em `NoDevice`: o PanVk não
entregou dispositivo, e sem dizer nada. Nada de Vulkan nem de Metal desenhou ou calculou.

Causa: sem `HAVE_LIBDRM`, o `vk_instance.c` do Mesa usa o `util/libdrm.h`, cujo `drmGetDevices2` não acha
nada. Corrigido em `panvk-darwin.patch`, que também faz o driver escrever no log os erros do Vulkan e o que achou
(`hakios-vk:`). **A correção só compila; não foi vista no aparelho.**

**Segunda rodada** (2026-12-29, `fastboot boot`, imagem `0dc70a4b…`, kernel e GL da `main` `ced8330`):

- **Visto no aparelho:** o `NoDevice` sumiu. O PanVk achou a GPU (`1 render device(s)`, `physical device 0:
  VkResult 0`). O System Check vê o plug-in (`metal.services PASS`); `metal.device` falha no app, como esperado
  com `metal=1`.
- **Sem resultado:** o `m2v_test` não escreveu nenhuma linha, nem a do autoteste, em vários minutos, e o
  `metal_test`, que vem depois dele, não apareceu.
- **Inferência, não confirmada:** o `m2v_test` travou depois de achar o dispositivo e antes do fim do autoteste
  (a saída dele é linha a linha). Falta saber em que chamada.

Log: [2026-12-29-metal-teste2-usb.log](logs/2026-12-29-metal-teste2-usb.log).

**Terceira rodada** (`fastboot boot`, imagem `8ae91332…`, `m2v_test` imprimindo a pilha):

- **Visto no aparelho:** o `m2v_test` ainda rodava depois de 40 s, dentro do autoteste, em `vkQueueSubmit` →
  `panvk_queue_submit` → `hakios_native_close` → `hakios_native_sync_close_fd`
  ([log](logs/2026-12-29-metal-teste3-usb.log)).
- **Causa, lida no código:** autotravamento em `hakios-native-sync.c`. O `close` do arquivo é trocado por
  `hakios_native_close`, que pede o cadeado que a função já tem.
- **Correção** (`#undef close` nesse arquivo): **só compila**; imagem de teste `metal-teste4`.

**Quarta rodada** (`fastboot boot`, imagem `metal-teste4`, `7e941afd…`), tudo visto no aparelho
([log](logs/2026-12-29-metal-teste4-usb.log)):

- A correção do autotravamento funcionou.
- **`m2v_test` passou inteiro:** autoteste (cálculo, desenho e importação, 0 erros), três kernels com 0 erros e um
  triângulo com 0 pixels errados, na Mali-G72.
- **API Metal (`metal_test`):** `MTLCreateSystemDefaultDevice()` devolve `"Mali-G72"`; buffers, a biblioteca de
  shaders do sistema (274 funções) e cópias/preenchimento pela GPU funcionam.
- **Não funciona:** CoreImage sobre Metal desenha **preto** (0 0 0, o esperado era 0 128 255).
- **Também visto:** CoreImage sobre OpenGL ES na GPU caiu (`signal 11`), e no Mesa por software desenhou 0 229 255
  em vez de 0 128 255. O teste parou de escrever no `CIContext` por software.
- **Não testado:** Metal desenhando na tela e nos aplicativos (`metal=2` e `3`).

**Metal nos aplicativos** (`metal=2`, imagem `metal-apps1`, `6794e15f…`): **não funciona**.

- **Visto no aparelho:** a tela fica toda preta. O SpringBoard registra o `HakiosMetalDevice` e morre em ciclo, a cada
  7 s, com `OS_REASON_GUARD`, namespace 23, código `0xa000000100000000`
  ([log](logs/2026-12-29-metal-apps1-usb.log)).
- **Causa:** confirmada pela pilha do kernel em 2026-12-29; ver "Pilha pelo kernel" abaixo. A imagem gravada
  (`metal` desligado) não é afetada.
- **Imagem `metal-apps2`** (imprime o relatório de queda): o iOS não grava nenhum relatório do SpringBoard neste
  port. O `mediaserverd` cai do mesmo jeito. Para ter a pilha, o caminho é o kernel escrevê-la em
  `vm_map_guard_exception` (endereço liberado, `pc`, `lr` e a cadeia de quadros).
- Log: [2026-12-29-metal-apps2-usb.log](logs/2026-12-29-metal-apps2-usb.log).

**Pilha pelo kernel (2026-12-29, noite).** O patch `core/xnu/patches/1527-vm-guard-stack-dump.patch` faz
`vm_map_delete`/`vm_map_guard_exception` escreverem no log, com o prefixo `hakios-guard:`, o intervalo pedido,
o pid e o nome do processo, o `gap_start`, o motivo, `pc`, `lr`, `sp`, `fp` e até 24 quadros do usuário
(`backtrace_user`), com o intervalo mapeado `[vme_start, vme_end)` e a proteção de cada endereço. A leitura da
pilha usa `pmap_find_phys_nofault`/`phystokv` em vez de `copyin` (o lock do mapa está em mãos). A escrita usa
`loader_log_line`: `printf` do kernel não chega à serial. O patch é aplicado por `xnu/apply.sh`; o kernel e a
imagem `xnu-troika-metal-guard8.img` (SHA-256 `67223b94…`), montada sobre a `metal-apps2` com o mesmo ramdisk e
`metal=2`, foram testados no aparelho.

- **Visto no aparelho** ([log, trecho filtrado](logs/2026-12-29-metal-guard-usb.log)): o `hakios-guard:` sai para
  `mediaserverd` e `SpringBoard`; por exemplo `pid 45 [mediaserverd] gap 0x1008f4000 reason 1`, `pc` em
  `libsystem_kernel` (`_munmap`), `lr` em `libhakios.vk` (`panvk_FreeMemory+0x64`) e a cadeia em
  `libmetal2vulkan` (`coherence::free_memory` → `release::object<DeviceMemory>` → `device::prime` →
  `Device::assemble` → `device::create::device_of` → `Device::system_default_with` → `nmb_device_open`),
  depois no plug-in `HakiosMetal`, em `Metal.framework`/`libdispatch` e em
  `libhakios.media`/`libhakios.sb` (callback de `dyld`).
- **Causa, lida no código e confirmada com um kernel de diagnóstico**
  ([log](logs/2026-12-29-metal-guard-diag-usb.log)): o PanVk mapeia BOs com `pan_kmod_bo_mmap` →
  `hakios_drm_map` (`IOConnectMapMemory64`, IOKit), mas desmapeia com `os_munmap` →
  `hakios_native_munmap` → `munmap` do sistema. O mesmo BO pode ser mapeado por mais de um caminho
  (`panvk_BindBufferMemory2`, buffer de índice em Mali v6, e `vkMapMemory`), e o IOKit devolve o mesmo
  mapeamento compatível para o mesmo BO: no log de diagnóstico `0x1007fc000` é mapeado duas vezes; o primeiro
  `unmap` (`unmap-ok 0x1007fc000-0x100800000`) remove o mapeamento e o segundo, no mesmo intervalo, cai em
  `gap 0x1007fc000`. O `munmap` também não avisa o IOKit; o par correto seria `IOConnectUnmapMemory64`
  (`hakios_drm_unmap`) ou um rastreamento com contagem no `hakios_native_munmap`.
- **Não testado / falta:** a correção do desmapeamento no PanVk/`hakios-drm` e novas rodadas com `metal=2`; o
  CoreImage preto e as abas Metal, Pixels e Scene do System Check continuam pendentes.

**Como montar as imagens de teste** (parte local, fora do git): `tools/mk-panvk.sh`; `tools/metal/test-ramdisk.sh`
sobre o ramdisk da imagem em uso; e a troca do ramdisk e da linha de comando (`metal=N`,
`loader_return_after=1800`) numa imagem completa já compilada. Para `metal=2`, restaurar o `etc/rc.jobs` original.

`core/tools/metal/test-ramdisk.sh` parte de um ramdisk já pronto do port (`root-boot-gl.apfs`) e:

- acrescenta o driver, a biblioteca e o `m2v_test`;
- troca o executável do `HakiosMetal.bundle` pelo plug-in de Metal sobre Vulkan (`metal-wip/frontend/`). O volume de
  sistema **não muda**: ele já aponta `/System/Library/Extensions/HakiosMetal.bundle` para o ramdisk (conferido no
  `system.apfs`);
- troca o `rc.jobs` por `m2v_test` (ponte: autoteste, três kernels e um triângulo, contra a CPU) e, depois, `metal_test`
  (o que a API Metal da Apple faz com o plug-in).

Iniciar com `metal=1`, que mostra o dispositivo só ao `metal_test`: o servidor de janelas não o usa e a tela segue no
OpenGL ES. Metal nos aplicativos (`metal=2` e `metal=3`) só depois desse teste passar.

A imagem comprimida com o `GL=1` e tudo isso deu 51 MB e o `mkimage.sh` aceitou: o limite de 64 MB, que o
`userland/build.sh` cita contra juntar `METAL=vk` e `GL=1`, não impediu este caso.

## Compilar (macOS)

Biblioteca com o patch do `metal-wip` (ele substitui os patches do AdrenoMetal e os de `core/tools/metal/m2v/`),
com o `rustup` da máquina e um toolchain que tenha o alvo `aarch64-apple-ios`:

    cd core
    M2V_WIP=1 HAKIOS_RUST=system RUST_VERSION=1.98.0 tools/metal/mk-metal2vulkan.sh ios

Sem o componente Metal Toolchain do Xcode (`xcodebuild -downloadComponent MetalToolchain`, 840 MB) a biblioteca
compila, mas sem os shaders do autoteste e sem o `m2v_test.metallib`. O driver:

    tools/mk-panvk.sh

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
