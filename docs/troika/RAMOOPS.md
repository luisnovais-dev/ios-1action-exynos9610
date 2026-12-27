# Layout do ramoops conferido no aparelho (2026-12-27): **difere do BOOT.md**

`/sys/module/ramoops/parameters/*` é atualizado pelo `ramoops_probe` com os valores em uso. No TWRP 3.7.0 e no
Android com root, iguais:

| Parâmetro | Lido |
|---|---|
| mem_address | **0xF9410000** (não 0xF9C10000) |
| mem_size | **0x100000** (não 0x200000) |
| record / console / ftrace / pmsg | 0x20000 |
| annotate_size | 4096 nos parâmetros do TWRP |

0xF9410000 + 1 MiB é o nó `log_pstore_user` do device tree. O `log_pstore` (0xF9C10000) existe no DT, mas o
kernel em uso não se prende a ele.

Pela conta de `ramoops_probe` (não lida da RAM: não há `/dev/mem`), com annotate de 0x800 como no código:
dump = 4 registros de 0x27E00 a partir de 0xF9410000; **console em 0xF94AF800**.

Consequência: a imagem `0c22dd4b…` grava em 0xF9DAF800, que o TWRP **não** mostra. No primeiro boot a tela é o
único registro. Para o log aparecer, apontar shim e loader para 0xF94AF800 e recompilar (não feito).

`dmesg | grep ramoops` veio vazio (o buffer já tinha girado).

O `fastboot boot troika/boot/boot_b_twrp.img` reiniciou sem abrir o TWRP. O TWRP instalado (`adb reboot
recovery`) abriu normalmente.
