# Melhorias de Wi-Fi: identificação errada, 5 GHz e o resto

Investigação de 2026-12-28 sobre [WIFI-BT.md](WIFI-BT.md), o código em `core/drivers/wifi/` e o log da rodada
daquela noite (17.558 linhas, varredura e conexão reais). Nada aqui foi testado no aparelho depois da rodada.

## O que a rodada mostrou

- A varredura ouviu 330 redes anunciadas, todas em 2,4 GHz, canais 1 a 11. Nenhuma frequência de 5 GHz
  aparece, porque o driver nunca pede esses canais.
- A conexão funcionou e houve tráfego DHCP. Os Ajustes, porém, mostram a rede WPA2 como WEP e IP, máscara e
  roteador em branco, como já registrado no sétimo teste de [WIFI-BT.md](WIFI-BT.md#sétimo-teste-scsc6-no-ios).

## Por que os Ajustes chamam WPA2 de WEP: causa provável

Três respostas do `hakios.apple80211.c` decidem o que os Ajustes entendem de segurança, e as três são
frágeis:

1. **AUTH_TYPE (pedido 2)** responde `lower = 1, upper = 8` quando o beacon tem elemento RSN (48), e
   `upper = 0` quando não tem. O comentário diz "open system, then WPA2 with a passphrase", mas o valor 8
   nunca foi conferido contra o que o userland 16.5 espera para WPA2-PSK. Se 8 for outro modo, os Ajustes
   classificam pelo que recebem, não pelo que aconteceu na associação, que funciona.
2. **O resultado da varredura e da rede atual** (`give_network`) copia `capability` e os elementos do beacon.
   Se o bit de privacidade (`0x10`) vem ligado e o elemento RSN não chega íntegro aos Ajustes, a leitura
   clássica de "privacidade sem RSN" é WEP. O driver corta os elementos quando não cabem no espaço que o
   chamador declarou (`elements_length` vira 0 em vez de truncar), e beacon com muitos elementos pode perder
   justamente o RSN.
3. **CAPABILITIES (pedido 12)** anuncia WPA2, mas não anuncia nada de WPA3, PMF nem largura de canal além de
   20 MHz. Isso não causa o WEP, mas limita o que os Ajustes oferecem.

A associação em si está certa: o `hakios.scsc.c` lê o RSN do beacon, recusa rede protegida por algo anterior
ao WPA2 e monta o elemento RSN da associação. O erro é de apresentação, não de conexão. A correção é conferir
os valores de AUTH_TYPE e a entrega dos elementos contra um log de pedidos do userland, um teste só de leitura
de log, sem mudar a associação.

## IP em branco nos Ajustes

Não é falta de endereço: houve DHCP e tráfego. É falta de serviço: o `configd` não tem serviço para o `en0`
nesta imagem, e quem pediu o DHCP foi o `net_test` dos trabalhos de inicialização. Os Ajustes leem do
`configd`, não da interface. A correção é registrar o serviço IPConfiguration para o `en0` na imagem do iOS,
o que também deve corrigir o proxy HTTP aparecendo como "Manual" sem ninguém configurar, outra leitura de
estado que o `configd` não tem.

## O que falta para 5 GHz

O chip S620 e o firmware `mx140` são de banda dupla no aparelho de fábrica; o limite é nosso, em três lugares:

1. **Regra regulatória fixa só de 2,4 GHz.** Sem `slsi_reg_database.bin` no `vendor`, o
   `a50-scsc-country.py --2g4` grava uma regra só, canais 1 a 11 a 20 dBm. Verificação de 2026-12-28:
   o `vendor.img` do firmware XT2013-1 guardado no MacBook foi convertido de sparse para raw no desktop e
   a busca por strings na imagem não encontrou `slsi_reg_database.bin` nem `scsc_country`, embora tenha
   encontrado `wlan.hcf` e `bt.hcf`, os arquivos de configuração do chip. Strings não é listagem de
   diretório, mas o nome de um arquivo presente apareceria nas entradas do sistema de arquivos; a ausência
   sustenta a afirmação do `WIFI-BT.md` para esse firmware. As regras brasileiras de 5 GHz terão de vir
   de fonte regulatória conferida, não desse `vendor`. Sem regra de 5 GHz, o firmware não
   transmite nem associa em 5 GHz, mesmo escutando. Falta gravar as regras brasileiras de 5 GHz (canais 36 a
   64 e 100 a 165, com DFS e limites de potência por faixa) no mesmo formato de 7 octetos, a partir de fonte
   regulatória conferida, não de memória.
2. **Varredura e lista de canais só de 2,4 GHz.** `scsc_channels` devolve 11 canais passivos de 2,4 GHz, e os
   pedidos de varredura montam a lista fixa 2412 a 2462 MHz. Falta incluir os canais de 5 GHz, passivos nos de
   DFS, e anunciar largura de 40/80 MHz no CHANNELS_INFO, que hoje só anuncia 20 MHz.
3. **Taxas e capacidades.** O join monta taxas 802.11g e o elemento HT; para 5 GHz com ganho real falta o VHT
   (802.11ac) no elemento de associação e nas capacidades anunciadas. Sem VHT, 5 GHz funciona em 802.11a/n,
   mais rápido que 2,4 GHz congestionado, mas longe do teto do chip.

Ordem segura: primeiro só escutar em 5 GHz (varredura passiva, sem regra nova de transmissão), depois regra
regulatória e associação em canal sem DFS, por último DFS e VHT.

## Outras melhorias, em ordem de valor

- **Endereço de fábrica.** Wi-Fi e Bluetooth usam endereço de diagnóstico; o de fábrica está nos bootargs e no
  `mac.info`, que só existe em `fw/`. Sem ele, a rede vê outro aparelho a cada imagem e o roteador não reconhece
  reserva de IP.
- **Sono e potência.** POWERSAVE (pedido 5) não é respondido; sem ele o rádio fica acordado e o consumo em
  espera é o do chip ligado. Ligar ao sono do sistema pede cuidado com o watchdog e com a volta.
- **Roaming e banda.** Sem varredura em segundo plano respondida (BACKGROUND_SCAN, pedido 47) nem preferência
  de banda, o aparelho fica no ponto de acesso em que entrou, mesmo com sinal fraco. Com 5 GHz, preferência
  por 5 GHz com volta para 2,4 GHz é o comportamento esperado.
- **Coexistência com Bluetooth.** Mesmo chip, antenas compartilhadas no desenho de fábrica. Bluetooth no iOS
  ainda não foi testado; testar Wi-Fi sob carga com busca BLE ao mesmo tempo antes de declarar os dois prontos.
- **WPA3 e PMF.** A associação só monta WPA2-PSK. Rede só WPA3 não entra; rede mista entra como WPA2. É
  melhoria posterior a 5 GHz, porque mexe na associação, não só na apresentação.

## Sequência de testes, um por vez

1. Log de pedidos apple80211 durante abrir os Ajustes já conectado: conferir AUTH_TYPE e elementos entregues.
   Evidência: valores pedidos e respondidos; critério de parar: se AUTH_TYPE já estiver certo, a causa é a
   entrega dos elementos.
2. Correção da apresentação e mesmo teste: Ajustes mostram WPA2. Sem mudar associação.
3. Serviço do `configd` para o `en0`: IP, máscara, roteador e proxy corretos nos Ajustes, Safari abrindo.
4. Varredura passiva incluindo 5 GHz, imagem `hello`: redes de 5 GHz no log, sem transmitir. Parar se o
   firmware recusar a lista de canais.
5. Regra regulatória brasileira de 5 GHz e associação em canal sem DFS pelos Ajustes: conectar, DHCP, página.
6. Canal DFS e, depois, VHT: velocidade medida contra o mesmo ponto em 2,4 GHz.
7. Endereço de fábrica, sono do rádio e coexistência com Bluetooth, nessa ordem, cada um com uso longo.

## Regra brasileira de 5 GHz e o que os outros ports fazem (2026-12-28)

Fontes: Ato Anatel nº 14.448/2017, itens 10 e 11, na leitura consolidada da atualização das regras do
Brasil no `wireless-regdb` (2022, com os itens citados um a um) e na tabela atual do Brasil dessa base.
O Ato nº 14.158/2025 revisou requisitos de radiação restrita para homologações novas a partir de 2026;
para um cliente Wi-Fi existente, as faixas e limites abaixo são os que a base regulatória do Linux
carrega hoje.

| Faixa (MHz) | Canais de 20 MHz | Ambiente | DFS | EIRP máximo na base | Largura máxima na base |
|---|---|---|---|---|---|
| 5150–5250 | 36, 40, 44, 48 | só interno | não | 27 dBm | 80 MHz |
| 5250–5350 | 52, 56, 60, 64 | só interno | sim | 27 dBm | 80 MHz |
| 5470–5725 | 100–140, passo 4 | interno ou externo | sim | 27 dBm | 160 MHz |
| 5725–5850 | 149, 153, 157, 161, 165 | interno ou externo | não | 30 dBm | 80 MHz |

Detalhes que a tabela resume: os 27 dBm das três primeiras faixas já são o limite sem TPC (o Ato pede
TPC com redução de pelo menos 6 dB abaixo de EIRP médio de 30 dBm, ou teto reduzido sem TPC); o canal
144 fica fora, porque se estende até 5730 MHz e a faixa de DFS termina em 5725 MHz; 5350–5470 MHz não
é faixa de Wi-Fi no Brasil; em 5725–5850 MHz o limite do Ato é potência conduzida de 1 W com ganho de
antena de até 6 dBi, que a base expressa como 30 dBm de EIRP. Larguras de 20/40/80 MHz cabem nas quatro
faixas; 160 MHz só aparece na faixa de 5470–5725 MHz e não é meta deste chip por ora.

**Como o ios-hyper trata isso.** Não trata: no `melvincarroz/ios-hyper` o pedido de código de país
(COUNTRY_CODE, ioctl 51) não é implementado, a varredura usa um código fixo que não é o do país do
usuário e pede canais de 5 GHz de 5180 a 5805 MHz de forma ampla, herdado do driver ath12k e do
firmware Qualcomm do aparelho. É o "aberto amplamente": funciona porque o firmware do chip aceita, não
porque exista regra conferida. Outros ports da linhagem HakiOS herdam o mesmo desenho do driver de
origem de cada chip, sem base regulatória própria no repositório.

**Recomendação para o troika: regra brasileira conferida, não aberto.** Aberto amplamente tem três
problemas aqui. Legal: transmitir fora das faixas e potências do Ato, ou em canal DFS sem detecção de
radar, é operar fora da radiação restrita, e o aparelho é usado no Brasil. Técnico: o firmware SCSC
sem país só escuta, então "aberto" neste chip significaria inventar regras largas no mesmo formato, sem
ganho sobre gravar as regras certas, que são quatro linhas. De manutenção: regra conferida com fonte
citada é revisável; regra larga sem fonte vira o próximo "quem disse?".

**Tabela pronta para o formato do `a50-scsc-country.py`, com o que falta.** O formato é: código `BR`,
região DFS (1 octeto), número de regras e, por regra, início e fim em meios-MHz, largura máxima,
potência em dBm e flags (7 octetos). As quatro regras de 5 GHz, somadas à atual de 2,4 GHz, seriam:

| Início–fim (MHz) | Largura | Potência proposta | Flags |
|---|---|---|---|
| 2402–2472 (atual) | 40 | 20 dBm | 0 (atual) |
| 5150–5250 | 80 | 20 dBm | interno, sem DFS |
| 5250–5350 | 80 | 20 dBm | interno, DFS |
| 5470–5725 | 80 | 20 dBm | DFS |
| 5725–5850 | 80 | 20 dBm | sem DFS |

A potência proposta é 20 dBm, a mesma da regra atual de 2,4 GHz e abaixo de todos os tetos da tabela:
cliente não precisa do teto, e potência menor é margem contra erro de ganho de antena não medido. O que
**não** dá para montar sem inventar: o valor numérico das flags (interno, DFS) e da região DFS no
formato da Samsung, que só aparecem dentro de um `slsi_reg_database.bin` de outro aparelho ou do código
do driver de origem. Sem esses dois valores conferidos, gravar a tabela é chute no octeto que decide
justamente o comportamento em canal de radar. O caminho é ler as flags de uma base Samsung legítima
(outro aparelho do mantenedor ou fonte pública do driver) ou provar por teste controlado, primeiro só
escutando em 5 GHz e associando em canal sem DFS (36–48 ou 149–165), onde flag errada de DFS não
transmite sobre radar.

Fontes desta seção: [atualização das regras do Brasil no wireless-regdb](https://www.spinics.net/lists/wireless-regdb/msg01541.html),
[tabela atual do Brasil](https://regdb.lizardsystems.com/country/BR),
[issue do ios-hyper sobre código de país não implementado](https://github.com/melvincarroz/ios-hyper/issues/22) e
[issue do ios-hyper com a varredura ampla de 5 GHz](https://github.com/melvincarroz/ios-hyper/issues/23).

## Flags e região DFS resolvidas no driver de origem (2026-12-28)

O que faltava acima foi encontrado no driver SCSC público de origem, sem precisar de base de outro
aparelho. Fatos, com crédito; nenhum código copiado:

- O enum de flags do firmware, `slsi_fw_regulatory_rule_flags` no `mgt.h` do driver SCSC (kernel
  Samsung público, por exemplo o `android_kernel_samsung_gta4xl` da LineageOS): `NO_IR = 1<<0`,
  `DFS = 1<<1`, `NO_OFDM = 1<<2`, `NO_INDOOR = 1<<3`, `NO_OUTDOOR = 1<<4`. Não é o enum do nl80211,
  onde DFS é `1<<4`; é formato próprio, e o driver remapeia um para o outro em
  `slsi_remap_reg_rule_flags()` no `mgt.c`. Interno é `NO_OUTDOOR` (`0x10`), DFS é `0x02`, os dois
  juntos `0x12`. Não há flag de TPC neste formato; o TPC entra pela potência reduzida, como na tabela.
- O `slsi_mlme_set_country()` no `mlme.c` do mesmo driver envia as flags da base cruas, sem remapear,
  no último octeto de cada regra de 7 octetos. Logo, o octeto de flags da nossa tabela é esse enum.
- A região DFS da base é atribuída direto ao `dfs_region` do cfg80211 em `slsi_reg_mib_to_regd()`, ou
  seja, usa a numeração do nl80211: 0 não definida, 1 FCC, 2 ETSI, 3 JP. O Brasil é DFS-FCC na base
  `wireless-regdb`, logo região **1**.
- O `reg_info.h` confirma o formato do arquivo que a nossa ferramenta já lê: faixas, regras com
  `max_eirp` e `flags`, coleções e países com `alpha2` e `dfs_region` nos dois primeiros bits.

Tabela brasileira completa em bytes, pronta para o `scsc_country.bin` (potência proposta de 20 dBm,
largura de 80 MHz em 5 GHz, como acima). Ainda não testada no aparelho:

| Regra | Flags | 7 octetos |
|---|---|---|
| 2402–2472, 40 MHz, 20 dBm | `0x00` | `c4 12 50 13 28 14 00` |
| 5150–5250, 80 MHz, 20 dBm | `0x10` (só interno) | `3c 28 04 29 50 14 10` |
| 5250–5350, 80 MHz, 20 dBm | `0x12` (interno, DFS) | `04 29 cc 29 50 14 12` |
| 5470–5725, 80 MHz, 20 dBm | `0x02` (DFS) | `bc 2a ba 2c 50 14 02` |
| 5725–5850, 80 MHz, 20 dBm | `0x00` | `ba 2c b4 2d 50 14 00` |

Arquivo inteiro, 39 octetos (`BR`, região 1, 5 regras, regras acima):

    42 52 01 05 c4 12 50 13 28 14 00 3c 28 04 29 50 14 10 04 29 cc 29 50 14 12
    bc 2a ba 2c 50 14 02 ba 2c b4 2d 50 14 00

Fontes desta seção: driver SCSC público no kernel Samsung
([mgt.h](https://github.com/LineageOS/android_kernel_samsung_gta4xl/blob/lineage-20/drivers/net/wireless/scsc/mgt.h),
[mgt.c e mlme.c no kernel do Galaxy A50](https://github.com/prashantpaddune/android_kernel_samsung_a50dd/tree/master/drivers/net/wireless/scsc))
e [Brasil como DFS-FCC no wireless-regdb](https://lore.kernel.org/wireless-regdb/1383169509-22619-6-git-send-email-mcgrof@do-not-panic.com/T/).
