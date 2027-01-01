<h1 align="center">iOS 16.5 no Motorola One Action</h1>

<p align="center">
  <b>troika</b> · XT2013-1 · Exynos 9610 · XNU direto no hardware, sem Qualcomm, sem UEFI
</p>

<p align="center">
  <img src="https://img.shields.io/badge/iOS-16.5-000000?style=for-the-badge&logo=apple&logoColor=white" alt="iOS 16.5">
  <img src="https://img.shields.io/badge/XNU-Darwin%2022.5-1f6feb?style=for-the-badge" alt="XNU Darwin 22.5">
  <img src="https://img.shields.io/badge/Exynos-9610-1428A0?style=for-the-badge" alt="Exynos 9610">
  <img src="https://img.shields.io/badge/Motorola-One%20Action%20(troika)-5C92FA?style=for-the-badge" alt="Motorola One Action troika">
</p>

<p align="center">
  <a href="README.md">🇬🇧 Read in English</a>
</p>

---

## O que é

Um port do **iOS 16.5** — o **kernel XNU de código aberto da Apple (Darwin 22.5)** com o espaço de usuário do
iOS 16.5 — para o **Motorola One Action** (`troika`, XT2013-1), rodando **direto no hardware**: sem Android por
baixo, sem emulador, sem UEFI. O aparelho liga sozinho pela partição `boot_b`, chega à tela inicial com **7
núcleos**, desenha pela GPU, responde ao toque físico, mantém um `/private/var` persistente e entra no Wi-Fi.

