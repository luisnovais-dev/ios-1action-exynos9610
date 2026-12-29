# Referências de outros ports e o que aproveitar no troika

Anotado em 2026-12-27 a partir da documentação dos projetos; nada testado no nosso aparelho. São outros chips:
aproveita-se o método, não endereços nem drivers. Ao copiar código, dar o crédito (e conferir a licença).

| Projeto | Aparelho | Licença vista |
|---|---|---|
| [orhunnx/ios-a5xelte](https://github.com/orhunnx/ios-a5xelte) | Galaxy A5 2016, Exynos 7580 | MIT |
| [wardevsa/ios-a5xelte, herolte](https://github.com/wardevsa/ios-a5xelte/tree/herolte) | Galaxy S7, Exynos 8890 | nenhum arquivo de licença visto |
| [egemengunel/ios-a5xelte](https://github.com/egemengunel/ios-a5xelte) | Galaxy Note FE, Exynos 8890 | nenhum arquivo de licença visto |

## Boot (A5 e S7)
- Sonda sem XNU antes de tudo (feita: `tools/troika-probe`). No S7, os endereços reais diferiam dos declarados no DT.
- Tela parada não prova falha: no A5 a escrita no framebuffer não chegava ao painel. Deixar marcas na RAM.
- Log persistente no fim da `userdata`, lido pelo recovery, sobrevive a reinício forçado.
- Etapas: sonda, XNU com um núcleo, armazenamento somente leitura, escrita limitada, depois tela e toque.
- Eles usam HFS+ na `userdata`; nossa base usa APFS em `system`. Alternativa se 3 GB apertarem.

## Estabilidade (Note FE)
- Tensão abaixo da tabela de fábrica derrubou processos; o valor varia por chip. Ler as tabelas do aparelho no TWRP
  antes de subir o clock da CPU ou da GPU.
- Watchdog de segurança para voltar ao recovery quando o sistema trava. Lá, o reinício pelo watchdog perdia o destino
  (INFORM2/3 zerados); foi preciso detectar isso no boot seguinte e refazer o SWRESET com recovery. Copiar a ideia
  quando começarem os testes do XNU. No troika: [VOLTA.md](VOLTA.md).

## Mais adiante
- Vários apps falhavam por permissões (TCC, entitlements) e por serviços que o `launchd` relançava sem parar.
- A memória do modem pode virar RAM para o iOS: arriscado e, lá, ainda não testado.
- Há uma investigação de Bluetooth com áudio (`docs/gracerlte-community.md`); o nosso chip é outro.

## Modem (Shannon)
- O [upstream Scion](https://github.com/Scion-Project/hackios-xnu-kernel) já tem driver `shannon` para o CP do
  Galaxy S9 (Exynos 9810), com dados no iOS 16.5: [starlte-cellular.md](https://github.com/Scion-Project/hackios-xnu-kernel/blob/main/docs/devices/starlte-cellular.md),
  [MODEM-IOS.md](https://github.com/Scion-Project/hackios-xnu-kernel/blob/main/docs/ios27/MODEM-IOS.md) e
  `drivers/modem/shannon/` (MIT-0). Serve de base de protocolo e estágios, não como cópia direta: o troika usa
  Shannon S337AP, PMU/SMC próprios do 9610, outra memória e outros canais. O estudo do troika está em
  [MODEM.md](MODEM.md).
