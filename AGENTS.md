# Para quem chega agora (IA ou pessoa)

Este fork porta o iOS 16.5 (XNU) para o **Motorola One Action** (`troika`, Exynos 9610): aparelho **sem Qualcomm e sem
UEFI**. Deriva do port do Galaxy A50 e do HakiOS (créditos no [README](README.md)).

*English: this fork ports to a non-Qualcomm, non-UEFI phone. XNU has run on the device with our own `hello` program as PID 1 (not Apple's
`launchd`); iOS 16.5 has booted to the home screen on it (seven cores, GPU through
Mesa, touch works, `/var` in RAM; status: `docs/troika/ESTADO.md`). Docs under `docs/troika/` are in Portuguese.*

## Leia nesta ordem

1. [docs/troika/PORTAR.md](docs/troika/PORTAR.md): o que está provado (com logs) e o passo a passo para portar.
2. [docs/troika/DECISOES.md](docs/troika/DECISOES.md): por que cada escolha e o que já falhou.
3. [docs/troika/BOOT.md](docs/troika/BOOT.md) para rodar; [docs/troika/CONTINUAR.md](docs/troika/CONTINUAR.md) para
   retomar o troika.

## Regras

- Peça autorização antes de gravar, apagar, desbloquear ou bloquear qualquer coisa no aparelho.
- Teste com `fastboot boot` (RAM). Um teste por vez; registre hash da imagem e log.
- Toda imagem de teste leva `restart_to=fastboot`. Sem ele, o reinício (inclusive após um panic esperado) tenta o slot
  `b`, que não inicia o Android: o aparelho entra em bootloop e troca para o slot `a` (`fastboot set_active b` resolve).
- Nunca escrever em partições de identidade, calibração ou boot: a lista completa (com os sufixos `_a`/`_b`) é
  `ufs_never_written` em [hakios.ufs_guard.h](core/xnu/files/bsd/sys/hakios.ufs_guard.h).
- Diga separado o que foi visto no aparelho, o que só compila e o que não se sabe.
- O repositório é público: sem IMEI, serial, MAC, `ufs_native_ref_fnv`, nomes, e-mails, caminhos da máquina ou
  endereços de rede; nada da Apple, do fabricante ou da pasta local `troika/`.
- Os `INSTALL.md`, `TESTING.md` e `installer/update-binary` da raiz são do Galaxy S9+: não usar em outro aparelho.
- Antes de commitar: `python3 core/tools/docs-check.py`.
