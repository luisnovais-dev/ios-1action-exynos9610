# Fila antiga (`imagens/`), 2026-12-28, 00:34 a 06:42

Pela RAM, uma por boot.

| Imagem | Resultado | Log |
|---|---|---|
| 03-toque2 | 43 toques, um dedo por vez; x de 61 a 1079, y de 62 a 2519; leitura em 2,8 ms (antes 18); 569 de 6920 com checksum errado | [log](logs/2026-12-28-03-toque2-console.log) |
| 04-bateria1 | o medidor respondeu: 99,53 %, 4358 mV, -14 mA, sem carregar | [log](logs/2026-12-28-04-bateria-console.log) |
| 05-psci-sem-low | terminou; sem `psci_low` o segundo núcleo não entrou (`cpu 1 ... has not joined`) | [log](logs/2026-12-28-05-psci-sem-low-console.log) |
| 10-wifi1 | só leitura: WLBT sem energia | [log](logs/2026-12-28-10-wifi1-console.log) |
| 11-wifi2 | WLBT ligado, o mailbox respondeu | [log](logs/2026-12-28-11-wifi2-console.log) |
| 12-wifi3 | `not started`: `mx140.bin` lido, `scsc_ka.bin` ausente (o objetivo do teste) | [log](logs/2026-12-28-12-wifi3-console.log) |
| 14-brilho1 | sonda do flip passou (27 quadros em 500 ms); `gpm2`/`gpm3` CON = 1, **não 3**: não rodar `lcd_bl=2` sem rever | [log](logs/2026-12-28-14-brilho1-console.log) |

- Depois do 04 o Mac deixou de ver o aparelho pelo USB; ele estava no Android e o log foi recuperado.
- O valor do medidor de bateria não foi comparado com o Android no mesmo momento.
- Há dois pares de logs da **mesma execução** (os mesmos tempos e contadores), não de testes repetidos:
  `03-toque2` e [`toque-3`](logs/2026-12-28-toque-3-console.log); `05-psci-sem-low` e
  [`psci-sem-low`](logs/2026-12-28-psci-sem-low-console.log).

## Wi-Fi, quarto teste (`scsc=3` com o patch embutido), 06:53: **passou**
Kernel do commit 3f3d352; imagem não distribuível (traz código GPL da Samsung). [Log](logs/2026-12-28-wifi4-console.log).

- `CFG_REQ after 2 ms`; configurado, `CFG_ACK` dado.
- `MM_START_IND`: o firmware do chip roda. `SM_MSG_START_CFM`: o serviço WLAN iniciou. Registro de panic zerado até +8 s.
- Armazenamento só leitura. Ainda não testado: varrer redes, conectar, Bluetooth.
