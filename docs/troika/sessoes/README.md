# Sessões por tópico: regras comuns

Cada arquivo desta pasta basta para uma sessão começar ou continuar um tópico, de qualquer máquina. **Leia este e o do
seu tópico antes de agir.**

## Objetivo do fork

Um Motorola One Action **utilizável e fluido** com iOS 16.5, e, no caminho, informação para quem for portar a outros
aparelhos. O estado atual está em [ESTADO.md](../ESTADO.md); a imagem gravada, em [IMAGEM-COMPLETA.md](../IMAGEM-COMPLETA.md).

## Branch e worktree

- Se o branch do tópico já existe, **use-o**; não crie outro. Se a worktree já existe (`git worktree list`), entre nela;
  senão: `git fetch && git worktree add .claude/worktrees/NOME BRANCH`.
- Ao começar, traga a `main` para o branch (`git merge origin/main`). Os branches `claude/*` de 2026-12-28 já estão
  nela. **Não refaça o que já foi feito:** leia os documentos, o `git log` e os logs antes.
- Branch novo (quando o arquivo disser) sai da `main`.
- `investigacao/*` é do mantenedor: pode ler, não escrever sem ele pedir.
- Juntar na `main` só quando o mantenedor pedir, sem regressões, compilando depois.

## Progresso

- Commit e push no fork a cada avanço. Nada importante fica só na sessão, no `/tmp` ou num computador.
- Documentação atualizada junto com o trabalho, inclusive o `ESTADO.md` ao mudar o que funciona.
- **Separe sempre** o visto no aparelho, o que só compila e o que não se sabe. Falhas também se registram.
- **Logs são commitados, depois de anonimizados**, em `docs/troika/logs/AAAA-MM-DD-assunto.log`, com `git add -f`
  (`*.log` está no `.gitignore`). Tire `ref_fnv`, número de série, IMEI, ICCID, UID, MAC, nomes de rede, nomes de
  pessoas e de aparelhos, coordenadas e contas. Confira o diff antes do push.
- Antes de commitar: `python3 core/tools/docs-check.py`.
- O repositório é **público**: nada da Apple, do fabricante, da pasta local `troika/`, nem capturas da interface.

## Aparelho (há um só)

- Antes de usar: `fastboot devices` e conferir que ninguém lê `/dev/cu.usbmodem*` (ou `ttyACM0`). Uma sessão por vez.
- Trava: antes de usar o aparelho, `mkdir /tmp/troika-device-lock` no MacBook e um arquivo `owner` com frente, imagem e
  hora; remova ao devolver o aparelho ao fastboot. Se a pasta já existe, o aparelho está em uso. Trava livre não prova
  aparelho livre: em 2027-01-01 uma sessão o usou sem criá-la.
- Testes pela RAM (`fastboot boot`), sempre com `restart_to=fastboot`.
- **Gravar, apagar ou desbloquear pede autorização a cada vez.** Nunca gravar identidade, calibração ou bootloader.
- `boot_b`: primeiro `fastboot --disable-verity --disable-verification flash vbmeta_b vbmeta_stock.img`, depois a imagem
  completada a 64 MB com rodapé AVB. Sem isso a gravação falha.
- Não iniciar o Android: `userdata` é o `/var` do iOS. Se cair no TWRP, `fastboot set_active b`.
- A temperatura da bateria não é vigiada: não deixar carregando sem alguém por perto.

## Construir

- Kernel e loader compilam no macOS ([BOOT.md](../BOOT.md)). A linha de comando tem 1023 caracteres; kernel e loader do
  mesmo commit.
- Fora do git, cada um gera o seu: `core/xnuloader/identity.h` (do IPSW), `core/drivers/wifi/hakios.scsc_ka.h` e o
  firmware (do aparelho).
- Ramdisk e volume do sistema: [IMAGENS.md](../IMAGENS.md) (o de GPU, só no Linux até aqui).

## Fora do escopo

Contornar o FairPlay ou apresentar o aparelho à Apple como um equipamento dela com chaves ou identidade de outro.

## Ao falar com o mantenedor

Em português, frases curtas e completas. Testes que pedem a mão dele vão para o fim da fila.

## Tópicos

| Tópico | Branch |
|---|---|
| [GPU e OpenGL ES nos aplicativos](gpu.md) | `claude/kind-proskuriakova-94541b` |
| [Metal](metal.md) | `investigacao/metal-nativo` |
| [Sensores de movimento e proximidade](sensores.md) | `investigacao/sensores-impressao-digital` |
| [Sensor de luz e brilho automático](luz.md) | `claude/upbeat-heyrovsky-2db89f` |
| [Câmeras](cameras.md) | `claude/troika-cameras` |
| [Wi-Fi](wifi.md) | `claude/wifi-bt` |
| [Bluetooth](bluetooth.md) | `claude/wifi-bt` |
| [AirDrop](airdrop.md) | `claude/wifi-bt` |
| [Som (alto-falante e fone)](som.md) | `investigacao/audio-vibracao-lanterna` |
| [Microfone](microfone.md) | `investigacao/audio-vibracao-lanterna` |
| [Vibração e lanterna](vibracao.md) | `investigacao/audio-vibracao-lanterna` |
| [Modem (chamadas, SMS, dados)](modem.md) | `claude/troika-modem` |
| [GPS e localização](gps.md) | `claude/troika-modem` |
| [Energia, sono e consumo](energia.md) | `investigacao/sono-fluidez-cpu` |
| [Carga, bateria e temperatura](carga.md) | `investigacao/bateria-medidor`; cabo e saúde em `investigacao/cabo-bateria-armazenamento` |
| [CPU, 8º núcleo e fluidez](cpu.md) | `investigacao/cpu-sustentada-estresse` |
| [Memória (4 GB)](ram.md) | `claude/nice-blackwell-a20c6f` |
| [Armazenamento e /var](armazenamento.md) | `claude/nifty-nightingale-ae5bda` |
| [Tela e toque](tela.md) | `investigacao/tela-base-inferior` |
| [Aplicativos e instalador de IPA](apps.md) | `claude/troika-apps` |
| [Imagens, build e guia para outros aparelhos](imagens.md) | `claude/recursing-mestorf-7a5e19` |
| [Impressão digital e NFC](digital-nfc.md) | `investigacao/sensores-impressao-digital` (só o desenho da digital) |
| FairPlay, App Store e iCloud ([FAIRPLAY-APPSTORE.md](../FAIRPLAY-APPSTORE.md)) | `investigacao/fairplay-appstore` |
