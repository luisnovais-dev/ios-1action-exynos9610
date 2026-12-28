# Log por USB no aparelho, 2026-12-28, 00:06 a 00:16

**Histórico: tentativas que falharam.** A causa foi achada depois e o log por USB funciona: [USB.md](USB.md).

Imagens `imagens2/usb*.img`, pela RAM, `cpus=1`. Cabo no Mac o tempo todo.

| `usb_gadget=` | Terminou e voltou | Resultado | Log |
|---|---|---|---|
| 1 | sim | `GSNPSID 5533310a`; PHY como o boot deixou | [usb1](logs/2026-12-28-usb1-console.log) |
| 2 | sim | PHY ligado (`SIDDQ 0`); `COMBO_PMA_CTRL ... (NOT as written)` | [usb2](logs/2026-12-28-usb2-console.log) |
| 3 | sim | `reset done in 10 us`, depois `endpoint 0 command 2: no answer in 5 ms (DEPCMD 00000402)`, `3: failed (5); off` | [usb3](logs/2026-12-28-usb3-console.log) |
| 5 | sim | mesma falha no passo 3; **nenhuma porta no Mac** | [usb5](logs/2026-12-28-usb5-console.log) |

- Nestes testes o log por USB não funcionou.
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

## Referência no TWRP, USB ativo (`configured`, high-speed), só leitura

[regdump completo](logs/2026-12-28-twrp-dwc3-regdump.log).

| Registrador | TWRP (funciona) | HakiOS |
|---|---|---|
| GCTL | `30c12004` | `00012004` (como o boot deixou) |
| GUSB2PHYCFG | `00102440` | `00102400` (no passo 3) |
| GUSB3PIPECTL | `110e0002` | `010c0002` (no passo 3) |

- No TWRP o bit 17 de `GUSB3PIPECTL` (suspensão do PHY SuperSpeed) está **ligado** e o USB funciona: a hipótese de
  que essa suspensão impede o comando fica enfraquecida.
- Outras diferenças, não testadas: `GCTL` bits altos (`PWRDNSCALE`), bit 28 de `GUSB3PIPECTL`, bit 6 de `GUSB2PHYCFG`.
- **PMU `0x11860704` e USBCON `0x131D0000` não foram lidos:** o kernel do TWRP não tem `/dev/mem` nem `devmem`.

## Clocks do USB e PMU (Android, root, USB `configured`)

```
configured
GATE_USB30DRD_QCH_USB30 rate=399750000 enable=2
GATE_USB30DRD_QCH_USBPHY_20CTRL rate=399750000 enable=1
GATE_USB30DRD_QCH_USBPHY_30CTRL_0 rate=399750000 enable=1
GATE_USB30DRD_QCH_USBPHY_30CTRL_1 rate=399750000 enable=1
MUX_CLKCMU_USB_DPGTC rate=399750000 enable=0
MUX_CLKCMU_USB_USB30DRD rate=399750000 enable=4
USB30DRD rate=49968750 enable=0
```

- **PMU `0x11860704` não lido:** não há `regmap` do PMU em `debugfs`, e não há `/dev/mem`.
- **Não ler `clk_summary` no TWRP:** o `grep` sobre ele causou `SError` e `Kernel panic` aos 27 s; o aparelho reiniciou
  no Android. Os valores acima vêm dos arquivos por clock, que o kernel guarda em memória.
