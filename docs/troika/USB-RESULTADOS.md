# Log por USB no aparelho, 2026-12-28, 00:06 a 00:16

Imagens `imagens2/usb*.img`, pela RAM, `cpus=1`. Cabo no Mac o tempo todo.

| `usb_gadget=` | Terminou e voltou | Resultado | Log |
|---|---|---|---|
| 1 | sim | `GSNPSID 5533310a`; PHY como o boot deixou | [usb1](logs/2026-12-28-usb1-console.log) |
| 2 | sim | PHY ligado (`SIDDQ 0`); `COMBO_PMA_CTRL ... (NOT as written)` | [usb2](logs/2026-12-28-usb2-console.log) |
| 3 | sim | `reset done in 10 us`, depois `endpoint 0 command 2: no answer in 5 ms (DEPCMD 00000402)`, `3: failed (5); off` | [usb3](logs/2026-12-28-usb3-console.log) |
| 5 | sim | mesma falha no passo 3; **nenhuma porta no Mac** | [usb5](logs/2026-12-28-usb5-console.log) |

- **O log por USB ainda não funciona.**
- O critério do degrau 2 no [USB.md](USB.md) (sem `NOT as written`) não foi cumprido; 3 e 5 rodaram porque o anterior terminou.
- `usb_gadget_clk=1` não foi tentado (o reset terminou). Hipótese não testada: falta um clock ao controlador para
  aceitar comandos de endpoint.

## Testes A, B e C (correção 1071fcc, branch `claude/magical-hawking-dc7a34`)

| Teste | Argumentos | Resultado | Log |
|---|---|---|---|
| A | `usb_gadget=3` | `endpoint 0 command 2: no answer` | [log](logs/2026-12-28-usbA-console.log) |
| B | `+ usb_gadget_pmu=1` | idem; `EL3 read: status 0x82000504 value 0` | [log](logs/2026-12-28-usbB-console.log) |
| C | `+ usb_gadget_pclk=1` | idem, com `CLKRST 00000084` | [log](logs/2026-12-28-usbC-console.log) |

- Os três falharam no passo 3, com a suspensão do PHY SuperSpeed desligada. O passo 5 não foi repetido.
- **Correção ao resultado anterior:** a escrita no PMU não pega (`+0x704 00000000 -> 00000000`), o PHY segue isolado.
- O `status` da chamada SMC é igual ao número da função; parece não reconhecida pelo firmware (não confirmado).
