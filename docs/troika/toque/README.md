# Toque: dados coletados (2026-12-27, Android com root)

- Himax confirmado: IRQ `hxcommon` em gpa2-4, tipo **Edge**; reset em gpa1-3 (saída, alto).
- `toque-proc.txt`: FW_VER 0x208, TOUCH_VER 0x0C, CID 0x2813, driver 1.2.2.50_moto_05.
- A Motorola envia firmware: `/vendor/firmware/himax-hix83112a-hx83112a-0C00-208-troika.bin` (não copiado).
- Com a tela apagada (`toque-gpio-tela-apagada.txt`) os dois pinos ficam no mesmo estado.
- `dmesg` e `logcat -b kernel` já tinham girado: resolução não obtida daqui.
