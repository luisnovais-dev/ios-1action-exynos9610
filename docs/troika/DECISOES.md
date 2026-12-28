# Decisões e tropeços do port do troika

Registro de 2026-12-27 (pendências revistas em 2026-12-28), tirado dos documentos, logs e `git log`. Passo a passo resultante: [PORTAR.md](PORTAR.md).

## Decisões

| Escolha | Por quê | Alternativas deixadas |
|---|---|---|
| Base: [nespaces/ios-a50-exynos9610](https://github.com/nespaces/ios-a50-exynos9610), iOS 16.5 (20F66) | mesmo SoC; GIC, UFS, GPU e Wi-Fi no mesmo lugar | outros ports: tabela em [README.md](README.md) |
| Shim próprio, sem UEFI | o A50 já fazia assim; o UEFI alternativo do troika só tinha tela e shell, segundo o README dele | [vizPilot/edk2-troikane](https://github.com/vizPilot/edk2-troikane) |
| Análise estática antes de compilar | saber o que o A50 faria de errado nesta placa (framebuffer, log, pinos) | compilar e ver |
| Sonda antes do XNU | separar "a imagem não roda" de "o kernel falhou" | ir direto ao kernel |
| Só `fastboot boot` | nada gravado: segurar o power desfaz | gravar em um slot |
| Primeiro boot com um núcleo, sem armazenamento, sem watchdog armado | menos causas possíveis; o bit do PMU do 9610 não foi conferido | tudo ligado |
| Framebuffer do bootloader, sem inicializar o display | em modo vídeo, escrever na memória já aparece ([DISPLAY.md](DISPLAY.md)) | driver DECON/DSIM |
| Reconhecer a placa pelo `model` | o `compatible` é igual ao do A50 | argumento de boot |
| Toque escrito do zero, só de fatos | GPL é incompatível com a APSL 2.0 do diretório | portar o driver da Motorola |
| UFS: somente leitura por padrão e lista de permissão | as listas herdadas não tinham as partições da Motorola | só lista de proibição |
| Um teste por vez, hash e log registrados | saber qual mudança causou o quê | juntar testes |
| Sessões paralelas, cada uma em um branch | drivers independentes avançam juntos | uma sessão só |
| 4 GB de RAM por `ram_banks=1`, desligado por padrão | a janela continua contínua; os outros bancos entram pelo pmap ([RAM.md](RAM.md)) | visto no aparelho, também com o iOS |
| Não recuperar as reservas do modem e da imagem de boot | sem respaldo em outros ports ([RAM.md](RAM.md)) | decidido |

## O que falhou e como foi achado

| Sintoma | Como foi achado | Causa | Saída |
|---|---|---|---|
| `fastboot boot` do TWRP: "Booting FAILED" | mensagem do fastboot | verificação do `vbmeta` ligada | desativá-la ([GUIA.md](GUIA.md)) |
| análise inicial apontava outro painel | sysfs e `dmesg` no Android | o nó `nt36672a` do DT não é o painel montado (é o HX83112A) | ler o aparelho, não só o DT |
| framebuffer "em 0xEC000000" | desmontagem do bootloader; confirmado pela sonda | 0xEC000000 é o início da reserva; o desenho começa em 0xED000000 | `TROIKA_FB_BASE` |
| sonda reiniciava em cerca de 1 s | ela aparecia na tela por um instante; depois, foto do relatório | `CNTFRQ_EL0 = 0`: toda espera acabava na hora | 26 MHz do device tree ([SONDA.md](SONDA.md)) |
| pstore sem texto da sonda | `/sys/module/ramoops/parameters` | o ramoops em uso é `log_pstore_user` (0xF9410000), não `log_pstore` | endereço corrigido no shim, loader e sonda ([RAMOOPS.md](RAMOOPS.md)); o log da primeira imagem não aparecia no TWRP |
| logs fora do repositório | notado depois do primeiro boot | regra `*.log` do `.gitignore` | copiados e adicionados à mão (758c13e) |
| 2 núcleos: `EARLY KERNEL EXCEPTION esr=96000021` | `elr` caía no `ldp [x0]` de `other_cpu_entry`, falha de alinhamento | o EL3 da Motorola não entrega o `context_id` em `x0` | endereço calculado pelo PC (ed142e8) |
| temperatura `-273000` | log do primeiro boot | driver fora do defconfig, sem `tmu9610=`, e sem se registrar em `kern.hakios.thermal_*` | os três corrigidos (76c5845) |
| UFS herdado podia escrever onde não devia | leitura do código, antes de qualquer teste | listas da Samsung; o modo próprio não respeitava `ufs_native_ro=1` | lista de permissão (365bae6) |
| pinos do A50 perigosos no troika | cruzamento do DT com os drivers | gpa1-3 é reset do toque; gpa2-1 é IRQ do S2MU106 | drivers fora do defconfig |
| compilação do A50 falha em máquina limpa | ao gerar a linha de base | `uuid-dev`, `SHELL=/bin/bash`, `LC_ALL=C` e outras | tabela em [BOOT.md](BOOT.md) |

## Núcleos no iOS (2026-12-28)

O primeiro boot foi com 1 núcleo e iniciou o iOS. Agora: **7 primeiro** (`cpus=7 bootcpu=4
psci_low=0xDA400000`, com vigia); **8** (`bootcpu=0`, sem vigia) só se os 7 ficarem estáveis com o iOS
([IOS-BOOT.md](IOS-BOOT.md)).

## Decisões de 2026-12-28

- O objetivo é um aparelho utilizável, com fluidez.
- O XNU vai morar em `boot_b`; iniciar pela RAM continua sendo o caminho de teste. A gravação ainda não funcionou
  ([IMAGEM-COMPLETA.md](IMAGEM-COMPLETA.md#gravação-no-boot_b-falhou)).
- O 8º núcleo não está descartado; a vigia sem ocupar núcleo é o watchdog de hardware.
- Imagem completa: GPU até 1053 MHz, bloqueio em 30 s, volta ao fastboot após 600 min.

## Em aberto

- Toque: no barramento rápido a leitura leva 2,8 ms e os arrastes saem inteiros, mas 569 de 6920 leituras tiveram
  checksum errado ([log](logs/2026-12-28-toque-3-console.log)). Hipótese, não testada: o relatório troca no meio da
  leitura ([TOQUE-TESTE.md](TOQUE-TESTE.md)).
- O desligamento por software nunca foi visto disparar.
- Carga só por cerca de 90 s ([SMP-RESULTADOS.md](SMP-RESULTADOS.md)); estabilidade em uso longo não se sabe.

Resolvido depois do registro: o sensor de temperatura 1 (lia -242,5; o campo está em [17:9], commit 0005faf) lê
valores coerentes no aparelho ([log](logs/2026-12-27-gpu-9-console.log)).