É um projeto independente, de hobby, sem afiliação nem endosso da Apple ou da Motorola. Ele não traz **nenhum
software da Apple nem firmware da Motorola**: veja [O que não está aqui](#o-que-não-está-aqui).

O objetivo é um aparelho utilizável, com fluidez — não só um boot de laboratório. Ainda não chegou lá: este README
separa o que foi **visto no aparelho**, o que **só compila** e o que **ainda falta**.

---

## Estado (visto no aparelho)

Detalhe completo, com logs: [docs/troika/ESTADO.md](docs/troika/ESTADO.md).

| Área | Estado |
|---|---|
| Boot | Liga sozinho pelo `boot_b`, sem cabo; imagens de teste vão primeiro pela RAM (`fastboot boot`) |
| Sistema | iOS 16.5 até a tela inicial com **7 núcleos**, SpringBoard em 13 a 21 s; 4 GB de RAM. 8 núcleos vistos numa branch de teste |
| Armazenamento | Sistema do iOS em `system_b`; `/private/var` persistente em `userdata`, mantido entre boots |
| Tela | Desenho pela GPU via Mesa/Panfrost (Mali-G72), clock variável visto até 1053 MHz; desenho por software também funciona |
| OpenGL ES nos aplicativos | Funciona em parte: contextos ES1/ES2/ES3, texturas, shaders de aplicativo e desenho na tela; 70 PASS / 4 FAIL / 10 SKIP / 0 CRASHED nos 84 testes do GPU Check |
| Metal | Estável com `metal=2`; CoreImage e SceneKit desenham e a aba Metal fecha com 106 de 137 testes; SpriteKit e MPS ainda têm falhas abertas |
| Toque | Toque físico (Himax) confirmado no aparelho |
| Brilho | Controle de brilho do iOS funciona; power apaga o painel e o bloqueio automático funciona |
| Wi-Fi | Entra em redes WPA2 pelos Ajustes e navega (Safari em HTTPS); 2,4 GHz e 5 GHz conectaram em testes, com IP/DNS/HTTP 200 |
| Bluetooth | Em andamento: init HCI, scan LE e uma conexão ACL vistos; a lista dos Ajustes fica vazia, sem pareamento nem áudio |
| Bateria | Nível mostrado no iOS; ícone de carregando ainda parcial |
| Clock da CPU | Clock por carga até 2314/1950 MHz; 20 min de carga sustentada a 1898/1638 MHz numa branch de teste |
| Controle por USB | Log, captura de tela, toque simulado e reinício pela USB |

---

## O que ainda falta

| Área | Estado |
|---|---|
| Áudio, vibração, lanterna | **Nenhum som ainda**: o codec responde, o amplificador não; vibração e lanterna só confirmadas no log |
| Câmeras e sensores | Drivers novos, **só compilados** |
| Impressão digital | Sem driver |
| Modem | O processador de modem sobe e lê SIM e sinal, mas **não registra na rede**: sem dados, SMS ou chamadas |
| Sono com núcleos desligados | Imagens prontas, **nunca exercitado**; consumo não medido |
| 8º núcleo no iOS | Visto no aparelho com o watchdog de hardware; falta juntar à `main` |
| Carga / USB-PD | O kernel não controla a carga; **a temperatura da bateria não é lida nem vigiada** |
| Parada por temperatura (85 °C) | Nunca exercitada |
| Margens da tela | Corrigidas numa branch de teste; na `main` o furo da câmera ainda cobre o relógio |
| App Store / Apple ID / iCloud | O catálogo abre sem conta em imagens de teste; nenhum login completou |

---

## Estado por área

| Área | Estado | Evidência |
|---|---|---|
| Boot até a tela inicial | ✅ Funciona | Sozinho pelo `boot_b`, 7 núcleos, SpringBoard em 13–21 s |
| Tela / composição por GPU | ✅ Funciona | Mesa/Panfrost na Mali-G72, clock variável até 1053 MHz |
| OpenGL ES nos aplicativos | ◐ Parcial | 70 PASS / 4 FAIL / 10 SKIP / 0 CRASHED em 84 testes do GPU Check |
| Metal | ◐ Parcial | 106 PASS / 22 FAIL / 8 SKIP / 1 CRASHED em 137 testes; SpriteKit e MPS abertos |
| Toque + botões | ✅ Funciona | Toque físico Himax confirmado; power acorda e bloqueia |
| Brilho | ✅ Funciona | Controle de brilho do iOS, painel apagando e bloqueio automático vistos |
| Wi-Fi | ✅ Funciona | WPA2 2,4/5 GHz, IP/DNS/HTTP 200 nos testes |
| Bluetooth | ◐ Parcial | Init HCI, scan LE e conexão ACL; lista vazia nos Ajustes, sem pareamento nem áudio |
| Bateria | ◐ Parcial | Nível mostrado; ícone de carregando parcial, temperatura não vigiada |
| Áudio / vibração / lanterna | ✕ Não funciona | Codec responde, amplificador não; nenhum som |
| Câmeras / sensores | ✕ Só compila | Drivers novos, não vistos funcionando |
| Impressão digital | ✕ Falta | Sem driver |
| Modem / celular | ✕ Não funciona | Lê SIM e sinal, mas não registra; sem dados, SMS ou chamadas |
| Sono com núcleos desligados | ✕ Não testado | Imagens prontas; consumo não medido |
| App Store / Apple ID | ◐ Parcial | Catálogo abre sem conta; login não completa |

### GPU em números (System Check, no aparelho)

- **OpenGL ES:** contextos ES1/ES2/ES3, texturas, shaders de aplicativo e desenho na tela. O GPU Check fechou
  em **70 PASS, 4 FAIL, 10 SKIP, 0 CRASHED** em 84 testes, com CoreImage e SceneKit desenhando; os pulados são
  extensões que o Mesa/Panfrost não anuncia (PVRTC, DXT, MSAA).
- **Metal:** a aba Metal agora fecha: **106 PASS, 22 FAIL, 8 SKIP, 1 CRASHED** em 137 testes (imagem `glmetal42`).
  O crash é o `mps.scale`; o `metal.spritekit` nunca passou. Detalhe:
  [docs/troika/METAL-PRE-GATE4.md](docs/troika/METAL-PRE-GATE4.md).
- **Clock e fluidez:** clock variável da GPU visto até **1053 MHz** sem job falho; o tempo de GPU por quadro caiu
  de ~32 ms para ~13 ms entre 338 e 1053 MHz, mas o movimento ficou em **20–24 fps** porque a thread de desenho
  gasta **~31 ms de CPU por quadro**. O gargalo é a CPU alimentando a GPU, não a GPU. Detalhe:
  [docs/troika/GPU-RESULTADOS.md](docs/troika/GPU-RESULTADOS.md) e
  [docs/troika/METAL.md](docs/troika/METAL.md).

---

## Por onde começar

A documentação detalhada fica em [docs/troika/](docs/troika/README.md). Comece por aqui:

1. [AGENTS.md](AGENTS.md) — regras para trabalhar neste fork (leia primeiro, pessoa ou IA).
2. [docs/troika/PORTAR.md](docs/troika/PORTAR.md) — o que está provado, com logs, e como o port foi feito.
3. [docs/troika/ESTADO.md](docs/troika/ESTADO.md) — estado atual no aparelho, o que funciona e o que falta.
4. [docs/troika/IMAGEM-COMPLETA.md](docs/troika/IMAGEM-COMPLETA.md) — como a imagem completa é gerada e gravada no `boot_b`.
5. [docs/troika/INSTALACAO.md](docs/troika/INSTALACAO.md) — instalação e o `/private/var` persistente.
6. [core/README.md](core/README.md) — a base HakiOS por baixo (fontes do XNU, Mesa, espaço de usuário do seu próprio IPSW).

Compilar exige o seu próprio IPSW do iOS 16.5 e arquivos do firmware original do seu próprio aparelho. Nada disso
está neste repositório.

---

## Segurança

- **Bootloader desbloqueado é requisito.** Desbloquear apaga o aparelho. Faça backup antes.
- **`userdata` é o `/private/var` do iOS.** Não inicie o Android do outro slot: o Android pode formatá-lo e os
  dados do iOS se perdem.
- **A temperatura da bateria não é vigiada** e o kernel não controla a carga. Não deixe o aparelho carregando sem
  alguém por perto.
- Imagens de teste sempre levam `restart_to=fastboot` e são iniciadas pela RAM (`fastboot boot`) antes de qualquer
  gravação. Um teste por vez, com hash da imagem e log registrados.
- Nunca grave partições de identidade, calibração ou boot; a lista completa é `ufs_never_written` em
  [core/xnu/files/bsd/sys/hakios.ufs_guard.h](core/xnu/files/bsd/sys/hakios.ufs_guard.h).
- Segurar o power por 6 s já deixou o aparelho em bootloop e trocou o slot para o `a` (`fastboot set_active b`
  resolve). Prefira `echo return` na porta USB, ou volume para baixo + power.
- Os `INSTALL.md`, `TESTING.md` e `installer/update-binary` da raiz são do port do Galaxy S9+: não use neste
  aparelho.

---

## O que não está aqui

- **Apple:** nenhum IPSW, nenhum binário do iOS/Darwin, nenhuma device tree, nenhum firmware. Cada um compila com
  o seu próprio IPSW; arquivos gerados ficam fora do git.
- **Motorola/Samsung:** nenhum bootloader, nenhum firmware de fabricante, nenhum plugin ACPM. O que vem do
  firmware original é extraído por cada um do seu próprio aparelho.
- **Identidade de aparelho nenhum:** sem IMEI, números de série, endereços MAC, nomes de rede ou dumps de
  partição. Os logs de boot do aparelho de teste ficam em `docs/troika/logs/`, sem identificadores.

---

## Origem e créditos

Este fork se apoia no trabalho de outras pessoas, com agradecimento:

- **[HakiOS](core/README.md)**, da equipe OOSEX GANG — o trabalho de kernel XNU, loader, drivers e substituições
  do espaço de usuário sobre o qual este port é construído.
- **O port do Galaxy A50** (`nespaces/ios-a50-exynos9610`) — o mesmo Exynos 9610, e a base direta deste fork.
- **O port do Galaxy S9+** ([danstronics/ios-s9plus-exynos](https://github.com/danstronics/ios-s9plus-exynos)) —
  o README dele fica guardado como [README-S9PLUS.md](README-S9PLUS.md) e o histórico dele é o histórico deste
  repositório.
- A comunidade hackios em volta — ios-sweet, ios-topaz, ios-hyper, iDroid/iAuth, OneiOS e o pessoal do r/hackios —
  cujas descobertas publicadas são referenciadas, com crédito, onde este fork aprendeu com elas.

Fatos e arquitetura aprendidos de outros projetos são citados onde são usados; código só é reaproveitado onde a
licença permite, arquivo a arquivo, com crédito.

---

## Licenças

Como no upstream: as partes de kernel (`core/xnu/`, `core/drivers/`) são trabalho derivado do XNU da Apple sob
APSL 2.0; o resto é MIT. Veja [core/LICENSE](core/LICENSE), [NOTICE](NOTICE) e [SOURCES.md](SOURCES.md). Apple,
iOS e iPhone são marcas da Apple Inc.; Motorola e Moto são marcas da Motorola Trademark Holdings; Samsung, Galaxy
e Exynos são marcas da Samsung Electronics. Elas aparecem aqui só para identificar o hardware e o software
original.
