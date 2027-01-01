# Modem (chamadas, SMS, dados)

Estado em 2026-12-29: **etapas 1, 1b e 1c executadas no aparelho (só leitura), etapa 2 executada (imagem em
`0xF0000000`, aceita pelo mundo seguro) e etapa 3 VENCIDA: com magic `0xBDBD` e o quadro `0xA400` na fila crua
o CP saltou ao MAIN, mandou `PHONE_START` e o link está aberto** (o FMT RX já recebe quadros `0xABCD`).
O ABL deixa o TOC em
`+0` e o BOOT em `+0x200`, mas MAIN/VSS/NV estão em `0xffffffff`. Este documento junta o que se sabe para começar. O branch do tópico é
`claude/troika-modem`; o roteiro curto fica em
[sessoes/modem.md](sessoes/modem.md).

## Resumo

- O CP do troika é um **Shannon S337AP** dentro do Exynos 9610. O firmware da partição `modem` identifica-se como
  `S337AP_MOTOONE_SGCS_QB4373313` / `S337AP_S_QB4373313` (`ShannonOS_3.5_R7`). O device tree o chama de
  `ss360ap` (`mif_pdata`); esse nome não é o do firmware.
- O AP fala com o CP por memória compartilhada em `0xF0000000` (`modem_if`, `0x08A00000`) e por mailbox em
  `0x11920000`, pela interface Samsung (SIPC), **não por QMI**. O `core/drivers/modem/` atual é o modem Qualcomm
  (QMI/MPSS/IPA) do POCO X5 Pro e não serve ao CP do troika.
