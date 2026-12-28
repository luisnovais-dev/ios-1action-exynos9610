# Velocidade de leitura do UFS (`system_b`), 2026-12-28, 00:17 a 00:36

Só leitura (`ufs_native_ro=1`), pela RAM. MB/s.

| Imagem | Configuração |
|---|---|
| bench1 | 1 núcleo, padrão |
| bench2 | 1 núcleo, `ufs_native_slots=4` |
| bench3 | idem, `ufs_native_buffer=131072` |
| bench4 | idem, `ufs_native_buffer=262144` |
| bench5 | **7 núcleos**, `ufs_native_slots=4` |

| bytes | em voo | bench1 | bench2 | bench3 | bench4 | bench5 |
|---|---|---|---|---|---|---|
| 4096 | 1 | 14 | 15 | 15 | 17 | 24 |
| 4096 | 2 | 22 | 23 | 23 | 21 | 48 |
| 4096 | 4 | 23 | 23 | 23 | 23 | 73 |
| 4096 | 8 | 22 | 23 | 23 | 23 | 72 |
| 4096 | 16 | 22 | 23 | 23 | 23 | 71 |
| 4096 | 31 | 22 | 23 | 23 | 23 | 72 |
| 32768 | 1 | 47 | 48 | 48 | 48 | 70 |
| 32768 | 2 | 47 | 48 | 48 | 48 | 100 |
| 32768 | 4 | 47 | 48 | 48 | 48 | 126 |
| 32768 | 8 | 47 | 48 | 48 | 48 | 120 |
| 32768 | 16 | 47 | 48 | 48 | 48 | 127 |
| 32768 | 31 | 46 | 47 | 48 | 47 | 123 |
| 131072 | 1 | 59 | 63 | 59 | 60 | 103 |
| 131072 | 2 | 58 | 66 | 63 | 63 | 146 |
| 131072 | 4 | 58 | 61 | 65 | 65 | 162 |
| 131072 | 8 | 58 | 62 | 65 | 65 | 159 |
| 131072 | 16 | 58 | 61 | 64 | 64 | 154 |
| 131072 | 31 | 58 | 61 | 64 | 64 | 148 |
| 524288 | 1 | 69 | 94 | 88 | 79 | 150 |
| 524288 | 2 | 68 | 84 | 84 | 95 | 171 |
| 524288 | 4 | 69 | 68 | 72 | 92 | 167 |
| 524288 | 8 | 68 | 71 | 72 | 86 | 163 |
| 524288 | 16 | 63 | 70 | 72 | 84 | 153 |
| 524288 | 31 | 68 | 73 | 72 | 83 | 151 |

- 24 medidas em cada, 0 `ERRORS`, 0 gravações. Máx. 49 °C (bench5).
- Com 7 núcleos o pico foi 171 MB/s, contra 95 MB/s com 1.
- Com 1 núcleo, slots e buffer mudaram pouco. Uma execução de cada; não é uma média.
- A linha `pid 1 exited` não aparece: o log termina logo depois da medição, com o retorno ao loader.
- Logs: [1](logs/2026-12-28-bench1-console.log), [2](logs/2026-12-28-bench2-console.log), [3](logs/2026-12-28-bench3-console.log), [4](logs/2026-12-28-bench4-console.log), [5](logs/2026-12-28-bench5-7nucleos-console.log)
