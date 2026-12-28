# Leitura de energia no aparelho (`troika_pm`), 2026-12-27, 23:37 a 23:48

Imagens de `claude/optimistic-haibt-f89b9c` (não publicar: têm o plugin da Samsung). Pela RAM, uma por boot.

| `troika_pm=` | Imagem (SHA-256) | Resultado | Log |
|---|---|---|---|
| 1 | `c281f0d611b80a3e…` | tabelas lidas, `done` | [pm1](logs/2026-12-27-pm1-console.log) |
| 2 | `d65e78edfa20dac0…` | PMIC: BUCK3 762500, BUCK2 781250, BUCK5 581250 uV, dentro das tabelas | [pm2](logs/2026-12-27-pm2-console.log) |
| 4 | `0a55796aba0e3b39…` | `fvp` anexado (`attached 1`); `GET` segue em **0 kHz** | [pm4](logs/2026-12-27-pm4-console.log) |
| 3 (8 núcleos) | `9014ef16e149eba2…` | A53 **1053 MHz**, A73 **1456 MHz**, lidos da PLL | [pm3](logs/2026-12-27-pm3-console.log) |

- 1053 MHz / 762,5 mV (A53) e 1456 MHz / 781,25 mV (A73) coincidem com os níveis da [tabela](TABELA-DVFS.md).
- Máx. 42 °C. Nenhuma frequência ou tensão alterada.
- A hipótese de que o plugin só devolve o que alguém já pediu **não foi testada**.
