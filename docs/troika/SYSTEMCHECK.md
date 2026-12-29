# System Check no aparelho (2026-12-28; GPU renovado em 2026-12-29)

[ios-system-check](https://github.com/xiongnemo/ios-system-check) 1.11, escrito para o port do Redmi K40, rodado no
troika com a imagem do `boot_b` (iOS 16.5, `SystemCheck.app` em `/Applications`). Os testes foram acionados pela USB; o
Metal e o vídeo também pelo mantenedor. Linhas do console: [log de 2026-12-28](logs/2026-12-28-systemcheck-usb.log) e
[log de 2026-12-29](logs/2026-12-29-systemcheck-gpu-usb.log). Os sensores só aparecem na tela do app e foram lidos por
captura, sem log.

## GPU e Metal

### 2026-12-29: OpenGL ES nos aplicativos

Com `libhakios.gl.dylib` e `libhakios.glapp.dylib` injetadas nos apps (ver
[GPU.md](GPU.md#nos-aplicativos-open-gl-es-2026-12-29)) e `/var` limpo numa imagem local de teste (ramdisk construído
a partir do `root-gl-ipa.apfs` com as bibliotecas novas):

- **60 passaram, 8 falharam, 11 foram pulados e 1 travou** em 80 linhas `gpucheck` no console; o app caiu em
  `scenekit.gles2` (SIGSEGV dentro do SceneKit) e os testes seguintes não rodaram.
- Passaram os contextos ES1/ES2/ES3, `ctx.bundle`, FBOs ES2/ES3, texturas (inclusive ETC1/ETC2/ASTC, NPOT e mipmap),
  RTT, VAO, mapbuffer, instancing, MRT, occlusion, fence, finish, `depth_texture`, `framebuffer_fetch`, derivatives,
  discard/invalidate, `es1.screen`, `es2.screen`, `es3.screen`, `es3.screen.msaa`, `es2.screen.discard`,
  `es3.screen.invalidate`, `displaylink.*`, `coreimage.eagl`, `coreimage.software` e `coreimage.default`.
  Os `es*.screen` passam pela leitura do renderbuffer: nessa imagem **nada chegava à tela** (corrigido depois,
  ver [GPU-RESULTADOS.md](GPU-RESULTADOS.md)). São 84 testes registrados,
  80 rodados, e o log é da imagem 13.
- Falharam: `ctx.sharegroup` (o segundo contexto não compartilha textura), `es1.fbo.d24s8` (`GL_INVALID_OPERATION`),
  `glkit.view` (drawable 0x0), `glkit.snapshot` (nil), `glkit.base_effect`, `glkit.texture_loader`,
  `glkit.texture_loader.async` e `metal.device` (sem dispositivo Metal).
- Foram pulados e falharam na tentativa: `es1.fbo.d16`, `es1.depth`, `es1.blend`, `es2.screen.msaa`, PVRTC (4) e DXT (2).

O resultado de 2026-12-28 (aba GPU: 4 passaram, 74 falharam, 5 travaram; aba Metal: 3 passaram, 2 falharam, 132
pulados, sem dispositivo Metal) ficou para trás: o app já cria contexto GL e a maior parte da aba GPU passa. O crash do
`scenekit.gles2`, o Metal, SceneKit/SpriteKit e o restante não-GL seguem no trabalho de Metal ([METAL.md](METAL.md));
GLKit, sharegroup, FBO de ES1, MSAA de ES2 e PVRTC/DXT são o que resta de GL.

## Vídeo

`AVPlayer` tocou o vídeo de teste de 640×360 em repetição, com o tempo avançando e `readyForDisplay 1`. **Passou.**

## Sensores e entradas

| Item | O que o app mostrou |
|---|---|
| Tela | 1125×2436 (perfil do iPhone X), máximo e medido 55 quadros/s |
| Toque | disponível, até 5 dedos |
| Bateria | nível e "charging"; estado térmico `nominal`; modo de pouca energia desligado |
| Proximidade | diz "available", mas não há driver ligado: 0 mudanças |
| Brilho da tela | 100 % |
| Luz ambiente | indisponível |
| Acelerômetro, giroscópio, magnetômetro, barômetro, pedômetro | esperando dados; nenhum valor |
| Localização | serviços desligados, permissão negada |
| Microfone | aparece como disponível, mas lê −120 dBFS (silêncio digital) |
| Câmeras | nenhuma encontrada |
| Bluetooth | não suportado |
| Botões de volume | 0 mudanças; nenhum botão foi apertado durante o teste |
| Orientação | retrato, 0 mudanças |
| Vibração (haptics) | **não vibra** (testado pelo mantenedor) |

## O que não foi rodado

GPS, Motion, Effects, Pixels, Scene, Flutter e IR. Pixels, Scene e Effects dependem de Metal.

## Próximos passos sugeridos

1. GLKit (`renderbufferStorage:fromDrawable:`/`presentRenderbuffer:`), sharegroup, FBO de ES1 e MSAA de ES2.
2. Metal, SceneKit/SpriteKit e o crash do `scenekit.gles2` ([METAL.md](METAL.md)).
3. Sensores, áudio e vibração: imagens prontas ainda não testadas ([ROTEIRO.md](ROTEIRO.md)).
