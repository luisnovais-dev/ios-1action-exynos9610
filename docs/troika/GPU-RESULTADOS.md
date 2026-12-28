# GPU do troika: resultados no aparelho

O roteiro (`GPU.md`) está na branch `claude/friendly-nash-516397`.

## Teste 1, só leitura (`mali=1`), 2026-12-27 23:05: passou
Imagem `41aa58123e97a8e8fa72a6051123c59526d9978557dbf4ffa62a24c8b3599598` (2f7fb5e).
[Log](logs/2026-12-27-gpu-1-console.log).

- Domínio G3D **ligado** (configuração 0xf, status 0x3000f).
- PLL_G3D **enabled, stable, 260 MHz** (M 160, P 4, S 2); a G3D está na PLL.
- Os registradores da GPU não foram lidos. A tabela deste chip pede 581,25 mV em 260 MHz
  ([TABELA-DVFS.md](TABELA-DVFS.md)); a tensão deixada pelo bootloader ainda não foi medida (teste 2).
