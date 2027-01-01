# Evidência DBT do certificado do IMEI e do NV protegido: lacuna declarada

Rodada off-line de 2026-12-31, hipótese do mantenedor sobre certificado do
IMEI, NV protegido e RFS. Este arquivo salva o que existe de forma
sanitizada e reproduzível e declara o que não existe, sem inventar trecho.
Nenhum identificador, certificado ou conteúdo de NV consta aqui.

## O que está transcrito no MODEM.md, com origem

Os trechos abaixo são transcrição do que já estava registrado em
`docs/troika/MODEM.md`, não log bruto presente no repositório:

- Início do `modem37`: linha de SIT com `IMEI Certi(2)` em falha e PLMN
  inválido, conforme a seção de DBT decodificado do documento.
- DBT decodificado do `modem38-sdm`: `MM_NO_IMSI`, `MM_LIMITED_SERVICE`,
  `GMM_LIMITED_SERVICE`, `PMM_DETACHED`,
  `MM_CAMPED_FOR_EMERGENCY_SERVICES_FLAG`, `NsStartupFullService = 0`,
  `SimState(3)`, `InitCompleted(1)`, `SimPresent(1)`, `ApplCoverage(4)`,
  `SimType(2:USIM)`, CS negado com causa de rejeição 0 e PLMN `72405`.
- Tabela de strings do CPLOG registrada no documento com
  `IMEI Certi OK/fail, start type %d` e `SIM IMSI Invalid`.

## Busca nos logs sanitizados: zero

Busca textual em `docs/troika/logs/` por `IMEI Certi`, `pal_Reg`,
`Default registry`, `Protected corrupted`, `NsStartupFullService`,
`MM_NO_IMSI` e `PROTECTED` retornou zero arquivos e zero linhas. Os logs
sanitizados não contêm essas linhas.

## Por que os bytes não recuperam o trecho

- O log do `modem38` com DBT em hex contínuo foi destruído pela
  sanitização: na cópia analisada, 79 trechos limpos e 7.038 trechos com
  redação, restando só 3.516 bytes limpos. Os ponteiros dos descritores
  alvo não aparecem nos bytes limpos.
- Os logs recentes com hex espaçado, `modem73` e `modem83`, têm cerca de
  311.667 e 292.912 bytes de DBT extraídos, mas os ponteiros exatos de
  `IMEI Certi`, `NsStartupFullService`, `MM_NO_IMSI` e
  `Default registry` não aparecem. O buffer de captura descarta quadros
  iniciais em grande quantidade, e a evidência de boot e de registro
  protegido provavelmente foi descartada antes do despejo.

## Conclusão da lacuna

Não há trecho decodificado reproduzível de `IMEI Certi`, `PROTECTED`,
`Default registry` ou `Protected corrupted` nos logs do repositório. O
que existe é a transcrição acima, com origem no documento. A captura
futura precisa preservar o início do CP sem inundar a serial: buffer
maior, despejo priorizado por descritores alvo ou captura desde antes do
início da sequência, atrás de boot-arg seguro e desligado por padrão.
