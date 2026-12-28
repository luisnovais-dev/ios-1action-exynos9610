# Apagar e acender a tela, e bloqueio automático

Escrito em 2026-12-28. **Compilado; nada testado no aparelho.**

## Como funciona
O iOS já avisa o kernel: o `backboardd` chama o seletor 12 do `IOMobileFramebuffer` (0 ao bloquear pelo power, 1 ao
acordar; patch 1522). No troika não havia driver de painel registrado, e a tela só ficava preta.

| Boot-arg | Apagar | Acender |
|---|---|---|
| `hx83112a=1` (com `lcd_bl=3`) | desliga o chip da luz (registrador 0x10, bit 0) | liga de novo, no mesmo brilho |
| `hx83112a=2` | o de cima e DCS `28`, `10` ao painel | DCS `11`, `29` e depois a luz |

Os atrasos do nível 2 são os do kernel GPL do aparelho (`dpu20/panels/hix83112a_lcd_ctrl.c`). O Android também corta os
trilhos do painel e reenvia uma tabela de inicialização. **Não se sabe** se o painel volta do sono sem ela; é o que o
nível 2 testa. O DECON e o DSIM continuam ligados (a leitura da memória não para).

`autolock=SEGUNDOS` (5 a 3600): com a tela acesa e sem toque nem tecla por esse tempo, o kernel aperta o botão de
bloqueio uma vez. Substitui o temporizador do SpringBoard, que não dispara ([README](../../README.md)); a causa disso
segue em aberto. Também bloqueia durante vídeo e chamada.

## Testar
Só `fastboot boot`, um de cada vez (SHA-256 das imagens na tabela; ficam fora do git).

| Ordem | Imagem | Passa se |
|---|---|---|
| 1 | `xnu-troika-ios3-7n-toque-sono1.img` (`6fdb2cde…`) | power apaga a luz; power de novo acende no mesmo brilho |
| 2 | `xnu-troika-ios3-7n-toque-sono2.img` (`743f33af…`, `autolock=30`) | o painel volta com imagem; o toque funciona depois; bloqueia sozinho após 30 s |

No log: `hx83112a: screen off` / `screen on`, `autolock: idle for`. Sem toque físico, pela USB: `button lock`.
Se a tela não voltar no nível 2, segurar o power 6 s (volta ao loader).

## Desenho com a tela apagada
Com a tela apagada o kernel avisa o iOS de um quadro novo 5 vezes por segundo em vez de 55 (`fb_off_hz=N`; 0 mantém o
ritmo; patch 1524), como faz o port do S7. **Não se sabe** quanto o iOS desenha apagado sem isso: ele pode já desligar
o aviso sozinho. Ao acender, o primeiro aviso pode atrasar até 0,2 s. Não está nas imagens `sono1` e `sono2` acima.

## CPU parada (idle)
O XNU já para cada núcleo ocioso com `WFI` (padrão do kernel; lido no código, não medido aqui). Estados mais fundos
(PSCI `CPU_SUSPEND`, desligar um cluster) não foram feitos: exigem retomar o núcleo pelo EL3 da Motorola, nunca testado.
O clock mais baixo com a tela apagada está no branch da CPU, à parte.

Desligar os núcleos ao dormir: [SONO-NUCLEOS.md](SONO-NUCLEOS.md).

## Medir o consumo
Falta. O medidor da bateria (S2MU106) só dá o nível; ligado por cabo, o aparelho está carregando. Para comparar, deixar
sem cabo por tempo fixo com a tela acesa e apagada e ler a percentagem.
