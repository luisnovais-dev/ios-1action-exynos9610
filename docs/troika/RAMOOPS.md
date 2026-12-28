# Layout do ramoops conferido no aparelho (2026-12-27): **não é o `log_pstore`**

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

Consequência: a imagem `0c22dd4b…` gravava em 0xF9DAF800, que o TWRP não mostra. O código foi corrigido para
0xF94AF800 (shim, loader e sonda). **Conferido no aparelho** no segundo boot ([PRIMEIRO-BOOT.md](PRIMEIRO-BOOT.md)).

## Evidências
- TWRP 3.7.0 e Android com root: `mem_address:4181786624` (= 0xF9410000), `mem_size:1048576`,
  `record_size:131072`, `console_size:131072`.
- `fs/pstore/ram.c`, `ramoops_probe`: esses parâmetros são sobrescritos com o `pdata` em uso.
- `lib/debug-snapshot-pstore.c`, `dss_pstore_init`: `pdata` vem do item `log_pstore` do debug-snapshot; no
  aparelho o endereço em uso coincide com o nó `log_pstore_user` do DT.
- DT: `log_pstore` `reg = 0x0 0xf9c10000 0x200000`.

`dmesg | grep ramoops` veio vazio (o buffer já tinha girado).

O `fastboot boot troika/boot/boot_b_twrp.img` reiniciou sem abrir o TWRP. O TWRP instalado (`adb reboot
recovery`) abriu normalmente.
