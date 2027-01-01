# Metal: conciliação da `investigacao/metal-nativo` com a `main`

Iniciada em 2027-01-01, sem PR e sem merge na `main`. A `main` (`4a32882`) foi trazida para a
branch no commit `b360083`. Os cinco conflitos ficaram com a versão da branch: o frontend da
`main` é o de `c86da96`, anterior ao da branch; o `mkimage.sh` da branch mantém um `wdt=` dado
na linha; `METAL-PRE-GATE4.md` é o registro completo aqui e o resumo curado lá.

## O que a branch tem e a `main` não

| Grupo | Arquivos | Destino proposto |
|---|---|---|
| Watchdog e CPU | `core/xnu`, `core/xnuloader`, `core/drivers`, `core/configs`, shim, `wdttick`, `com.hakios.wdt.plist`, `build.sh`, `hello.c`, `mkimage.sh`, `boot-args.md`, `WATCHDOG.md` | **Não é desta frente.** Iguais aos das branches `investigacao/watchdog-hardware`, `cpu-sustentada-estresse` e `sono-fluidez-cpu`; entram na consolidação delas. |
| Sonda de flush de buffers | as duas cópias do frontend | **Não levar.** Refutada como correção na `glmetal43`. |
| Bytes da textura no censo | as duas cópias do frontend | Não levar: é instrumentação. |
| Comentário sobre o `rt` na bridge | `bridge/NativeMetalObjects.rs` | Pode ir: só comentário. |
| Registro sessão a sessão e logs | `METAL-PRE-GATE4.md`, `docs/troika/logs/` | Fica na branch. |
| Toggle de clear verde | as duas cópias do frontend | Removido da branch depois da `glmetal44`; nunca levar. |

O toggle da `glmetal44` está no commit `564a1d7` e foi desfeito em seguida; o código da branch não
corresponde mais à imagem `glmetal44`.

## Conclusão: não há código Metal novo para a `main`

A próxima fatia curada é só de documentação. O resumo que está na `main` precisa de:

1. **Correção:** ele diz que o SpriteKit "passou magenta" nas `glmetal31`, `glmetal34` e
   `glmetal38` a `glmetal42`. Essas passagens são do `spritekit.texture` (aba GPU). O
   `metal.spritekit` nunca passou em nenhum log.
2. `glmetal43`: o flush não resolve; a imagem foi provada no aparelho, e não mais "só compilada".
3. `glmetal44`: o draw fresco não escreve nada no alvo.
4. O `spritekit.texture` oscila: PASS na `glmetal43`, FAIL `(0,0,0,0)` na `glmetal44`.

## Falta decidir (mantenedor)

- Abrir ou não a PR dessa fatia de documentação.
- Quando a frente de watchdog e CPU será consolidada.
