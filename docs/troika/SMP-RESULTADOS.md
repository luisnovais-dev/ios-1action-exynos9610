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
