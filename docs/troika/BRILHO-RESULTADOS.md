# Brilho no aparelho (`lcd_bl`), 2026-12-28, 06:44 a 06:52

Kernel do commit 6669e66, pela RAM.

| Teste | Resultado | Log |
|---|---|---|
| `lcd_bl=2` | pinos `gpm2`/`gpm3` de 1 para 3; registradores lidos: `10=0f`, `1f=00`, `19=cc` | [log](logs/2026-12-28-14-brilho-lcd_bl2-console.log) |
| `lcd_bl=3`, nível 60 | `set`; a tela escureceu (observado) | [log](logs/2026-12-28-brilho-lcd_bl3-60-console.log) |
| `lcd_bl=3`, nível 255 | `set`; a tela clareou (observado) | [log](logs/2026-12-28-brilho-lcd_bl3-255-console.log) |

Código do bootloader 1638 de 2047; teto do driver 1228 (60 %). O chip é tratado como LM36923: o Android usa o driver
`lm36923` ([BRILHO-CHIP.md](BRILHO-CHIP.md)), os registradores são coerentes e a escrita mudou o brilho.
