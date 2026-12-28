# Brilho no aparelho (`lcd_bl`), 2026-12-28, 06:44 a 06:52

Kernel do commit 6669e66, pela RAM.

| Teste | Resultado | Log |
|---|---|---|
| `lcd_bl=2` | pinos `gpm2`/`gpm3` de 1 para 3; registradores lidos: `10=0f`, `1f=00`, `19=cc` | [log](logs/2026-12-28-14-brilho-lcd_bl2-console.log) |
| `lcd_bl=3`, nível 60 | `set`; a tela escureceu (observado) | [log](logs/2026-12-28-brilho-lcd_bl3-60-console.log) |
| `lcd_bl=3`, nível 255 | `set`; a tela clareou (observado) | [log](logs/2026-12-28-brilho-lcd_bl3-255-console.log) |

Código do bootloader 1638 de 2047; teto do driver 1228 (60 %). O chip é tratado como LM36923: o Android usa o driver
`lm36923` ([BRILHO-CHIP.md](BRILHO-CHIP.md)), os registradores são coerentes e a escrita mudou o brilho.

## No iOS (controle deslizante): funciona, visto no aparelho em 2026-12-28

O caminho não precisou de código novo. O `libhakios.dylib` dos ramdisks atuais já leva a ponte
(`userland/src/brightness_bridge.inc`): no `backboardd`, o `DisplayBrightness` vira a propriedade `brightness` (2 a 255)
do serviço de tela `disp0`; o `MiniIOMobileFramebuffer` a entrega a `hakios_panel_brightness()`, onde o `lm36923` se
registra com `lcd_bl=3`. Faltavam o kernel com o conserto dos pinos (commit `6669e66`) e o argumento. **Não** passar
`brightness_bridge=` (troca para a ponte do `SpringBoard`, que escreve num `sysctl` que este aparelho não tem).

Imagem de 2026-12-28, gerada no Mac a partir das partes da `xnu-troika-ios3-7n-toque.img` ([IMAGENS.md](IMAGENS.md)),
com o kernel novo e `lcd_bl=3`: `xnu-troika-ios3-7n-toque-brilho.img` (33 124 352 bytes), SHA-256
`ef088ead6f73029b23ef710cce219b0a154e3ed70490d26846af5ac28286ed03`.

Iniciada por `fastboot boot`, slot `b` ([trecho do log](logs/2026-12-28-ios-brilho-slider.log)): o chip registrou
(teto 1228 de 2047), a ponte pegou o `DisplayBrightness` e o valor inicial (0,5, 128 de 255) chegou ao painel sem erro.
O usuário mexeu no controle e **a tela escureceu e clareou** (observado).

Não verificado: brilho automático (sem sensor de luz), tela apagada e reacesa, e a imagem com GPU (`ios3-7n-gl`).
O log do kernel mostra o controle indo de 2 a 255 (ele registra só as primeiras 64 escritas no serviço de tela).
