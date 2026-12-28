# Chip da retroiluminação: o Android usa o driver LM36923

**Depois deste registro, `lcd_bl=2` e `lcd_bl=3` rodaram e o brilho mudou: [BRILHO-RESULTADOS.md](BRILHO-RESULTADOS.md).**

2026-12-27, Android de fábrica com root, 44 s depois de ligar. Só leitura.

    $ adb shell su -c "dmesg | grep -iE 'lm36923|sgm37603'"
    [   15.625183] lm36923_resume:now write mode to 0
    [   17.748711] lm36923_mode_store: current mode=0, now write to 0

    $ adb shell su -c "ls -l /sys/bus/i2c/drivers/*/*-0036"
    .../drivers/OV12A10/3-0036 -> .../138a0000.hsi2c/i2c-3/3-0036     (câmera, outro barramento)
    .../drivers/lm/0-0036 -> .../11d10000.hsi2c/i2c-0/0-0036          (nome do dispositivo: backlight_i2c)

O driver ligado ao `backlight_i2c` (0x36 em `hsi2c@11D10000`) chama-se `lm`, e as mensagens são de funções
`lm36923`. Nenhuma linha `sgm37603`. Não apareceu a mensagem de detecção `lm36923 chip`: a identificação vem do
driver em uso, não da leitura de um registrador de ID. O dump do `lcd_bl=2` (FLIP.md) ainda deve confirmar antes de
`lcd_bl=3`.
