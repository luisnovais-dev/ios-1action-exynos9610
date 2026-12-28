# GPU do troika: o que falta para o clock variável (DVFS)

Levantamento de 2026-12-28, só leitura do código. Hoje a GPU roda fixa em 260 MHz, na tensão do bootloader. Os degraus
[`mali_climb`](GPU.md#subir-o-clock-mali_climb) só compilam: sobem, medem e voltam a 260 MHz; **não são DVFS**.

## O que o código já tem e o que não serve

| Peça | Estado no troika |
|---|---|
| Troca da PLL_G3D (`pll_switch`) | escrita; nunca rodou no troika |
| Tabela de clock e tensão | [lida do chip](TABELA-DVFS.md); o driver a lê do APM na execução |
| Escrita do BUCK5 pelo ACPM, com filtro (`troika_pm_write=1`) | escrita; nunca rodou. O filtro aceita só tensões dentro da fvmap |
| Governador por carga (`mali_gov`) | existe (veio do S9) e está **desligado no troika** |

O governador não pode ser só religado:

1. **Não mexe na tensão.** Troca só a PLL. Acima de 338 MHz o troika precisa subir o BUCK5 antes.
2. **Não veria a temperatura.** Ele pergunta ao `hakios_exynos_tmu_zone_mc()` (driver do S9), que no troika é um
   substituto vazio. "Não lido" hoje significa **sem limite**.
3. **Usa as taxas do S9** (inclui 764 MHz, que pede 743,75 mV, acima do teto de 700 mV).
4. **Piso de 572 MHz enquanto há quadros** (`mali_gov_frame`), que no troika exige 656,25 mV.
5. Depende de `mali_pll=1`, que o troika força a 0.
6. Os limites de 85 e 95 °C são do S9. O `tmu_stop=85` das imagens devolve o aparelho antes de chegar a 95.

## Ordem dos testes no aparelho

| # | Teste | Para avançar |
|---|---|---|
| 0 | iOS com `mali=9 mali_troika=1` (260 MHz) | passo 9; linhas `mali: GPU busy N%` (o iOS usa a GPU?), sem job falho; temperatura nas linhas `a50_tmu:` |
| 1 | `mali_climb=1` | a contagem da GPU acompanha 338 MHz |
| 2 | `mali_climb=2` | primeira escrita no BUCK5 lida de volta igual |
| 3 | `mali_climb=3`, `4`, `5`, um por boot | idem, sem job falho |
| 4 | iOS desenhando, clock fixo em cada degrau (falta código) | 10 min por degrau, sem falha, abaixo de 70 °C |
| 5 | governador só entre 260 e 338 MHz (falta código) | trocas sem falha; não escreve tensão |
| 6 | governador com tensão, subindo o teto um degrau por vez (falta código) | idem |
| 7 | limite térmico: baixar o limiar por boot-arg e ver o clock descer | desce e volta |

O teste 0 decide o resto: se o iOS não mandar jobs à GPU, o DVFS não tem carga para seguir. Os testes 1 a 3 não
dependem do iOS; o 4 em diante depende. 260 e 338 MHz usam a mesma tensão (581,25 mV), então o passo 5 dá o primeiro
DVFS útil sem escrever no PMIC.

## Tensão (ACPM e `troika_pm`)

- Argumentos para escrever: `mali_acpm=1 acpm_soc=9610 troika_pm=2 troika_pm_write=1`. Nunca foram usados junto do
  iOS com 7 núcleos.
- Ordem: subir é tensão, espera, clock; descer é clock, depois tensão. O `mali_climb` já faz assim.
- A escrita passa pelo APM (`acpm_lock`). Quanto demora não se sabe; medir no teste 2 antes de escolher a frequência
  das trocas. O governador roda a cada 16 ms, na mesma thread que executa os jobs: uma troca lenta atrasa o quadro.
- O filtro não confere se a tensão serve para o clock atual, só se está dentro da faixa. Quem garante o par é o driver.

## O que dá para escrever já, sem o aparelho

Tudo opt-in; sem argumento novo, continua 260 MHz.

1. Tabela do troika: 260, 338, 385, 455, 572, 683, com a tensão tirada da fvmap na execução e teto de 700 mV.
2. Teto escolhido por boot-arg (ex.: `mali_gov_max=338`), recusando o que passar da tensão permitida.
3. Clock fixo para os programas, para o teste 4.
4. Temperatura por `hakios_thermal_max_mc()`, com **não lida = 260 MHz**, limiar por boot-arg e histerese. A leitura é
   a do sensor mais quente do SoC (CPU incluída), a cada 2 s: conservador, mas lento.
5. Par tensão e clock no governador; qualquer falha de escrita ou de troca volta a 260 MHz e desliga o governador.
6. Piso de quadro limitado ao teto, e uma linha periódica com clock, tensão, carga e temperatura.

Itens 1 a 4 antes dos testes; o 5 só depois do teste 2, que mostra se a escrita no BUCK5 funciona.

## Riscos

| Risco | Efeito | Contenção |
|---|---|---|
| Clock acima do que a tensão sustenta | job falha, imagem corrompida ou travamento | ordem das escritas; voltar a 260 na primeira falha |
| Fórmula do BUCK5 errada (conferida só em um valor) | tensão diferente da pedida | ler de volta no teste 2; teto de 700 mV |
| Calor com os shaders trabalhando | parada a 85 °C (`tmu_stop`); os degraus leves não medem isso | teste 4 e limite térmico |
| Pânico ou reinício com a tensão alta | não se sabe se o PMIC volta sozinho ao valor do boot | desligar por completo antes do próximo teste |
| Troca da PLL com a GPU ocupada | travamento | trocar só entre jobs, sob `mali_job_lock` (já é assim) |
| M/P/S calculados aqui, limites da PLL do 9610 não conferidos | PLL não trava | `pll_switch` repõe a anterior |
