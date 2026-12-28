# Widgets Weather e Calendar em branco

No primeiro boot com tela (`xnu-troika-ios2`, 1 núcleo, sem GPU nem rede, `/var` na RAM) os dois widgets apareceram
como retângulos brancos, numa foto. O log fica fora do git.

**Depois, com 7 núcleos (`ios2-7n`), os dois desenharam** (foto): o Weather com "No weather data", o Calendar com o dia e
"No events". Isso bate com a hipótese 1 (ainda não tinham sido entregues com um núcleo). O log dessa execução cobre só
8 segundos e não confirma nem desmente; a investigação fica encerrada.

## O que o log mostra

- `chronod` (o hospedeiro dos widgets) subiu às 08:10:31, sem reiniciar depois.
- **Nenhum processo de extensão de widget** (`WeatherWidget`, `CalendarWidgetExtension`) até o pid 104, o último que
  o `launchd` registrou no log. Nenhum `XPC_EXIT_REASON_EXTENSION_CHECK_IN_TIMEOUT`.
- `lsd` subiu às 08:10:34, `pkd` (registro de extensões) só às 08:11:41 e `installd` às 08:14:53.
- `PosterBoard` não subiu nesse trecho; o `poster_retry` não imprimiu nada.
- Nenhuma linha de jetsam (`memorystatus`).
- `backboardd` avisa `Software renderer!` (esperado sem GPU).
- As linhas do `launchd` chegam atrasadas: a última é das 08:14:53, e já há uma linha de `calaccessd` (pid 133) das
  08:17:57. **Os processos 105 a 133 não estão no log**: uma extensão pode ter subido ali.
- O log de 7 núcleos está vazio.

No `system.apfs` existem `WeatherWidget.appex`, `CalendarWidgetExtension.appex` e o `default.metallib` do
`RenderBox` (conferido com `apfs-tool`).

## Hipóteses

1. **Os widgets ainda não tinham sido pedidos ou entregues** (a mais provável, não provada). Com `/var` na RAM todo
   boot é o primeiro: o iOS refaz o registro dos apps e extensões, num núcleo e sem GPU. O branco seria o lugar
   reservado.
2. A extensão subiu depois do trecho registrado e foi morta no prazo de 5 s do `launchd`, como no S9 com dois
   núcleos ([poster_retry.c](../../core/userland/src/poster_retry.c)).
3. A extensão entregou e o desenho se perdeu. Menos provável: o comentário de `build.sh` registra os dois widgets
   desenhados no QEMU, sem GPU (o Calendar com o dia; o Weather com "No weather data").

Falta de rede não explica o Calendar.

## Correção proposta

Nada a mudar antes de separar as hipóteses:

1. **Sem imagem nova:** na próxima execução, fotografar a tela de novo perto do fim (8 a 10 minutos) e deixar a
   captura do log correr até o aparelho voltar. Repetir com 7 núcleos.
2. Se continuarem brancos, imagem de diagnóstico pela receita de
   [rc.jobs.widgets](../../core/userland/rc.jobs.widgets): `chronod` com o despejo de camadas e o `os_log` no console.
   Refaz o `root.apfs`; o `system.apfs` gravado não precisa mudar (**A VERIFICAR**).
3. Se aparecer `CHECK_IN_TIMEOUT`: `poster_retry=2` nos argumentos reinicia o `chronod` uma vez depois do tumulto do
   início. Só age depois que o `PosterBoard` subir.
