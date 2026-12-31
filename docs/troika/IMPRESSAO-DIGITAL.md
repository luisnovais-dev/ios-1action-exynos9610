# Impressão digital: desenho e limites

**Estado (2026-12-31): sem driver, nada testado no aparelho.** Este documento é o desenho off-line da frente de
sensores e impressão digital, no mesmo padrão de estágios de [SENSORES.md](SENSORES.md): leitura antes de qualquer
escrita, um boot por vez pela RAM, e nenhum dado de digital guardado em lugar nenhum. A fila de testes dos sensores
está em [SENSORES-TESTES.md](SENSORES-TESTES.md); a digital só entra nela depois que o leitor for identificado.

## O limite honesto, primeiro

Sem SEP (Secure Enclave) não há Touch ID de verdade. No iOS, o cadastro da digital, o desbloqueio biométrico e as
chaves do Keychain liberadas por biometria são amarrados ao Secure Enclave e ao pareamento dele com o sensor: é o
enclave que guarda o modelo, confere a leitura e assina a liberação. Este aparelho não tem esse enclave para o iOS,
então mesmo que o leitor responda perfeitamente, o máximo que dá para publicar é **evento de toque e presença de
dedo** — o leitor como botão ou gesto. Desbloqueio biométrico, cadastro nos Ajustes e liberação de chave não são
prometidos, e nenhuma imagem de digital é guardada no aparelho, no log ou no repositório.

## O que se sabe do leitor

- O [ROTEIRO.md](ROTEIRO.md) nomeia o leitor como **ET320, da EgisTec**, por último junto do NFC, e
  [sessoes/digital-nfc.md](sessoes/digital-nfc.md) registra "nada feito" em 2026-12-29.
- Registros públicos do troika nomeiam o sensor como "egis". Isso é nome de família, não ligação: **barramento,
  endereço, pinos de reset e de interrupção e alimentação do ET320 no XT2013-1 não estão documentados neste
  repositório** e não foram confirmados em fonte confiável nesta rodada. Qualquer barramento ou pino escrito aqui
  hoje seria chute, então não está escrito.

## O que falta identificar, e como

1. **No device tree do aparelho**: procurar o nó do leitor (nome, `compatible`, barramento e endereço, GPIOs de
   reset e interrupção, reguladores). É a mesma fonte que nomeou os pinos do toque e das teclas
   ([CONTINUAR.md](CONTINUAR.md)).
2. **No log do Android do próprio aparelho**: o driver do leitor anuncia o chip ao subir, como o log do hub nomeou
   os chips de sensores ([SENSORES.md](SENSORES.md)).
3. **No kernel GPL da Motorola** ([vizPilot/kernel_motorola_exynos9610](https://github.com/vizPilot/kernel_motorola_exynos9610)):
   só como fonte de fatos lida sem cópia, que é o padrão do repositório — o nome do driver, o barramento e os pinos
   são fatos; o código é GPL e não entra aqui.

Só com barramento, endereço e pinos vindos de uma dessas fontes o desenho abaixo vira código.

## O desenho, em estágios

Mesmo formato dos sensores (`tsens=`): boot-arg próprio, um estágio por boot, cada um dito antes de ser feito, e a
fila para na primeira falha.

| Estágio | O que faz | O que prova |
|---|---|---|
| 1 | só lê: estado dos pinos, do barramento e da alimentação, sem tocar no leitor | a ligação lida do device tree é a que o aparelho tem |
| 2 | lê só a identidade do leitor no barramento identificado; nada é escrito nele | o chip responde, e é o ET320 esperado |
| 3 | configura o mínimo para detectar presença e publica toque/presença de dedo como evento | o dedo encostando e saindo vira evento, sem imagem guardada |

Regras que valem em todos os estágios: imagem com `restart_to=fastboot`, boot pela RAM, hash e log registrados,
nenhuma escrita em partição, e nenhum quadro de imagem de digital em log, arquivo ou repositório — no estágio 3 só
saem o evento e o instante dele.

## Não sabido

- Barramento, endereço, pinos e alimentação do ET320 neste aparelho (acima, e como identificar).
- Se o leitor responde sem o firmware ou o serviço do Android que o acompanha.
- Se presença de dedo dá para ler sem capturar imagem; se só der com captura, o estágio 3 não roda como desenhado e
  o desenho é revisto antes, não depois.
- Qualquer uso além de toque/gesto: fora do alcance sem SEP, como está no limite honesto.
