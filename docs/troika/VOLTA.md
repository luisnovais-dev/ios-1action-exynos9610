# Para onde o aparelho volta (fastboot ou recovery)

Análise feita no computador em 2026-12-28. **No aparelho, só `restart_to=fastboot` no fim normal de um teste passou** (abaixo); o resto não
foi testado.

Hoje o fim de um teste (retorno do kernel ou travamento visto pelo vigia) é o reset por software do PMU, sem motivo
escrito: o aparelho tenta o boot normal. Com o `system_b` regravado, o Android desse slot não inicia mais.

## O que o bootloader e o kernel do aparelho fazem

Lido na desmontagem de `bootloader_a` e do kernel do `boot_stock.img` (cópias locais, fora do repositório):

- O bootloader lê o motivo em `0x1186081C` (PMU), guarda e **zera** esse registrador e o `SYSIP_DAT0` (`0x11860810`).
- O kernel Android escreve ali antes de reiniciar, e depois faz o mesmo reset por software (`PMU+0x400`):

| Pedido | `+0x810` | `+0x81C` |
|---|---|---|
| `reboot bootloader` / `fastboot` | `0xFC` | `0x77665500` |
| `reboot recovery` | `0xFF` | `0x77665502` |

- O bootloader compara o motivo com `0x77665500` e com `0x77665502` em pontos diferentes. Que o primeiro leva ao
  fastboot e o segundo ao recovery é **leitura nossa** desses nomes e valores, a confirmar no aparelho.

## O que foi feito: `restart_to=` (opt-in)

`restart_to=fastboot` ou `restart_to=recovery` faz o loader escrever os dois registradores **logo no começo** e de novo
antes de reiniciar. Sem o argumento, nada muda. Só registradores do PMU: nenhuma partição é escrita (não se usa a
`misc`).

## Confirmado no aparelho: `restart_to=fastboot`

Uma execução, por `fastboot boot`, `cpus=1 loader_return_after=60`,
[log](logs/2026-12-28-volta-fastboot-console.log) (`volta:linha`):

- o loader escreveu `+810 fc, +81C 77665500` no começo (`volta:15`) e reiniciou por SWRESET (`volta:50`);
- depois dos 60 s o aparelho apareceu no fastboot (visto na hora, não está no log);
- o TWRP, iniciado pela RAM a partir do fastboot, leu o `console-ramoops` com o log do XNU: **o ramoops sobreviveu a
  essa passagem.**

Escrito no começo, o motivo **pode** valer também para um reset que o loader não faz (watchdog, power segurado). Não se
sabe se esses resets preservam o PMU. **Não testados:** `recovery`, travamento (`hang_after`) e a volta ao boot
normal com `fastboot reboot`.

**Qual usar:** `fastboot` primeiro. O troika não tem partição recovery: o recovery é o ramdisk do `boot_a`/`boot_b`,
hoje o TWRP. Se um dia o XNU for gravado no `boot_b`, "recovery" deixa de ser o TWRP; o fastboot não depende disso.
Do fastboot, `fastboot boot twrp-...img` para ler o log. O ramoops sobreviveu a essa passagem numa execução.

## Como testar o que falta (quando houver autorização)

1. Depois do teste com `fastboot`, `fastboot reboot` deve voltar ao boot normal (o bootloader zera o motivo).
2. `restart_to=fastboot hang_after=45 cpus=7 bootcpu=4 psci_low=0xDA400000`: o travamento também deve cair no
   fastboot. Antes de regravar o `system_b`.
3. `restart_to=recovery`: passa se abrir o TWRP.

## O que falta no vigia de travamento

- **Com `bootcpu=0` (o padrão de um núcleo) não há vigia:** um kernel travado fica travado até o power. O vigia só
  existe com `bootcpu` diferente de 0, o que no troika foi testado com 2 ou mais núcleos; `cpus=1 bootcpu=4` nunca foi
  testado.
- **Travamento do SoC inteiro ou do próprio loader** não é visto. Para isso serve o watchdog de hardware, que as imagens
  desligam (`wdt=0`): no troika os endereços vêm do 9810 e o bit no PMU não foi conferido. Falta ler esses registradores
  no aparelho, armar com um prazo longo e ver se o reset preserva o motivo. Investigação em etapas, aberta em
  2026-12-28: [WATCHDOG.md](WATCHDOG.md).
- **Energia:** se o reset forçado pelas teclas apaga o PMU, `restart_to` não ajuda nesse caso (não se sabe).
- **Slot A/B:** o bootloader conta tentativas por slot. Um `boot_b` gravado que nunca se marque como bom pode ser
  abandonado pelo outro slot (**hipótese**, só os textos do bootloader). Pela RAM (`fastboot boot`) isso não se aplica;
  conferir `fastboot getvar all` antes de gravar qualquer `boot`.