- O kernel GPL do troika tem `drivers/misc/modem_if` e `drivers/misc/mcu_ipc` (a cópia de fábrica). O upstream
  [Scion-Project/hackios-xnu-kernel](https://github.com/Scion-Project/hackios-xnu-kernel) já tem um driver
  `drivers/modem/shannon` para o CP do Galaxy S9 (Exynos 9810) e os estágios de boot, link e dados; é a melhor
  base de estágios e da arquitetura XNU, mas **não se copia inteiro**: mudam PMU/SMC, memória, canais, firmware,
  o caminho de boot e o próprio link (o troika usa o mapa legado de 4 MB e quadros EXYNOS de 12 bytes, não o
  SIPC5/SBD do S9).
- No iOS, o CommCenter esbarra em serviços IOKit do baseband da Apple (`AppleBasebandPCI` e `AppleIPAppender`).
  O caminho pequeno, já visto no S9 com iOS 16.5, é o driver do CP expor `pdp_ip0` e sysctls, um daemon publicar
  o serviço no `configd` e uma injeção no SpringBoard mostrar o sinal. Chamadas e SMS não saem por esse caminho.
- Primeiro teste: **etapa 1 (olhar)** — só ler o PMU e o mailbox; sem escrever, sem SMC, sem `AP2CP_CFG`, sem
  carregar firmware e sem ler a memória do CP. Implementada como `troika_pm=5` em
  `core/drivers/core/hakios.troika_pm.c`; **rodada no aparelho** em 2026-12-29 (ver
  [Resultado](#resultado-do-teste-1-visto-no-aparelho)).

## O que o aparelho tem

Lido do device tree do aparelho (`live-fdt.dtb`) e do backup local das partições (`troika/partitions`, fora do
git). É fato de hardware; nada disto foi exercitado pelo port.

### Endereços

| O quê | Valor | Origem |
|---|---|---|
| Memória do CP (`modem_if`) | `0xF0000000`, `0x08A00000` (138 MiB) | `reserved-memory/modem_if`; o loader a mantém fora do XNU ([loader.c](../../core/xnuloader/loader.c)) |
| Base que o CP vê | `0x40000000` | TOC do firmware; driver GPL |
| PMU (`system-controller`) | `0x11860000` | device tree; `pmucal_*_exynos9610.h` |
| Mailbox do CP (`mcu_ipc@11920000`) | `0x11920000`, `0x180`; IRQ SPI 40 (`<0 0x28 0>`) | device tree; `mcu_ipc.c` |
| `AP2CP_CFG` | `0x14000000` | `mif_pdata`; `modem-ss360ap-sit-pdata.dtsi` |
| Interrupção de `mif_pdata` | GIC SPI 75 (`0x4b`) | `mif_pdata` |
| `shmem` no device tree | `cp_size=0x7900000`, `vss_size=0x700000`, `ipc_offset=0x8000000`, `ipc_size=0x400000` | `shmem@F0000000` |

Cuidado: `0x14820000` é o **`sysmmu_dpu`** no troika, não o `AP2CP_CFG` do S9. O `AP2CP_CFG` do troika é
`0x14000000`. No S9, ler o `AP2CP_CFG` antes de o domínio do CP existir causou SError; não ler/tocar esse
registrador na etapa 1.

### Partição `modem` (TOC)

`modem_a.img` e `modem_b.img` (100 MB cada) têm o mesmo começo: um TOC de 32 bytes por entrada, com magic
`TOC`, em `0x0`. Entradas (as duas partições batem nestas entradas):

| Entrada | Offset na partição | Endereço no CP | Tamanho | CRC-32 |
|---|---|---|---|---|
| `TOC` | `0x0` | — | `0x200` | — |
| `BOOT` | `0x200` | `0x40000000` | `0x1bb0` | `0x48e05d2f` |
| `MAIN` | `0x1db0` | `0x40010000` | `0x2a2f790` | `0x28a338a1` |
| `VSS` | `0x2a31540` | `0x47900000` | `0x50f978` | `0x91c74fb8` |
| `NV_NORM` | `0` (sem bytes) | `0x47300000` | `0x80000` | — |
| `NV_PROT` | `0` (sem bytes) | `0x47380000` | `0x80000` | — |

O CRC-32 do TOC não cobre o bloco inteiro do `BOOT` e do `MAIN`: cobre os primeiros `tamanho − 284` bytes do
`BOOT` e `tamanho − 276` do `MAIN` (os últimos 256 bytes de cada são uma cauda de alta entropia que difere
entre `modem_a` e `modem_b`; no `VSS`, o CRC cobre o bloco inteiro). `modem_a` e `modem_b` só diferem nesses
dois blocos de 256 bytes, e `modem_b` coincide com o `modem.bin` do pacote de fábrica; o que é a cauda (provável
assinatura por slot) não se sabe. O driver `shannon` do S9 confere o CRC do bloco inteiro: no troika isso
falharia na carga e precisa ser adaptado.

O firmware tem também a tabela de memória do CP em `BOOT + 0xa0`: `dram_size=0x7900000`,
`ext_mem_size=0x1100000`, três entradas. Lidas como o driver Android as lê (ordem de bytes invertida em relação ao
texto do arquivo), são: **VSS** em `0x7900000`/`0x700000`, **IPC** em `0x8000000`/`0x800000`, **VPA** em
`0x8800000`/`0x200000`. **Não há entrada ZMC** nesta tabela.

O `shm_ipc.c` do kernel GPL usa essa tabela quando ela é válida e sobrepõe os valores do device tree; é por isso
que o IPC real é **8 MB** (`0x800000`), e não os 4 MB do nó `shmem`. O upstream do S9 assume IPC de 5 MB e uma
região ZMC de 11 MB; o troika não tem esse ZMC nem esse tamanho de IPC.

Os `NV_NORM`/`NV_PROT` não têm bytes na partição; no kernel GPL nada trata NV. No S9 o daemon do Android copia
`/efs/nv_data.bin` para o lugar do NV; no troika a origem não está confirmada. Nunca gravar `efs` nem as
partições `modem_*`; o NV lido (se um dia for) fica só na RAM do run, e só tamanho/CRC podem aparecer no log.

### Canais e protocolo

`mif_pdata` declara 22 iodevs, `mif,ipc_version = 0x32` (50, SIPC 5.0), `mif,link_name = "shmem"`, `link_attrs = 0x7C8`, e
`iod,attrs = 0x82`. Mas esses marcadores são inertes no driver do troika (ver abaixo). Os canais que importam agora:

| Iodev | id | Formato | App |
|---|---|---|---|
| `umts_boot0` | 241 (`0xf1`) | BOOT | CBD |
| `umts_ipc0`, `umts_ipc1` | 245 (`0xf5`), 246 (`0xf6`) | FMT | RIL |
| `umts_rfs0` | 41 (`0x29`) | RAW | RFS |
| `rmnet0`…`rmnet7` | 1…8 | RAW | NET |
| `multipdp` | 0 | MULTI_RAW | RIL |
| `umts_router`, `umts_dm0`, `umts_loopback` | 21, 81, 82 | RAW | Data Router, DIAG, LOOPBACK |
| `umts_rcs0/1`, `umts_wfc0/1`, `embms0/1` | 91/92, 93/94, 30/31 | FMT/RAW | RCS, WFC, eMBMS |

**Os canais do S9 não são os do troika.** O driver `shannon` do upstream usa, para o S9, boot `215`, FMT `235`/`236`,
RFS `245`, router `25`, dm0 `28` e dados `10`/`11`. Aqui `umts_boot0` é `241`, `umts_ipc0` é `245`, `umts_rfs0` é `41`, os dados são
`rmnet0`…`rmnet7` (`1`…`8`). Copiar `ring_cfgs` ou os canais do S9 daria o protocolo errado.

**O link do troika é o legado de 4 MB, não o SIPC5/SBD do S9.** O GPL do troika
(`vizPilot/kernel_motorola_exynos9610`, `twelve`, e o mesmo arquivo no LineageOS) **não lê** `mif,ipc_version`
nem `mif,link_attrs`; de `iod,attrs` só consulta `ATTR_NO_LINK_HEADER` (bit 8), que nenhum iodev tem. O caminho
compilado é `struct shmem_4mb_phys_map` (magic/access + filas FMT e RAW com head/tail; magic de boot `0xBDBD`,
de IPC `0xAA`, `access=1`) e quadros com cabeçalho EXYNOS de 12 bytes começando em `0xABCD` (`frame_seq`,
`frag_cfg`, `len`, `ch_id`, `ch_seq`). Os `attrs=0x82` ("SIPC5 | SBD") e `ipc_version=50` são, na prática,
inertes nesse driver. Portanto **não usar o SIPC5 (`0xF8`) nem os anéis SBD do S9**; o link do port tem de sair
do GPL do troika. O mapa legado usa só os primeiros 4 MB da região de IPC; o `shm_ipc.c` usa 8 MB se o
bootloader deixou a `MEM` table em `0xF00002A0`, senão os 4 MB do device tree (o que sobra não é usado pelo
mapa legado).

## Como o Android carrega e fala com o CP

Isto é leitura do kernel GPL do troika e do driver `shannon` do upstream; **não foi visto no aparelho**.

### Carga e boot

- O kernel GPL do troika **não lê `modem_a/b`** nem tem parser de TOC: quem lê a partição é o userspace (o
  iodev `umts_boot0` tem `app = "CBD"`; o código do `cbd` não está no GPL), que manda os pedaços por ioctl. O
  kernel só recebe `data_info` em `IOCTL_XMIT_BIN` → `shmem_xmit_bin`, que
  copia para `0xF0000000 + (endereço − 0x40000000)` (BOOT em 0, MAIN em `0x10000`, VSS em `0x7900000`,
  NV_NORM/NV_PROT em `0x7300000`/`0x7380000`). `IOCTL_MODEM_ON` (`sh333ap_on`) zera o mailbox, escreve o estado
  do AP e solta o CP com 1 em `AP2CP_CFG`; `IOCTL_SEC_CP_INIT` (modo 2) e `IOCTL_CHECK_SECURITY` (modo 0) são
  as chamadas ao mundo seguro.
- No troika, o `shm_probe` lê a `MEM` table em `0xF00002A0`: isso indica que o ABL provavelmente deixa pelo
  menos TOC+BOOT em `0xF0000000` (o TOC começa em `0x200` na partição e BOOT+0xa0 cai em `0x2A0`), mas não há
  prova de que carregue MAIN/VSS/NV, ligue o domínio ou escreva `AP2CP_CFG`. O teste 1 e um 1b só-leitura podem
  confirmar.
- O monitor seguro do 9610 usa `SMC 0x82000700`: leitura de `CP_CTRL_S/_NS` com `x1=3`, `x2=0/1` (baixo/alto) e
  `x3=0/1` (S/NS); escrita com `x1=4`, `x2=valor`, `x3=reg`. A checagem é `x1 = 0xF0000000 | modo`,
  `x2 = tamanho do BOOT`, `x3 = tamanho do MAIN`. O clock do SSS usa `SMC 0xC2001011` no vendor do 9610
  (`x1=0` liga, `1` desliga); o upstream do S9 usa `0x82001011`; o valor do 9610 ainda pede confirmação.
- Os bits de `CP_CTRL_NS`/`CP_CTRL_S` do 9610 são outros dos do S9. No 9610, `pmucal_cp_exynos9610.h` (com
  `CP_CTRL` roteado por SMC e o resto escrito direto no PMU `0x11860000`): `cp_init` põe NS bit 18 (`PWR_REQ`),
  S bit 0 (`CP_START`), espera `RESET_SEQUENCER_STATUS` (`+0x504`) bits 2:0 = 5 e `+0x8004` bit 0 = 1, e limpa
  NS bits 20 e 18; `cp_reset_assert` mexe em `+0x280` bit 16, `+0x1320..0x1338`, `+0x3920/0x3924` e NS bit 0;
  `cp_reset_release` usa NS bits 18/20/16 e limpa o bit 0. O S9 usa `NS_PWRON` bit 1 e `S_START` bit 3. **Nada
  disso se reutiliza do S9 sem trocar.**
- Depois de carregado e verificado, o CP é solto com 1 em `AP2CP_CFG` (`0x14000000`); `sh333ap_boot_on` espera
  `mbx_cp_status` (palavra 3, bits 4:1) ficar diferente de 0; `sh333ap_boot_off` espera `PHONE_START` do CP
  (`mbx_cp2ap_msg`, palavra 1 = `0xC8`) por até 15 s. O kernel responde `INIT_END` (`0xC2`), chama
  `init_shmem_ipc` (magic `0xAA`, access 1) e marca online. **O handshake do S9 (`0x900D/0xA00D`, `0x9F00/0xAF00`,
  `PIF_INIT_DONE`) não é o do 9610**; aqui não há `PIF_INIT_DONE` no driver.

### Mailbox e palavras

O layout do `mcu_ipc` do troika é o mesmo do S9: `MCUCTLR 0x0`, `INTGR0 0x8`, `INTCR0 0xC`, `INTMR0 0x10`,
`INTSR0 0x14`, `INTGR1 0x1C`, `INTCR1 0x20`, `INTMR1 0x24`, `INTSR1 0x28`, `ISSRn 0x80 + 4n`. Palavras: 0 =
mensagem do AP, 1 = mensagem do CP, 2 = estado do AP, 3 = estado do CP; interrupt 0 de cada lado é "há
mensagem". O driver do upstream lê por polling, sem usar as IRQs; é o que o teste 1 deve fazer.

### O que o upstream do S9 já tem

O `drivers/modem/shannon` do upstream (S9, Exynos 9810) tem estágios 1–7 (`cp=N`): olhar (1), carregar e
verificar (2), iniciar e fazer o handshake (3), subir o link com NV próprio e em modo de baixo consumo (4), pedir
rede normal (5), contexto de dados (6) e três pacotes de teste (7). Com `cp_nv=2` lê o `/nv_data.bin` do EFS
somente leitura; com `cp_if=1` cria `pdp_ip0`; com `cp_iaa=2`/`cp_apn=` traz o perfil de attach LTE. É a
referência de estágios e da arquitetura XNU, **não do link**: para o troika mudam PMU/SMC, memória, o link
(4 MB/EXYNOS 12 B), os canais, o TOC (`NV_NORM`/`NV_PROT`, CRC com cauda), o nome da partição
(`modem_a`/`modem_b` em vez de `RADIO`), o NV e o caminho de boot (no S9 o pre-stage roda no S-Boot porque o
mundo seguro recusava a carga atrás do UEFI; no troika não há UEFI/Carbon e o ABL pode deixar o estado seguro
diferente).

## O que o CommCenter espera

Isto vem do IPSW local (rootfs e kernelcache), do upstream e da experiência do Redwood; **nada foi testado com o
CP do troika**.

- O fork se apresenta como **iPhone10,3** (iPhone X, D22AP, iOS 16.5 20F66; `uname`, `mg_test` e System Check
  nos logs). O baseband dessa identidade é o Qualcomm "Mav17" (firmware `Mav17-8.50.04.Release.bbfw`; o
  iPhone10,6 é o Intel ICE17). O device tree da Apple para o D22AP tem o nó `baseband` (`baseband-pcie`,
  `baseband-chipset=mav17`); o FDT do troika não tem, e o `mg_test` responde `HasBaseband=false`
  (`telephony=true`, `cellular-data=false`). O `launchd` escolhe `com.apple.CommCenter` ou
  `com.apple.CommCenter-noncellular` por esse nó; sem ele, a variante noncellular.
- O CommCenter (CoreTelephony) é o dono do baseband: cuida de SIM, registro, operadora, barras, contextos de
  dados, SMS e chamadas. Os clientes (SpringBoard, Ajustes) falam com ele por XPC privado
  (`com.apple.commcenter.*`, inclusive `com.apple.basebandd.xpc`, que é um serviço do próprio CommCenter; não
  existe `/usr/libexec/basebandd`).
- Hoje o CommCenter **nem está na imagem**: `core/userland/mkjobs.py` o deixa em `DENY`. Os logs do troika só
  têm `failed lookup` para `com.apple.commcenter.xpc`, `.coretelephony.xpc`, `.atcs.xpc`,
  `.carrierspace.xpc` e `com.apple.basebandd.xpc`, além de `HasBaseband=false`. Não há CommCenter rodando nem
  crash dele nos logs do troika.
- No rootfs do iPhone10,3/16.5 os plists existem (`com.apple.CommCenter.plist` com
  `_LimitLoadToDeviceTree=baseband`; o `-noncellular` com `_LimitLoadFromDeviceTree=baseband`). Os drivers de
  baseband não ficam no rootfs, e sim no kernelcache:
  - `com.apple.driver.AppleBasebandPCI` (`IONameMatch=baseband-pcie`; famílias MAV e ICE, no D22AP a MAV), com
    `AppleBasebandPCIMAVControl`/`MAVPDP`, sobre `IOPCIFamily`, `IOSkywalkFamily` e `IONetworkingFamily`;
    publica o serviço que o userland chama de `AppleBaseband`;
  - `com.apple.driver.AppleIPAppender` (`AppleIPAppender`/`AppleIPAppenderUserClient`, interface
    `AppleIPAppenderInterface`), para contextos PDP, fluxos e QoS; os dois dependem de `IONetworkingFamily`.
  O CommCenter ainda cria/configura `pdp_ipN` e publica o serviço celular no SystemConfiguration/configd.
- Na experiência do Redwood (mesma identidade e rootfs iPhone10,3 16.5), com `ALLOW=CommCenter` o launchd
  escolhe a noncellular, que sobe e responde aos XPC, mas morre em loop: 11 de 20 SIGSEGV logo depois de
  `Could not find AppleIPAppender service` (user client `ApplePDPHelperInterface`), e 9 de 20 SIGABRT logo
  depois de `Unable to communicate with AppleBaseband driver` (`AppleBasebandPCI`). Só tapar o primeiro não
  resolve o segundo.
- Portanto, incluir plists e um nó `baseband` no FDT não basta: faltam os dois serviços IOKit da Apple e, atrás
  deles, um protocolo de baseband (no D22AP, MAV/QMI sobre PCIe/QMAP/Skywalk, inferido dos nomes; não
  capturado) que não é o SIPC do CP. O upstream do S9 (identidade iPhone 11, modem Intel por PCIe/ARI) também
  não faz o CommCenter subir, e o "CommCenter shim" de lá é só plano, não iniciado.
- O caminho pequeno já visto no S9 com iOS 16.5 (e o realista para o troika): o driver do CP no kernel expõe
  `pdp_ip0` e sysctls; `scion-celld` publica `State:/Network/Service/<id>/IPv4` e `/DNS` no configd, e o
  IPMonitor cria rota e resolvedor (dados e DNS para os apps); `scion-bars`, injetado no SpringBoard, mostra
  barras/operadora. Ajustes continua dizendo "sem SIM"; chamadas e SMS não saem por esse caminho. O shim do
  CommCenter fica para decisão do mantenedor; o upstream do Pixel 10 estuda um cliente de protocolo direto em
  `callservicesd`/`imagent`, mas é outra etapa e outro modem.

Fora do escopo em qualquer caminho: contornar FairPlay, apresentar o aparelho à Apple como equipamento dela com
identidade de outro, gravar `efs`, `modem_*` ou partições de identidade/calibração, mexer em IMEI/NV, desbloquear,
ou fazer chamadas/SMS sem o mantenedor pedir e acompanhar.

## Teste 1: olhar (só leitura)

Objetivo: saber se o domínio do CP já foi ligado neste power-on e o que o ABL deixa no PMU e no mailbox, sem
escrever nada, sem SMC, sem tocar `AP2CP_CFG` e sem ler a memória do CP.

Implementação: `troika_pm=5` em `core/drivers/core/hakios.troika_pm.c` (driver `TROIKA_PM`, já compilado no
troika). Sem o argumento, nada roda. **Ainda não foi compilada nem executada**; o código só usa leitura de
registrador e as mesmas funções do driver `TROIKA_PM` (`ml_io_map`, `say`). O que ele faz:

1. conferir que nenhuma página de `0xF0000000..0xF8A00000` é do XNU (`pmap_valid_page`), como o driver do S9 faz;
2. mapear `PMU + 0x11860000` e `mailbox + 0x11920000` e **só ler**:
   - PMU: `0x38` (`CP_STAT`, em `0x11860000 + 0x38`; o `exynos-pm` do device tree aponta o offset, não outra
     base), `0x504` (`RESET_SEQUENCER_STATUS`), `0x280`/`0x284`
     (`CENTRAL_SEQ_CP_CONFIG`/`STATUS`), `0x1320..0x1338` os sete de power-down, `0x3920`/`0x3924`
     (`CLEANY_BUS_CP`), `0x600`/`0x60c` (`wakeup_stat`; bits do device tree: 20 `CP_RESET_REQ`, 24
     `INT_MBOX_CP2AP`, 25 `CP_ACTIVE`, 29 `INT_MBOX_CP2AP_S`);
   - mailbox: `MCUCTLR`, `INTMR0`, `INTSR0`, `INTMR1`, `INTSR1`, `ISSR(0)`…`ISSR(9)`;
3. registrar os valores em linhas `cp:` e terminar. Não ler `AP2CP_CFG`, não chamar SMC, não escrever memória nem
   registrador.

A leitura de SFR/RAM reservada pode dar falha de barramento (proteção do mundo seguro ou domínio desligado) e
derrubar o run; se isso acontecer, segurar o power e anotar o último `cp:` que saiu, sem repetir às cegas. SFR
também pode ter efeito read-clear; os offsets acima são os do `pmucal`/`exynos-pm` do GPL, conferir antes de
incluir qualquer outro.

Leitura:

| Valor | O que significa | O que fazer |
|---|---|---|
| `RESET_SEQUENCER_STATUS & 7 == 0` | o domínio do CP nunca foi ligado neste power-on; o ABL não iniciou o modem | os próximos passos são carga/verificação (etapa 2), depois de autorização e do desenho do pre-stage se o EL3 recusar |
| `RESET_SEQUENCER_STATUS & 7 == 5` | o domínio já foi ligado (por outro boot/kernel) | **não** ler a memória do CP nem carregar; anotar e recomeçar de um boot frio |
| `ISSR(1)` = `0xC8` (`PHONE_START`) ou `ISSR(3)` bits 4:1 ≠ 0 (estado do CP) | o CP pode estar rodando | parar e anotar; não escrever |
| mailbox todo zero | como esperado com o CP parado | seguir para a etapa 2 |

O **teste 1b** (outra execução, só leitura) está implementado como `troika_pm=6`: lê os primeiros 4 KiB de
`0xF0000000` e registra só o magic em `+0` (`TOC` = `0x00434f54`), o tag em `+0x2A0` (`MEM` = `0x4d454d00`) e
`dram`/`ext`/`count` em `+0x2A4..+0x2AC`; não despeja a memória. Se der falha de barramento, a memória está
protegida e o assunto volta para o desenho do boot.

**Resultado do teste 1b (visto no aparelho):** imagem `xnu-troika-pm6.img` (SHA-256
`8f4849a501bedc052c4b33bf4fa222cb4fabdf5c22d935a429d19f6d0a9004f8`), `fastboot boot`, com
`troika_pm=6 usb_gadget=5 restart_to=fastboot` (log:
[2026-12-29-cp1b-console.log](logs/2026-12-29-cp1b-console.log)):

| Leitura | Valor visto |
|---|---|
| `0xF0000000 +0` | `0x00434f54` = `TOC`; palavras seguintes `0` |
| `0xF00002A0` (tag) | `0x4d454d00` = `MEM` |
| `+0x2A4` dram | `0x7900000` |
| `+0x2A8` ext | `0x1100000` |
| `+0x2AC` count | `3` |

**Visto:** o ABL deixa TOC e a tabela `MEM` em `0xF0000000` (o pré-carregamento existe; a `shm_probe` do kernel
GPL que lê `+0x2A0` faz sentido). Não prova que MAIN/VSS/NV estão lá; a primeira página só mostra TOC/BOOT. O CP
continua desligado (etapa 1). **Próximo:** o teste 2a (TOC da partição pelo UFS) e confirmar o que mais o ABL
deixou na memória do CP.

O **teste 2a** está implementado como `troika_pm=7`: depois que o UFS sobe, uma thread lê os primeiros 4 KiB da
partição `modem` (o `hakios_ufs_read_partition` tenta `modem`, `modem_a`, `modem_b`; só leitura) e registra o TOC
e a tabela `MEM` (sem despejar o firmware). Precisa de `ufs_native=4 ufs_native_soc=exynos9610
ufs_native_ref_fnv=<valor local, nunca no git> ufs_native_ro=1`. Ainda não foi rodado.

O **teste 1c** está implementado como `troika_pm=8`: lê uma página em cada offset de interesse da memória do CP
(`TOC` em 0, `BOOT` em `0x200`, `MAIN` em `0x10000`, `NV_NORM` em `0x7300000`, `NV_PROT` em `0x7380000`, `VSS`
em `0x7900000`), conta palavras não-zero e registra só as primeiras palavras; nada escrito, sem SMC.

**Resultado do teste 1c (visto no aparelho):** imagem `xnu-troika-pm8.img` (SHA-256
`d4f34040d1b815392b25aa2e4024eeed0713dc7e99552e61bd9bb5b992fcf368`), `fastboot boot`, com
`troika_pm=8 usb_gadget=5 restart_to=fastboot` (log:
[2026-12-29-cp1c-console.log](logs/2026-12-29-cp1c-console.log)):

| Região | Primeiras palavras | Palavras não-zero |
|---|---|---|
| `TOC` `0xF0000000` | `0x00434f54 0 0 0` | 895/1024 |
| `BOOT` `0xF0000200` | `0xea000033 0xe59ff1b8 0xe59ff1b8 0xe59ff1b8` (código ARM) | 992/1024 |
| `MAIN` `0xF0010000` | `0xffffffff …` | 1024/1024 (tudo `0xffffffff`) |
| `NV_NORM` `0xF7300000` | `0xffffffff …` | 1024/1024 (tudo `0xffffffff`) |
| `NV_PROT` `0xF7380000` | `0xffffffff …` | 1024/1024 (tudo `0xffffffff`) |
| `VSS` `0xF7900000` | `0xffffffff …` | 1024/1024 (tudo `0xffffffff`) |

**Visto:** o ABL pré-carrega só **TOC + BOOT** em `0xF0000000`; MAIN, NV_NORM, NV_PROT e VSS estão em
`0xffffffff` (não carregados). Juntando com a etapa 1 (CP desligado), a etapa 2 precisa carregar MAIN/VSS/NV a
partir da partição `modem` e ligar o CP; o TOC/MEM já está na memória para a carga. **Próximo:** o teste 2a (TOC
pelo UFS) e o desenho da carga.

### Etapa 2 implementada (`troika_pm=9`)

Implementada em `core/drivers/core/hakios.troika_pm.c` (thread depois do UFS; nada sem o boot-arg). Ainda **não
rodada** no aparelho. O que ela faz, nesta ordem:

1. lê o TOC de `modem_b` (se não der, `modem_a`), só leitura, e prepara os CRC-32: `BOOT` e `MAIN` excluem a
   cauda final (os primeiros `tamanho − 284` e `tamanho − 276` bytes), `VSS` é o bloco inteiro;
2. mapeia a memória do CP por `hakios_physmap_wc(0xF0000000, 0x08A00000)` (o `ml_io_map` só tem 8 MB de submapa);
3. liga o domínio do CP pelas chamadas do `pmucal_cp_exynos9610.h`: SMC `0x82000700` lê/escreve `CP_CTRL_NS`
   (x3=1) e `CP_CTRL_S` (x3=0) com `x1=3/4`; põe NS bit 18 e S bit 0; espera `RESET_SEQUENCER_STATUS` 5 e
   `SHARED_PWR_REQ_CP_STATUS` bit 0; limpa NS bits 20 e 18;
4. chama o SMC `0x82000700` modo 2 (abrir a memória) com o clock SSS `0xC2001011` (0 liga, 1 desliga);
5. copia `BOOT` para `+0` (o ABL o deixa em `+0x200`, layout cru da partição), `MAIN` (`+0x10000`,
   0x2a2f790 bytes) e `VSS` (`+0x7900000`, 0x50f978 bytes) de `modem_b` para a memória
   do CP e confere os CRC-32; zera `NV_NORM` e `NV_PROT` (0x80000 cada; **não** lê EFS ainda);
6. pede a verificação ao mundo seguro: SMC `0x82000700` com `x1=0xF0000000`, `x2=tamanho do BOOT`,
   `x3=tamanho do MAIN`, com o clock SSS; registra o código e o significado.

Não escreve `AP2CP_CFG`, não inicia o CP e não grava armazenamento; a partição é lida com
`ufs_native=4 ufs_native_soc=exynos9610 ufs_native_ref_fnv=<local> ufs_native_ro=1`. Se a verificação aceitar a
imagem, a próxima etapa (3) é soltar o CP e fazer o handshake.

**Resultado da etapa 2 (visto no aparelho):** imagem `xnu-troika-pm9.img` (SHA-256
`5243f3682ffaecf1d509781500089da65664df856fd885fb2cfdb8e384605cb6`), por `fastboot boot`, com
`troika_pm=9 ufs_native=4 ufs_native_soc=exynos9610 ufs_native_ref_fnv=0x<valor local> ufs_native_ro=1
usb_gadget=5 restart_to=fastboot` (log: [2026-12-29-cp2-console.log](logs/2026-12-29-cp2-console.log)):

| Passo | Valor visto |
|---|---|
| TOC lido de `modem_b` | `BOOT` off `0x200` addr `0x40000000` size `0x1bb0`; `MAIN` off `0x1db0` addr `0x40010000` size `0x2a2f790`; `VSS` off `0x2a31540` addr `0x47900000` size `0x50f978` |
| `CP_CTRL` antes | NS `0x381480`, S `0` |
| domínio após `cp_init` | `RESET_SEQUENCER_STATUS=5`; `SHARED_PWR_REQ_CP_STATUS=0x20001`; `CP_CTRL` NS `0x281480`, S `0x1` |
| SMC modo 2 (abrir memória) | `0xb` (`CP not working`); registrado e não bloqueou |
| `BOOT` → `+0` | 7088 bytes, CRC `0x48e05d2f` = TOC |
| `MAIN` → `+0x10000` | 44234640 bytes, CRC `0x28a338a1` = TOC |
| `VSS` → `+0x7900000` | 5306744 bytes, CRC `0x91c74fb8` = TOC |
| `NV_NORM`/`NV_PROT` | zeroed (0x80000 cada; EFS não lido) |
| **SMC check modo 0** (`x1=0xF0000000`, BOOT 7088, MAIN 44234640) | **`0` (no error)** |

**Visto:** a imagem foi colocada na memória do CP e o mundo seguro **aceitou** (`SECURE CHECK mode 0: 0`); o
CP **não** foi iniciado (nada escrito em `AP2CP_CFG`). A UFS foi lida só de `modem_b` (leitura); o layout do
ABL é o começo cru da partição (`TOC` em `+0`, `BOOT` em `+0x200`), por isso a etapa 2 copia o `BOOT` para `+0`
antes do check. O caminho até aqui teve três tropeços de sonda, corrigidos: `ufs_native_ref_fnv` sem `0x` (o
parser do XNU lê decimal), nomes do TOC com pontos (não achava `"BOOT"`) e o `BOOT` em `+0x200` em vez de `+0`.
O modo 2 devolveu `0xb`, mas o modo 0 aceitou a mesma imagem; a etapa 3 deve repetir a carga no mesmo run (o
domínio do CP se perde no reset) antes de escrever `AP2CP_CFG` e esperar o `PHONE_START`.

### Etapa 3: primeira tentativa (`troika_pm=10`)

Implementada em `core/drivers/core/hakios.troika_pm.c`: repete a etapa 2, limpa o mailbox, escreve 1 em
`AP2CP_CFG` (`0x14000000`), espera o CP sair do estado 0, espera `PHONE_START` (`0xC8` na palavra 1) por 15 s,
inicializa o mapa IPC de 4 MB (`magic 0xAA`/`access 1` em `0xF8000000`) e responde `INIT_END` (`0xC2` na palavra
0, `INTGR1` bit 0).

**Visto no aparelho (1ª tentativa):** imagem `xnu-troika-pm10.img` (SHA-256
`145254ce6c78d564a768d23621f6d0aaa9ff748be624a85e50613ba8cb7a06c2`), com a mesma carga da etapa 2; a etapa 2
foi aceita de novo (`SECURE CHECK 0`) e `AP2CP_CFG` passou de 0 para 1; **o CP foi para `state word 0x2`
(status 1)**, ou seja, o bootloader dele rodou, mas **não veio `PHONE_START` em 15 s** (log:
[2026-12-29-cp3-console.log](logs/2026-12-29-cp3-console.log)). O run voltou ao fastboot.

**Reteste com o estado do AP preparado (`cp3b`):** o mailbox é limpo e a palavra de estado do AP sai com status
1, PDA active, sys_rev 0, dual SIM 1, LCD on = `0x08004022`. Mesmo com o magic `0xBDBD` no mapa, o CP foi para
`state word 0x2` e não veio `PHONE_START` em 15 s. A desmontagem do `BOOT` mostrou que `0xBDBD` não é erro: é o
modo download do bootloader, que espera quadros do AP pela fila crua.

**Reteste com o mapa IPC zerado (`troika_pm=10`):** imagem `xnu-troika-pm10.img` (SHA-256
`15fdd0c119c6005cc8630dc43f60d1f7737823a9fc633193b3d5ef00a273e6a8`), mesmo `fastboot boot` e argumentos (log:
[2026-12-29-cp3c-console.log](logs/2026-12-29-cp3c-console.log)). A etapa 2 foi aceita de novo, o mapa foi
zerado (`magic 0`) e `AP2CP_CFG` foi a 1; o CP subiu para `state word 0x2` (status 1), mas **continuou sem
`PHONE_START` em 15 s** (`word1 0, word3 0x2, INTSR0 0, ISSR0-3 0 0 0x8004022 0x2`). A espera agora registra
`word1`/`word3`/`INTSR0` no timeout. Conclusão: o mapa IPC zerado não bastou para o CP mandar `PHONE_START`.

**O que o `BOOT` faz (desmontagem completa, offline; confirmada pelo `cp3d`):**

- `0xd8`: `r8 = 0x82001000`; lê `r1 = *(u32 *)0x82001004` (visão do CP: registradores internos, o AP não
  lê). Se `r1 == 0`, põe `r11 = 1` e exige `*(0x82001000) == 1` (senão trava em `0x100`); se `r1 != 0`, põe
  `r11 = 0`. Em `0x104`–`0x1a4` desliga cache/MMU e inicializa controladores (`0x1778`, `0x1848`, `0x1870`).
  O `BOOT` roda na RAM interna do CP (variáveis em `0x1a58`..`0x1b04`, pilha em `0x2dd0`/`0x2df0`).
- `0x1a8`: `cmp r11, #1`; se `r11 == 1`, `ldr r12, [0x204]` (`0x40010000`) e `bx r12` → **salta direto ao
  MAIN** (só quando `*(0x82001004)==0` e `*(0x82001000)==1`).
- Senão, `bl 0x24c` e depois trava em `0x1c0`:
  - `r4 = *(0x82001004)`; `bl 0x7f4`; se `r4 == 0`, vai direto ao teste do magic (`0x2c4`);
  - se `r4 != 0` (nosso caso), imprime o banner `S337AP_EVT0 (Feb  1 2019/12:47:54) : SIT...`, lê
    `r5 = *(0x48000000)` (magic; o CP vê `0x48000000` onde o AP vê `0xF8000000`), imprime `Mode=<magic>` e
    compara com `0xBDBD`;
  - `0x2c4`: **magic `0xBDBD`** → `bl 0xc04` (prepara a fila crua/estado do download) e entra no laço
    `0x2dc`: `0x138c` (lê e valida quadros AP→CP) + `0x1190` (decodifica o comando e responde);
  - **magic diferente de `0xBDBD`**: se `r4 == 0` → `0x2fc` (`bl 0x59c` e `blx 0x40010000` → MAIN); se
    `r4 != 0` → imprime `Unknown` e **trava em `0x2f8`**.

**Resultado da sonda `cp_boot_log` (`cp3d`):** imagem `xnu-troika-pm10.img` (SHA-256
`48a4ad85268700933370c7070e55552a0032e47a3c00adee5822607e6acad8da`), log:
[2026-12-29-cp3d-console.log](logs/2026-12-29-cp3d-console.log). A etapa 2 foi aceita de novo, o mapa foi
zerado (`magic 0`), `AP2CP_CFG=1`, o CP ficou em `state word 0x2` e o `BOOT` imprimiu `S337AP_EVT0
(Feb  1 2019/12:47:54) : SIT0FeG..Mode=00000000..Unknown` (contagem `0x48`; lidos 64 dos 72 bytes). Ou seja:
o `BOOT` reconheceu o chip, viu o magic `0`, comparou com `0xBDBD` e, como `*(0x82001004) != 0`, caiu em
`Unknown` e parou. O mapa zerado não leva ao MAIN neste aparelho.

**O protocolo de download do `BOOT` (deduzido da desmontagem):** o laço lê a fila crua AP→CP em
`0xF8000000+0x3000` (CP: `0x48003000`), com `raw_tx_head` em `+0x18` e `raw_tx_tail` em `+0x1c`. Quadro
EXYNOS de 16 bytes: `sync=0xABCD` (+0), `frame_seq` (+2), `frag_cfg` (+4; `0xC000` = único), `len=16` (+6),
`ch_id=0xF1` (+8), `ch_seq` (+9), e payload de 4 bytes em +12: comando (`u16`) + argumento (`u16`). O
`0x138c` exige `sync=0xABCD`, `ch_id` 241/242 e **nibble alto do comando = 0xA**; o `0x1190` separa estágio
(`bits 11:8`) e comando (`bits 3:0`):

- estágio `0x200` (`0xA2xx`): comandos `0x0`/`0xB`/`0xD`;
- estágio `0x400` (`0xA4xx`): `bl 0x1090` (avança o tail), responde e **`bl 0x30c` com `r0 = 0x40010000`** →
  salta ao MAIN;
- estágio `0xD00` e outros: mensagem/erro.

O `0x30c` inicializa (`0x9e0`, `0x19e8`), limpa cache (`0x59c`) e faz `bx r12` (`0x40010000`).

**Resultado no aparelho (`troika_pm=11`, `cp3e`):** imagem `xnu-troika-pm11.img` (SHA-256
`5ff577c1754912d99408f2581c5cd09ab608b82fc28345f64c4eb9e37d02e707`), `fastboot boot`, log:
[2026-12-29-cp3e-console.log](logs/2026-12-29-cp3e-console.log). A etapa 2 foi aceita de novo (`SECURE CHECK
mode 0: 0`), o mapa foi zerado e recebeu `magic 0xBDBD`, `AP2CP_CFG` foi a 1 e o CP subiu para `state word
0x2`. O AP escreveu o quadro `0xA400` em `raw_tx_buff` (`raw_tx_head` 0 → 0x10). Em seguida a palavra 1 do
mailbox passou a `0x83`, `INTSR0=0x10000` e ~0,8 s depois veio **`0xC8` (`PHONE_START`, cmd 0x8)**; o driver
inicializou o mapa IPC (`magic 0xAA`, access 1) e respondeu `INIT_END` (`0xC2` na palavra 0, `INTGR1` bit 0).
**O `MAIN` está rodando e o CP está no link**: o `cp_link_watch` viu no FMT RX um quadro `sync=0xabcd, len=20,
ch=0xf5` (240 bytes em `fmt_rx_buff`, tail 0 → 0xf0); estado do CP `0x22` (status 1, LTE active 1). O run
voltou ao fastboot. **Próximo:** capturar/decodificar os quadros do FMT e do RAW (payload do primeiro quadro
ch 0xF5) e responder ao handshake do link (SIPC4/FMT), depois rede/dados.

**Sonda `cp3f` (dump dos quadros, 2026-12-29):** imagem `xnu-troika-pm11.img` (SHA-256
`746370dbb15fdcc44b0cfc46873ce0abfccf3a4bb990eada6b2cc5069073ac75`), log:
[2026-12-29-cp3f-console.log](logs/2026-12-29-cp3f-console.log). Com o CP no link, a fila FMT RX recebeu
**10 quadros de 24 bytes** (`fmt_rx_head`/`tail` 0 → `0xf0`), nos canais `0xf5` e `0xf6`, e a fila RAW RX
recebeu **2 quadros** no canal `0x29` (41 = umts_rfs0): `len 48` e `len 36`. Os payloads FMT impressos (16
primeiros bytes) foram: `ch f5`: `02 00 02 08 0c 00 00 00 00 00 00 00`, `02 00 18 00 09 00 00 00 00`;
`ch f6`: `02 00 03 08 08 00 00 00`, `02 00 10 02 08 00 00 00`. Os quadros RAW: `04 00 00 00 1c 00 00 00
04 00 00 00 12 00 00 00 ...` e `06 00 01 00 10 00 00 00 01 00 00 00 ...`. O `cp_link_watch` perdeu na
serial os quadros pares (rajada de `say`), por isso a sonda seguinte (`cp3g`) imprime `seq`/`frag_cfg` de
cada quadro, põe `IOSleep` entre as linhas e faz dump hex dos 0x100 primeiros bytes do FMT RX e 0x60 do RAW
RX. Imagem pronta (compilada, **sem teste**): `xnu-troika-pm11.img` (SHA-256
`7f74af66385e5e7b479aac96289ae458b967b0521387850771b2dac78bf2abfe`).

**Protocolo do FMT: RCM sobre EXYNOS (confirmado no `cp3g` e no `libsitril.so`):** o payload do FMT não é o
`ipc_fmt_header` do `libsamsung-ipc`, e sim uma mensagem **RCM**: o `libsitril.so` do aparelho (extraído de
`vendor.img`, o RIL SIT do Exynos 9610) tem `struct RCM_HEADER`, `InitRequestHeader`, `InitIndRequestHeader` e
`RCM_IND_HEADER`. Há dois cabeçalhos:

- **indicação (CP→AP)**: 8 bytes: `u8 type=2` em +0, `u16 msg_id` em +2, `u16 total_len` em +4, 2 bytes
  zerados em +6; os dados vêm em +8. `total_len` inclui o cabeçalho (8, 9, 12, …).
- **pedido/resposta**: 12 bytes: `u8 type` em +0 (0 = pedido AP→CP, 1 = resposta CP→AP), `u16 msg_id` em +2,
  `u16 total_len` em +4, `u32 token` em +6 (o pedido escolhe; a resposta repete), `u16 cause/erro` em +10;
  os dados vêm em +12. `total_len` = 12 + dados.

O `msg_id` é o `SIT_*` do `libsitril.so` (`rcmMsgToString`): `0x0800 SIT_SET_RADIO_POWER`,
`0x0801 SIT_GET_RADIO_POWER`, `0x0802 SIT_IND_RADIO_STATE_CHANGED`, `0x0803 SIT_IND_RADIO_READY`,
`0x0200 SIT_GET_SIM_STATUS`, `0x0210 SIT_IND_SIM_STATUS_CHANGED`, `0x0018
SIT_IND_EMERGENCY_SUPPORT_RAT_MODE`, `0x0c28 SIT_IND_GPS_LOCK_MODE`, `0x000d SIT_IND_EMERGENCY_CALL_LIST`,
`0x070e SIT_IND_NTW_STATE_CHANGED`, `0x072d SIT_IND_MCC`, `0x0906 SIT_IND_SIGNAL_STRENGTH`. O quadro EXYNOS
que envolve o RCM tem o `len` **sem** o padding (o total no anel é `round8(len)`; ex.: len 20 → 24 bytes);
`ch_id` 0xF5 (FMT0/SIM1) ou 0xF6 (FMT1/SIM2); `frag_cfg` 0xC000 (quadro único). Para enviar, escreve-se no
`fmt_tx_buff` (`+0x1000`) e avança-se `fmt_tx_head` (`+0x08`); depois avisa-se o CP com `ISSR0 = 0x82`
(`INT_NON_CMD(INT_MASK_SEND_F)`) e `INTGR1` bit 0 (escrita 1 em `mbox+0x1c`), como o `shmem_send_ipc` do vendor.

**Resultado do `cp3g` (visto no aparelho, 2026-12-29):** log
[2026-12-29-cp3g-console.log](logs/2026-12-29-cp3g-console.log). Depois de `PHONE_START`/`INIT_END`, o CP
mandou 5 indicações em cada FMT (10 quadros): `0x0803 RADIO_READY`, `0x0802 RADIO_STATE_CHANGED`,
`0x0210 SIM_STATUS_CHANGED`, `0x0018 EMERGENCY_SUPPORT_RAT_MODE`, nos canais `0xf5` e `0xf6`. O AP enviou
`SIT_GET_RADIO_POWER` (`0x0801`, token 0x4101) e `SIT_SET_RADIO_POWER` (`0x0800`, token 0x4102, payload
`02 00 00 00 00 00` = estado 2/ON). O CP respondeu:

- `0x0801` resposta (type 1, token 0x4101, rlen 16): dados `03 00 00 00` (estado 3);
- `0x0800` resposta (type 1, token 0x4102, rlen 12): `cause=0`, aceito;
- novas indicações: `0x0802 RADIO_STATE_CHANGED` com dados `02 00 00 00` (estado 2), `0x070e
  NTW_STATE_CHANGED`, `0x072d MCC` (dados `09 37 32 34`), `0x0906 SIGNAL_STRENGTH` (62 bytes), `0x0c28
  GPS_LOCK_MODE`, `0x000d EMERGENCY_CALL_LIST` (715 bytes).

O estado do CP no mailbox passou de `0x22` para `0x20` depois do `SET_RADIO_POWER`.

**Estado do SIM (hardware) — 2026-12-29/30:** os testes `cp3g` a `cp3j` rodaram **sem chip no aparelho**
(slot 1 vazio). No `cp3j` o CP respondeu `RCM_E_SIM_ABSENT` (`0x0b`) a `SET_UICC` (`0x249`),
`GET_SLOT_STATUS` (`0x24d`) e `GET_IMSI` (`0x400`). **O mantenedor colocou um chip no slot 1** (slot 2
vazio); por isso o `cp3k` já viu o SIM. **Não registrar IMSI/ICCID/IMEI**: no log do `cp3k` os dígitos longos
foram redigidos (`REDACTED_DIGITS`).

**Sondas `cp3h`/`cp3i`/`cp3j` (sem SIM):** logs em `docs/troika/logs/2026-12-29-cp3{h,i,j}-console.log`.
- `cp3h`: mandou `SIT_GET_SIM_STATUS` 2,5 s após ligar o rádio; resposta de 79 bytes toda zerada (e o
  `NTW_STATE_CHANGED`/MCC/sinal do `cp3g` não apareceu);
- `cp3i`: atrasou `GET_SIM_STATUS` para depois de `NTW_STATE_CHANGED` (~6,5 s): a resposta continuou 79 bytes
  de zeros;
- `cp3j`: mandou `SET_SIM_CARD_POWER` (`0x24c`, byte 1) → resposta `01 00 4c 02 0c 00 04 41 00 00 02 00`
  (bytes 10–11 = `02 00` com chip; em `cp3j`, sem chip, `00 00`); `SET_UICC_SUBSCRIPTION` (`0x249`, byte 0) →
  `0x0b`; `GET_SLOT_STATUS` (`0x24d`) → `0x0b`; `GET_IMSI` (`0x400`, byte 0) → `0x0b`; `GET_SIM_STATUS`
  (79 B) e `GET_ATR` (47 B) zerados. O `0x0b` foi decodificado pela tabela `rcmErrorToString` do
  `libsitril.so` como **`RCM_E_SIM_ABSENT`**. O CP mandou `NTW_STATE_CHANGED`, `MCC` e `SIGNAL_STRENGTH`.

**Resultado do `cp3k` (com chip no slot 1):** log
[2026-12-29-cp3k-console.log](logs/2026-12-29-cp3k-console.log), imagem
`df0984d2fca6e24fe60efeb045593eac013177b239a662fa05eb157ee638bb4f`. Com o rádio ligado, o driver mandou
`SET_SIM_CARD_POWER` (on), `SET_UICC_SUBSCRIPTION` (slot 0), `GET_SIM_STATUS`, `GET_ATR`, `GET_SLOT_STATUS` e
`GET_IMSI` (~30 ms entre cada). Respostas:
- `SET_UICC_SUBSCRIPTION` (`0x249`): **cause 0** (aceito; antes era `0x0b`) e indicação `0x0210
  SIM_STATUS_CHANGED`;
- `GET_SIM_STATUS` (`0x200`): rlen 142, dados úteis (começa `01 03 01 02 01 02 10 a0 ...`; estado/aplicações
  do SIM — não é mais zeros);
- `GET_ATR` (`0x212`): rlen 47, ATR `3b 9f 96 80 1f c7 80 31 e0 73 fe 21 15 57 4a 33 0e 3f 33 35` (USIM);
- `GET_SLOT_STATUS` (`0x24d`): rlen 143, com ATR e status de presença;
- `GET_IMSI` (`0x400`): rlen 29, IMSI de 15 dígitos lido (redigido no log; **não** registrar em lugar
  nenhum);
- o watch de 12 s terminou com `fmt_rx` ainda com `0xc8` bytes não lidos (`head 0x1d0`/`tail 0x108`): o CP
  continuava mandando quadros. O estado do CP no fim era `0x22`.

O `libsitril.so` também mostra os builders dos próximos pedidos: `SIT_SET_UICC_SUBSCRIPTION` = `0x0249`
(payload 1 byte), `SIT_SET_SIM_CARD_POWER` = `0x024c` (payload 1 byte), `SIT_GET_SIM_STATUS` = `0x0200`,
`SIT_GET_ATR` = `0x0212`, `SIT_GET_IMSI` = `0x0400` (payload 1 byte), `SIT_SET_LOGICAL_TO_PHYSICAL_SLOT_MAPPING`
= `0x0250` (payload `u8 count` + bytes; o CP não lista esse nome, mas aceitou), e
`ProtocolNetworkBuilder::BuildRadioPower` → `0x0800`, payload `u32 estado`, `u8`, `u8`.

**Sondas `cp3l`/`cp3m`/`cp3n` (rede/registro, com chip no slot 1):** logs em
`docs/troika/logs/2026-12-29-cp3{l,m,n}-console.log`. Depois do SIM o driver envia:
`SIT_SET_PREFERRED_NTW_TYPE` (`0x070a`, payload u32 = 9 = LTE/GSM/WCDMA auto), `SIT_SET_NTW_MODE_AUTO`
(`0x0704`, sem payload), `SIT_SET_PS_SERVICE` (`0x0710`, byte 1 = permitir dados) e
`SIT_SET_DUAL_NTW_AND_PS_TYPE` (`0x072b`, 16 B: u32 9, 9, 1, 1). Respostas: `0x070a` cause 0; `0x0704` e
`0x24c` com bytes 10–11 = `02 00`; `0x0710` e `0x072b` cause 0. Depois: `GET_CS_REG_STATE` (`0x0700`),
`GET_PS_REG_STATE` (`0x0701`) e `GET_OPERATOR` (`0x0702`, dados `37 32 34 30 35 23` = `"72405#"`, PLMN
72405). Em `cp3l`/`cp3m` o watch acabou antes do polling; em `cp3n` a sequência do SIM só começou depois de
`NTW_STATE_CHANGED` (~t=7 s) e a condição do polling não disparou (corrigida no `cp3o`). O estado do CP ficou
`0x20` depois do rádio ligado. **Ainda não se sabe se registrou**: os campos das respostas `0x0700`/`0x0701`
(56 e 36 bytes de dados) precisam ser decodificados (o `libsitril.so` não mostrou um adapter com nome óbvio;
comparar com `struct ipc_net_regist_response_data` do `libsamsung-ipc`). Imagem `cp3o` (compilada, **sem
teste**): `2feb7f95b94dc0351bf2fca497253996ad71351ea967582946b84162cc8b2c67` — inicia o SIM em `t_sent+300`,
envia rede e faz polling `0x0700/0x0701/0x0702` a cada ~0,5 s (até 8 vezes) num watch de 30 s.

Para dados, o `libsitril.so` tem os builders: `SIT_SET_INITIAL_ATTACH_APN` (`0x0603`, 238 B de dados),
`SIT_SETUP_DATA_CALL` (`0x0600`, 228 B), `SIT_GET_DATA_CALL_LIST` (`0x0602`), `SIT_SET_DATA_CALL` (`0x0618`),
`SIT_DEACT_DATA_CALL` (`0x0601`); os layouts estão no `libsamsung-ipc` LTE (`include/gprs.h`) e nos builders.

**Decodificação do registro e do SIM (offline, `cp3l`/`cp3m`/`cp3n`):** os adapters do `libsitril.so`
(`ProtocolNetVoiceRegStateAdapter`, `ProtocolNetDataRegStateAdapter`) leem do payload (após os 12 B do RCM):
estado em `data[0]`, causa em `data[1]`, RAT em `data[2]` (voz) / `data[3]` (dados), LAC/TAC `u16` em
`data[3..4]` (voz) / `data[4..5]` (dados), cell id `u32` em `data[7..10]` / `data[8..11]`, PSC em `data[11]` /
`data[12]`. Visto no `cp3n`: voz `state=3` (RIL `REG_DENIED`), PS `state=0` (não registrado), RAT 3 (UMTS),
TAC/LAC `0x75e1`, cell id `0x00ab2dba`, PSC `0x54`, causa 0; operador `72405`. O SIM (`GET_SIM_STATUS`, 142 B)
tem `count=1` aplicação e, pelo `ProtocolSimStatusAdapter` (`payload[72..77]`): PIN1 state `3` (desabilitado),
PIN2 state `1`, contadores `3/10` — o SIM **não** está bloqueado por PIN. Hipótese para o `REG_DENIED`: a etapa
2 zerava `NV_NORM`/`NV_PROT` e o CP fica sem IMEI/calibração/NV; sem NV o registro pode ser recusado.

**NV do EFS (nova etapa 2, `cp3p`):** o `efs.img` tem `nv_normal.bin` e `nv_protected.bin` de `0x80000` bytes
cada (os tamanhos do `NV_NORM`/`NV_PROT` do TOC). O estágio 2 passou a ler esses dois arquivos do EFS via
`hakios_partition_file("efs", "/efs", ...)` (`hakios.ext4.c`, somente leitura, nada gravado) e copiá-los para a
RAM do CP; o log mostra só tamanho e CRC, nunca o conteúdo. Os `.md5` do EFS não foram usados. Se a leitura
falhar, a região fica zerada como antes. Imagem `cp3p` (testada; ver abaixo):
`ecd79d6c3eaa6792429f3b238dfe3b199fda3d977128087422d1d246f35b34f0`.

**Resultado do `cp3p` (NV do EFS no aparelho):** log
[2026-12-29-cp3p-console.log](logs/2026-12-29-cp3p-console.log). O EFS foi lido: `ext4: efs: 4096-byte blocks,
5120 of them, 1 groups, features 0x2c2`; `ext4: efs:/nv_normal.bin: 524288 bytes in 7 ms`;
`ext4: efs:/nv_protected.bin: 524288 bytes in 3 ms`; o driver copiou os dois (`/nv_normal.bin ... CRC
0x372e3adc`, `/nv_protected.bin ... CRC 0x67af7596`) e o `SECURE CHECK mode 0` continuou 0. Offline, o
leitor ext4 do fork (`hakios.ext4.h`) foi conferido contra o `7z` no `efs.img`: os dois arquivos extraídos
idênticos (os `.md5` do EFS **não** são MD5 simples do arquivo; ignorados). Com o NV, o operador passou a
`72402` (antes `72405`) e a célula mudou, mas voz continuou `state=3` (`REG_DENIED`), PS `0`, causa 0, em
todos os polls. O IMSI do chip tem MCC/MNC `72411` (dígitos não registrados), diferente das redes vistas
(72402/72405) — **hipótese forte: o chip é de outra operadora e o registro é negado por roaming**.

**`cp3q` (ActivationStatus=1) e `cp3r` (diagnóstico de rede):** o handler `SetUiccHandler` do `libsitril.so`
mostra que `SIT_SET_UICC_SUBSCRIPTION` (`0x0249`) leva `ActivationStatus` no único byte. Em `cp3q` mandamos 1
e as respostas de CS/PS/operador ficaram **todas zeradas** (a rede sumiu; o SIM continuou lido); com 0
(`cp3p`) havia rede — então **0 é o valor que mantém a rede** (apesar do nome, não usar 1 nos testes). Em
`cp3r` o byte voltou a 0 e foram acrescentados: `GET_AVAILABLE_NETWORKS` (`0x0706`, sem payload) depois do 2º
poll e `SET_NTW_MODE_MANUAL` (`0x0705`, payload `u32 9` + `"72402#"`) depois do 4º poll; o log de FMT agora
sai em blocos de 80 bytes (o `say` trunca em 400 chars — era por isso que faltava 1 byte nos payloads
grandes). Imagem `cp3r`: `4650cf711d5606dc1587c978069db542be048edb6cfdf63bca58effbf90b3b0f`.

**Resultados do `cp3r`/`cp3s`/`cp3t` (rede, lista de redes, seleção manual e IMEI):** logs
[cp3r](logs/2026-12-29-cp3r-console.log), [cp3s](logs/2026-12-29-cp3s-console.log) e
[cp3t](logs/2026-12-29-cp3t-console.log). O `cp3r` repetiu o `cp3p` e pediu `GET_AVAILABLE_NETWORKS` (`0x0706`)
sem payload. O `cp3s` (`8382c11994e9d4c552b021e84c16c3a87ceb6519567da9534ad42a6c65ede6e4`) mandou o `0x0706` com o
payload que o framework usa (a variante `BuildQueryAvailableNetwork(int)`: `u32` RAT; valores 1..6 viram o
próprio valor, o resto vira 0) e duas seleções manuais (`0x0705`, `u32` RAT 4 + `"72411#"`/`"72402#"`). O
`cp3t` (`af4a3ae63a839818dd6f1acbb4a4f7dce661d5b16bc4aff3ba6080f0053936ff`) acrescentou `GET_IMEI` (`0x0401`;
o log só traz estatísticas: 15 dígitos ASCII, 14 não-zero — IMEI plausível, valor nunca registrado).
Resultados:

- operador **72411** em todos os polls (a home do IMSI), RAT 3 (UMTS), TAC `0x9d55`, cell `0x0175c329`, PSC
  `0x6a`; CS `state=3` (`REG_DENIED`), PS `0` e causa 0 do início ao fim, antes e depois das duas seleções
  manuais (ambas responderam cause 0, mas não mudaram o estado); `GET_AVAILABLE_NETWORKS` voltou vazia
  (rlen 12) com RAT 0 e com RAT 3.
- PIN1 desabilitado (`3` = `RIL_PINSTATE_DISABLED`), ATR/IMSI lidos, IMEI válido: não é SIM ausente, SIM
  bloqueado por PIN nem IMEI inválido. **Conclusão provisória: a rede recusa o registro deste SIM
  (barrado/inativo do lado da operadora); falta testar com outro chip ativo (72402/72405) quando houver.**
- Em `cp3s`/`cp3t` os tokens das seleções manuais (`0x4131`/`0x4132`) colidiram com os dos polls seguintes
  (`0x4131`/`0x4132`); corrigido no `cp3u` (extras em `0x5000`.., dados em `0x5100`..).

Imagem `cp3u` (compilada, **sem teste**):
`c82c8f5092d0f495c72620be675ecc269a03cf198e856a071d2b77cb262783cd`: `SET_PREFERRED_NTW_TYPE` = **4 (LTE
only)** e dual 4/4, polls a cada 3 s (6 polls), e depois `SET_INITIAL_ATTACH_APN` (`0x0603`, APN `internet`,
protocolo IP), `SETUP_DATA_CALL` (`0x0600`, cid 1, radioTech 13=LTE, APN type default) e `GET_DATA_CALL_LIST`
(`0x0602`).

**Builders SIT de rede e dados (decodificados do `libsitril.so`; para o cliente RCM):**

- `SIT_SET_PREFERRED_NTW_TYPE` (`0x070a`, 16 B): data `u32` = RIL preferred network type. Tabela
  `translateNetworktype` (0..0x35): 0..12 → o mesmo valor (4 = LTE only, 9 = LTE/GSM/WCDMA auto); 13..22 →
  23..32; 23..28 → 13..18; 29 → 33; 30..33 → 34..37; 34..49 e >0x35 → 10; 50..53 → 50..53. Enviamos 9
  (`cp3l`..`cp3t`) e agora 4 (`cp3u`).
- `SIT_SET_NTW_MODE_AUTO` (`0x0704`, 12 B, sem dados).
- `SIT_GET_AVAILABLE_NETWORKS` (`0x0706`): **duas** variantes — sem payload (12 B) e `BuildQueryAvailableNetwork(int)`
  (16 B: `u32` RAT, 1..6 → o próprio valor, resto → 0). O framework chama a variante com `int` (RAT em
  `data[0..3]`); sem payload ou com RAT 3 a resposta veio vazia (rlen 12).
- `SIT_SET_PS_SERVICE` (`0x0710`, 13 B): `data[0] = 1` (allow data).
- `SIT_SET_DUAL_NTW_AND_PS_TYPE` (`0x072b`, 28 B): 4 ints = 2 tipos de rede (traduzidos por
  `translateNetworktype`) + 2 flags; enviamos 9, 9, 1, 1 e depois 4, 4, 1, 1.
- `SIT_SET_NTW_MODE_MANUAL` (`0x0705`, 22 B): `u32` RAT + PLMN em 6 bytes ASCII com `#` (`"72411#"`,
  `"72402#"`); o builder aceita comprimento 5 ou 6 e RAT até 0x10.
- `SIT_SET_UICC_SUBSCRIPTION` (`0x0249`, 13 B): `data[0]` = ActivationStatus; 0 manteve a rede, 1 zerou
  operador/CS/PS.
- `SIT_SET_INITIAL_ATTACH_APN` (`0x0603`, 250 B = 12+238, `BuildSetInitialAttachApn(PdpContext*, bool)`):
  `data[0]` = byte baixo de `PdpContext[0]` (o `cid`/perfil); `data[1]` = **14** (constante); `data[2]` =
  (`PdpContext[0x28]==1`); `data[3]` = tipo de APN (`GetProtocolApnType`: default=1); `data[4..103]` = APN
  (100 B); `data[105..153]` = user (49); `data[155..203]` = pass (49); `data[205]` = auth (1..4, senão 0);
  `data[206]`/`data[207]` = protocolo/roaming de `FillApnInfo` (1=IP, 2=IPV6, 3=IPV4V6); `data[236]`/
  `data[237]` = o par de protocolo do attach (mesmo mapeamento; o builder grava a partir de
  `ApnSetting+0x158`); o resto zero.
- `SIT_SETUP_DATA_CALL` (`0x0600`, 240 B = 12+228, `BuildSetupDataCall(radioTech, PdpContext*, rilSocketId,
  apnTypesBitmap, handoverAddr)`): `data[0]` = `cid` (byte baixo de `PdpContext[0]`); `data[1]` = radio
  technology RIL (13=LTE, 3=UMTS; `FillApnInfo` trata 4..8/12 à parte); `data[2]` = (`PdpContext[0x28]==1`);
  `data[3]` = tipo de APN (default=1); `data[4..103]` APN; `data[105..153]` user; `data[155..203]` pass;
  `data[205]` auth; `data[206]`/`data[207]` protocolo/roaming; o resto zero. O `setup` do `cp3u` usa cid 1,
  radioTech 13, APN `internet`, protocolo IP.
- `SIT_GET_DATA_CALL_LIST` (`0x0602`, 12 B, sem dados), `SIT_DEACT_DATA_CALL` (`0x0601`, 16 B: `u32` cid),
  `SIT_SET_DATA_PROFILE` (`0x0613`, 306 B: perfil + APN etc.).

**Para o driver de verdade:** o driver `MODEM` já existente em `drivers/modem` é do POCO X5 Pro (redwood,
Qualcomm/QMI/GLINK/SMP2P) e não serve para o troika; mas expõe
`sysctl kern.hakios.cellular_{up,registered,bars,operator,data,mtu,ip,gateway,dns,dbm,radio}`
(`drivers/modem/hakios.mpss.c:5136-5156`), que é o contrato que o userland lê (`userland/src/inject_sb.c` já
lê `_up`, `_registered`, `_bars`, `_dbm`, `_radio` e `_operator` para os itens celulares da barra de status).

**Driver `TROIKA_MODEM` (`drivers/modem/hakios.troika_modem.c`, boot-arg `troika_modem=1`, testado no aparelho
no primeiro `modem1`; ver o resultado abaixo):** o CP sobe pela etapa 2+3 que o `troika_pm.c` passou a exportar em
`hakios_troika_cp_bringup()` (mesmo caminho da sonda: BOOT/MAIN/VSS de `modem_b`, NV do EFS somente leitura,
SECURE CHECK, magic `0xBDBD` + quadro `0xA400`, `PHONE_START` → `INIT_END`), e então o driver:
- mapeia o mapa de 4 MB (`+0` magic/access e os 8 ponteiros head/tail; FMT TX/RX de 4096 B, RAW TX de 0x1FD000,
  RAW RX de 0x200000 em `+0x1000`/`+0x2000`/`+0x3000`/`+0x200000`) e usa as filas circulares como o link GPL:
  `space = qsize + tail - head - 1` no TX, `usage = head - tail` no RX, `ring_next` com wrap e padding de 8 B;
- liga a interrupção do mailbox: `mcu_ipc@11920000` tem `interrupts = <0 0x28 0>` = **SPI 40 (GIC INTID 72)**,
  não a SPI 75 (essa é a de `mif_pdata`); desmascara o bit 16 de `INTMR0` (mensagem CP→AP, `irq_cp2ap_msg=0`),
  limpa por `INTCR0` e acorda a thread do motor; para enviar usa `ISSR0=0x82` + `INTGR1` bit 0;
- tem um motor RCM com um pedido em voo (token incremental, resposta casada pelo token, timeout de 1,5–2 s,
  indicações `tipo 2` tratadas com o cabeçalho de 6 B; respostas `tipo 1` com cabeçalho de 12 B, causa em
  `+10`, dados em `+12`);
- faz a sequência SIT: `GET/SET_RADIO_POWER` (ON=2), `SET_SIM_CARD_POWER` (1), `SET_UICC_SUBSCRIPTION` (0),
  `GET_SIM_STATUS` (contagem em `data[2]`; PIN1/PIN2 em `data[60]`/`[61]`, i.e. offsets 72/73 do RCM completo),
  `GET_ATR` (`data[0]=1`, `data[1]=tamanho`, `data[2..]=ATR`), `GET_SLOT_STATUS`, `GET_IMSI` (só nº de dígitos),
  `GET_IMEI` (só estatísticas), modo de rede 9 (LTE/GSM/WCDMA auto), `SET_NTW_MODE_AUTO`, `SET_PS_SERVICE` e
  `SET_DUAL_NTW_AND_PS_TYPE` (9,9,1,1), e depois polls de 5 s: CS (`0x0700`), PS (`0x0701`), operador (`0x0702`,
  `"72411#"` → nome por PLMN) e `GET_SIGNAL_STRENGTH` (`0x0900`); publica `kern.hakios.cellular_{up,registered,
  bars,operator,data,mtu,ip,gateway,dns,dbm,radio}` (os de dados ainda zerados);
- `troika_modem=2` registra cada quadro FMT RX (vista de bring-up). Ainda faltam: RAW/data, SMS, chamadas, o
  segundo SIM (FMT1 `0xF6`), o `pdp_ip0`, o daemon/configd e o teste no aparelho. A sonda em
  `hakios.troika_pm.c` (`troika_pm=5..11`) continua a referência do protocolo.

**Primeiro teste do driver (`modem1`, 2026-12-30):** imagem `xnu-troika-modem1.img` =
`ce894497068957b70c4130e1ee7388787b1100bba489aecbb3feaed1854f4bed` (`troika_modem=1`, `restart_to=fastboot`,
`-s 120`), log [2026-12-30-modem1-console.log](logs/2026-12-30-modem1-console.log), captura de 100 s. **Visto no
aparelho:**
- o CP subiu pelo caminho refatorado do `troika_pm.c` (etapa 2: BOOT/MAIN/VSS CRC iguais, NV do EFS lido,
  `SECURE CHECK mode 0: 0`; `PHONE_START` → `INIT_END`) e o mapa veio `magic 0xaa access 0x1` com as filas em
  `0`/`0`;
- a IRQ do mailbox foi anexada: **SPI 40 (GIC INTID 72)**, `INTSR0` bit 16, desmascarada; `GET/SET_RADIO_POWER`
  (`SET` ON=2, cause 0), SIM: `SET_SIM_CARD_POWER` (cause 2, aceito), `SET_UICC_SUBSCRIPTION` (cause 0),
  `GET_SIM_STATUS` = 130 B de dados, 1 aplicação, PIN1 desabilitado, PIN2 não verificado; `GET_ATR` = 33 B,
  USIM; `GET_SLOT_STATUS` 131 B; `GET_IMSI` 17 B/15 dígitos; `GET_IMEI` 15 dígitos (14 não-zero) — só a forma
  no log;
- `SET_PREFERRED_NTW_TYPE` (auto 9) cause 0, `SET_NTW_MODE_AUTO` cause 2, `SET_PS_SERVICE` ON cause 0,
  `SET_DUAL_NTW_AND_PS_TYPE` cause 0; polls de 5 s: **CS 3 (`REG_DENIED`), PS 0, RAT 3 (UMTS), LAC `0xcbd1`,
  cell `0x2dc8b6b`, operador `72402` → "TIM"**, do primeiro poll (27,9 s) ao último (93,1 s), sem variação;
- o `GET_SIGNAL_STRENGTH` (`0x0900`) respondeu cause 0 mas o driver ainda não achou um campo dBm plausível
  (0 dBm / 0 barras); o `modem2` (`xnu-troika-modem2.img` = `717f03d220d90c830fa796ab40f971f25838589d9491f81a5678559293356a37`,
  `troika_modem=2`, verbose) despeja os primeiros dados de sinal e acrescenta `SET_INITIAL_ATTACH_APN` (`0x0603`,
  APN `internet`, protocolo IP), `SETUP_DATA_CALL` (`0x0600`, cid 1, radioTech 13=LTE ou 3=UMTS, APN default) e
  `GET_DATA_CALL_LIST` (`0x0602`) — compilado, **sem teste**;
- não houve quadro FMT ruim, resposta inesperada nem timeout; as primeiras indicações só chegaram depois de 1 s
  ("initial frames drained: 0"), o que não impediu o rádio/SIM de funcionar em seguida. (Os quadros iniciais vêm
  por volta de 2,3 s depois do `INIT_END`, nas duas FMT: `0xF5` e `0xF6` — o motor lê as duas.)
- **achado do `modem2`/`modem3`:** o `sit_say` usava `vprintf` direto, que só vai para o buffer do kernel (o
  console USB cru mostra o que sai por `printf`); o buffer com timestamps só é despejado depois do
  `loader_return` (~94 s com `hello_wait=90`). Por isso as capturas de 65–70 s de `modem2`/`modem3` não
  mostraram linhas `modem:` (os `cp: stage` da sonda apareceram porque o `say` dela usa `vsnprintf`+`printf`),
  e a parada aparente em 23 s era só o fim do bloco cru. O `sit_say` passou a usar `vsnprintf`+`printf`, e o
  `modem4` mostrou que ainda faltava a chamada que o `say` do `troika_pm.c` faz antes do `printf`:
  **`loader_log_line(line)`** — é ela que põe a linha no console USB na hora (o `printf` sozinho só a leva ao
  buffer do kernel). O `sit_say` do `modem5` chama `loader_log_line` e depois `printf`.
**Segundo teste do driver (`modem5`, 2026-12-30 01:19):** log
[2026-12-30-modem5-console.log](logs/2026-12-30-modem5-console.log), captura de 75 s com log ao vivo
(`loader_log_line`). Imagem `xnu-troika-modem5.img` =
`2eb018a63a56a59f2799d8bc3dca487d6c22624fa8a0c83b3102f94a31cb1e98` (`troika_modem=1`). **Visto no aparelho:**
- link e IRQ: `61` e depois `77` quadros FMT recebidos, `0` ruins, `29` indicações, **`71` e `107` acertos de
  IRQ** (a SPI 40 está de fato acordando o motor; o polling de 10 ms é só a rede de segurança); a IRQ é anexada,
  `INTSR0` bit 16, desmascarada e o motor a reconhece;
- SIM e rede como no `modem1`: SIM 1 aplicação/PIN1 desabilitado, ATR USIM, IMSI/IMEI só forma, attach APN
  `internet`/IP **aceito** (`cause 0`, sem dados); `SETUP_DATA_CALL` (`0x0600`, cid 1, radioTech 3=UMTS,
  apn type default, internet, IP) respondeu **cause 0 com 239 B** de dados começando em `ff ff 01 00` (o resto
  zero), mas `GET_DATA_CALL_LIST` (`0x0602`) voltou **1 byte = `00`** (nenhuma chamada de dados ativa) e o PS
  segue `0`; ou seja, o CP aceita o pedido mas não ativa o PDP sem registro — o caminho de dados fica pronto
  para quando houver rede;
- polls: **CS 3 (`REG_DENIED`), PS 0, RAT 3 (UMTS), LAC `0x9d55`, cell `0x175c329`, operador 72411 → "Vivo"**
  em todos os polls (o operador variou entre execuções: 72411/Vivo e 72402/TIM, sempre a rede negando o
  registro);
- sinal: `GET_SIGNAL_STRENGTH` (`0x0900`) respondeu `flags 0x1`, 62 B, com `data[2..5] = 12` (RSSI em ASU),
  `data[6..9] = 99` (desconhecido) e `data[58..61] = 40`; pelo adapter (`ProtocolMiscSigStrengthAdapter`,
  bit 0 → `data+2`/`data+6`) 12 ASU = `-113 + 2*12` = **-89 dBm → 3 barras**; o `modem5` ainda não convertia
  ASU (ficou 0 dBm/0 barras) e o `modem6` passou a converter.
**`modem6` (sinal ASU):** log [2026-12-30-modem6-console.log](logs/2026-12-30-modem6-console.log), imagem
`450d8ebcde957246f38d9e0edad109e47aa86ea26d3fe20ecbcd25816f3362e4`: `flags 0x1`, ASU 9 → **−113 + 2·9 =
−95 dBm, 3 barras**, 62 quadros FMT, 0 ruins, 30 indicações, 67 acertos de IRQ; primeiro poll `CS 0` (ainda
acampando), depois `CS 3`, `PS 0`, RAT 3, LAC `0xcbd1`, cell `0x2dc8b6b`, operador 72402 (TIM).

**`cp3u` (LTE-only, tipo preferido 4):** log [2026-12-30-cp3u-console.log](logs/2026-12-30-cp3u-console.log),
imagem `xnu-troika-pm11.img` = `c82c8f5092d0f495c72620be675ecc269a03cf198e856a071d2b77cb262783cd`: com
preferido 4 o modem **perde o serviço** — CS/PS 0, RAT 6, operador `00000#`, LAC/cell 0 — nos 6 polls; o
attach APN seguiu aceito (cause 0), `SETUP_DATA_CALL` deu cause 0 com 251 B (12+239: `ff ff 01 00…`), a
indicação `0x604` (`IND_DATA_CALL_LIST_CHANGED`) chegou e `GET_DATA_CALL_LIST` = `00` (0 chamadas). Ou seja,
LTE-only não ajuda; o(auto) 9 é o que acampa em UMTS (e é o valor do driver).

**`modem7` (ciclo de rádio OFF→SIM→ON, diagnósticos, Luhn):** log
[2026-12-30-modem7-console.log](logs/2026-12-30-modem7-console.log), imagem `xnu-troika-modem7.img` =
`9c4fc7d4635dac3932b8997c755a5090fcca0e63adf85c8582ccaa71c089370a`. **Visto:**
- `GET_RADIO_POWER` antes: estado raw 1; `SET_RADIO_POWER` OFF (`data[0]=1`; o builder `BuildRadioPower` usa
  1=OFF, 2=ON) cause 0; SIM power cause 2 (`RCM_E_GENERIC_FAILURE`, como sempre — o SIM funciona), UICC 0
  cause 0; SIM 130 B, 1 app, PIN1 desabilitado; ATR USIM; IMSI 15 dígitos; **IMEI 15 dígitos, Luhn OK**
  (válido); `SET_RADIO_POWER` ON cause 0;
- `SET_PREFERRED_NTW_TYPE` 9 cause 0; `SET_NTW_MODE_AUTO` cause **2 (`RCM_E_GENERIC_FAILURE`)**; `SET_PS_SERVICE`
  cause 0; `SET_DUAL_NTW_AND_PS_TYPE` cause 0; o mapa de causas veio de `rcmErrorToString` do `libsitril.so`
  (0=SIM/SUCCESS… na verdade 0=`RCM_E_SUCCESS`, 2=`RCM_E_GENERIC_FAILURE`, 11=`RCM_E_SIM_ABSENT` etc.);
- diagnósticos: `GET_NTW_MODE` = `00000000` (0 = automático), `GET_PREFERRED_NTW_TYPE` = `09000000` (9),
  `GET_PS_SERVICE` = `01` (permitido), `GET_RADIO_CAPABILITY` = `88a20200`, `GET_BAND_MODE` =
  `0100000000000000`, `GET_DUPLEX_MODE` = `0303`, `GET_UPLMN` cause 2, `GET_BASEBAND_VERSION` 320 B (primeiros
  24 zeros);
- **resultado do registro: continua `CS 3 (REG_DENIED)`, `PS 0`**, operador 72402 (TIM), LAC `0xcbd1`, cell
  `0x2dc8b6b`, sinal −99/−101 dBm 2 barras, 67 frames/0 ruins/26 indicações/75 IRQ; o ciclo de rádio **não**
  resolveu.
**`modem8` (espera USIM READY) e `modem9-u1/u2` (variações de `SET_UICC_SUBSCRIPTION`):** logs
[modem8](logs/2026-12-30-modem8-console.log), [u1](logs/2026-12-30-modem9u1-console.log),
[u2](logs/2026-12-30-modem9u2-console.log). O `modem8` (`d1a3d25252386bdb054b066b8ba66876c7bf44089d4ca80601615f075a20bafc`)
mostrou que com `SET_UICC_SUBSCRIPTION(0)` o `appState` fica **1 em todas as 13 leituras** (não vira 5), o rádio
acampa em ~5–10 s e o registro continua **CS 3 (`REG_DENIED`), PS 0**; nesse boot acampou em **72405 (Claro)**,
LAC `0x75e1`, cell `0x00ab2dba/0x00ab76ac`, sinal −89..−93 dBm/3 barras, 79 frames/0 ruins/26 indicações/82 IRQ.
As variações (imagens `modem9-u1` `c97beb1e…`, UICC=1; `modem9-u2` `4e9ef6b9…`, UICC=2 skip) mostraram o
contrário do esperado: **com UICC=1 ou skip o `appState` já vem 5 (READY), mas o rádio NÃO acampa** (CS 0, PS 0,
RAT 0, operador `-`, sinal `flags 0`, `SET_NTW_MODE_AUTO`/`0x704` estoura timeout de 1,5 s e os polls ficam
zerados). Conclusão: **o valor 0 é o que ativa a assinatura** (o `appState=1` é o normal do CP nesse estado), e
1/skip desativam a assinatura; o SIM Vivo é lido com IMSI 15 dígitos e IMEI Luhn OK.

**`modem10` (config antes do rádio ON, sem `SET_NTW_MODE_AUTO`):** suspeita de que o CP comece a busca de rede
antes de receber o tipo preferido/PS/dual/attach APN, e de que o `0x704` (que só devolve
`RCM_E_GENERIC_FAILURE`) atrapalhe. O `sit_start` agora manda `SET_PREFERRED_NTW_TYPE`, `SET_PS_SERVICE`,
`SET_DUAL_NTW_AND_PS_TYPE` (os três com o valor de `troika_modem_rat`, padrão 9) e
`SET_INITIAL_ATTACH_APN` (`internet`, IP) **com o rádio ainda OFF**, não manda `0x704`, e só então liga o rádio.
Imagens `xnu-troika-modem10-r9.img` = `b1c96d5cefa434cefafc2a55cf150b294f62083686f188f9f8582155f29fa448`
(`troika_modem=1 troika_modem_rat=9`) e `xnu-troika-modem10-r4.img` =
`ac004a61d59b02c332f2e6cf9b5d28231eeb61d83f02f6dd1cbe432baa796ea9` (`troika_modem_rat=4`, LTE-only).
**Testadas em 2026-12-30 01:50–01:51** (logs [r9](logs/2026-12-30-modem10r9-console.log),
[r4](logs/2026-12-30-modem10r4-console.log)):
- `modem10-r9`: `SET_PREFERRED_NTW_TYPE (9)` cause 0, `SET_PS_SERVICE` cause 0,
  `SET_DUAL_NTW_AND_PS_TYPE` cause 0, `SET_INITIAL_ATTACH_APN` cause 0, rádio ON cause 0; `GET_NTW_MODE`
  `00000000`, `GET_PS_SERVICE` `01`; polls: **CS 3 (`REG_DENIED`), PS 0, RAT 3, LAC `0xcbd1`, cell
  `0x2dc8b6b`, operador 72402 (TIM), sinal −97/−95 dBm 2–3 barras**; 69 frames/0 ruins/26 indicações/79 IRQ.
  Mover a configuração para antes do rádio e não mandar `0x704` **não mudou o registro**.
- `modem10-r4` (LTE-only): `GET_PREFERRED_NTW_TYPE` `04000000`, `GET_NTW_MODE` `00000000`, `GET_PS_SERVICE`
  `01`; polls: **CS 0, PS 0, RAT 6, operador `00000`, sinal 0/0** em todos; 74 frames/0 ruins/31 indicações/65
  IRQ. LTE-only não acampa neste aparelho/local.
**`modem11` (SIM READY antes de ativar a assinatura), `modem11-r1` (preferido 1=GSM only) e `modem12` (ciclo de
energia do SIM OFF→ON):** logs [modem11](logs/2026-12-30-modem11-console.log),
[r1](logs/2026-12-30-modem11r1-console.log), [modem12](logs/2026-12-30-modem12-console.log).
- `modem11` (`3c0eaf82fa9a1816241fe1cd4c68a7a74b38604b24adea1729c76fabf42ad9d9`): SIM power OFF/ON (cause 0),
  `SIM status try 0` = **appState 5 (READY)**, `SET_UICC_SUBSCRIPTION(0)` cause 0 → `SIM status after
  subscription` = **appState 1**, depois rádio ON/config; polls **CS 3 (`REG_DENIED`), PS 0, RAT 3, LAC
  `0xcbd1`, cell `0x2dc8b6b`, operador 72402 (TIM), −97 dBm/2 barras**; 67 frames/0 ruins/26 indicações/74 IRQ.
  Esperar READY antes do `SET_UICC` **não** mudou o resultado: o próprio `SET_UICC(0)` leva o CP de appState 5
  para 1.
- `modem11-r1` (`9e3d0744…`, `troika_modem_rat=1`): `SET_PREFERRED_NTW_TYPE (1)` cause 0 mas
  `GET_PREFERRED_NTW_TYPE` devolveu `00000000`; o rádio continuou em **RAT 3 (UMTS)**, TIM 72402, −97 dBm/2
  barras, CS 3/PS 0. O tipo preferido não mudou o RAT do camp.
- `modem12` (`0dc94bffdcc081c3df66b2088ed88d6fb31b89f4b281e07c8e3e755fb9facc01`): ciclo de energia do SIM
  `SET_SIM_CARD_POWER OFF` **cause 0** e `ON` **cause 0** (o cause 2 anterior era o SIM já ligado), READY →
  UICC 0 → appState 1; rádio ON; acampou em **72405 (Claro)**, LAC `0x75e1`, cell `0x00ab2dba`, sinal
  −85/−87 dBm/3–4 barras; continua **CS 3/PS 0**; 73 frames/0 ruins/31 indicações/82 IRQ. O ciclo de energia do
  SIM também não tirou o CP do `REG_DENIED`.
- **`modem13`/`modem14` (IMEISV, slot mapping, seleção manual):** o `0x0250` (`{2,0,1}`) respondeu
  **cause 0x16 (`RCM_E_UNDEFINED_CMD`)**; o `modem13` foi interrompido por outra sessão no console. O
  `modem14-plmn` (log [modem14plmn](logs/2026-12-30-modem14plmn-console.log), `11c92949…`) revelou dois bugs
  nossos: (1) `PE_parse_boot_argn("troika_modem_plmn", …, 8)` com o valor `72411` guardou o **número**
  (`0x11adb` → bytes `db 1a 01`), não o texto; o PLMN manual enviado foi `db 1a 01` + `#` e o CP respondeu
  **cause 0x2 (`GENERIC_FAILURE`)** — o teste manual anterior nunca chegou a pedir Vivo; (2) depois do
  `SET_SIM_CARD_POWER OFF` o `ON` demorou mais de 1,5 s e estourou o timeout (resposta atrasada descartada; o
  SIM ainda ficou READY). O `modem14-plmn` acampou em 72405 (Claro), LAC `0x75e1`, cell `0x00ab76af`, −89 dBm
  3 barras, CS 3/PS 0; 75 frames/0 ruins/30 indicações/85 IRQ. **IMEISV (`GET_IMEISV`, `0x0402`)**: 17
  dígitos, 16 não-zero (valor não logado; o formato do CP parece ser IMEI 15 + SVN 2, não os 16 do IMEISV
  clássico).
- **`modem15` (seleção manual de verdade):** o `sit_start` aceita `troika_modem_plmn=vivo|tim|claro` (ou
  dígitos com `#`) e manda `SET_NTW_MODE_MANUAL` (`0x0705`) com **RAT 0** (é o que o RIL manda quando não há
  access network: `getRadioTechnologyFromRadioAccessNetwork(0)` → 0; antes usávamos 9/4 por engano), depois do
  rádio ON; o `SET_SIM_CARD_POWER ON` tem agora timeout de 4 s. Imagens `xnu-troika-modem15.img` =
  `6af29af3674f53280f231eed20cb38342d066abf5fc1ddf42f13adbf7a0befcc` (sem manual),
  `modem15-vivo` = `6c91465a5fd56d418340a78a2e9c030cc468c8a8a8a188d5d9ffc9ee8dce6593` (`troika_modem_plmn=vivo`)
  e `modem15-tim` = `75d59d9441442f12862d3be27cbe5f25945ccb8d61b28c127c91afbfbb5bc172`. **`modem15-vivo` testado**
  (log [modem15vivo](logs/2026-12-30-modem15vivo-console.log)): SIM power OFF/ON cause 0; SIM READY(5) →
  `SET_UICC(0)` → appState 1; IMEI Luhn OK; IMEISV 17 dígitos/16 não-zero; `SET_NTW_MODE_MANUAL (72411, RAT 0)`
  foi enviado com o PLMN certo, mas o CP respondeu **cause 0x2 (`GENERIC_FAILURE`)** — provavelmente porque
  ainda estava buscando/acampando 3 s após o rádio ON. Polls: acampou em **72405 (Claro)**, LAC `0x75e1`, cell
  `0x00abc9fa`, −87 dBm/3 barras, **CS 3/PS 0**; 76 frames/0 ruins/31 indicações/87 IRQ.
- **`modem16-vivo` (seleção manual depois do primeiro poll):** imagem
  `8ef37f25f22cd7291af97e3d19bf5461155c620359734c990a28a32e9a3ed5fd`, log
  [modem16vivo](logs/2026-12-30-modem16vivo-console.log). SIM power OFF/ON cause 0; SIM READY(5) →
  `SET_UICC(0)` → appState 1; IMEI Luhn OK; IMEISV 17 dígitos/16 não-zero; após o 1º poll (já acampado em
  72405/Claro, LAC `0x75e1`, cell `0xab76ac`), `SET_NTW_MODE_MANUAL (72411, RAT 0)` respondeu **cause 0x2
  (`GENERIC_FAILURE`)**. Polls seguintes em Claro 72405 (LAC `0x75e1`, cell `0xab2dba`, −93 dBm/3 barras),
  **CS 3/PS 0**; 87 frames/0 ruins/34 indicações/96 IRQ. O `modem16-tim` não foi testado.

**Pistas novas (offline, 2026-12-30 03:00–04:15):**
- **Reject cause da rede é 0:** os getters `ProtocolNetVoiceRegStateAdapter::GetRejectCause` leem `data[1]` do
  `GET_CS_REG_STATE` (`0x700`), e no `modem16-vivo` esse byte é **0** (o `GET_PS_REG_STATE` `0x701` também tem
  `data[1]=0`). Ou seja, não há causa de rejeição da rede (PLMN not allowed, IMSI unknown, illegal ME…); o
  `REG_DENIED` com causa 0 é o CP dizendo que **não tentou/recusou internamente** — compatível com
  “SIM inválido/`StartFullService=false`”, não com rejeição do HLR.
- **RAW RX e CPLOG (`EXYNOS_CH_ID_CPLOG = 81`, `umts_dm0`):** o anel `raw_rx` (`ipc_map[8]`/`[9]`, 2 MB em
  `+0x200000`) usa o mesmo cabeçalho EXYNOS de 12 bytes do FMT. O canal **0x51** carrega o log de debug do CP
  (`DBT`/`[SIT_0_NET] …`, a mesma tabela de strings `IMEI Certi OK/fail, start type %d`,
  `SIM IMSI Invalid`, etc.). O driver agora drena o RAW RX (`raw_pump_rx`: valida `sync 0xABCD`, `len`, avança
  `raw_rx_tail`), conta os quadros e mostra o CPLOG: os 3 primeiros payloads inteiros (até 1 KB, hex) e, nos
  quadros seguintes, só os runs de texto ASCII que citam `IMEI/SIM/PLMN/REG/START/CERT/SERVICE/DENIED/REJECT/…`
  (até 160 linhas), para pegar o `IMEI Certi` mesmo que ele venha depois de muitos quadros de boot. O
  `modem20` trocou o limite antigo de 12 quadros por esse filtro; o `modem21` (abaixo) mudou o default do
  `ActivationStatus` para 1 (ACTIVATE).
  O primeiro teste com esse código (`modem17-raw`, 02:46) travou no **primeiro quadro CPLOG** por um estouro de
  pilha nosso (`text[97]` para payload de até 160 B); corrigido para `sample[1024]`/`text[301]` e runs de texto.
  O `modem17-raw` também mostrou que o CP já manda CPLOG **sem** comando de start nosso (o crash aconteceu no
  ramo `ch == 0x51` logo após `radio power OFF`). O teste válido ficou pendente porque fairplay e wifi-bt
  mantiveram a serial ocupada.
- **`SET_AP_SYSTEM_TIME` (`0x0949`):** `ProtocolMiscBuilder::BuildSetApSystemTime` manda 6 bytes:
  `[ano-1900, mês 0..11, dia, hora, min, seg]` (localtime do AP). O CP valida o certificado de IMEI no *network
  start*; um relógio do CP errado pode fazer o certificado parecer inválido/fora da validade. O driver agora
  manda `SIT_SET_AP_SYSTEM_TIME` com a hora UTC do kernel (`clock_get_calendar_microtime`) **antes de ligar o
  rádio** (`sit_send_time()`), no `modem19-raw`/`-u1`/`-u2`.
- **Poll pós-assinatura:** depois de `SET_UICC_SUBSCRIPTION(0)`, o driver relê `GET_SIM_STATUS` até 8 vezes
  (300 ms) e loga a evolução do `appState`, para saber se o 1 (DETECTED) é transitório ou permanente.
- **Imagens compiladas (sem teste até o fechamento desta rodada):** `xnu-troika-modem19-raw.img` =
  `097bae8aa48d7d4ab2d005906ebef8a5eea19a71e760313725b7611b0bf5667a` (UICC 0),
  `xnu-troika-modem19-raw-u2.img` =
  `29558ff19101fc9ec1b9ca561cbb5459614a23d48103f9b71b47aebe54afa4cf` (`troika_modem_uicc=2`, skip) e
  `xnu-troika-modem19-raw-u1.img` =
  `ac67a8361be3e9be60f2b2e3bf59113ced9ad8a285fc2a6314985dac47415dac` (`=1`, deactivate). Um runner automático
  espera 60 s sem fairplay/wifi-bt/leitores para rodar u0 e u2 assim que a serial liberar.
- **Bug do `ActivationStatus` — provável causa do “SIM inválido”:** o handler `SetUiccHandler` loga
  `Slot(%d), AppIndex(%d), SubscriptionType(%d), ActivationStatus(%d)` e `BuildSetUicc` manda **só o quarto
  campo, `ActivationStatus`**. No `IRadio` 1.0 (`types.hal`),
  `enum UiccSubActStatus : int32_t { DEACTIVATE, ACTIVATE }`: **0 = DEACTIVATE, 1 = ACTIVATE**. O driver vinha
  mandando **0 (deactivate)** por padrão; é isso que explica o `appState` cair de **5 READY → 1 DETECTED**
  depois do `SET_UICC`, o CP acampar em qualquer PLMN, o `REG_DENIED` com reject cause 0 e a seleção manual
  responder `GENERIC_FAILURE`. Os testes antigos com `1` (`cp3q`, `modem9-u1`) usaram o fluxo velho
  (rádio/config/`0x704`), não valem como conclusão. O default do driver agora é **1 (ACTIVATE)**.
  Imagens novas (compiladas, **sem teste**): `xnu-troika-modem21-raw.img` =
  `a3c25995abeecd720b3c1be8f83a7e9a2bf6cd55ac4b0f10d92b74626cc825a0` (default: ACTIVATE + CPLOG + poll
  pós-assinatura + `SET_AP_SYSTEM_TIME`) e `xnu-troika-modem21-raw-u2.img` =
  `23f776d434015c0b9c92f1b7ad14a83c8e56dc8d3d2d8565820d2c95dbf3c7b9` (`troika_modem_uicc=2`, skip). O runner
  automático espera 60 s sem fairplay/wifi-bt/leitores e roda as duas em sequência.
- **`modem22`** (`43426075bd761bb539d6c0f87e32c9c9eff21fc1acc6e85f3e988fa3c22a10fe`) e **`-u2`**
  (`18b95efee53b81d1c698bf90457c15be81360115a66c69b418316b690971a1cb`) acrescentam o **reject cause de CS e
  de PS** (`data[1]` de `0x700`/`0x701`, conforme `ProtocolNetVoiceRegStateAdapter::GetRejectCause` e
  `ProtocolNetDataRegStateAdapter::GetRejectCause`) no log do poll; são as imagens na fila do aparelho.
- **`modem23`** (`8088d4497a892642973271815ddf3998840a868388f48fda333491eefc06055f`) e **`-u2`**
  (`394e6f3c56883510e70b84154ed1a8809cab986c870a1669fbcb738947dc9cf9`): imagens finais na fila, geradas do
  kernel atual com ActivationStatus=1, CPLOG filtrado, `SET_AP_SYSTEM_TIME`, poll pós-assinatura, reject cause
  de CS/PS e o caminho de dados en1/PDP inerte.
- **`modem24`** (`f1889ccb24888c0d235256e7bf2869149ba87e06bee472de8383da6478904890`) e **`-u2`**
  (`8e75c8d416276e405c93a85a8427fc0fcd04f26c6d35f2f6ef5f294289392576`): o `sit_data_probe` agora só roda
  quando o CS/PS registra (`cellular_registered` ou `sit_ps_state` 1/5) e loga o response inteiro de
  `SETUP_DATA_CALL` (até 256 B) e de `GET_DATA_CALL_LIST` (até 320 B), para decodificar IP/máscara/gateway/DNS
  na primeira sessão ativa. São as imagens na fila.
- **`modem25`** (`ec8c9e94ef549efa961131e482667979b8cfdb2e805e94aa2f3d1d769f5f6273`) e **`-u2`**
  (`b117d9cc5db7f5620f2ef2443c605647ae4f063353e5cf7258e97f04eb4f63b0`): acrescentam o envio de SMS por
  `troika_modem_sms=<PDU hex>` depois do registro e o log das indicações de chamada/SMS; são as imagens na fila.
- **`modem26`** (`df692083aecc6b324279d210f57fc7a388539b0c5ce654aa228370dbb044c903`) e **`-u2`**
  (`d29da5a8f8e0269809e38c845657aaa8832589ee012fcb28eb001f03742fdc73`): depois do primeiro probe de dados, um
  `sit_data_poll` relê `GET_DATA_CALL_LIST` (`0x602`) a cada 4 polls, logando o payload inteiro quando o
  tamanho muda (a sessão pode ativar alguns segundos depois do `SETUP_DATA_CALL`); são as imagens na fila.
- **Teste de isolamento (2026-12-30 07:33–07:38, feito com autorização do usuário):**
  `modem26-raw` (UICC 1) e `modem26-raw-u2` (skip) **não acamparam**: CS 0, PS 0, RAT 0, operador `-`, sinal 0,
  23 indicações; `SET_AP_SYSTEM_TIME` respondeu **cause 0x16 (`RCM_E_UNDEFINED_CMD`)** e `appState` ficou 5
  (READY) depois do `SET_UICC(1)`/skip. `modem27-raw-u1` (`b7ea64ed…`, UICC 1 **sem** `SET_AP_SYSTEM_TIME`)
  também não acampou (CS 0/RAT 0): o tempo não é o culpado. `modem27-raw-u0` (`5ecb78bb…`, UICC 0 sem tempo)
  **acampou**: CS 3 (cause 0), PS 0, RAT 3 (radio 5), LAC `0x75e1`, cell `0xab76ac`, Claro 72405, −85 dBm
  4 barras, `appState` 1 (detected) em 8 leituras pós-assinatura, 87 frames/0 ruins, 30 indicações, 78 IRQ.
  `modem28-raw` (`91d2c524…`, UICC 0 **com** `SET_AP_SYSTEM_TIME`): `SET_AP_SYSTEM_TIME ... cause 0x16`,
  acampou igual (CS 3, RAT 3, Claro 72405, −85 dBm 4 barras, 88 frames/0 ruins/30 indicações/79 IRQ) — o
  `SET_AP_SYSTEM_TIME` não muda o camp. **Conclusão:** `ActivationStatus=1` (ACTIVATE) **desliga o camp**
  (CS 0/RAT 0), `ActivationStatus=0` (DEACTIVATE) é o único que mantém o rádio acampando (CS 3/PS 0,
  `REG_DENIED` causa 0); o CP não está tratando o SIM como inválido por causa do valor 0 — o `appState` 1 é
  consequência, não causa. Logs: [modem26raw](logs/2026-12-30-modem26raw-console.log),
  [u2](logs/2026-12-30-modem26rawu2-console.log), [u1](logs/2026-12-30-modem27rawu1-console.log),
  [u0](logs/2026-12-30-modem27rawu0-console.log), [m28](logs/2026-12-30-modem28raw-console.log). O
  `SET_AP_SYSTEM_TIME` virou o switch `troika_modem_time=1` (padrão **off**).
- **SDM/CPLOG FUNCIONANDO (2026-12-30 08:26–08:31):** o CP só fala no canal RAW `0x51` (`EXYNOS_CH_ID_CPLOG`,
  `umts_dm0`) depois de uma sessão SDM iniciada pelo AP. O driver ganhou `troika_modem_sdm=1`: após o rádio ON
  envia pelo `raw_tx` canal `0x51` a sequência de start do SCAT (`sdmcmd.py`/`samsungparser.py`): quadros
  `7F <len1:u16 LE> 00 <len2:u16 LE> <stamp> a0 <group> <cmd> <ts:u32> <payload> 7E` com
  `len2 = 3+5+payload+2`, `len1 = len2+3`; `CONTROL_START` (group 0, cmd 0) com magic `0x41414141` big-endian,
  `CHANGE_UPDATE_PERIOD` (0x06, payload `05`), `ITEM_SELECT` 0x10/0x20/0x30/0x40/0x44 (`ff` = tudo) e
  `ITEM_REFRESH` 0x12/0x22/0x32/0x42/0x46 (`ff`). **Resultado (`modem29-sdm`, `2a669c56…`; `modem30-sdm`,
  `09f03ee6…`):** o CP respondeu `CONTROL_START_RESPONSE` (`7f 68 00 00 65 00 00 00 a1 00 01 …`, group 0 cmd 1)
  e passou a mandar **~800–2000 quadros CPLOG/s (~1,5–3,3 MB em 85 s)**, 0 quadros ruins; os headers dos
  registros são `a1 <group> <cmd>` (ex.: `a1 05 10` = TRACE_DATA/0x10; `a1 00 01` = start response);
  aparecem os logs `NS_SERVICE_IND`, `NS_NETWORK_REGISTRATION_NTF`, `NS_NETWORK_REGISTRATION_GET_RSP` (repetido
  a cada ~1 s), `NS_PLMN_SELECT_MODE_GET_RSP`, `EF_UPLMNwACT`, `EF_PLMNsel`, `USIM_CARD_PRESENT`, `USIM_SUCCESS`,
  `LibVer`/`Jun 24 2021 11:50:49`/`S337AP_MOTOONE_SGCS_QB43733137`. Logs:
  [modem29sdm](logs/2026-12-30-modem29sdm-console.log), [modem30sdm](logs/2026-12-30-modem30sdm-console.log).
  O texto PSS/DBT (`| … <== …`) aparece em payloads SDM; para achar `IMEI Certi`, `StartFullService` e o
  *start type*, o próximo passo é **decodificar os registros SDM offline** (SCAT: `sdmcmd.py`, `sdmlteparser.py`,
  `sdmcommonparser.py`) e/ou selecionar itens específicos (LTE NAS/EMM `0x5A`, RRC OTA `0x52`, COMMON
  SIGNALING `0x03`, COMMON BASIC `0x00`) em vez de `0xff`; o `modem30` mostrou que o texto ASCII puro dos
  primeiros 256 B é majoritariamente binário. `troika_modem_sdm` está nos catálogos (656 args).
- **DBT decodificado — CAUSA DO `REG_DENIED` ACHADA (2026-12-30 16:33–16:35, `modem38-sdm`,
  `998150b4cb3bb170…`, `troika_modem_uicc=0 troika_modem_sdm=1 troika_modem_time=1`, 534 frames DBT, log
  [modem38sdm](logs/2026-12-30-modem38sdm-console.log)):** o decoder offline (ponteiros DBT contra o MAIN de
  `modem_b.img`, `0x40010000`) lê o log PSS. O CP acampou (Claro 72405, LAC `0x75e1`, cell `0xabc9fa`, −91/−93
  dBm, CS 3/PS 0, 2056 quadros CPLOG/2,6 MB) e o log diz o porquê:
  - `[256] Plmn State = MM_ON_ANY_PLMN`; `[256] mm_State -> MM_IDLE MM Service State -> MM_PLMN_SEARCH
    **MM Update Status -> MM_NO_IMSI** in mm_CheckRecoveryFromLossOfCoverage`; `[267] [I]PlmnState :
    **PLMN_TRY_ANY_PLMN**`; `[256] Plmn State = MM_ON_ANY_PLMN`;
  - `[257] mm_GmmRegistrationStatusCause -> MM_LIMITED_SERVICE_STAT_CAUSE`; `[261] GmmServiceState =
    GMM_LIMITED_SERVICE`, `GmmState = GMM_NULL`, `PMM_DETACHED`; `[268] mm_ServiceState =
    MM_LIMITED_SERVICE_AVAILABLE`; `[268] CELL DB FLAG: MM_CAMPED_FOR_EMERGENCY_SERVICES_FLAG -> TRUE`;
  - `[263] Avoid sending status update to USAT as Stack is in Limited Service. **NsStartupFullService = 0**`;
    `[354/410/412/495] NS STATE: StackState(1), StackModuleState(7), **SimState(3)**`;
  - `[407] [SIT_0_INFO] [SIM] InitCompleted(1), SimPresent(1), ApplCoverage(4), SimType(2:USIM), CardType(1)`;
    `[408] [SIT_0_NET] Rx Network Registration RSP(Act=0x4:UMTS, ServiceDomain=2:CIRCUIT, RegStatus=4:DENIED,
    RejectCause=0x0)`; `Lac=75E1, Tac=FFFE`; `PLMN : HEX=27-F4-50`; `[407] CSReg(3:DENIED)`.
  - **Leitura:** o SIM é inicializado e lido pelo SIT, mas o **MM não tem o IMSI** (`MM_NO_IMSI`) — o USIM não
    passou o IMSI ao MM/NS, então o CP entra em **Limited Service/Emergency** e `PLMN_TRY_ANY_PLMN` (por isso
    acampa em qualquer PLMN e responde `REG_DENIED` com reject cause 0). Antes (`modem37`, início do log) já
    havia `[SIT_1_INFO] [ETC] ... **IMEI Certi(2)**` (fail) e `[SIT_0_NET] PLMN : HEX=FF-FF-FF is invalid`.
    Falta descobrir **por que** o MM/NS não recebe o IMSI do USIM (mensagem `NS_SIM_INFO`/SIM read do SIT ao
    NS, `SimState(3)` é qual estado?, `InitCompleted(1)` × `SimState(3)`), e por que `IMEI Certi(2)`; a captura
    `modem38` alcançou os frames 41–515 (o pós-rádio ON já está no log decodificado).
- **DBT desde o início do `sit_start` + hipóteses dos perfis do operador e do ciclo do SIM (2026-12-30 16:41–21:40,
  `modem39`–`modem48`; logs [39sdm](logs/2026-12-30-modem39sdm-console.log),
  [40sdm](logs/2026-12-30-modem40sdm-console.log), [41sdm](logs/2026-12-30-modem41sdm-console.log),
  [42sdm](logs/2026-12-30-modem42sdm-console.log), [43sdm](logs/2026-12-30-modem43sdm-console.log),
  [44u1w](logs/2026-12-30-modem44u1w-console.log), [45u1long](logs/2026-12-30-modem45u1long-console.log),
  [46sim1](logs/2026-12-30-modem46sim1-console.log), [47u0sim1](logs/2026-12-30-modem47u0sim1-console.log),
  [48profile](logs/2026-12-30-modem48profile-console.log)):** o `troika_modem_sdm=2` passou a abrir o SDM antes do
  `sit_start` e o dump DBT a cobrir o `sit_start` inteiro (`sdm_dump` só liga no poll 1). O que os DBTs
  decodificados mostraram:
  - **`SimState(4)` (SIM Ready, frame 294) → `SimState(2)` (frame ~782/819/867/825)** em todos os fluxos, e logo
    depois `UICC_DEACTIVATION`, `[USIM_0] SIM Absent ind to NS` e `SIM_ABSENT_IND`; depois o NS volta a
    `SimState 2=>4`. A queda **não** é do power-cycle do SIM (`SET_SIM_CARD_POWER` OFF/ON): no `modem46`/`modem47`
    (`troika_modem_sim=1`, sem power-cycle e sem slot map) o `SimState(2)` acontece igual, **antes** do
    `GET_SIM_STATUS` (frame 932) e durante o settle do rádio OFF (`SET_RADIO_POWER` OFF no frame 257/652).
  - **`uicc=1` (ACTIVATE) mantém `appState 5 (READY)` após a assinatura**, mas o rádio **não acampa**:
    `modem42`/`modem44` (RAT 9 e RAT 2) ficam CS 0/RAT 0; no `modem42` o CP inicia busca LTE (banda 28) e falha
    71× no decode dos SIBs (`LTERRC_ASN_DECODE_FAIL` → `LTE_CELL_BARRED`); no `modem46` (uicc=1, sem
    power-cycle) o rádio ficou `STOPPED`. **`uicc=0` (DEACTIVATE) acampa** (CS 3, TIM 72402 no `modem47`,
    LAC 0xcbd1, −93 dBm) mas o `appState` cai para 1 (`detected`).
  - `uicc=2` (skip) com SDM antecipado (`modem41`): o NS não tem `NS_SIM`/`SimState` nenhum e o rádio não acampa
    (CS 0).
  - **Hipótese 1 (perfis de operadora no layout do RIL, como no Pixel 9):** comparado o `libsitril.so` do
    aparelho (`/tmp/modem-research/ris/lib64/libsitril.so`) com o nosso cliente: `0x0603`
    (`BuildSetInitialAttachApn`+`FillApnInfo`) confere (cid, 14, APN `internet` em `data[4..]`, auth 0, proto
    1/1, par attach 1/1, resto zero); o `0x0600` (`SETUP_DATA_CALL`) mandava `setup[3]=1` (tipo de APN) e o RIL
    manda **0** para APN `default` (`GetProtocolApnType` com profile -1) — corrigido. O **`0x0613`
    (`SET_DATA_PROFILE`)** — o que o Android manda com os perfis — **não era enviado**; implementado
    (`troika_modem_profile=1`) no layout do `BuildSetDataProfile`/`prepareSetDataProfileRequest` (234 B de dados:
    profileId `0..3`, APN 100 em `4..103`, protocolo/roaming/auth `105..107`, user/pass `108..206`, 300/1023,
    enabled, bitmap de tipos, bearer). **Teste `modem48`** (`troika_modem_profile=1`, uicc=0, profile 1
    `internet` IP): o CP aceitou o `0x0613` (**cause 0**) e o attach APN (cause 0), mas o resultado não mudou —
    CS 3/PS 0, TIM 72402, e o DBT repetiu `SimState(4)`→`SimState(2)`/`SIM_ABSENT_IND` sem `LTERRC_ASN_DECODE_FAIL`.
    Ou seja: um perfil default sozinho **não** destrava; a lista completa de perfis do Android (vários por PLMN,
    tipos default/ims/mms, ids específicos) ainda é uma hipótese aberta, mas o `SimState` caindo antes do attach
    aponta para SIM/NS (hipótese 2) e RFS/NV (hipótese 3).
  - **Hipótese 2 (ordem/tempo do UICC):** só a variante "manter o SIM do boot" (`troika_modem_sim=1`) foi testada
    no aparelho (`modem46`/`modem47`); as três sequências do plano (assinatura antes do rádio, rádio antes da
    assinatura, assinatura esperando o evento de SIM pronto) **não** foram testadas.
  - **Hipótese 3 (NV/RFS):** não testada.
  - **Offline (2026-12-30 18:31–19:00, não no aparelho):** portados `hakios.cell_pdp.c/.h` (do Scion; `pdp_ip0`
    ponto-a-ponto, MTU 1400, fila 64, orçamento, `SIOCAIFADDR`/`RTM_ADD`) e ligados no `hakios.troika_cell.c`
    (o `en1`/ARP/DHCP provisório saiu) e `hakios_troika_cell_drain()` no loop do modem; `celld.c` (adaptação do
    `scion-celld`, sintaxe MIT-0) lê `kern.hakios.cellular_{data,ip,gateway,dns,mtu,up,registered,bars,dbm,radio}`
    e publica `State:/Network/Service/<id>/{IPv4,DNS}` no configd (testado no host em modo `SCION_CELLD_FAKE` +
    `SCION_CELLD_DRY`: publish/withdraw/publish, sem gateway, sem modem; `celld -d`). Kernel compila
    (`BUILD_EXIT:0`); **nada disso rodou no aparelho** — o parse do `GET_DATA_CALL_LIST` ainda não chama
    `hakios_troika_cell_session()` nem preenche `cellular_data/ip/gateway/dns/mtu`, e `cellular_sim/roaming/plmn`
    continuam sem existir.
- **Ordens de ativação e instrumentação RFS implementadas offline (2026-12-30, não no aparelho):** o cliente
  ganhou `troika_modem_order` (padrão `0` = sequência atual, sem mudança de comandos). `=1` manda o
  `SET_UICC_SUBSCRIPTION` (`0x0249`) como primeiro comando SIT, antes de qualquer `SET_RADIO_POWER`, e não o
  repete no ponto usual. `=2` segura a assinatura até depois da ligação do rádio e da espera de 3 s, antes do
  diagnóstico e dos polls. `=3` não manda comando SIT nenhum antes da indicação `0x0210` do SIM ou de um timeout
  de 10 s (a sessão SDM de diagnóstico, quando pedida, já está aberta para o DBT cobrir a espera; a indicação
  pode ter chegado já na drenagem inicial, o que continua sendo antes de qualquer comando). O byte da assinatura
  continua vindo de `troika_modem_uicc`. Cada ordem emite marcadores distintos no log
  (`modem: ORDER<n> MARKER ...`) com o número do quadro RAW e o contador de quadros DBT do instante, para
  alinhar o log do console com o dump DBT offline. As indicações `0x0210` (SIM), `0x0802` (rádio) e `0x0803`
  (rádio pronto) passaram a ser contadas e logadas com o instante desde o início da drenagem inicial, sem logar
  o payload. Para a hipótese 3, só registro e nenhuma resposta: quadro RAW fora dos canais `0x51` (CPLOG) e
  `1..10` (PDP) é contado por canal e logado nas primeiras ocorrências (3 por canal, teto de 64 linhas) com
  canal, sequência, tamanho do payload, fase atual do `sit_start` (`before-radio-off`, `radio-off-settle`,
  `after-subscription`, `after-radio-on`) e os primeiros 8 bytes do payload; a linha periódica de link traz o
  total dos outros canais e o do RFS (`0x29`). Sem fonte conferida para o layout de resposta RFS neste link,
  nenhum protocolo foi inventado e nada é servido ao CP. **Só compila:** o arquivo alterado compilou isolado
  para objeto arm64 contra os cabeçalhos da árvore montada pelo `xnu/apply.sh` e, em 2026-12-30, o kernel
  completo compilou e linkou neste ambiente (`make troika_defconfig && LC_ALL=C make kernel`, com
  `flex`/`bison`/`m4`/`autoconf`/`automake` dos pacotes oficiais do Ubuntu e theos com toolchain Linux e
  `iPhoneOS16.5.sdk`; `hakios-kernel` de 15.769.712 bytes, SHA-256
  `e0d34c19ffc3499c03306bec3839fbbd5ef8c52d602b35ecdd9dd5404dc1a7af` já com o padrão `troika_modem_uicc=0`,
  com o objeto do cliente modem dentro;
  os checks de conjuntos de símbolos de kext falham como já falhavam nesta configuração). Nenhuma imagem foi
  gerada aqui (falta o `boot_stock.img` do aparelho). **Não sabido:** tudo o que depende do
  aparelho, a começar por se alguma ordem muda o `SimState(4 → 2)`.
  - **Divergência código × documento resolvida (decisão do mantenedor, 2026-12-30):** o padrão de
    `troika_modem_uicc` no código era `1` (ACTIVATE), embora a seção de testes descartados abaixo dissesse
    "Default = 0"; os testes recentes passaram `uicc=0` explícito, então o padrão não foi o que rodou. O
    mantenedor decidiu corrigir o padrão para `0` no código, que é o valor que acampa; `=1` e `=2` continuam
    disponíveis por boot-arg para comparação. Resta outra divergência, sem mudança de comportamento:
    `troika_modem_sdm` é booleano no código: qualquer valor
    diferente de zero abre o SDM antes do `sit_start` e liga o dump DBT desde o início, sem a distinção
    `=1`/`=2` que os relatos dos testes `modem39`–`modem48` sugerem; a fila abaixo mantém `=2` só para
    comparar com esses testes.
  - **Fila da sessão única no aparelho (aguardando o mantenedor liberar o aparelho):** imagens geradas onde o
    `boot_stock.img` existir, sempre com `restart_to=fastboot`, boot por RAM (`fastboot boot`), um teste por
    vez, hash SHA-256 da imagem registrado antes de cada boot e log sanitizado guardado em `docs/troika/logs/`
    na sequência dos nomes `modem49`, `modem50`, ... Argumentos comuns a todos os testes:
    `troika_modem=1 troika_modem_sdm=2 restart_to=fastboot`, mais a ordem e o `uicc` de cada linha. A
    instrumentação RFS e o registro das indicações vão ativos em todos, inclusive na linha de base. **Critério
    de parar:** na primeira mudança de sintoma — `SimState` não cair de 4 para 2, `appState 5` mantido com o
    rádio acampado, CS/PS diferente de 3/0 ou `NsStartupFullService=1` — a fila para, o log é guardado e a
    mesma configuração é repetida uma vez para confirmar antes de qualquer conclusão. Se as seis ordens caírem
    do mesmo jeito, a hipótese 2 fica refutada nas três sequências e o passo seguinte é a hipótese 3 com os
    pedidos RAW registrados (quais canais, em qual fase, o que ficou sem resposta), comparando com o que Scion,
    ztOS e s21-modem servem, com referência e licença conferida arquivo a arquivo antes de reaproveitar.
    1. **Linha de base:** `troika_modem_order=0 troika_modem_uicc=0`. Objetivo: repetir o sintoma conhecido
       (`modem47`/`modem48`) já com a instrumentação nova. Evidência esperada: marcadores nenhum, indicações
       `0x0210`/`0x0802`/`0x0803` contadas e cronometradas, linhas `RAW other channel` se o CP pedir algo fora
       de CPLOG/PDP, `SimState(4 → 2)` no DBT e CS 3/PS 0 nos polls.
    2. **Ordem 1, `uicc=1`:** `troika_modem_order=1 troika_modem_uicc=1`. Objetivo: assinatura ACTIVATE antes
       de qualquer comando de rádio. Evidência esperada: marcadores `ORDER1 ... subscription-before-radio-*` e
       `subscription-not-repeated`, causa da assinatura, `appState` depois dela e se o rádio acampa desta vez.
    3. **Ordem 1, `uicc=0`:** `troika_modem_order=1 troika_modem_uicc=0`. Objetivo: a mesma ordem com
       DEACTIVATE, que é o byte que acampa hoje. Evidência esperada: os mesmos marcadores e se o `SimState`
       ainda cai durante o assentamento do rádio desligado.
    4. **Ordem 2, `uicc=1`:** `troika_modem_order=2 troika_modem_uicc=1`. Objetivo: rádio configurado e ligado
       sem assinatura, ACTIVATE só depois dos 3 s. Evidência esperada: marcadores
       `subscription-held-until-radio-on` e `subscription-after-radio-on-*`, e o estado CS/PS antes e depois
       da assinatura nos polls.
    5. **Ordem 2, `uicc=0`:** `troika_modem_order=2 troika_modem_uicc=0`. Objetivo: a mesma ordem com
       DEACTIVATE tardio. Evidência esperada: os mesmos marcadores e se acampar antes da assinatura muda o
       registro.
    6. **Ordem 3, `uicc=1`:** `troika_modem_order=3 troika_modem_uicc=1`. Objetivo: nenhum comando SIT antes
       da indicação `0x0210` (ou 10 s), depois a sequência atual com ACTIVATE. Evidência esperada: marcadores
       `wait-sim-indication-begin` e `wait-sim-indication-seen` ou `wait-sim-indication-timeout-10s`, com o
       instante da indicação desde a drenagem inicial.
    7. **Ordem 3, `uicc=0`:** `troika_modem_order=3 troika_modem_uicc=0`. Objetivo: a mesma espera com
       DEACTIVATE. Evidência esperada: os mesmos marcadores e o comportamento do `SimState` depois da espera.
    8. **Isolamento de SIM (item do mantenedor, em paralelo à fila):** o chip atual em outro aparelho, para
       confirmar que ele registra fora do troika, e outro chip ativo no troika repetindo a linha de base, para
       tirar rede e HLR da equação. Trocar o chip muda uma variável de cada vez: o resultado entra como
       evidência separada, sem misturar com as ordens acima.
  - **Sessão única executada em parte (2026-12-30/31, visto no aparelho):** a fila parou na primeira
    mudança de sintoma, como manda o critério, e as ordens 2 e 3 **não** foram testadas. Kernel compilado
    no desktop a partir de `614386e` (`hakios-kernel` de 15.798.664 bytes, SHA-256
    `c632ce94183f8b051e2302e77db6aec895052319eb770dbf285dd5b3ffb99947`), imagens com
    `troika_modem=1 troika_modem_sdm=2 ufs_native=4 ufs_native_soc=exynos9610 ufs_native_ref_fnv=<local>
    ufs_native_ro=1 usb_gadget=5 restart_to=fastboot`, retorno programado de 160 s, boot só pela RAM, um
    teste por vez, hash conferido nos dois lados antes de cada boot e captura USB desde o início. As
    tentativas `modem49`–`modem52` foram inválidas e não contam como teste da fila: faltavam os argumentos
    de UFS e depois o valor local do `ref_fnv`, o CP não subiu (`modem partition not read`) e a fila foi
    refeita a partir do `modem53`. Logs sanitizados:
    [53base](logs/2026-12-31-modem53base-console.log),
    [54o1u1](logs/2026-12-31-modem54o1u1-console.log),
    [55o1u0](logs/2026-12-31-modem55o1u0-console.log) e
    [60o1u0confirm](logs/2026-12-31-modem60o1u0confirm-console.log).
    - **Linha de base `modem53`** (`order=0 uicc=0`, imagem
      `c14470cbd1ab049810164e919b92d00c89901075c12d42501fa6365b6eb7798b`): sintoma conhecido reproduzido.
      `appState 5 (READY)` antes da assinatura e `appState 1 (detected)` em todas as leituras depois dela;
      polls CS 3/PS 0, RAT 3, TIM `72402`, −97 dBm. Sem registro.
    - **Ordem 1 com `uicc=1`, `modem54`** (imagem
      `f728ed86cbd0ffcd482398a1207a3ac27d51493d2d146bdb4c5b1d4aa568b246`): marcadores
      `subscription-before-radio-begin/done` e `subscription-not-repeated`; `appState 5 (READY)` mantido
      depois da assinatura, mas CS 0/PS 0 e RAT 0 em todos os polls, sem acampamento, como no `uicc=1` da
      ordem atual.
    - **Ordem 1 com `uicc=0`, `modem55`** (imagem
      `d6224488fe7791906a0b913e728d6c53c25b4428a99a4c1fc70269e9123e8079`): **mudança de sintoma**.
      `appState 5 (READY)` mantido depois da assinatura, diferente da linha de base, mas CS 0/PS 0 e RAT 0
      em todos os polls: o rádio deixou de acampar, diferente da linha de base com o mesmo `uicc=0`. A fila
      parou aqui pelo critério.
    - **Confirmação `modem60`**, mesma imagem do `modem55`: reproduziu os dois lados da mudança,
      `appState 5 (READY)` mantido e CS 0/PS 0/RAT 0 em todos os polls.
    - **Hipótese 3, primeira evidência:** nos quatro testes válidos o CP fez exatamente 3 pedidos no canal
      RAW `0x29` (RFS), todos sem resposta e idênticos entre configurações: um de 36 bytes na fase
      `before-radio-off` (cabeçalho `040000001c000000`) e dois na fase `radio-off-settle`, de 12 bytes
      (`0700010004000000`) e 24 bytes (`0600020010000000`). Nenhum outro canal fora de CPLOG/PDP apareceu;
      a linha de link fecha em `other channels 3 frames (RFS 0x29: 3)`.
    - **Leitura:** mandar a assinatura antes de qualquer comando de rádio mantém o SIM em READY com os dois
      bytes de `uicc`, mas nessa ordem o rádio não acampa com nenhum dos dois. O portão da fase 1 não
      fechou: não houve CS/PS registrados em nenhum teste, e o `NsStartupFullService` não foi lido do DBT
      decodificado nesta sessão, portanto continua não sabido. O que isso abre, sem avançar de fase:
      decodificar o DBT dos `modem55`/`modem60` para ver `SimState` e `NsStartupFullService` com o SIM
      READY; testar as ordens 2 e 3 que a parada deixou pendentes; e comparar os 3 pedidos RFS acima com o
      que Scion, ztOS e s21-modem servem, com referência e licença conferida arquivo a arquivo, antes de
      responder qualquer um. O isolamento de SIM continua item do mantenedor, em paralelo.
  - **Análise offline da sessão (2026-12-31, sem aparelho): a ordem 1 não aplicou assinatura nenhuma.** Nos
    `modem54`/`55`/`60` a assinatura antecipada foi **recusada com causa `0xb`** nos dois bytes de `uicc`, e
    `0xb` é `RCM_E_SIM_ABSENT` pela tabela `rcmErrorToString` do `libsitril.so` (a mesma causa dos testes sem
    chip `cp3j` acima). Como a ordem 1 não repete a assinatura no ponto usual, o efeito líquido foi o de pular
    a assinatura, igual ao `uicc=2` do `modem41`: SIM em READY porque nada mexeu nele, e rádio sem acampar
    porque a assinatura nunca foi aceita. Na linha de base `modem53` a assinatura no ponto usual teve causa 0
    e o `appState` caiu de 5 para 1, com acampamento CS 3/PS 0. Também difere o estado do rádio antes do
    desligamento: estado 10 nos três testes da ordem 1, estado 1 na linha de base; o significado do estado 10
    não está documentado aqui e fica não sabido. Portanto a hipótese 2 não foi refutada nem confirmada pela
    ordem 1: o que ela provou é que mandar a assinatura antes de qualquer comando de rádio é cedo demais para
    o CP, que ainda vê o SIM como ausente nesse instante.
  - **DBT dos `modem53`/`54`/`55`/`60`: `SimState` e `NsStartupFullService` continuam não sabidos, com prova
    do porquê.** Os registros DBT carregam um ponteiro `dbt_addr` para a string de formato dentro da imagem
    MAIN do CP (`0x40010000`), e essa imagem é material do fabricante e não está neste repositório, portanto
    sem ela nenhum registro ganha nome. Além disso, a sanitização que preparou os logs para o repositório
    público substituiu sequências de dez ou mais dígitos por `REDACTED_DIGITS`, e o hex contínuo do dump é
    cheio delas: dos cerca de 9.600 trechos de hex de cada log, só 99 a 282 sobreviveram inteiros, com cerca
    de 28 mil redações dentro do hex por log, e os deslocamentos se perderam. O analisador novo
    `core/tools/troika-dbt.py`, com teste sobre os logs reais em `core/tools/troika-dbt-test.py`, conta quadros
    e bytes por marco do console e extrai candidatos a ponteiro só dos trechos inteiros, dizendo explicitamente
    o que não sabe; ele contou 1.052 quadros DBT no `modem53`, 1.058 no `54`, 1.102 no `55` e 1.058 no `60`.
    Como a sobrevivência de um trecho depende das sequências de dígitos que a sanitização comeu, ponteiro
    ausente nessa comparação não prova que o CP não registrou. Para a próxima sessão o dump DBT passou a sair
    com um espaço a cada quatro bytes, que a sanitização não come, e o teste do analisador prova que o hex
    espaçado sobrevive inteiro.
  - **Ordem 4 implementada offline (só compila):** `troika_modem_order=4` é a ordem 1 com a assinatura
    recusada repetida no ponto usual, com marcadores `subscription-retry-begin/done`; se a antecipada for
    aceita, não repete. É a variante que a análise justifica, porque separa o efeito de tentar cedo do efeito
    de nunca aplicar. O kernel completo compilou e linkou neste ambiente com a ordem 4 e o dump espaçado
    (`hakios-kernel` de 15.769.712 bytes, SHA-256
    `8685e29c818663896b6417af515bf7bedc976e8d919a4f5977acba3e308b8bb5`); nenhuma imagem foi gerada aqui,
    porque falta o `boot_stock.img`. Nada disso rodou no aparelho.
  - **Hipótese 3 contra as fontes: nenhuma cobre o formato do canal `0x29`, e nenhum código de resposta
    entrou.** Os três pedidos se decompõem aritmeticamente como comando `u16`, identificador `u16` crescente
    (0, 1, 2) e comprimento do corpo `u32`: comando 4 com corpo de 28 bytes em 36, comando 7 com corpo de 4
    em 12 e comando 6 com corpo de 16 em 24. Essa leitura é hipótese aritmética, não formato documentado. O
    que as fontes servem, com licença conferida arquivo a arquivo, é outro formato: cabeçalho de 6 bytes com
    comprimento total `u32`, comando `u8` e identificador `u8`, no canal RFS 245. Nesse formato os pedidos do
    troika teriam comprimentos totais 4, 65543 e 131078, contra os tamanhos reais 36, 12 e 24, o que prova o
    não casamento. Scion (Galaxy S9; obrigado ao projeto Scion e ao HakiOS) responde leitura e escrita de NV
    (`0x01`/`0x02`) e abertura de arquivo com ENOENT (`0x11`) no canal 245, com `SPDX-License-Identifier:
    MIT-0` nos arquivos do RFS, embora o `LICENSE` do repositório declare `drivers/` sob APSL-2.0 e o
    `LICENSING.md` diga que as primeiras linhas de cada arquivo mandam. ztOS (Galaxy S9 mainline; obrigado ao
    tenkuma e a Ometh Abeyrathne) responde escrita de NV, abertura com ENOENT e fechamento com EBADF no canal
    `0xf5`, com `LICENSE` GPL-3.0 na raiz e o documento do modem sem cabeçalho de licença próprio, portanto
    ambíguo arquivo a arquivo. s21-modem (Exynos 2100; obrigado ao PhialsBasement e ao SalaniLeo pela issue)
    responde só leitura e escrita de NV no canal 245, com `LICENSE` GPL-2.0 na raiz e `src/rfsd.py` sem
    cabeçalho próprio. libsamsung-ipc do Replicant (obrigado ao Replicant e a Paul Kocialkowski) define só
    leitura e escrita de item de NV sobre o mesmo cabeçalho de 6 bytes, com GPL-2.0-or-later nos cabeçalhos
    conferidos. A tabela completa de comandos `0x01` a `0x17` desse formato, incluindo comandos sem tratador
    que não recebem resposta, está documentada publicamente a partir de análise do RIL de fábrica de outra
    geração, mas os nomes clássicos não combinam com os corpos daqui: fechamento clássico tem pedido de 10
    bytes, não 24, e envio de arquivo clássico passa de mil bytes, não 12. A geração do canal RAW 41/`0x29`,
    a mesma numeração do troika, é a dos Pixel com modem Shannon, onde quem serve o `umts_rfs0` é um daemon
    `rfsd` separado do fabricante e o `libsitril.so` fica só com o canal FMT, segundo a pesquisa pública do
    omamobile (obrigado ao projeto e a Derek Ross; arquivo de pesquisa MIT, `LICENSE` MIT na raiz); o formato
    interno dos quadros desse daemon não está documentado nas fontes achadas. Conclusão: servir resposta agora
    seria inventar protocolo, então nada é respondido; o desenho que falta é a fonte do formato de 8 bytes ou
    observação própria do corpo dos pedidos, e o corpo continua fora do log por poder carregar dado de NV.
  - **Fila da próxima sessão curta no aparelho (aguardando a trava, sem adquirir nesta rodada):** um teste
    por vez, `fastboot boot` só pela RAM, nenhuma partição escrita, nunca Android, imagem gerada onde o
    `boot_stock.img` existir com
    `core/devices/troika/mkimage.sh -b boot_stock.img -s 160 -o <imagem> troika_modem=1 troika_modem_sdm=2
    ufs_native=4 ufs_native_soc=exynos9610 ufs_native_ref_fnv=<local> ufs_native_ro=1 usb_gadget=5
    restart_to=fastboot troika_modem_order=<n> troika_modem_uicc=<b>`, hash SHA-256 registrado antes de cada
    boot e conferido nos dois lados, captura desde o início, log sanitizado na sequência a partir de
    `modem61`, trava `/tmp/troika-device-lock` no MacBook adquirida só com a fila pronta e liberada logo após
    o retorno ao fastboot conferido, e no MacBook só a imagem atual da frente e a anterior imediata, com hash
    registrado antes de apagar qualquer outra. **Critério de parar:** na primeira mudança de sintoma em
    relação ao conhecido daquela configuração, a fila para, o log é guardado e a mesma configuração é repetida
    uma vez para confirmar antes de qualquer conclusão. A ordem da fila é esta:
    1. **Ordem 4, `uicc=0`:** objetivo, tentar a assinatura cedo e repeti-la no ponto usual depois da recusa
       `0xb`. Evidência esperada: causa `0xb` na antecipada, marcadores `subscription-retry-*`, causa da
       repetição, `appState` depois dela e se acampa mantendo READY, acampa caindo para 1 como a linha de
       base, ou não acampa.
    2. **Ordem 4, `uicc=1`:** objetivo, a mesma repetição com ACTIVATE. Evidência esperada: as mesmas causas e
       marcadores, e se o ACTIVATE aceito no ponto usual acampa desta vez.
    3. **Ordem 2, `uicc=0`:** objetivo, rádio configurado e ligado sem assinatura, DEACTIVATE só depois dos
       3 s. Evidência esperada: marcadores `subscription-held-until-radio-on` e
       `subscription-after-radio-on-*`, causa, e CS/PS antes e depois da assinatura nos polls.
    4. **Ordem 2, `uicc=1`:** objetivo, a mesma ordem com ACTIVATE tardio. Evidência esperada: os mesmos
       marcadores e se o ACTIVATE depois do rádio ligado acampa e mantém READY.
    5. **Ordem 3, `uicc=0`:** objetivo, nenhum comando SIT antes da indicação `0x0210` ou 10 s, depois a
       sequência atual com DEACTIVATE. Evidência esperada: marcadores `wait-sim-indication-*` com o instante
       da indicação, causa da assinatura e o comportamento do `appState`.
    6. **Ordem 3, `uicc=1`:** objetivo, a mesma espera com ACTIVATE. Evidência esperada: os mesmos marcadores
       e se esperar o evento muda o acampamento com ACTIVATE.
    7. **Isolamento de SIM (item do mantenedor, em paralelo):** o chip atual em outro aparelho e outro chip
       ativo no troika repetindo a linha de base, para tirar rede e HLR da equação, como evidência separada.
  - **Sessão das ordens 4/2/3 no aparelho (2026-12-31, manhã): fila inteira sem mudança de sintoma, portão
    continua aberto.** Seis boots pela RAM, um por vez, trava adquirida e liberada em cada um após retorno ao
    fastboot no slot `b` conferido, hash igual nos dois lados antes de cada boot, nenhuma partição escrita e
    nenhum Android. Ao fim, aparelho liberado em fastboot no slot `b` e sem trava da frente; no MacBook
    ficaram só a imagem atual `modem66` e a anterior `modem64`, removidas as da própria frente `modem61`,
    `63`, `67` e `68`, já superadas e com hash registrado abaixo, liberando cerca de 107 MiB. Logs
    sanitizados em `docs/troika/logs/2026-12-31-modem{61o3u0,67o4u0,68o4u1,63o2u0,64o2u1,66o3u1}-console.log`,
    com o dump DBT espaçado sobrevivendo à sanitização. O defeito achado no caminho: o parse de
    `troika_modem_order` limitava o valor a 3, então a imagem preparada como ordem 4 `uicc=0` rodou ordem 3
    no `modem61`; corrigido no commit `4974185`, kernel recompilado e linkado (SHA-256
    `7f8bfca00c7ba7e9ce24fae3c8a54d1af03f20852bb6d612a0bb9cd33ea1fb8b`) e a ordem 4 refeita como `modem67`/
    `modem68`. Com isso `modem62` e `modem65` não rodaram, porque repetiriam o `modem66` e o `modem61`.
    - `modem61` ordem 3 `uicc=0` (imagem `9bcc749c…`): indicação `0x0210` vista aos 9,4 s, assinatura causa
      0, `appState` 5 para 1, acampou CS 3/PS 0 RAT 3 em 72402 a −95 dBm, sem registro. Igual à linha de base.
    - `modem67` ordem 4 `uicc=0` (imagem `14e9252b…`): antecipada recusada `0xb`, repetição no ponto usual
      causa 0, `appState` 5 para 1, acampou CS 3/PS 0 RAT 3 em 72411 a −93 dBm, sem registro.
    - `modem68` ordem 4 `uicc=1` (imagem `8e8d9a05…`): antecipada recusada `0xb`, repetição causa 0,
      `appState` 5 mantido, CS 0/PS 0 RAT 0 em todos os polls, sem acampamento.
    - `modem63` ordem 2 `uicc=0` (imagem `9ff039c6…`): assinatura segurada até depois do rádio ligado, causa
      0 aos 57,7 s, acampou CS 3/PS 0 RAT 3 em 72411 a −91 dBm, sem registro; não há leitura de `appState`
      depois da assinatura tardia neste desenho.
    - `modem64` ordem 2 `uicc=1` (imagem `f33fa667…`): assinatura tardia causa 0, CS 0/PS 0 RAT 0, sem
      acampamento.
    - `modem66` ordem 3 `uicc=1` (imagem `4be2ae98…`): indicação vista aos 9,4 s, assinatura causa 0,
      `appState` 5 mantido, CS 0/PS 0 RAT 0, sem acampamento.
    - Nos seis testes o CP fez exatamente os mesmos três pedidos RFS no canal `0x29`, sem resposta: 36 bytes
      em `before-radio-off` e 12 e 24 bytes em `radio-off-settle`, cabeçalhos iguais aos da sessão anterior.
      Nenhum outro canal fora de CPLOG e PDP apareceu, e nenhum poll mostrou PS registrado.
    - **Leitura:** a ordem de ativação não é o bloqueio. Com `uicc=0` toda ordem acampa CS 3/PS 0 sem
      registrar e o `appState` cai para 1 quando lido depois da assinatura aceita; com `uicc=1` toda ordem
      mantém READY e não acampa. A hipótese 2 fica refutada nas três ordens que faltavam e na variante de
      repetição: nem assinar cedo com repetição, nem assinar depois do rádio, nem esperar o evento de SIM
      pronto muda o sintoma. O que sobra de pé é a hipótese 3, os três pedidos RFS sem resposta idênticos em
      toda configuração, e o isolamento de SIM do mantenedor. `NsStartupFullService` continua não lido,
      porque o DBT segue sem nomes sem a imagem MAIN do CP; o dump espaçado desta sessão preserva os quadros
      para quando houver fonte de layout. Portão da fase 1 não fechou: nenhum CS/PS registrado.
  - **Análise offline pós-sessão (2026-12-31, sem aparelho): DBT preservado, mas cortado pelo dump.**
    O hex espaçado sobreviveu inteiro nos seis logs (zero redações), mas o dump tinha dois tetos que a
    análise achou: cada quadro era cortado em 720 bytes e o dump parava em 900 quadros, antes dos polls.
    Deduplicando os quadros repetidos da captura serial (135 a 174 por log), cada log tem 900 quadros
    únicos, 461 a 500 deles truncados, e só cerca de 46% dos bytes de payload chegaram ao log. O
    analisador `core/tools/troika-dbt.py` passou a deduplicar por número de quadro e a reportar bytes
    despejados, quadros truncados e duplicatas, com teste sobre os seis logs. Sem a imagem MAIN do CP,
    nenhum registro ganha nome: a correlação de ponteiros candidatos entre os três testes `uicc=0`
    acampados e os três `uicc=1` prontos sem acampar não isolou candidato a `SimState` nem a
    `NsStartupFullService`. São 1.844 ponteiros presentes em todos os seis, nenhum com contagem média
    acima de 10 diferindo mais de três vezes entre os grupos, e os 35 ponteiros só dos `uicc=0` e 4 só
    dos `uicc=1` aparecem uma a quatro vezes por log, dentro do ruído de valores que caem na faixa do
    MAIN sem ser ponteiro, como carimbos de tempo do próprio trace. As strings embutidas nos registros
    são as mesmas nos dois grupos (`USIM_SUCCESS`, `Default_Init` e afins, contagens parecidas).
    Portanto `SimState` e `NsStartupFullService` continuam não sabidos, e nenhum campo é nomeado como
    candidato com essa evidência. Correção para a próxima sessão, só compila: o dump DBT sai com o quadro
    inteiro e teto de 2.000 quadros, e o kernel completo compilou e linkou com ela e com a forma do
    corpo RFS (`hakios-kernel` de 15.786.096 bytes, SHA-256
    `d56fb364c95f6eebfedc39051ac977307601e1f3a803ed8922bb4df8fc8f12b9`).
  - **Hipótese 3, fonte do formato do canal `0x29`: continua sem fonte, e nenhum código de resposta
    entrou.** A pesquisa desta rodada não achou formato documentado do canal RAW 41 nem do daemon `rfsd`
    dos Shannon que case com os três pedidos por tamanho e cabeçalho. O que as fontes públicas provam é o
    formato clássico de 6 bytes já registrado acima, com comandos `0x01` a `0x17` e respostas de
    leitura e escrita de NV, abertura com ENOENT e fechamento com EBADF, que não casa com os corpos de
    28, 4 e 16 bytes daqui. A geração do canal 41 segue sendo a dos Pixel com Shannon, com daemon
    separado do fabricante e formato interno não documentado nas fontes achadas. No próprio repositório,
    o canal `0x29` é o `umts_rfs0` RAW do device tree do troika e o `libsitril.so` registrado aqui só
    cobre o canal FMT. Servir resposta agora seria inventar protocolo. No lugar, a instrumentação passou
    a logar a forma do corpo sem o conteúdo, só compila: tamanho do corpo, quantos bytes imprimíveis,
    quantos zeros, maior sequência imprimível e quantos valores distintos, além do cabeçalho de 8 bytes
    já logado. Um pedido de arquivo com caminho no corpo aparece como quase tudo imprimível com uma
    sequência longa; um pedido de NV binário aparece como pouco imprimível. Nenhum byte do corpo vai
    para o log, porque ele pode carregar dado de NV.
  - **Hipótese 3, rodada paralela A de fontes (2026-12-31, sem aparelho): nenhum formato novo casa, e
    nenhum código de resposta entrou.** Fontes novas conferidas, com licença arquivo a arquivo e
    agradecimento: o device tree público do troika no kernel da LineageOS (obrigado ao projeto
    LineageOS; arquivo `modem-ss360ap-sit-pdata.dtsi` com cabeçalho GPL-2.0) declara o `umts_rfs0` com
    `iod,id = <41>`, formato RAW e `iod,app = "RFS"`, aplicativo distinto do `"RIL"` dos canais
    `umts_ipc0/1`, e a árvore comum do Exynos 9610 só dá dono e permissão ao nó, sem serviço `rfsd`
    nomeado; o dossiê público do CellGuard (obrigado ao sssnake/SetecLabs; arquivo sem cabeçalho de
    licença próprio, portanto só fato citado, nada reaproveitado) mapeia o mesmo canal `0x29` RAW no
    Shannon S5400 dos Pixel e prova o enquadramento SIPC5 do `cpif`: o kernel põe e tira o cabeçalho
    de enlace e o espaço de usuário troca só o payload, o que confirma que os 36, 12 e 24 bytes daqui
    já são payload do RFS, sem cabeçalho de enlace escondido dentro; o kernel público `gs` do AOSP
    (GPL-2.0 nos arquivos do `cpif`) só confirma essa camada, sem formato de payload; e o
    ShannonBaseband do grant-h (obrigado ao autor; MIT só nos arquivos com SPDX) é ferramenta de
    engenharia reversa do firmware, sem formato do canal. Decomposição dos três cabeçalhos contra cada
    candidato, por aritmética: na leitura `u16` comando, `u16` identificador crescente e `u32`
    comprimento do corpo, os três fecham exatos, 4/0/28 em 36, 7/1/4 em 12 e 6/2/16 em 24, mas isso
    segue hipótese aritmética sem fonte. No formato clássico de 6 bytes, comprimento total `u32`,
    comando `u8` e identificador `u8`, os comprimentos lidos seriam 4, 65543 e 131078 contra os
    tamanhos reais 36, 12 e 24: não casa. Os valores de comando 4, 7 e 6 coincidem com os nomes
    clássicos `IPC_RFS_WRITE_FILE`, `IPC_RFS_PUT_FILE` e `IPC_RFS_CLOSE_FILE` da tabela pública do
    Replicant (obrigado ao Replicant e a Paul Kocialkowski), mas os corpos não combinam com esses
    nomes na geração clássica, fechamento com corpo de 16 bytes e envio de arquivo com corpo de 4, e
    a ordem write, put, close sem open antes também não fecha uma sequência de arquivo clássica;
    coincidência de número não é fonte de formato. Como quadro SIT também não casa: o primeiro byte
    seria tipo 4, 7 e 6, fora de pedido, resposta e indicação, e o comprimento no deslocamento do
    SIT não bate com os tamanhos. Descartados nesta rodada: device tree e árvores do troika, dossiê
    do CellGuard, kernel `gs` do AOSP e ShannonBaseband, todos sem payload do canal 41, somados aos
    já descartados Scion, ztOS, s21-modem, libsamsung-ipc e omamobile. A observação seguinte mais
    barata já está implementada e só compila: a forma do corpo sem conteúdo na próxima sessão, que
    separa caminho imprimível de corpo binário e, com isso, pedido de arquivo de pedido de NV, antes
    de qualquer resposta ser desenhada. Sem essa forma e sem fonte do formato de 8 bytes, responder
    continua sendo inventar protocolo.
  - **A queda do `appState` já está isolada pela evidência existente, e a fila seguinte a confirma nas
    mesmas condições.** Com a assinatura pulada (`uicc=2`, `modem41`), o `appState` ficou 5 depois do
    ponto da assinatura e o rádio não acampou. Com ACTIVATE aceito (`uicc=1`), ficou 5 e não acampou.
    Com DEACTIVATE aceito (`uicc=0`), caiu para 1 e acampou sem registrar. Ou seja, a queda de 5 para 1
    é efeito da assinatura DEACTIVATE aceita, não do assentamento do rádio desligado, que é igual nos
    três casos. O que continua sem explicação é o outro lado: por que o estado que acampa é justamente o
    que perde o SIM pronto, e por que o estado pronto nunca acampa.
  - **Fila da próxima sessão curta no aparelho (aguardando a trava, sem adquirir nesta rodada):** um
    teste por vez, `fastboot boot` só pela RAM, nenhuma partição escrita, nunca Android, imagem com a
    receita já registrada acima e `restart_to=fastboot`, hash SHA-256 antes de cada boot e conferido
    nos dois lados, captura desde o início, log sanitizado na sequência a partir de `modem69`, trava
    adquirida só com a fila pronta e liberada logo após o retorno ao fastboot conferido, e no MacBook só
    a imagem atual da frente e a anterior imediata. **Critério de parar:** na primeira mudança de
    sintoma, a fila para, o log é guardado e a mesma configuração é repetida uma vez para confirmar. A
    ordem da fila é esta:
    1. **Ordem 0, `uicc=2`, com `troika_modem_sdm=2`:** objetivo, repetir o pulo da assinatura com o
       dump DBT inteiro e a forma do corpo RFS logada. Evidência esperada: `appState` depois do ponto
       da assinatura, CS/PS/RAT nos polls, os três pedidos RFS com forma do corpo e DBT sem truncamento
       até os polls.
    2. **Ordem 0, `uicc=0`, com `troika_modem_sdm=2`:** objetivo, a linha de base nas mesmas condições
       do item anterior, para a comparação ser só a assinatura. Evidência esperada: causa 0, queda do
       `appState`, acampamento CS 3/PS 0, forma do corpo dos três pedidos e DBT inteiro.
    3. **Ordem 0, `uicc=1`, com `troika_modem_sdm=2`:** objetivo, o ACTIVATE nas mesmas condições.
       Evidência esperada: causa 0, `appState` mantido, sem acampamento, forma do corpo e DBT inteiro.
    4. **Isolamento de SIM (item do mantenedor, em paralelo):** o chip atual em outro aparelho e outro
       chip ativo no troika repetindo a linha de base. É o teste que tira rede e HLR da equação: se o
       outro chip registrar no troika, o bloqueio segue o chip; se não registrar, o bloqueio está no CP
       ou na nossa sequência, e a hipótese 3 vira a principal.
- **Sequência de registro comparada com o Android (offline, 2026-12-31, sem aparelho):** comparação comando a
  comando do nosso `sit_start` (ordem 0, `core/drivers/modem/hakios.troika_modem.c`) com a sequência que o
  Android de fábrica manda, reconstruída das fontes abaixo. Não é captura do Android neste aparelho: onde a
  fonte é o framework, o comando SIT correspondente é o que o `libsitril.so` do aparelho tem builder para
  mandar, e a ordem entre camadas é a do framework, não uma ordem de fio provada. Hipóteses 1 (perfil/APN) e
  2 (ordem de ativação) seguem refutadas e não são reabertas aqui.
  - **Fontes, com licença conferida arquivo a arquivo e agradecimento:** framework de telefonia do AOSP pela
    árvore do LineageOS (`android_frameworks_opt_telephony`, commit `3e3411c`, arquivos sob Apache-2.0;
    obrigado ao AOSP e ao LineageOS); `libsamsung-ipc` do Replicant pela árvore do LineageOS
    (`android_external_libsamsung-ipc`, commit `6d24441`, cabeçalhos e `tools/ipc-modem.c` sob
    GPL-2.0-or-later; obrigado ao Replicant, a Paul Kocialkowski, Joerie de Gram e Simon Busch);
    `s21-modem` (`PhialsBasement/s21-modem`, commit `1cd7f76`, `LICENSE` GPL-2.0 e README declarando
    GPL-2.0-or-later, `src/radio_on.py` e `src/ril4.py` sem cabeçalho próprio; obrigado ao autor);
    `libsitril.so` do próprio aparelho, binário do fabricante já usado neste documento só como fonte de
    protocolo (builders, adapters e tabela de causas), sem código nem material dele no git. O RIL Shannon 315
    aberto do `gtaxllte`/`a3y17lte` apareceu em índice público, mas o repositório não foi localizado para
    leitura nesta rodada, então nada aqui depende dele.
  - **A nossa sequência, ordem 0:** `GET_RADIO_POWER` (`0x0801`); `SET_RADIO_POWER` OFF (`0x0800`, byte 1,
    6 B) e espera de 800 ms; `SET_SIM_CARD_POWER` OFF e ON (`0x024c`) com esperas de 300 ms;
    `SET_LOGICAL_TO_PHYSICAL_SLOT_MAPPING` (`0x0250`, `{2,0,1}`); `GET_SIM_STATUS` (`0x0200`) até
    `appState 5`; `SET_UICC_SUBSCRIPTION` (`0x0249`, um byte); `GET_SIM_STATUS` até 8 vezes; `GET_ATR`
    (`0x0212`), `GET_SLOT_STATUS` (`0x024d`), `GET_IMSI` (`0x0400`), `GET_IMEI` (`0x0401`) e `GET_IMEISV`
    (`0x0402`); com o rádio ainda desligado, `SET_PREFERRED_NTW_TYPE` (`0x070a`, 9), `SET_PS_SERVICE`
    (`0x0710`, 1), `SET_DUAL_NTW_AND_PS_TYPE` (`0x072b`, 9,9,1,1), perfil `0x0613` só com
    `troika_modem_profile=1` e `SET_INITIAL_ATTACH_APN` (`0x0603`, `internet` IP); `SET_RADIO_POWER` ON
    (byte 2), espera de 3 s, diagnósticos de leitura (`0x0703`, `0x070b`, `0x0711`, `0x0718`, `0x0715`,
    `0x0709`, `0x071a`, `0x0901`) e polls de CS (`0x0700`), PS (`0x0701`), operador (`0x0702`) e sinal
    (`0x0900`). Seleção manual (`0x0705`) só com `troika_modem_plmn` e depois do acampamento; dados só depois
    de registrar. Só o canal FMT0 é operado; o FMT1 do segundo SIM é lido e drenado, sem comando nosso.
  - **A sequência do Android, pela reconstrução:** o `cbd` carrega o CP e o daemon de RFS serve os arquivos
    que o CP pede durante toda a vida do modem; o framework lê o estado do SIM por indicação e
    `getIccCardStatus`, liga o rádio uma vez pelo estado desejado (`ServiceStateTracker.setPowerStateToDesired`
    só manda `setRadioPower(true)` se estiver desligado, sem ciclo OFF e ON no boot), aplica os tipos de rede
    permitidos do usuário e da operadora, manda seleção automática só se o modem estiver em manual ou se o SIM
    carregar com troca de assinatura (`GsmCdmaPhone` e `ServiceStateTracker` no AOSP), manda a lista completa
    de perfis de dados e o perfil de attach quando os perfis carregam (`DataProfileManager` chamando
    `setDataProfile` e `setInitialAttachApn`), manda `setDataAllowed` conforme o telefone ativo para dados
    (`PhoneSwitcher`), e faz polls de registro, operador e sinal reagindo às indicações. A assinatura UICC é
    configurada pela camada de assinaturas com slot, índice de aplicação, assinatura e estado
    (`CommandsInterface.setUiccSubscription`, 1 ativa e 0 desativa); o builder do `libsitril.so` já registrado
    aqui manda só o byte de estado no fio, então slot e aplicação são resolvidos antes, provavelmente pelo
    canal FMT de cada SIM. Num aparelho de dois SIM, a configuração alcança os dois slots, não só o primeiro.
  - **O que o Android manda e nós não mandamos:**
    1. **Serviço de RFS durante o assentamento.** É a hipótese 3 já de pé: três pedidos `0x29` sem resposta,
       idênticos em todo teste. Pode explicar os dois sintomas, porque o CP pode estar esperando arquivo de
       NV ou de configuração antes de entregar o IMSI ao MM ou de iniciar o serviço completo. Teste mais
       barato: nenhum de boot-arg resolve sem formato; a fila `modem69` já captura a forma do corpo, e a
       resposta só entra com fonte de layout, sem inventar protocolo.
    2. **Assinatura nos dois slots.** Nós mandamos um byte no FMT0 e nada no FMT1. Se o CP espera a
       configuração completa dos dois SIM antes do serviço completo, isso pode explicar pronto sem acampar com
       ACTIVATE e acampar de emergência com DEACTIVATE. Teste mais barato: variante atrás de boot-arg
       mandando a assinatura também no FMT1, nas combinações ativar o primeiro e desativar o segundo e o
       inverso, um teste por vez; o layout é o mesmo byte já provado, só muda o canal.
    3. **`setDataAllowed` do telefone ativo.** Nós mandamos `SET_PS_SERVICE` 1, que pode ou não ser o mesmo
       comando no `libsitril.so`; isso não está provado. Explicaria PS 0, mas não CS negado nem a queda do
       `appState`. Teste mais barato: primeiro decodificar offline qual builder do `libsitril.so` atende
       `setDataAllowed` e com que id; só depois, se o id for outro, variante atrás de boot-arg. Sem id
       provado, não implementar.
    4. **Lista completa de perfis de dados.** Nós mandamos um perfil default só com switch, já refutado como
       destrave sozinho. A lista completa segue aberta, mas explica no máximo o attach PS, não o CS nem o SIM.
       Teste mais barato: variante com vários perfis por tipo atrás do switch existente, depois dos itens
       acima, porque é a hipótese 1 em versão maior e já perdeu uma vez.
    5. **Seleção automática explícita depois do rádio ligado.** Nós não mandamos `0x0704` porque ele respondeu
       `GENERIC_FAILURE` no fluxo antigo e `GET_NTW_MODE` já diz automático. O framework só manda se estiver
       em manual. Pode explicar pronto sem acampar se o CP estiver esperando a ordem de seleção, mas a
       evidência atual é contra. Teste mais barato: variante atrás de boot-arg mandando `0x0704` uma vez
       depois do rádio ON, layout já conhecido de 12 B sem dados, causa e polls no log.
    6. **Repetição do rádio ligado.** O `s21-modem` espera o SIM responder, manda a sequência de ligar e repete
       a cada 15 s até aparecer PLMN, porque o primeiro ligar depois do boot às vezes é ignorado naquela
       pilha. Nós mandamos ON uma vez e só observamos. Pode explicar pronto sem acampar se o nosso ON cair
       numa janela morta do CP. Teste mais barato: variante atrás de boot-arg repetindo `SET_RADIO_POWER` ON
       uma vez aos 15 s se CS seguir 0, sem ciclo OFF, com marcador e causa no log.
    7. **Pronto de SMS e estado normal em dois passos.** No `libsamsung-ipc` clássico, o registro vem depois de
       SIM inicializado, `SMS_DEVICE_READY` e pedido de modo normal; no `s21-modem`, ligar é habilitar o
       modem, ligar o SIM e dois passos de estado do telefone. Nós não temos equivalente provado no SIT e não
       mandamos nada disso. Pode explicar `NsStartupFullService` nunca subir. Teste mais barato: nenhum sem
       fonte; primeiro procurar o builder correspondente no `libsitril.so` offline e só desenhar o teste com
       id e layout provados.
  - **O que nós mandamos e o Android não manda, ou não manda assim:**
    1. **Ciclo de rádio OFF e ON em todo boot.** O CP já sobe com o rádio ligado e o Android só liga o que
       está desligado. O nosso OFF pode derrubar um registro em curso e deixar o NS em serviço limitado, e
       nenhuma ordem testada isolou isso, porque todas desligam primeiro. Pode explicar acampar sem registrar.
       Teste mais barato e primeiro da fila nova: variante atrás de boot-arg sem o OFF inicial, configurando
       com o rádio como ele subiu e mandando ON só se a leitura disser desligado, com `uicc=0` e `uicc=1`.
    2. **Ciclo de energia do SIM e mapa de slots em todo boot.** O Android liga o SIM e só remapeia slot quando
       a configuração muda. Pular os dois juntos já foi testado (`troika_modem_sim=1`) sem mudar o sintoma,
       então os dois juntos estão descartados; isolados, nenhum dos dois foi testado. Explicação fraca para
       os dois sintomas. Teste mais barato: só se o item 1 mudar algo, separar mapa de slots de ciclo de SIM
       em duas variantes; sem mudança no item 1, não gastar boot nisso.
    3. **Configuração de rede com o rádio desligado, incluindo tipo preferido, PS, dual e attach APN.** O
       framework aplica tipos permitidos e perfis quando eles carregam, sem amarrar ao estado do rádio, e o
       `s21-modem` registra sem mandar nenhum dos quatro antes de ligar. Um dos quatro pode estar travando a
       busca ou o serviço completo, e o dual com flags 1,1 é o menos provado dos quatro. Teste mais barato:
       ablação um por vez atrás de boot-arg, começando por não mandar o dual, depois não mandar o attach APN,
       depois não mandar o PS e por último não mandar o tipo preferido, sempre com o mesmo byte de assinatura.
    4. **Leituras de diagnóstico em rajada logo depois do rádio ON.** ATR, slot, IMSI, IMEI, IMEISV e os oito
       GET de diagnóstico são leituras que o Android espalha ou não faz. Não devem mudar estado, mas ocupam o
       canal na janela do assentamento. Explicação fraca. Teste mais barato: variante sem diagnósticos e sem
       leituras de identidade, só SIM, assinatura, rádio e polls, se a ablação do item 3 não mudar nada.
    5. **Polls desde 3 s depois do ON.** O Android reage a indicação e faz poll de estado; nós perguntamos CS,
       PS, operador e sinal a cada 5 s desde cedo. Leitura não deveria negar registro. Sem teste dedicado;
       entra de graça na variante enxuta do item 4.
  - **Fila desenhada a partir da comparação, para a próxima sessão, um teste por vez e parada na primeira
    mudança de sintoma com repetição de confirmação:** primeiro sem o ciclo OFF inicial com `uicc=0`, depois
    com `uicc=1`; depois assinatura nos dois slots nas duas combinações; depois repetição do ON aos 15 s com
    `uicc=1`; depois ablação do dual e do attach APN; por último `0x0704` depois do ON. Cada variante atrás
    de boot-arg próprio, padrão mantendo a sequência atual, marcador no log e causa de cada comando novo ou
    omitido registrada. Nada disso foi implementado nesta rodada, que é só análise e documento, e nenhum
    comando novo entra sem layout provado na fonte. Visto no aparelho nesta rodada: nada. Só compila: nada
    novo. Não sabido: qual diferença, se alguma, explica o bloqueio, o id do `setDataAllowed` e de um
    eventual pronto de SMS no SIT, e o formato do RFS.
- **Variantes da comparação implementadas offline (2026-12-31, sem aparelho; só compila):** as cinco
  variantes desenhadas acima entraram atrás de boot-arg próprio, com padrão mantendo a sequência atual e
  marcadores `VARIANT MARKER` distintos no log, com número do quadro RAW, contador DBT, bytes de assinatura
  e instante desde a drenagem inicial. Nenhum comando novo sem layout provado entrou.
  1. **Sem o ciclo OFF inicial, `troika_modem_nooff=1`:** o `SET_RADIO_POWER` OFF e o assentamento de
     800 ms são pulados, a configuração segue com o rádio como o CP o trouxe e o ON do ponto usual só é
     mandado se a leitura inicial não disser que o rádio já está ligado. Estado 1 é a leitura vista neste
     ponto em toda linha de base e estado 10 a vista depois da tentativa antecipada de assinatura; o
     significado do 10 segue não documentado, então os dois são logados e tratados como já ligado, e
     qualquer outro valor, ou falta de resposta, ainda recebe o ON. A fase dos pedidos RFS neste desenho
     sai como `no-off-settle`, para não confundir com o assentamento do rádio desligado.
  2. **Assinatura nos dois slots, `troika_modem_uicc2=<byte>`:** o mesmo byte único já provado no FMT0 é
     mandado também no FMT1, canal `0xF6` do segundo SIM, logo depois da assinatura do FMT0, uma única
     vez; sem o boot-arg, nada é mandado no FMT1, como hoje. O layout é o mesmo `0x0249` de um byte e só
     muda o canal, como a comparação registrou; a resposta é casada pelo token, como nas demais chamadas.
     Combinações desenhadas: `uicc=1` com `uicc2=0` e o inverso.
  3. **Repetição do ON, `troika_modem_reon=<n>`:** com teto de `n` repetições, o `SET_RADIO_POWER` ON é
     repetido a cada três polls, cerca de 15 s, enquanto nenhum operador tiver sido lido, com marcador e
     causa por repetição, seguindo o `s21-modem` já citado com licença conferida. Na fila, `reon=3` com
     `uicc=1`, o estado pronto sem acampar que um ON ignorado explicaria.
  4. **Ablação, `troika_modem_nodual=1` e `troika_modem_noattach=1`:** cada um pula só o seu comando da
     configuração de rede, `SET_DUAL_NTW_AND_PS_TYPE` ou `SET_INITIAL_ATTACH_APN`, com marcador do que
     foi omitido e o restante da sequência igual.
  5. **Seleção automática explícita, `troika_modem_autosel=1`:** manda `SET_NTW_MODE_AUTO` (`0x0704`) uma
     vez depois do rádio ON e da espera de 3 s. O layout já estava provado no código e neste documento,
     sem payload, 12 B com o cabeçalho RCM, e a causa vai para o log; no fluxo antigo, antes do ON, ele
     respondeu `GENERIC_FAILURE`, que é justamente o que a variante retesta depois do ON.
  O catálogo de boot-args foi regenerado com os seis argumentos novos, 667 no total. O kernel completo
  compilou e linkou neste ambiente com as variantes (`hakios-kernel` de 15.786.456 bytes, SHA-256
  `e6c56f4b002b1fce38a2f32bb7a1956e1fd1fd9a7b37e8756c412829cecc16b3`, cópia do driver na árvore do XNU
  idêntica ao arquivo editado e marcadores presentes no artefato); nenhuma imagem foi gerada aqui, porque
  falta o `boot_stock.img`. Checks antes do commit: documentos com 59 páginas e 149 links, boot-args com
  667 argumentos, drivers com 130 arquivos e o teste do analisador DBT sem falhas. Commit `29cffd9`.
  Visto no aparelho nesta rodada: nada. Só compila: as cinco variantes e o kernel completo. Não sabido:
  se alguma muda o sintoma, o significado do estado de rádio 10 e o formato dos pedidos RFS.
- **Fila única da próxima sessão, `modem69` e variantes por força de evidência (aguardando a trava, sem
  adquirir nesta rodada):** um teste por vez, `fastboot boot` só pela RAM, nenhuma partição escrita, nunca
  Android, imagem gerada onde o `boot_stock.img` existir com a receita já registrada acima acrescida dos
  boot-args de cada item e `restart_to=fastboot`, hash SHA-256 antes de cada boot e conferido nos dois
  lados, captura desde o início, log sanitizado na sequência a partir de `modem69`, trava
  `/tmp/troika-device-lock` no MacBook adquirida só com a fila pronta e liberada logo após o retorno ao
  fastboot conferido, sem deixar o aparelho preso, e no MacBook só a imagem atual da frente e a anterior
  imediata, com hash registrado antes de apagar qualquer outra da própria frente. **Critério de parar:** na
  primeira mudança de sintoma em relação ao conhecido daquela configuração, a fila para, o log é guardado,
  a mesma configuração é repetida uma vez para confirmar e a trava é liberada para a colega antes da
  análise. A ordem é esta, primeiro o trio diagnóstico que fixa a comparação nas mesmas condições de dump
  inteiro e forma do corpo RFS, depois as variantes na ordem de força da comparação:
  1. **`modem69`, ordem 0, `uicc=2`:** pulo da assinatura com dump DBT inteiro e forma do corpo RFS.
     Evidência esperada: `appState` depois do ponto da assinatura, CS/PS/RAT, forma dos três pedidos.
  2. **`modem70`, ordem 0, `uicc=0`:** linha de base nas mesmas condições. Evidência esperada: causa 0,
     queda do `appState`, acampamento CS 3/PS 0, forma dos três pedidos e DBT inteiro.
  3. **`modem71`, ordem 0, `uicc=1`:** ACTIVATE nas mesmas condições. Evidência esperada: causa 0,
     `appState` mantido, sem acampamento, forma dos três pedidos e DBT inteiro.
  4. **`modem72`, `troika_modem_nooff=1`, `uicc=0`:** sem o ciclo OFF com o byte que acampa. Evidência
     esperada: estado inicial do rádio, marcadores `nooff-*`, se o ON foi pulado, `appState` e se acampa
     e registra, acampa sem registrar como a linha de base, ou não acampa.
  5. **`modem73`, `troika_modem_nooff=1`, `uicc=1`:** sem o ciclo OFF com ACTIVATE. Evidência esperada: os
     mesmos marcadores e se o estado pronto passa a acampar sem o OFF inicial.
  6. **`modem74`, `uicc=1`, `troika_modem_uicc2=0`:** ativar o primeiro slot e desativar o segundo.
     Evidência esperada: causas dos dois canais, marcadores `uicc2-*`, `appState` e acampamento.
  7. **`modem75`, `uicc=0`, `troika_modem_uicc2=1`:** o inverso, desativar o primeiro e ativar o segundo.
     Evidência esperada: as mesmas causas e marcadores, e se o acampamento muda em relação à linha de base.
  8. **`modem76`, `troika_modem_reon=3`, `uicc=1`:** repetição do ON a cada cerca de 15 s sem PLMN.
     Evidência esperada: marcador e causa de cada repetição, e se algum poll passa a mostrar operador,
     CS ou RAT diferentes de zero.
  9. **`modem77`, `troika_modem_nodual=1`, `uicc=0`:** ablação do dual com o byte que acampa. Evidência
     esperada: marcador da omissão, acampamento e se PS ou o registro mudam em relação à linha de base.
  10. **`modem78`, `troika_modem_noattach=1`, `uicc=0`:** ablação do attach APN com o mesmo byte. Evidência
      esperada: marcador da omissão, acampamento e se PS ou o registro mudam.
  11. **`modem79`, `troika_modem_autosel=1`, `uicc=1`:** seleção automática explícita depois do ON com o
      estado pronto. Evidência esperada: causa do `0x0704` depois do ON e se os polls passam a acampar.
  12. **Isolamento de SIM (item do mantenedor, em paralelo):** o chip atual em outro aparelho e outro chip
      ativo no troika repetindo a linha de base, para tirar rede e HLR da equação.
- **Sessão `modem69`–`72` no aparelho (2026-12-31, fim da manhã): fila parada na primeira mudança de
  sintoma, no `modem72`, com repetição de confirmação; portão continua aberto.** O dump DBT inteiro com
  `troika_modem_sdm=2` inviabilizou o trio diagnóstico como desenhado: em duas tentativas idênticas do
  `modem69` (imagem `1644d95b…`) a sequência parou no `SIM card power OFF`, com 422 quadros DBT de cerca
  de 1.970 bytes inundando a serial, e o kernel panicou no `launchd` antes dos polls. As onze imagens
  foram regeneradas no desktop com o mesmo kernel e os mesmos boot-args, só com `troika_modem_sdm=0`, e a
  fila rodou nessa forma; o DBT inteiro e o `NsStartupFullService` seguem não obtidos. Trava adquirida e
  liberada em cada boot após retorno ao fastboot no slot `b` conferido, hash igual nos dois lados antes de
  cada boot, nenhuma partição escrita e nenhum Android. Ao fim, aparelho liberado em fastboot no slot `b`
  e sem trava da frente; no MacBook ficaram só a imagem atual `modem72` e a anterior `modem71`, removidas
  as da própria frente `modem64` e `modem66`, já superadas e com hash registrado. Logs sanitizados em
  `docs/troika/logs/2026-12-31-modem{69u2nosdm,70u0nosdm,71u1nosdm,72nooffu0,72nooffu0confirm}-console.log`.
  - `modem69`, ordem 0, `uicc=2`, sem SDM (imagem `67e24470…`): assinatura pulada, `appState` 5 mantido,
    CS 0/PS 0 RAT 0 em todos os polls, sem acampamento. Igual ao pulo conhecido.
  - `modem70`, ordem 0, `uicc=0`, sem SDM (imagem `b18c7408…`): assinatura causa 0, `appState` 5 para 1,
    acampou CS 3/PS 0 RAT 3 em 72405 a −95 dBm, sem registro. Linha de base reproduzida.
  - `modem71`, ordem 0, `uicc=1`, sem SDM (imagem `307736bd…`): assinatura causa 0, `appState` 5 mantido,
    CS 0/PS 0 RAT 0 em todos os polls, sem acampamento. Igual ao ACTIVATE conhecido.
  - `modem72`, `troika_modem_nooff=1`, `uicc=0`, sem SDM (imagem `2c2953d7…`): marcadores
    `nooff-skip-radio-off` e `nooff-radio-already-on`, assinatura causa 0, `appState` 5 para 1, mas
    CS 0/PS 0 RAT 0 em todos os polls, sem acampamento, diferente da linha de base com o mesmo byte. A
    repetição da mesma imagem reproduziu os dois lados. É a primeira mudança de sintoma da fila, e por
    isso `modem73`–`79` não rodaram nesta sessão.
  - Nos quatro testes válidos o CP fez exatamente os mesmos três pedidos RFS no canal `0x29`, sem
    resposta, com a forma do corpo logada: 36 bytes em `before-radio-off` com corpo de 28 bytes, 17
    imprimíveis em sequência e 9 zeros; 12 bytes com corpo de 4 bytes, nenhum imprimível e 3 zeros; e
    24 bytes com corpo de 16 bytes, 2 imprimíveis e 12 zeros. A fase do segundo pedido variou com a
    configuração, `after-subscription` com `uicc=0` e `after-radio-on` com `uicc=1` e `uicc=2`, sem
    mudar cabeçalho nem forma. Nenhum outro canal fora de CPLOG e PDP apareceu e nenhum poll mostrou
    PS registrado.
  - **Leitura:** sem o ciclo OFF inicial, o byte que acampa deixa de acampar. O OFF e o ON seguintes não
    são só ruído nosso: nesta sequência eles fazem parte do que leva o CP a acampar com `uicc=0`, e
    removê-los piora o sintoma em vez de destravar o registro. Isso refuta a variante sem OFF como
    destrave e não reabre a hipótese 2. O que sobra de pé segue sendo a hipótese 3, os três pedidos RFS
    sem resposta idênticos em toda configuração, o isolamento de SIM do mantenedor e as variantes ainda
    não testadas `modem73`–`79`, que a parada deixou pendentes para a próxima sessão. Visto no aparelho:
    o trio diagnóstico sem SDM e a mudança do `modem72` com confirmação. Só compila: nada novo nesta
    sessão. Não sabido: `SimState` e `NsStartupFullService`, o formato do RFS e se alguma variante
    restante muda o sintoma. Portão da fase 1 não fechou: nenhum CS/PS registrado.
- **Captura DBT redesenhada offline (2026-12-31, sem aparelho): buffer em memória e despejo limitado depois
  da sequência, padrão seguro.** A causa do desenho é a sessão acima: despejar cada quadro DBT inteiro na
  serial durante o `sit_start` inundou o console, parou a sequência no `SIM card power OFF` e panicou antes
  dos polls, duas vezes. O boot-arg novo `troika_modem_dbt` escolhe a captura: `0`, o padrão, guarda os
  quadros num buffer de 512 KiB em memória com número do quadro RAW, tamanho, fase e instante, sem imprimir
  nada enquanto o `sit_start` roda, e só despeja depois que ele retorna, no laço dos polls, em fatias de um
  balde de fichas de 4.096 bytes de payload por segundo com rajada máxima de 1.024 bytes, cerca de 11 KB de
  texto por segundo no pior segundo simulado. Quadro que não cabe é contado como descartado, nunca impresso
  depois em rajada; conforme o despejo drena, a compactação libera espaço e quadros novos voltam a ser
  guardados. `1` só conta quadros e bytes. `2` é o despejo imediato antigo, só explícito, e reproduz a
  inundação. Os marcadores de ordem e variante e a linha periódica de link passaram a trazer capturados,
  descartados, na fila e mostrados, e cada quadro despejado traz fase e instante de chegada. Prova offline:
  `core/tools/troika-dbt-test.py` simula o volume real do `modem67`, 900 quadros e 855.524 bytes de payload
  chegando todos de uma vez, com as constantes lidas do código do driver: 337 quadros guardados somando
  524.282 bytes, 563 descartados contados, pior segundo de console com 11.444 bytes e despejo completo
  dentro da imagem de 160 s contando do fim da sequência. O kernel completo compilou e linkou com o desenho,
  `hakios-kernel` de 15.786.880 bytes, SHA-256
  `177e30e6f267e433a4e0a9fe5a13b95a272588d6cd99b7a6b18ade89681d3323`. Checks antes do commit: documentos
  com 59 páginas e 149 links, boot-args com 668 argumentos, drivers com 130 arquivos e o teste do
  analisador com a simulação sem falhas. Visto no aparelho nesta rodada: nada. Só compila: a captura em
  buffer, o despejo limitado e o kernel completo. Não sabido: se o despejo limitado evita o panic no
  aparelho, quanto do DBT sobrevive aos descartes numa sessão real e o `NsStartupFullService`.
- **Fila pendente renumerada `modem73`–`79` com o desenho novo, por força de evidência (aguardando a trava,
  sem adquirir nesta rodada):** os sete testes que a parada do `modem72` deixou pendentes, renumerados na
  ordem de execução porque nenhum rodou ainda. Todos com `troika_modem_sdm=2 troika_modem_dbt=0` explícitos,
  mais os boot-args de cada item e `restart_to=fastboot`, um por vez, hash antes de cada boot e conferido
  nos dois lados, captura desde o início, trava só com a fila pronta e liberada logo após o retorno ao
  fastboot conferido, no MacBook só a imagem atual e a anterior da frente. O primeiro teste também valida o
  desenho novo: se a sequência parar ou panicar antes dos polls, o despejo limitado falhou, a fila para e o
  log é guardado. Critério de parar de sempre: primeira mudança de sintoma em relação ao conhecido daquela
  configuração, repetição da mesma configuração uma vez para confirmar e trava liberada antes da análise.
  Evidência de cada item inclui os marcadores da variante, causas, `appState`, CS/PS/RAT e operador nos
  polls, a forma do corpo dos três pedidos RFS e as linhas de DBT capturado, descartado e drenado.
  1. **`modem73`, `uicc=1`, `troika_modem_uicc2=0`:** ativar o primeiro slot e desativar o segundo, a
     assinatura nos dois canais como o Android faz. Evidência esperada: causas dos dois canais, marcadores
     `uicc2-*`, `appState`, acampamento e os polls alcançados com o DBT em buffer.
  2. **`modem74`, `uicc=0`, `troika_modem_uicc2=1`:** o inverso, desativar o primeiro e ativar o segundo.
     Evidência esperada: as mesmas causas e marcadores, e se o acampamento muda em relação à linha de base.
  3. **`modem75`, `troika_modem_autosel=1`, `uicc=1`:** seleção automática explícita depois do ON com o
     estado pronto. Evidência esperada: causa do `0x0704` depois do ON e se os polls passam a acampar.
  4. **`modem76`, `troika_modem_reon=3`, `uicc=1`:** repetição do ON a cada cerca de 15 s sem PLMN.
     Evidência esperada: marcador e causa de cada repetição, e se algum poll mostra operador, CS ou RAT
     diferentes de zero.
  5. **`modem77`, `troika_modem_nodual=1`, `uicc=0`:** ablação do dual com o byte que acampa. Evidência
     esperada: marcador da omissão, acampamento e se PS ou o registro mudam em relação à linha de base.
  6. **`modem78`, `troika_modem_noattach=1`, `uicc=0`:** ablação do attach APN com o mesmo byte. Evidência
     esperada: marcador da omissão, acampamento e se PS ou o registro mudam.
  7. **`modem79`, `troika_modem_nooff=1`, `uicc=1`:** sem o ciclo OFF com ACTIVATE, por último porque o
     `modem72` refutou o sem OFF como destrave com o byte que acampa. Evidência esperada: marcadores
     `nooff-*`, `appState` e se o estado pronto passa a acampar sem o OFF inicial.
  8. **`modem80`, `uicc=0`, `troika_modem_plmn=vivo`, `troika_modem_plmn_rat=4`,
     `troika_modem_plmn_late=4`, `troika_modem_netlist=4`:** a seleção manual da rede doméstica com RAT 4
     repetida no poll 4, depois de acampar fora dela, com a leitura da lista de redes no poll 3. Se acampar
     na Vivo e registrar, o bloqueio era seleção; se acampar na Vivo e seguir CS 3, seleção não é o
     bloqueio. Desenho e evidência na seção de PLMN abaixo.
  9. **Isolamento de SIM (item do mantenedor, em paralelo):** o chip atual em outro aparelho e outro chip
     ativo no troika repetindo a linha de base, para tirar rede e HLR da equação.
- **PLMN, rede doméstica e seleção manual (2026-12-31, análise offline e variantes que só compilam):** fato
  do mantenedor, sem identificador: o SIM físico é da Vivo, no slot 1, e a linha foi portada da TIM para a
  Vivo há mais de cinco anos. A portabilidade antiga não muda o IMSI nem a rede doméstica, definida pelo
  MCC/MNC do chip, aqui `72411`; acampar em TIM `72402` ou Claro `72405` é serviço limitado fora da rede
  doméstica, onde não há registro como rede própria, e esses acampamentos não são evidência sobre o
  bloqueio. O slot 1 confirma que o canal principal é o do chip presente e o segundo canal da variante de
  dois slots é slot sem chip relatado. Visto no aparelho, pelos logs: acampamentos em `72411` com `uicc=0`,
  CS 3 e PS 0 sem registro, no `modem5`, `modem39`, `modem43`, `modem63` e `modem67`; nenhum em `72410`; com
  `uicc=1` nenhum teste acampou. Portanto forçar a rede doméstica não basta como explicação: acampar nela
  já aconteceu várias vezes sem registro e sem causa de rejeição da rede, o que aponta recusa interna do CP
  antes de qualquer resposta da rede, compatível com o SIM não chegar ao serviço completo. A seleção manual
  já existe e já foi testada: `troika_modem_plmn` manda `SET_NTW_MODE_MANUAL` `0x0705`, layout provado de
  `u32` RAT mais PLMN em cinco dígitos ASCII com `#`, com RAT 0 depois do primeiro poll; no `modem15-vivo` e
  no `modem16-vivo` respondeu causa `0x2`, falha genérica, sem mudar o acampamento. Nas sondas `cp3s`/`cp3t`,
  seleções com RAT 4 responderam causa 0, mas já acampado na Vivo. `GET_AVAILABLE_NETWORKS` `0x0706` voltou
  vazia nas sondas, sem payload e com `u32` RAT, e não estava no driver. `GET_UPLMN` `0x0715` responde causa
  `0x2` com comprimento zero nos diagnósticos; é a lista de preferidos do usuário, não a de proibidos, para
  a qual não há comando provado e nenhum layout foi inventado. O que não foi testado é a seleção manual da
  Vivo com RAT 4 mandada acampado fora da rede doméstica. Variantes implementadas atrás de boot-arg, padrão
  inalterado: `troika_modem_plmn_rat=<n>` escolhe o RAT do `0x0705`, padrão 0;
  `troika_modem_plmn_late=<poll>` manda a seleção só nesse poll e só acampado fora do alvo, com marcadores
  `plmn-late-*` e a causa no log, e já no alvo ou sem acampar loga o caso e não manda nada;
  `troika_modem_netlist=<rat>` pede o `0x0706` com `u32` RAT uma vez no poll 3, logando causa, comprimento
  e forma da resposta, imprimíveis, maior sequência, zeros e valores distintos, sem decodificar layout não
  provado. Catálogo regenerado com 671 argumentos. Kernel completo compilado e linkado com as variantes,
  `hakios-kernel` de 15.787.008 bytes, SHA-256
  `cab2f451512305edc4c46e4ce0567f84df9f82256f5f1dfae87eee940d4377bc`, marcadores presentes no artefato.
  Checks: documentos com 59 páginas e 149 links, boot-args com 671 argumentos, drivers com 130 arquivos e
  o teste do analisador DBT sem falhas. A fila `modem73`–`79` fica como está e o `modem80` entra ao fim,
  com o critério de parar de sempre. Visto no aparelho nesta rodada: nada. Só compila: as três variantes e
  o kernel completo. Não sabido: se a seleção com RAT 4 é aceita fora da rede doméstica, o que a lista de
  redes devolve pelo driver atual, a lista de PLMN proibidos, `SimState`, `NsStartupFullService` e o
  formato do RFS. Portão da fase 1 segue aberto.
- **Sessão `modem73`–`80` no aparelho (2026-12-31, fim da tarde): fila inteira sem mudança de sintoma,
  portão aberto.** Oito imagens de 28.098.560 bytes montadas no desktop a partir de `475cf5e`, kernel
  `cab2f451…`, todas com `troika_modem_sdm=2 troika_modem_dbt=0` e `restart_to=fastboot` conferidos dentro
  da imagem, hash igual nos dois lados antes de cada boot, trava por boot liberada só após retorno ao
  fastboot no slot `b`, só `fastboot boot` pela RAM e nenhuma partição escrita. A primeira tentativa do
  `modem73` não conta: a captura serial começou antes de o dispositivo USB existir e o log saiu vazio; a
  captura passou a esperar o dispositivo e a repetição, `modem73a`, é o teste válido. Hashes das imagens:
  `modem73` `da287561…`, `modem74` `9747c590…`, `modem75` `3ae5854f…`, `modem76` `71b61186…`, `modem77`
  `a6fdf0f9…`, `modem78` `a71ec968…`, `modem79` `8e8a3b03…` e `modem80` `b672a5e8…`. Logs sanitizados em
  `docs/troika/logs/2026-12-31-modem73u1uicc20-console.log` e seguintes até o `modem80plmnvivou0`.
  A captura DBT em buffer está validada no aparelho: a sequência completou e os polls foram alcançados nos
  oito testes, sem a inundação da serial da sessão anterior. O despejo começou com 331 a 338 quadros
  capturados somando cerca de 524 mil bytes de payload e 467 a 1.481 descartados contados, e a linha de
  link mostrou 70 a 73 quadros despejados até ali, com capturados, descartados e na fila explícitos. O
  `NsStartupFullService` segue não lido, porque os registros não ganham nome sem a imagem MAIN do CP.
  Visto no aparelho, um por vez: `modem73a`, `uicc=1` com `uicc2=0`, assinatura do primeiro canal causa 0 e
  a do segundo canal recusada com causa `0xb`, `appState` 5 e CS 0, PS 0, RAT 0 sem acampar, igual ao
  `uicc=1` sozinho. `modem74`, `uicc=0` com `uicc2=1`, primeiro canal causa 0, segundo recusado com
  `0xb`, `appState` 5 para 1 e acampou CS 3, PS 0, RAT 3 na Claro `72405` a −89 dBm, igual à linha de
  base. Assinatura nos dois canais fica refutada como destrave: o segundo canal responde como slot sem
  chip e nada muda nos dois sentidos. `modem75`, seleção automática depois do ON com `uicc=1`: o
  `SET_NTW_MODE_AUTO` ficou sem resposta, `appState` 5 e nenhum acampamento. `modem76`, repetição do ON
  com `uicc=1`: duas repetições dentro da janela, ambas causa `0x2`, nenhum operador. `modem77`, ablação
  do dual com `uicc=0`, e `modem78`, ablação do attach APN com `uicc=0`: os dois acamparam CS 3, PS 0 na
  Claro `72405`, sem registro, iguais à linha de base; nenhum dos dois comandos é o bloqueio. `modem79`,
  sem OFF com `uicc=1`: marcadores `nooff-*`, `appState` 5 e nenhum acampamento, igual ao `uicc=1` com o
  ciclo. `modem80`, `uicc=0` acampado na Claro `72405`: lista de redes no poll 3 respondeu causa `0x2` com
  comprimento zero e a seleção manual da Vivo `72411` com RAT 4 no poll 4 respondeu causa `0x2`, sem mudar
  o acampamento nem registrar; seleção manual tardia e lista de redes não destravam neste estado.
  Nos oito testes os mesmos três pedidos RFS no canal `0x29`, sem resposta e com a mesma forma de corpo:
  36 bytes com corpo de 28 e 17 imprimíveis em sequência, 12 bytes com corpo de 4 sem imprimíveis e 24
  bytes com corpo de 16 e 2 imprimíveis. A fase do segundo pedido variou entre depois da assinatura, nos
  testes com `uicc=0`, e depois do rádio ligado, nos com `uicc=1` e no sem OFF, sem mudar cabeçalho nem
  forma. Nenhum outro canal desconhecido e nenhum poll com PS registrado.
  No MacBook ficaram só a imagem atual `modem80` e a anterior `modem79`; as antigas da própria frente
  `modem72` a `modem77` foram removidas ao longo da sessão, superadas e com hash registrado, com 3,5 GiB
  livres ao fim. Aparelho liberado em fastboot no slot `b` às 17:01, sem trava do modem.
  Leitura: as variantes da comparação com o Android e a seleção da rede doméstica estão refutadas como
  destrave nesta sequência. O que sobra de pé é a hipótese 3, os três pedidos RFS sem resposta idênticos em
  toda configuração, e o isolamento de SIM como item do mantenedor. Só compila: nada novo nesta sessão.
  Não sabido: formato e resposta dos pedidos RFS, `SimState`, `NsStartupFullService` e por que o estado que
  acampa é o que perde o SIM pronto. Portão da fase 1 não fechou: nenhum CS ou PS registrado.
- **Comparação com a PR 1151 do Scion (offline, 2026-12-31, noite): o comando é outro, o conteúdo do
  nosso nunca foi o da operadora.** Agradecimento ao Scion e ao autor da PR, baxino:
  [Scion-Project/scion-kernel#1151](https://github.com/Scion-Project/scion-kernel/pull/1151), mesclada em
  `4538441`. Arquivos lidos no commit mesclado, licença arquivo a arquivo: `hakios.shannon.c`,
  `hakios.shannon_data.c`, `hakios.shannon_fmt.c`, `hakios.shannon_load.c`, `hakios.shannon_rfs.c`,
  `hakios.shannon_internal.h`, `hakios.ext4ro.h` e `tools/starlte-modem-prestage/cppre.c` levam
  `SPDX-License-Identifier: MIT-0`; `docs/devices/starlte-cellular.md` não leva cabeçalho e o `LICENSE`
  do repositório põe documentação e ferramentas sob MIT e `drivers/` sob APSL 2.0, com os SPDX MIT-0
  dos arquivos de driver prevalecendo como declaração do próprio arquivo. Nada foi copiado; só fatos e
  layouts foram comparados. O `0x0D14` do S9 é o IPC clássico (main `0x0d`, sub `0x14`, SET, 194 B:
  mode 1, profile 1, IPv4 = 2, APN no byte 3 em 101 B, roaming 2 no byte 192), mandado com `cp_iaa=2`
  em low power, logo antes do modo normal e só com o SIM pronto, ou com `cp_iaa=1` depois do registro.
  Não é o nosso comando: aqui o equivalente é o SIT `SET_INITIAL_ATTACH_APN` `0x0603` de 238 B, já
  mandado com o rádio desligado antes do ON e aceito com causa 0 em toda sessão, mais o
  `SET_DATA_PROFILE` `0x0613` de 234 B atrás de `troika_modem_profile=1`, também causa 0 no `modem48`.
  E o sintoma que o `0x0D14` destravou no S9 não é o nosso: lá o aparelho já registrava e quem era
  recusada com `0x8005` era a ativação do contexto de dados (`0x0D04` SET, `cp_act=2` de 105 B), depois
  do registro; aqui quem não acontece é o próprio registro CS/PS, e o nosso `SETUP_DATA_CALL` já
  respondeu causa 0 sem ativar. O pré-estágio também não se aplica: ele existe porque o mundo seguro do
  S9 recusa a imagem atrás do UEFI e aceita logo após o S-Boot; aqui não há UEFI, o `SECURE CHECK`
  mode 0 já responde 0, o CP sobe, lê SIM e IMEI e acampa. A leitura de NV/EFS idem: o S9 lê
  `/nv_data.bin` somente leitura recusando inode cifrado em vez do sistema de arquivos com a feature
  `encrypt`; aqui `nv_normal.bin` e `nv_protected.bin` já são lidos do EFS somente leitura e o check
  continua 0. No RFS, o Scion serve o formato clássico do canal 245 (cabeçalho de 6 B: comprimento
  `u32`, comando, id; NV read = 1 e write = 2 com offset e comprimento, open = `0x11` respondido
  ENOENT com `cp_rfs=1`, NV respondido da cópia em RAM); os nossos três pedidos são do canal RAW `0x29`
  com cabeçalho de 8 B e comandos 4, 7 e 6, que não casam com nenhum dos três comandos clássicos nem
  com o enquadramento, então nenhum deles é um pedido de NV que o Scion sirva de outro jeito com o
  formato dele. A hipótese 3 segue de pé sem formato documentado que case.
  A diferença real que a comparação expôs é de conteúdo, e ela diferencia da hipótese 1 já refutada:
  o Scion manda o APN da operadora do chip (`cp_apn=NAME`), e nós sempre mandamos `internet`, IP, sem
  autenticação e sem usuário/senha, que não são os valores da Vivo `72411`, cujo perfil público é
  `zap.vivo.com.br`, usuário e senha `vivo`, PAP, protocolo IPV4V6 e roaming IP, tipos
  `default,ia,supl`. Além disso o nosso attach manda `data[3] = 0`, quando o layout do
  `BuildSetInitialAttachApn` registrado acima põe em `data[3]` o tipo de APN com default = 1. Ou seja,
  a hipótese 1 testou perfil e attach com valores de outra operadora; com os da rede doméstica nunca
  foi testado. Implementado atrás de `troika_modem_vivoapn=1`, padrão desligado e comportamento atual
  byte a byte sem ele: attach com `data[3] = 1`, APN, usuário, senha, auth 1 (PAP), protocolo/roaming
  3/1 e par de attach 3/1 nos mesmos campos provados, e o `0x0613`, quando pedido, com os mesmos
  valores; marcadores `vivoapn-attach-apn` e `vivoapn-data-profile`. Catálogo regenerado com 672
  boot-args. Kernel completo compilado e linkado com a variante, 15.787.040 bytes, SHA-256
  `43284acd137ebd0adf8b112036ed0886a66dd3d4367fc4696f08249db6cf0128`, marcadores presentes no artefato;
  nenhuma imagem gerada aqui, porque falta o `boot_stock.img`. Checks: documentos 59 páginas e 149
  links, boot-args 672, drivers 130 arquivos, teste do analisador DBT sem falhas.
  Fila curta seguinte, um teste por vez, parada na primeira mudança de sintoma com repetição de
  confirmação, todos com `troika_modem_sdm=2 troika_modem_dbt=0` e o protocolo de trava de sempre:
  `modem81` ordem 0, `uicc=0`, `troika_modem_vivoapn=1`; `modem82` o mesmo com `uicc=1`; `modem83`
  `uicc=0` com `troika_modem_profile=1 troika_modem_vivoapn=1`. Se algum registrar CS e PS, o bloqueio
  era o conteúdo do attach; se acampar igual sem registrar nos três, o conteúdo também fica refutado e
  sobram a hipótese 3 e o isolamento de SIM. Visto no aparelho nesta rodada: nada. Só compila: a
  variante e o kernel. Não sabido: se o conteúdo da operadora muda o registro, o formato e a resposta
  dos pedidos RFS, `SimState` e `NsStartupFullService`. Portão da fase 1 segue aberto.
- **Sessao modem81-82 (2026-12-31, noite):** fila com `troika_modem_sdm=2 troika_modem_dbt=0`,
  imagens de 28.098.560 bytes com `restart_to=fastboot` conferido dentro e hash igual nos dois
  lados antes de cada boot, trava por boot e retorno ao fastboot no slot `b` conferido. `modem81`
  (ordem 0, `uicc=0`, `troika_modem_vivoapn=1`, imagem `3a215b03...`): assinatura causa 0,
  `appState` 5 para 1, attach `zap.vivo.com.br` IPV4V6 PAP causa 0 com marcador
  `vivoapn-attach-apn`, acampou CS 3, PS 0, RAT 3 na Claro 72405 a -87 dBm sem registrar, igual a
  linha de base. `modem82` (o mesmo com `uicc=1`, imagem `709854c3...`): assinatura causa 0,
  `appState` 5 mantido, attach causa 0, CS 0, PS 0, RAT 0 sem acampar, igual ao ACTIVATE conhecido.
  Nos dois, os mesmos tres pedidos RFS no canal `0x29` sem resposta e com a mesma forma de corpo
  (36 bytes com 17 imprimiveis em sequencia, 12 sem imprimiveis, 24 com 2 imprimiveis); DBT em
  buffer com 335 e 333 quadros capturados e descartes contados, sem inundar a serial;
  `NsStartupFullService` segue nao lido sem a imagem MAIN do CP. O `modem83` (perfil mais
  variante, `uicc=0`, imagem `9debdd07...` montada e conferida) **nao bootou**: a copia ao MacBook
  travou e o MacBook ficou inalcancavel pelo Tailscale a partir do desktop, com a trava da frente
  ainda presente nele e sem retorno conferido depois disso; o aparelho estava em fastboot no slot
  `b` antes da copia e nenhum boot do `modem83` foi enviado. Conteudo do attach com a variante
  nos dois bytes nao mudou o sintoma; falta o `modem83` para fechar a fila, e sobram a hipotese 3
  e o isolamento de SIM. Logs sanitizados `2026-12-31-modem81vivoapnu0-console.log` e
  `2026-12-31-modem82vivoapnu1-console.log`. Portao da fase 1 segue aberto, sem CS/PS registrados.
- **Fechamento da fila, `modem83` (2026-12-31, noite):** com o MacBook de volta, a trava presente
  nele era a desta frente para o `modem83` e o aparelho estava em fastboot no slot `b`; a copia
  parcial da imagem foi refeita com hash igual nos dois lados (`9debdd07...`, 28.098.560 bytes,
  `restart_to=fastboot` e boot-args conferidos dentro), boot so pela RAM as 22:15, nenhuma
  particao escrita e nenhum Android. No MacBook ficou so a atual `modem83` e a anterior
  `modem82`, removida a `modem81` superada e com hash registrado, 3,0 GiB livres ao fim.
  Retorno ao fastboot no slot `b` conferido, trava liberada as 22:17 e conferida ausente.
  `modem83` (ordem 0, `uicc=0`, `troika_modem_profile=1 troika_modem_vivoapn=1`,
  `troika_modem_sdm=2 troika_modem_dbt=0`): assinatura causa 0, `appState` 5 para 1, marcador
  `vivoapn-data-profile`, `SET_DATA_PROFILE` e `SET_INITIAL_ATTACH_APN` com
  `zap.vivo.com.br` IPV4V6 PAP causa 0, acampou CS 3, PS 0, RAT 3 na Claro 72405 entre -97 e
  -91 dBm sem registrar, igual a linha de base. Os mesmos tres pedidos RFS no canal `0x29` sem
  resposta e com a mesma forma de corpo (36 bytes com 17 imprimiveis em sequencia antes do
  desligamento do radio, 12 sem imprimiveis depois da assinatura, 24 com 2 imprimiveis depois
  do radio ligado); DBT em buffer com 436 quadros capturados e 2.263 descartados contados na
  linha de link, sem inundar a serial; `NsStartupFullService` segue nao lido sem a imagem MAIN
  do CP. Com os tres testes da fila, o conteudo do attach e do perfil com os valores da
  operadora domestica fica refutado por inteiro como destrave; sobram a hipotese 3 e o
  isolamento de SIM, item do mantenedor. Log sanitizado
  `2026-12-31-modem83profilevivoapnu0-console.log`. Portao da fase 1 segue aberto, sem CS/PS
  registrados.
- **Isolamento de SIM, preparação offline (2026-12-31, noite): Claro no slot 1, Vivo no slot 2, fila
  `modem84`–`88` pronta.** Fato do mantenedor, sem identificador: chip da Claro no slot 1 e chip da Vivo
  no slot 2. A rede doméstica do slot 1 passa a ser a Claro `72405`, a rede em que a linha de base já
  acampava em serviço limitado com o chip da Vivo; acampar nela agora é acampar na rede própria, e o
  acampamento sem registro passa a ser evidência direta sobre o bloqueio. O segundo canal já tinha o
  necessário para a assinatura: mapa de slots `{0,1}` em todo boot e `troika_modem_uicc2=<byte>` mandando
  o mesmo `SET_UICC_SUBSCRIPTION` `0x0249` de um byte no FMT1, recusado com `0xb` quando o slot estava
  vazio. O que faltava era ler o estado do segundo SIM: a assinatura no FMT1 agora é seguida de um
  `GET_SIM_STATUS` `0x0200` no mesmo canal, mesmo layout já provado no FMT0, logando só bytes, número de
  aplicativos, `appState` e `persoState`, sem identificador. Limite registrado: configuração de rede,
  attach e polls seguem no FMT0, então nenhum teste desta fila prova registro pela Vivo do slot 2
  sozinha; o que o FMT1 prova é presença, causa da assinatura e estado do aplicativo. Variante de
  conteúdo análoga à da Vivo implementada atrás de `troika_modem_claroapn=1`, padrão desligado e
  comportamento atual byte a byte sem ela, com precedência sobre `vivoapn` se os dois forem pedidos:
  attach e perfil com os valores públicos da Claro `72405`, APN `java.claro.com.br` com usuário e senha
  `Claro` e tipo `default,supl` pela página oficial de configuração da operadora, PAP e IPV4V6/IP nos
  mesmos campos provados da variante da Vivo, tipo de APN 1, marcadores `claroapn-attach-apn` e
  `claroapn-data-profile`. Catálogo regenerado com 673 boot-args. Kernel completo não compilado nesta
  worktree nova: a árvore XNU foi montada, mas as ferramentas do hospedeiro param na etapa de setup sem
  os ajustes da worktree antiga, então a compilação fica para a sessão de aparelho no desktop, onde a
  fila monta as imagens. Checks antes do commit: documentos, boot-args e drivers, com os números no
  relato da rodada. Fila curta, um teste por vez, parada na primeira mudança de sintoma com repetição de
  confirmação, todos ordem 0 com `troika_modem_sdm=2 troika_modem_dbt=0`, trava e disco no protocolo de
  sempre, registrando por teste causas dos dois canais, `appState` dos dois slots, acampamento
  CS/PS/RAT e operador, pedidos RFS com forma do corpo e contadores do DBT:
  1. **`modem84`, `uicc=0`, linha de base com a Claro no slot 1:** se registrar CS e PS, o bloqueio
     seguia o chip da Vivo, a rede ou o HLR dela, e o portão fecha com a repetição de confirmação; se
     acampar na Claro `72405` em CS 3, PS 0 sem registrar, com o SIM caindo de 5 para 1 como antes, o
     bloqueio não é do chip nem da rede doméstica e está no CP ou na nossa sequência, com a hipótese 3
     virando a principal.
  2. **`modem85`, `uicc=1`:** se mantiver o SIM pronto e acampar ou registrar, o ACTIVATE depende do
     chip ou da rede; se repetir pronto sem acampar, o comportamento do byte é da sequência, não do
     chip.
  3. **`modem86`, `uicc=1` com `troika_modem_uicc2=0`:** ativar a Claro e desativar a Vivo do slot 2. A
     causa do FMT1 e o `appState` dele dizem se o segundo slot com chip presente é aceito, contra o
     `0xb` de slot vazio; mudança no acampamento isola interferência do segundo chip.
  4. **`modem87`, `uicc=0` com `troika_modem_uicc2=1`:** desativar a Claro e ativar a Vivo do slot 2, o
     inverso. Se o FMT1 aceitar com causa 0 e `appState` 5, o slot 2 e o canal estão bons e o bloqueio
     não é do slot; se recusar ou cair, o problema acompanha o chip da Vivo ou o segundo canal, e a
     causa separa os dois.
  5. **`modem88`, `uicc=0` com `troika_modem_claroapn=1`:** conteúdo da operadora doméstica do slot 1.
     Registrar aqui e não no `modem84` aponta o conteúdo do attach também para a Claro; acampar igual
     sem registrar refuta o conteúdo nas duas operadoras e sobram a hipótese 3 e a sequência. Perfil
     mais conteúdo, análogo ao `modem83`, só entra como `modem89` se algum teste anterior mudar o
     sintoma sem fechar o portão.
  Visto no aparelho nesta rodada: nada. Só compila: nada provado nesta worktree, variante e leitura do
  FMT1 aguardando a compilação da sessão de aparelho. Não sabido: se a Claro registra, a causa e o
  estado do slot 2 com chip presente, o formato do RFS, `SimState` e `NsStartupFullService`. Portão da
  fase 1 segue aberto.
- **Isolamento de SIM, sessão `modem84`–`87` (2026-12-31, 22:46–23:15): sintoma invertido, nenhum
  registro, fila interrompida por decisão do mantenedor.** O `modem84` rodou com o kernel anterior a
  esta preparação, porque a fila começou antes de ela empurrar; os demais rodaram com o kernel novo
  compilado na sessão, SHA-256 `3cf7f2961c81330f79088ed08708227367c93b76d37153aa37f47de363605ae9`,
  marcadores da variante presentes. Imagens de 28.098.560 bytes, `restart_to=fastboot` conferido
  dentro, hash igual dos dois lados antes de cada boot, trava por boot liberada após retorno ao
  fastboot no slot `b`, só boot pela RAM, nenhuma partição escrita. No disco do MacBook ficaram a
  atual `modem87` e a anterior `modem86`, removidas as antigas da própria frente superadas e com
  hash registrado, 1,9 GiB livres ao fim. A trava foi liberada às 23:15 e conferida ausente; o
  `modem88` não rodou, por decisão do mantenedor de focar o Metal, e fica pendente com a imagem já
  montada e conferida.
  Visto no aparelho: no `modem84`, `uicc=0`, imagem `982ba3cd…`, o SIM do slot 1 estava READY
  (`appState 5`), a assinatura respondeu causa 0, o `appState` caiu para 1 e o rádio **não acampou**,
  CS 0, PS 0 e RAT 0 em todos os polls, diferente da linha de base com a Vivo no slot 1, que acampava
  em serviço limitado com o mesmo byte. A repetição da mesma imagem reproduziu os dois lados. No
  `modem85`, `uicc=1`, imagem `6f842f6c…`, o estado do SIM já veio com 0 aplicativos e `appState 0`
  antes da assinatura, a assinatura foi recusada com causa `0xb` e o rádio **acampou** na Claro
  `72405`, CS 3, PS 0 e RAT 3 a −89 dBm, sem registrar; a repetição reproduziu. No `modem86`,
  `uicc=1` com `uicc2=0`, imagem `7ec59e4d…`, os dois canais recusaram com `0xb`, o estado no FMT1
  veio com 0 aplicativos e o acampamento na Claro seguiu igual. No `modem87`, `uicc=0` com
  `uicc2=1`, imagem `1864f7cf…`, os dois canais também recusaram com `0xb` e o acampamento seguiu
  igual. Nos seis boots, os mesmos três pedidos RFS no canal `0x29` sem resposta e com a mesma forma
  de corpo, e nenhuma linha decodificada do DBT com `IMEI Certi`, `PROTECTED`, `Default registry`
  ou `Protected corrupted` apareceu nos logs sanitizados; o `NsStartupFullService` segue não lido.
  Leitura: com os dois chips presentes, nenhum dos dois canais aceita assinatura nos testes com o
  kernel novo e o CP acampa na rede da Claro sem registrar, enquanto a única assinatura aceita foi a
  do `modem84`, que derrubou o SIM e o acampamento. Isso não separa chip, rede e slot como a fila
  desenhava, porque o estado do SIM já difere antes da assinatura entre o kernel anterior e o novo,
  e a diferença de kernel entre o `modem84` e os demais é uma variável não isolada. A hipótese de
  verificação de certificado do IMEI e NV protegido dentro do CP, com os pedidos RFS como leituras
  de arquivo de NV, segue de pé sem evidência nova nestes logs. Pendente: `modem88` com o conteúdo da
  Claro, repetir a linha de base `uicc=0` com o kernel novo para isolar a variável de kernel e, se
  algum mudar sem fechar, o `modem89`. Logs sanitizados
  `2026-12-31-modem84clarou0-console.log`, `2026-12-31-modem84bclarou0-console.log`,
  `2026-12-31-modem85clarou1-console.log`, `2026-12-31-modem85bclarou1-console.log`,
  `2026-12-31-modem86u1u2zero-console.log` e `2026-12-31-modem87u0u2um-console.log`. Portão da
  fase 1 segue aberto, sem CS/PS registrados.
- **Hipótese do mantenedor, certificado do IMEI, NV protegido e RFS (rodada off-line de
  2026-12-31, noite): formato do RFS provado na MAIN, palpite do nome corrigido, lacuna de
  evidência declarada.** A direção foi: a fila de boot-args varia comandos do AP e tudo cai no
  mesmo estado, indicando bloqueio antes desses comandos, em algo que o CP precisa e não
  recebe; a verificação de certificado do IMEI dentro do CP falharia, possivelmente por NV
  protegido lido errado, carregando registro padrão; os três pedidos RFS sem resposta seriam
  leituras de arquivo do CP. Visto no aparelho nesta rodada: nada, rodada sem aparelho e sem
  trava, em worktree separada enquanto o isolamento de SIM roda na branch. Só compila: o
  teste off-line novo `core/tools/troika-rfs-test.py` passa sobre os três cabeçalhos gravados
  e as formas de corpo. Não sabido: se o certificado falha por NV, relógio, registro padrão
  ou outra causa, e a contagem e o CRC que o CP valida no NV protegido.
  1. **Evidência DBT: lacuna declarada, sem trecho inventado.** Salvo em
     `logs/2026-12-31-dbt-imei-nv-evidencia.md`: os trechos transcritos neste documento com
     origem (`IMEI Certi(2)` em falha no início do `modem37`; `MM_NO_IMSI`,
     `MM_LIMITED_SERVICE`, `NsStartupFullService = 0` e demais campos no DBT do
     `modem38-sdm`), a busca textual zero nos logs sanitizados por `IMEI Certi`, `pal_Reg`,
     `Default registry`, `Protected corrupted`, `NsStartupFullService`, `MM_NO_IMSI` e
     `PROTECTED`, a destruição do hex contínuo do `modem38` pela sanitização e a ausência dos
     ponteiros alvo nos logs recentes com hex espaçado, com descartes do buffer de captura
     como causa provável. Captura futura precisa preservar o início do CP sem inundar a
     serial, atrás de boot-arg seguro.
  2. **RFS desmontado na MAIN, só fatos e layouts, sem material do fabricante no git.** Correção
     ao palpite inicial: `vcgApi_sendRfsRequest` é caminho de áudio e tuning, não prova de
     leitura de NV; o protocolo real é o NV_RFS de `pkthndNvRfsHnd.c`. Cabeçalho de fio
     provado no código de envio: comando `u16`, id de transação `u16` crescente, comprimento
     do corpo `u32` alinhado a 4, corpo com preenchimento. Pedidos do CP ao AP: 4 abrir
     `{u32 fileID, u32 comprimento do nome mais 1, nome terminado em zero}`, 5 fechar
     `{u32 fileID}`, 6 ler `{u32 fileID, u32 offset, u32 tamanho, u32 rw}`, 7, 8 e `0x101`
     `{u32 fileID}`. Respostas que o despacho do CP aceita: 1 dados de leitura
     `{u32 fileID, u32 offset, u32 tamanho, dados}`, 2 confirmação de escrita e 3 status
     `{u32 errorStatus, u32 fileID}`. Confronto com os três pedidos vistos, por cabeçalho,
     tamanho e forma, sem corpo logado: `(4, 0, 28)` é abrir com nome de 17 caracteres, pois
     8 mais 18 alinha para 28 com 17 imprimíveis em sequência; `CP_AUDIO_SLSI.bin`, nome do
     leitor de áudio na MAIN e arquivo presente no EFS com 338.730 bytes, tem exatamente 17
     caracteres, enquanto `NV_PROTECTED.bin` tem 16 e daria corpo 24, e o nome minúsculo com
     barra não aparece na MAIN. `(7, 1, 4)` é o pedido de um `u32` e `(6, 2, 16)` é ler com
     quatro `u32`. Ou seja, o primeiro pedido casa com arquivo de áudio, não com NV, e a
     hipótese de que os três pedidos são a leitura do NV protegido fica enfraquecida; o que
     fica provado é que o CP espera um serviço de arquivos no canal `0x29` que nós não
     respondemos.
  3. **NV protegido conferido sem expor conteúdo.** Na MAIN constam os nomes de função e
     strings curtas já citados pelo mantenedor, `pal_ReadProtectedFromFlash`, registro
     protegido com contagem e tamanho esperados, `Protected corrupted`, checksum, tabela de
     índices e descompressão, e os itens de registro ligados ao certificado só pelo nome, sem
     valor lido nem registrado. No EFS, somente leitura: `nv_protected.bin` e `nv_normal.bin`
     com 524.288 bytes cada, dados úteis só até cerca de 67.668 e 26.564 bytes, resto
     `0xff`, sem marcadores textuais de registro, coerente com conteúdo empacotado ou
     comprimido. O CRC32 do arquivo inteiro calculado nesta rodada difere do CRC registrado
     na sonda `cp3p`, por cobertura ou algoritmo diferentes, e não se conclui sem conferir a
     cobertura que o CP valida. O driver já copia os dois arquivos byte a byte para a RAM do
     CP, somente leitura, logando só tamanho e CRC. Contagem de itens e CRC validados pelo CP
     seguem não sabidos.
  4. **Desenho da resposta, atrás de boot-arg desligado, sem implementar serviço.** Com o
     formato provado pelo próprio CP, o desenho é `troika_modem_rfs=1`, padrão desligado e
     comportamento atual byte a byte sem ele: responder no canal RAW `0x29` só leitura, abrir
     com status 3 e `errorStatus` 0 para nome conhecido no EFS lido somente leitura, ler com
     dados 1 no offset e tamanho pedidos com teto por quadro, fechar e pedidos 7, 8 e `0x101`
     com status 3, nome desconhecido com `errorStatus` não zero, nunca escrever no EFS e
     logar só comando, id, tamanho e causa, sem nome de arquivo sensível nem conteúdo. O teste
     off-line `core/tools/troika-rfs-test.py` valida cabeçalhos gravados, formas de abrir,
     comando 7 e ler, e as respostas de status e dados. Implementação e sessão no aparelho
     só com autorização e fila própria, depois do isolamento de SIM: se responder ao RFS
     mudar o sintoma, o bloqueio estava no serviço de arquivos; se não mudar, o certificado e
     o NV voltam ao centro, com captura DBT que preserve o início do CP. Portão da fase 1
     segue aberto, sem CS e PS registrados e sem `NsStartupFullService=1` visto.
- **Caminho de dados (esboço offline, 2026-12-30 05:15):** novo `core/drivers/modem/hakios.troika_cell.c`
  (no `TROIKA_MODEM`, `drivers/map` e `conf`) adapta o `en1` + ARP/DHCP do `hakios.cell.c` para o troika. O
  `raw_pump_rx` agora entrega os payloads IP dos canais RAW **1..10** (`EXYNOS_CH_ID_PDP_0..9`, IP puro após o
  cabeçalho EXYNOS, como no `rx_multi_pdp` do GPL) a `hakios_troika_cell_receive`; e
  `hakios_troika_data_transmit` monta o quadro EXYNOS (sync `0xABCD`, seq, `frag 0xC000`, `ch 1`, `ch_seq`) no
  `raw_tx` (`ipc_map[6]`/`[7]`, 2 MB) e acorda o CP como o `fmt_send`. A sessão só é ativada quando o parse do
  `GET_DATA_CALL_LIST` chamar `hakios_troika_cell_session(...)` com IP/máscara/gateway/DNS/MTU; esse parse
  ainda não está feito (o `sit_data_probe` só loga). Até lá `en1` **não** é criado (o caminho fica inerte e não
  afeta o registro) e o RAW TX do PDP ainda não foi testado. O kernel compila e linka
  `hakios.troika_cell.o`; `drivers-check`/`boot-args --check` passam (novo `troika_cell_trace`, 653 args).
- **SMS e chamadas (mapeamento offline, 2026-12-30 05:35):** `SIT_ANSWER` (`0x0004`) não leva payload;
  `SIT_HANGUP` (`0x0008`) leva 8 B (`BuildHangup`: `u32 id`, `u32 1`); `SIT_DIAL` (`0x0001`) é montado pelo
  `ProtocolCallBuilder::BuildDial` (mais campos: número, CLIR, UUS, tipo de chamada). `SIT_SEND_SMS` (`0x0100`,
  ou `0x0101` com *expect more*) leva **259 B** no `BuildSendSms`: `data[0]` = formato/SMSC (0), `data[1]` =
  tamanho do SMSC (0 = usar o padrão), `data[2..13]` = SMSC, `data[14]` = tamanho do PDU (1..244),
  `data[15..]` = PDU em **hex ASCII**; `SIT_IND_NEW_SMS` (`0x010c`) e `SIT_IND_NEW_SMS_STATUS_REPORT`
  (`0x010d`) ainda serão decodificados. O driver ganhou o caminho de teste `troika_modem_sms=<PDU hex>`: após o
  CS/PS registrar, manda `SIT_SEND_SMS` uma vez (SMSC default, `data[14]` = tamanho do PDU, `data[15..]` =
  PDU) e loga só tamanho/causa; as indicações `0x0009`, `0x000a`, `0x010c` e `0x010d` agora aparecem no log
  (SMS só com o tamanho, sem conteúdo). Ainda não testado no aparelho.

**O que o Scion (S9, 25/12) ajuda e o que não ajuda (avaliado em 2026-12-30 08:10):**
o anúncio de 25/12 é o [starlte-cellular.md](https://github.com/Scion-Project/hackios-xnu-kernel/blob/main/docs/devices/starlte-cellular.md)
+ [MODEM-IOS.md](https://github.com/Scion-Project/hackios-xnu-kernel/blob/main/docs/ios27/MODEM-IOS.md), já citados
em [REFERENCIAS.md](REFERENCIAS.md). **Não resolve o bloqueio do troika:** o S9 registra porque o driver `shannon`
fala o SIPC5/canais dele e faz o pre-stage no S-Boot; o troika usa o link legado de 4 MB/quadros EXYNOS, PMU/SMC
e canais próprios (e o `cp_iaa`/attach `0x0D14` de 194 B do S9 não é o nosso `SET_INITIAL_ATTACH_APN` `0x0603`,
que já vai com cause 0). **Ajuda muito na parte de dados/iOS, que ainda não temos:**
- `drivers/modem/sipc/hakios.cell_pdp.c/.h` (MIT-0): interface **`pdp_ip0` de verdade**, ponto-a-ponto, IPv4,
  MTU 1400, fila de 64 pacotes, orçamento de bytes, endereço + rota padrão via `SIOCAIFADDR`/`RTM_ADD`; é a mesma
  para todo modem. Substitui o nosso `en1` fake/ARP/DHCP (`hakios.troika_cell.c`), que só existe porque o
  `pdp_ip0` ainda não estava portado.
- `tools/ios27/modem/scion-celld.c` + `66-celld.sh` + `userland/com.hakios.celld.plist`: daemon root que publica
  `State:/Network/Service/<id>/{IPv4,DNS}` no `configd` (Addresses, InterfaceName `pdp_ip0`, Router = endereço,
  DNS); o IPMonitor cria rota/resolver e os apps usam os dados. No S9 ele lê `kern.hakios.cp.info`/`.addr`
  (`hakios.cell_info.c`); no troika basta adaptá-lo aos `cellular_*` (ou publicar `cp.info`/`cp.addr`).
- `userland/src/telephonyd.m` + `telephonyd_sim.h` + `telephonyd_data.h` + `com.hakios.telephonyd.plist`:
  substituto do CommCenter (serviços `com.apple.commcenter.xpc` e `com.apple.commcenter.coretelephony.xpc`) que dá
  SIM/operadora/sinal/“Dados Móveis” aos clientes CoreTelephony e mata o loop de `IdleTimerReset` do SpringBoard.
  Ele já lê os mesmos `kern.hakios.cellular_{up,registered,bars,dbm,radio,operator}` que o troika publica, mas
  para descrever a assinatura precisa também de `cellular_sim`, `cellular_roaming`, `cellular_plmn` (o S9 publica;
  o troika ainda não) e do formato `cellular_operator` = `"MCC MNC nome"` (hoje é só o nome). O `baseband=1` no
  loader (`telephonyd` + Settings > Mobile Data) também é do S9 e ainda não existe no nosso `xnuloader`.
- `kern.hakios.cellular_data_on` (switch de Dados Móveis) e `scion-fetch` (GET https de teste pelo stack do iOS)
  são portáveis.
**Não se aplica:** driver `shannon`/SIPC5/SBD, pre-stage/UEFI (`cppre.c`), `hakios.ext4ro.h` (o troika já lê
`nv_normal.bin`/`nv_protected.bin` do EFS por ext4 ro). Plano: prioridade continua o registro (CPLOG/SDM);
em paralelo, portar `cell_pdp` + `scion-celld` + `telephonyd` e os `cellular_sim/roaming/plmn` para o dia em que
o registro subir.

**Próximos passos no registro (SIM Vivo válido, usuário confirmou) — estado em 2026-12-30 08:10:**
o CP acampa em células reais (72411/Vivo, 72402/TIM ou 72405/Claro, conforme o boot), lê o SIM/IMSI/IMEI
(Luhn OK), está em seleção automática (`GET_NTW_MODE=0`), tipo preferido 9 aplicado, PS permitido
(`GET_PS_SERVICE=1`) e responde CS 3 (`REG_DENIED`, reject cause 0) / PS 0.

**Já testado e descartado:**
- `SET_UICC_SUBSCRIPTION` com `ActivationStatus=1` (ACTIVATE) e skip (2): **não acampa** (CS 0/RAT 0, 23
  indicações). `0` (DEACTIVATE) é o único que acampa; não é a causa do “SIM inválido”. O padrão de
  `troika_modem_uicc` no código é `0` desde a decisão do mantenedor em 2026-12-30 (antes era `1`, divergência
  registrada e resolvida na seção das ordens de ativação acima).
- `SET_AP_SYSTEM_TIME` (`0x0949`): responde `RCM_E_UNDEFINED_CMD` (`0x16`) e não muda o camp; switch
  `troika_modem_time=1` (padrão off).
- Esperar USIM READY antes do `SET_UICC`, ciclo de energia do SIM (OFF→ON), ciclo de rádio, config antes do
  rádio (sem `0x704`), `SET_PREFERRED_NTW_TYPE` 9/4/1, `SET_PS_SERVICE`, `SET_DUAL_NTW_AND_PS_TYPE`,
  `SET_INITIAL_ATTACH_APN`, `SET_LOGICAL_TO_PHYSICAL_SLOT_MAPPING` (`0x250` = `0x16`), seleção manual
  `72411`/RAT 0 antes e depois do camp (`GENERIC_FAILURE`), `SETUP_DATA_CALL` (cause 0, PDP não ativa).
- Duração total de poll: 40–90 s, sempre CS 3/PS 0. Um único boot (cp3r) acampou em 72411/Vivo — também CS 3.
- `GET_CS_REG_STATE`/`GET_PS_REG_STATE`: `data[1]` (reject cause) = 0; não é rejeição da rede.
- `troika_modem_uicc=1` com DBT/SDM (2026-12-30 17:32–18:10, `modem42`/`modem44`): o SIM fica READY (appState 5)
  após a assinatura, mas o rádio não acampa (CS 0/RAT 0); com RAT 9 o CP tenta LTE na banda 28 e falha 71× no
  decode dos SIBs (`LTERRC_ASN_DECODE_FAIL` → `LTE_CELL_BARRED`); com RAT 2 (WCDMA) também não acampa.
  `troika_modem_uicc=1` + `troika_modem_sim=1` (sem power-cycle/slot map, `modem46`): rádio `STOPPED`, CS 0.
  `troika_modem_uicc=0` + `troika_modem_sim=1` (`modem47`): acampa, CS 3 (TIM 72402). `uicc=2` (skip, SDM
  antecipado, `modem41`): sem `NS_SIM`/`SimState`, CS 0.
- `troika_modem_profile=1` (`SET_DATA_PROFILE` 0x0613, perfil default 3GPP `internet` IP, `modem48`, uicc=0): CP
  aceita (cause 0) mas nada muda — CS 3/PS 0, `SimState(4 → 2)`/`SIM_ABSENT_IND` igual. Um perfil default sozinho
  não destrava; a lista completa de perfis do Android (vários por PLMN/tipo/id) não foi testada.
- **RAW RX/CPLOG:** nos testes `modem26`–`modem28` o RAW RX recebeu só 3 quadros (não-PDP/CPLOG) e **nenhum
  CPLOG**. O CP não manda CPLOG sozinho: o `dmd` do Android abre `/dev/umts_dm0` e escreve os comandos de
  sessão SDM (canal RAW 0x51). O driver já drena/valida o RAW e mostra qualquer CPLOG que chegar.

**Ordem sugerida daqui para frente:**
1. **Registro (bloqueio nº 1)**: o `SimState(4 → 2)`/`SIM_ABSENT_IND` acontece durante o settle do rádio OFF,
  **antes** do `GET_SIM_STATUS` e sem relação com o power-cycle do SIM (`modem46`/`modem47`). Próximos testes:
  as três sequências da hipótese 2 (assinatura antes do rádio, rádio antes da assinatura, espera pelo evento de
  SIM pronto), depois a hipótese 3 (RFS/NV: quais pedidos o CP faz e o que fica sem resposta) e, se sobrar,
   a lista completa de perfis do Android no `0x0613` (vários por PLMN/tipo/id). Com DBT já disponível
   (`troika_modem_sdm=2`), ler no log `IMEI Certi`, `StartFullService`/`start type`, `SIM Invalid`, GMM/PLMN.
2. **Rede/registro de verdade**: com CS 1/5 e PS 1/5, revalidar `SETUP_DATA_CALL`/`GET_DATA_CALL_LIST`, parsear
   IP/máscara/gateway/DNS/MTU (layout `u8 count` + itens; `count × 132/234/239/246` B; 239 B = `dc_type=3`;
   parser `0x1b6750`), chamar `hakios_troika_cell_session(...)` (já portado: `pdp_ip0` do Scion, no lugar do
   `en1`) e testar o RAW TX do PDP (`hakios_troika_data_transmit`), depois `celld`/configd (já portados, não
   testados no aparelho) e os sysctls `cellular_data/ip/gateway/dns/mtu` (o driver ainda não os preenche) e
   `cellular_sim/roaming/plmn`.
5. **SMS/chamadas**: com registro de pé, testar `troika_modem_sms=<PDU hex>` (SMS PDU em hex; 259 B no
   `SIT_SEND_SMS`), decodificar `SIT_IND_NEW_SMS` (`0x010c`)/status report (`0x010d`), mapear `SIT_DIAL`
   (`BuildDial`: 91 B, número até 82, tipo/CLIR), `SIT_ANSWER` (`0x4`, sem payload), `SIT_HANGUP` (`0x8`, 8 B),
   `SIT_IND_CALL_STATE_CHANGED` (`0x9`) e `SIT_IND_CALL_RING` (`0xa`).
6. **2º SIM**: FMT1 (`0xF6`, SIT_1); o driver já lê os dois canais mas só opera no FMT0. Ligar o slot 2,
   `GET_SLOT_STATUS`, assinatura e registro do SIM2.
7. **Driver final**: watchdog/contagem de erros, flow control (REQ_ACK/RES_ACK do RAW/FMT), wrap testado com
   buffers cheios, timeouts/retry do RCM, RAW TX/RX de dados e teste em boot iOS completo (barras/operadora via
   `inject_sb.c`; `cellular_registered=0` hoje deixa o status bar sem operadora).
8. **Isolar SIM/HLR**: testar o chip Vivo noutro aparelho (ou outro chip ativo no troika) para separar
   SIM/HLR de configuração do CP.

Nada disso está resolvido: o modem ainda **não registra** e, sem registro, não há dados/SMS/chamadas.

**O que NÃO fazer:** não iniciar CommCenter/shim sem decisão do mantenedor; não escrever `AP2CP_CFG` fora da
etapa 3; não gravar imagem; nunca gravar `efs`/`modem`/identidade/calibração; não registrar IMEI/ICCID/número
(a leitura dos dois NV do EFS é somente leitura, para a RAM do CP, e só tamanho/CRC vão para o log).

O MAIN começa em `0x40010000` com vetores (`ldr pc, [pc, #0x7c]`) e uma tabela em `+0x80`; o código é grande
(44 MB) e não foi analisado a fundo. O pacote do Android manda `INIT_START`/`PIF_INIT_DONE` só **depois** de o
CP mandar `PHONE_START` (ver `cmd_handler` do vendor: responde `INIT_END`; nada de `PIF_INIT_DONE`). O `PIF_INIT_DONE`
citado no driver do S9 não existe no driver do troika — não enviar.

Imagem e execução (quando o teste for aprovado): no worktree, `make loader-open hello`, `make troika_defconfig &&
LC_ALL=C make kernel`, depois `devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o
xnu-troika-pm5.img troika_pm=5 restart_to=fastboot`, com o boot por RAM (`fastboot boot`), e leitura do log pelo TWRP
([BOOT.md](BOOT.md)). Um teste por vez; aparelho na mão; nada de `fastboot flash`.

### Resultado do teste 1 (visto no aparelho)

Em 2026-12-29, imagem `xnu-troika-pm5.img` (SHA-256
`5758bfa91037a2a093c72062924129104c46f393da955dfcb30b5c58b3e3b611`), por `fastboot boot`, com
`troika_pm=5 usb_gadget=5 restart_to=fastboot` (log:
[2026-12-29-cp1-console.log](logs/2026-12-29-cp1-console.log)):

| Leitura | Valor visto |
|---|---|
| `RESET_SEQUENCER_STATUS` (`0x504`) | `0` (seq 0: domínio nunca ligado) |
| `CP_STAT` (`0x38`) | `0x1` |
| `CENTRAL_SEQ_CP` (`0x280`/`0x284`) | `0x10000` / `0` |
| `SHARED_PWR_REQ_CP_STATUS` (`0x8004`) | `0` |
| power-down `0x1320..0x1338` | `0xfffffffc 0xffffffff 0xfffffffc 0xffffffff 0xffffffff 0xffffffff 0xffffffff` |
| `CLEANY_BUS_CP` (`0x3920`/`0x3924`) | `0x1` / `0x1` |
| `wakeup_stat` (`0x600`/`0x60c`) | `0` / `0` (nenhum bit de CP) |
| mailbox `MCUCTLR/INTMR0/INTSR0/INTMR1/INTSR1` | todos `0` |
| `ISSR[0..9]` | todos `0` |
| estado do AP, mensagem do CP, estado do CP | `0`, `0`, `0` (status 0, LTE active 0, wake lock 0) |

**Visto:** o ABL não liga o domínio do CP, não escreve `AP2CP_CFG` e não deixa o CP rodando; o mailbox e o
`wakeup_stat` estão zerados. O run leu só PMU/mailbox, sem escrita, sem SMC, sem `AP2CP_CFG` e sem tocar em
`0xF0000000`; a sonda terminou e o kernel chegou ao `hello`. **Próximo:** o teste 1b (ler 4 KiB em
`0xF0000000` e conferir `TOC`/`MEM`), depois desenhar a carga (etapa 2).

## O que falta antes de implementar

1. **Etapa 3 vencida**: `PHONE_START` (`0xC8`) e `INIT_END` (`0xC2`) vistos no aparelho; o FMT RX já tem
   quadros `0xABCD` (primeiro `len=20, ch=0xF5`). Próximo teste: registrar o conteúdo dos quadros FMT/RAW
   recebidos e responder ao handshake SIPC4/FMT (o driver GPL do troika diz os comandos: o pacote do Android
   manda `INIT_START`/`PIF_INIT_DONE` só depois do `PHONE_START`; o `INIT_END` já foi respondido).
2. **Link do GPL do troika em XNU**: mapa de 4 MB (`0xBDBD`/`0xAA`, access, filas FMT/RAW), quadros EXYNOS de
   12 bytes, `PHONE_START` → `INIT_END`, canais do DTS. O driver `shannon` do S9 serve de molde para os estágios,
   SMC, sysctls e cuidado com NV, **não** para o link.
3. **NV**: a etapa 2 zerou `NV_NORM`/`NV_PROT`; para rede/SIM de verdade será preciso ler `/nv_data.bin` do EFS
   somente leitura (o fork tem `core/drivers/storage/hakios.ext4.c`; o upstream tem `hakios.ext4ro.h`), sem
   nunca gravar; registrar só tamanho/CRC.
4. **CommCenter**: decidir com o mantenedor entre caminho pequeno (daemon + injeção, já provado no S9) e shim
   IOKit/CommCenter; não iniciar o shim por conta própria. Chamadas/SMS depois de dados e registro.

## Referências

- Device tree do troika: `live-fdt.dtb` / `live-fdt.dts` (pasta local do troika; não vai para o git).
- Kernel GPL do troika: [vizPilot/kernel_motorola_exynos9610, branch `twelve`](https://github.com/vizPilot/kernel_motorola_exynos9610/tree/twelve)
  (`drivers/misc/modem_if`, `drivers/misc/mcu_ipc`, `drivers/soc/samsung/cal-if/exynos9610`, DTS
  `modem-ss360ap-sit-pdata.dtsi`, `arch/arm64/boot/dts/exynos/exynos9610-rmem.dtsi`).
- Upstream que já trouxe o Shannon do S9 e dados no iOS 16.5:
  [Scion-Project/hackios-xnu-kernel](https://github.com/Scion-Project/hackios-xnu-kernel) — `drivers/modem/shannon/`,
  `drivers/modem/sipc/`, `docs/devices/starlte-cellular.md`, `docs/ios27/MODEM-IOS.md`,
  `docs/pixel10-cellular.md`, `tools/starlte-modem-prestage/` (lido em 2026-12-29, commit `1b25c399`; os arquivos
  de driver levam `SPDX-License-Identifier: MIT-0`).
- CommCenter e o que ele pede: `core/userland/mkjobs.py` (comentário que registra a experiência), logs
  `docs/troika/logs/2026-12-28-ios7-toque-usb.log`, `mg_test` no mesmo log.
- Estado geral do port e riscos de memória: [ESTADO.md](ESTADO.md), [RAM.md](RAM.md),
  [DRIVERS.md](DRIVERS.md), [BOOT.md](BOOT.md), [IMAGEM-COMPLETA.md](IMAGEM-COMPLETA.md).
- Código atual (Qualcomm, outro modem): [core/docs/cellular.md](../../core/docs/cellular.md) e
  `core/drivers/modem/`; não confundir com o CP Shannon do troika.
