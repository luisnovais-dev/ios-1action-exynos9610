# Estado no aparelho (2026-12-28)

O que já se faz no Motorola One Action (troika) e o que falta. Tudo pela RAM (`fastboot boot`), com o sistema do iOS
gravado em `system_b`. Detalhes e logs: [IOS-BOOT.md](IOS-BOOT.md).

## Já funciona (visto no aparelho)

| O quê | Observação |
|---|---|
| iOS 16.5 até a tela inicial, 7 núcleos | `SpringBoard` em 13 a 21 s; 38 s com 1 núcleo |
| Tela pela GPU (Mesa/Panfrost, `mali=9 mali_troika=1`) ou por software | 260 MHz por padrão; clock variável com `mali_gov=1` visto até 1053 MHz ([resultados](GPU-RESULTADOS.md)) |
| Toque físico (`himax=1`, imagem `ios3-7n-toque`) | o usuário confirmou; 48 toques no log aos 345 s. Precisão e multitoque não avaliados |
| Abrir os Ajustes, rolar e voltar ao início | feito com os comandos da USB |
| Nível da bateria no iOS | `s2mu106=1`; não comparado com o Android |
| Tecla power | acorda a tela; segurar 6 s encerra a execução |
| Log, captura de tela, toque simulado e reinício pela USB | [IOS-BOOT.md](IOS-BOOT.md#controlar-o-ios-pela-usb-sem-toque-físico) |
| UFS (leitura e autoteste de escrita), temperatura, brilho (`lcd_bl=3`), início do chip Wi-Fi | fora do iOS ([DRIVERS.md](DRIVERS.md)) |

## Pendente

| O quê | Situação |
|---|---|
| Apagar a tela de verdade e bloqueio automático | **visto no aparelho**; consumo não medido ([SONO.md](SONO.md)) |
| Controle de brilho no iOS | código na `main` (`lcd_bl=2`/`3` com o conserto dos pinos), imagem pronta, **não testado no aparelho** |
| Ícone de carregando | leitura do cabo e despejo dos registradores (só leitura) na `main`, **não testados** |
| `/var` persistente | hoje na RAM; instalador corrigido e volume de dados gerado, [falta gravar `userdata` e testar](INSTALACAO.md#privatevar-persistente) |
| GPU: uso longo e fluidez | o clock variável funciona até 1053 MHz (`mali_gov=1`, [resultados](GPU-RESULTADOS.md)); o gargalo visto é a CPU |
| Wi-Fi e Bluetooth no iOS | o chip inicia; busca de redes, conexão e Bluetooth não testados |
| Áudio, vibração, impressão digital | sem driver |
| Sensores e câmeras | drivers novos, **só compilados**: [SENSORES.md](SENSORES.md) (`tsens=`), [CAMERAS.md](CAMERAS.md) (`tcam=`) |
| Carga e USB-PD | o kernel não controla a carga |
| Temperatura da bateria | **não é lida nem vigiada**; adiada ([CARGA.md](CARGA.md#pendência-temperatura-da-bateria-adiada)). Não deixar carregando sem alguém por perto |
| Parada por temperatura (85 °C) | nunca exercitada |
| 4 GB de RAM | `ram_banks=1` funciona com o `hello` (3606 MiB) e o iOS chegou à tela inicial com ele (3602 MiB, uns 7 min); uso longo e GPU não testados ([RAM.md](RAM.md)) |
| 8 núcleos no iOS | imagem antiga pronta, não iniciada |
| Modem | última etapa |
| Margens da tela | o furo da câmera cobre o relógio |

Logs do iOS: [sem GPU](logs/2026-12-28-ios5-7nucleos-usb.log), [com GPU](logs/2026-12-28-ios6-gpu-usb.log),
[com toque](logs/2026-12-28-ios7-toque-usb.log).

**Cuidados:** segurar o power por 6 s já deixou o aparelho em bootloop e trocou o slot para o `a`
(`fastboot set_active b` resolve). Para reiniciar, prefira `echo return > /dev/ttyACM0` ou volume para baixo + power.

A `main` juntou em 2026-12-28 o trabalho de GPU, 4 GB, imagens no macOS, `/var`, brilho e carga. **O conjunto
ainda não foi compilado nem iniciado depois da junção**; cada parte foi testada (ou não) no seu próprio branch. Em
andamento, fora da `main`: energia, sensores e câmeras, áudio, CPU, Metal e Wi-Fi/Bluetooth ([ROTEIRO.md](ROTEIRO.md)).

## Continuar pelo MacBook

1. Atualize o clone: `git pull` na `main`.
2. Kernel e imagens `hello` se compilam no Mac ([BOOT.md](BOOT.md)). **As imagens do iOS que rodaram foram geradas no Linux
   x86-64** ([IMAGENS.md](IMAGENS.md); desde 2026-12-28 também [no macOS](IMAGENS.md#no-macos), sem boot no aparelho); copie as prontas pela rede local. Elas têm o `ref_fnv` do aparelho: não publicar.
3. Boot: `fastboot getvar current-slot` (deve ser `b`) e `fastboot boot xnu-troika-....img`.
4. No Mac a porta é `/dev/cu.usbmodem*`: `cat /dev/cu.usbmodem*` para o log, `echo return > /dev/cu.usbmodem*` para
   reiniciar, e `python3 core/tools/usb-shot.py -n 3 -o tela.png` para capturar a tela.

### Testado no Mac (2026-12-28)

Num MacBook (M1), com a `xnu-troika-ios3-7n-toque.img` (SHA-256 `696ab801…`, [IMAGENS.md](IMAGENS.md)) por
`fastboot boot`, slot `b` ([trecho do log](logs/2026-12-28-mac-usb.log)):

| O quê | Resultado |
|---|---|
| Porta serial | `/dev/cu.usbmodem01`, cerca de 5 s depois do `fastboot boot` |
| Log (`cat` na porta, depois `echo log`) | funcionou |
| `usb-shot.py -n 3` | funcionou (360×840) |
| Captura aos ~90 s | toda preta; depois de um `touch` simulado, a tela inicial (provável tela apagada, não conferido) |
| `touch 614 710` (ícone Settings) | os Ajustes **não** apareceram na captura seguinte; não repetido |
| `echo return` | de volta ao fastboot em 7 s, slot `b` |

A tela física não foi observada neste teste. As imagens vieram do computador Linux por `rsync` sobre Tailscale e o
`shasum -a 256 -c SHA256SUMS` deu OK nos 16 arquivos.
