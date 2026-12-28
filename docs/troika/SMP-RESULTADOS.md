# Carga e travamento com 7 núcleos (2026-12-27, 23:26 a 23:33)

Roteiro: `SMP.md` e código no commit b14aa0f (`claude/distracted-feistel-cc21a7`). Imagens pela RAM, `cpus=7
bootcpu=4 psci_low=0xDA400000 tmu9610=3`.

| Teste | Imagem (SHA-256) | Resultado | Máx. | Log |
|---|---|---|---|---|
| `hello_burn=1` | `5eaccbbdcdce7014…` | 7 processadores, `pid 1 exited` aos 96 s | 44 °C | [burn1](logs/2026-12-27-burn1-console.log) |
| `hello_burn=7` | `fe9c0e7cd15f8c82…` | idem | 56 °C | [burn7](logs/2026-12-27-burn7-console.log) |
| `hang_after=45` | `502060b4dc06fd4d…` | `THE KERNEL HUNG on core 100`, log e reinício sozinho | 44 °C | [hang](logs/2026-12-27-hang-console.log) |

- Carga de cerca de 90 s; não prova estabilidade em uso longo. A parada a 95 °C não foi alcançada.
- O vigia do loader funciona no aparelho.

## UFS com 7 núcleos (23:50), só leitura: passou
Imagem `a0689c17ca472249…`. [Log](logs/2026-12-27-ufs7-console.log). Mesmo FNV da referência, GPT certa, 42 partições,
`userdata` igual; `0 writes`, 0 erros; `pid 1 exited`; máx. 42,7 °C. Escrita com vários núcleos não testada.

## `small_cores_after=0` (23:52): passou
Imagem `7a1d6cdc010544cc…`. [Log](logs/2026-12-27-sca0-console.log). `7 of 7 processors are running` aos 6,0 s (antes,
4 de 7 até os 33 s); `pid 1 exited` aos 96 s. Uma execução só.

Kernel da pasta `integracao` (fc1600e). O padrão (`cpus=1`) não foi alterado.
