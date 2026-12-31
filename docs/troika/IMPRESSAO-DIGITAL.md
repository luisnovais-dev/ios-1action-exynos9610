# Impressão digital: desenho e limites

**Estado (2026-12-31): sem driver, nada testado no aparelho.** Este documento é o desenho off-line da frente de
sensores e impressão digital. A fila de testes dos sensores está em [SENSORES-TESTES.md](SENSORES-TESTES.md); a
digital só entra numa fila depois que o sistema seguro e o leitor forem identificados neste aparelho.

## A referência do Galaxy S9, e o que ela muda

Em 2026-12-31 o mantenedor apontou o [jacobjjcc/s9-ios-fingerprint](https://github.com/jacobjjcc/s9-ios-fingerprint):
o leitor do Galaxy S9 Exynos (SM-G960F) funcionando no iOS 16.5 sobre o kernel do Scion, com driver que sobe o
sistema seguro do aparelho (Kinibi), alimenta o leitor e fala com o software de impressão digital da própria
Samsung, lido da partição VENDOR do próprio aparelho (`/vendor/app/mcRegistry/`, trustlets `.tlbin`/`.drbin` do
leitor, do aplicativo de impressão digital e do gatekeeper); página Touch ID nos Ajustes para cadastrar e apagar
dedo e ligar e desligar o desbloqueio; tela de bloqueio abrindo com o dedo cadastrado; pop-up de Touch ID para
apps; e app de teste passo a passo com log copiável. Agradecemos ao autor; os créditos dele vão para o Scion e o
HakiOS, os fatos de hardware foram lidos do kernel GPL da Samsung sem cópia de código, e a licença é APSL 2.0 no
kernel e MIT no restante, conferida no `LICENSE` dele arquivo a arquivo antes de qualquer uso aqui.

Estado declarado por ele, separado como este repositório separa: leitor sente, salva e reconhece o dedo, **visto no
aparelho**; dedo abre a tela de bloqueio, **visto no aparelho**; dedo salvo depois de reiniciar é problema
conhecido, com possível correção no código não confirmada no aparelho; pop-up para apps só visto em emulador com
leitor simulado. A cópia separada compila, linka e passa nos autotests, mas não rodou no aparelho nessa forma. Um
dedo por vez. RPMB só lido, com escrita recusada em dois lugares, e EFS intocado. Os patches são para o
scion-kernel num commit de 2026-12-09 e não encaixam nas versões de fim de dezembro.

Isso muda a figura do limite honesto: **desbloqueio por dedo sem SEP já foi visto num aparelho**, então não é mais
"no máximo toque e presença de dedo". O que continua verdade é que não é o Touch ID da Apple, e o custo está
declarado no documento dele (`files/docs/fingerprint-unlock.md`): sem Secure Enclave, uma cópia das chaves
protegidas pela senha fica na memória do kernel enquanto o dedo pode desbloquear, então o aparelho bloqueado fica
um pouco menos protegido que só com a senha — contra quem lê a memória do kernel, as classes protegidas valem como
num aparelho desbloqueado. Depois de reiniciar, ou com o interruptor desligado, volta a ser como antes, e a senha é
exigida uma vez antes de o dedo voltar a abrir. Os dados do dedo ficam selados pelo sistema seguro em
`/private/var/hakios-fp-finger`, com a calibração em `/private/var/hakios-fp-calibration`, nunca para compartilhar.
Nenhum arquivo proprietário de fabricante entra em repositório nenhum: o desenho que interessa é ler os trustlets
da partição do próprio aparelho.

## O que é transferível e o que é do S9

Transferível como arquitetura, porque não depende do chip: o driver que sobe o sistema seguro em estágios, um por
boot-arg e cada um dito antes de ser feito; falar com o trustlet do fabricante em vez de reimplementar a biometria;
ler os trustlets da partição do próprio aparelho, sem copiar arquivo de fabricante para o repositório; RPMB só
leitura, com escrita recusada; a página de Ajustes e o app de teste com log; e as regras de quando o dedo pode
desbloquear (depois de reiniciar só com a senha uma vez, sem senha nada, cinco dedos errados seguidos param, prazos
de 48 e 156 horas, dedo novo cadastrado pede a senha), com o custo de segurança declarado do mesmo jeito.

Específico do S9 e da Samsung, que não se presume aqui: o Kinibi e os UUIDs e protocolos dos trustlets dele, o
leitor ET510 que o código dele nomeia, o pino de reset no chip do Bluetooth, os endereços e o caminho SMC do
Exynos 9810, e os patches, que são contra o scion-kernel de 2026-12-09. O leitor do troika é o **ET320, da
EgisTec**, nomeado pelo [ROTEIRO.md](ROTEIRO.md), com registros públicos nomeando o sensor como "egis"; família
parecida não é protocolo igual, e nada disso foi presumido.

Por isso, nesta rodada, **nenhum arquivo dele foi copiado**: o driver e as mensagens são do sistema seguro e dos
trustlets da Samsung naquele aparelho, e as regras de desbloqueio só fazem sentido depois que o sistema seguro
deste aparelho responder. O que entra aqui é o desenho e o crédito, em [REFERENCIAS.md](REFERENCIAS.md). Quando a
etapa do sistema seguro existir, a interface de mensagens e as regras são os primeiros candidatos a reaproveitar,
com licença conferida arquivo a arquivo, referência e agradecimento, e compilando na bancada.

## O que falta identificar no troika, e como

Não está identificado nesta frente qual é o sistema seguro do XT2013-1, nem o que o vendor dele traz para o leitor
egis: nome do TEE, trustlets, barramento, endereço, pinos de reset e interrupção e alimentação do ET320 não estão
documentados neste repositório e não foram confirmados em fonte confiável nesta rodada. Qualquer barramento, pino ou
UUID escrito aqui hoje seria chute, então não está escrito. O caminho para identificar, nesta ordem:

1. **No device tree do aparelho**: o nó do leitor e o do sistema seguro (nome, `compatible`, barramento e endereço,
   GPIOs de reset e interrupção, reguladores, memória reservada do mundo seguro). É a mesma fonte que nomeou os
   pinos do toque e das teclas ([CONTINUAR.md](CONTINUAR.md)).
2. **Na partição vendor do próprio aparelho**: listar o que há de registro de trustlets e de serviço de impressão
   digital, só nomes e tamanhos, sem copiar arquivo proprietário para cá. É o equivalente ao `/vendor/app/mcRegistry/`
   do S9, se este aparelho tiver um.
3. **No log do Android do próprio aparelho**: o serviço do leitor e o do sistema seguro anunciam o que sobem, como o
   log do hub nomeou os chips de sensores ([SENSORES.md](SENSORES.md)).
4. **No kernel GPL da Motorola** ([vizPilot/kernel_motorola_exynos9610](https://github.com/vizPilot/kernel_motorola_exynos9610)):
   só como fonte de fatos lida sem cópia, que é o padrão do repositório — nomes, barramentos e pinos são fatos; o
   código é GPL e não entra aqui.

## As etapas, nesta ordem, e o que cada uma prova

Mesmo formato dos sensores (`tsens=`): boot-arg próprio, um estágio por boot pela RAM, imagem com
`restart_to=fastboot`, hash e log registrados, nenhuma escrita em partição, RPMB só leitura se ele entrar, e a fila
para na primeira falha. Nenhum quadro de imagem de digital em log, arquivo ou repositório em etapa nenhuma; dado de
dedo, quando existir, fica selado pelo sistema seguro no aparelho, nunca compartilhado.

| Etapa | O que faz | O que prova |
|---|---|---|
| 1. Identificar | device tree, vendor e log do Android, sem boot novo | qual é o sistema seguro, quais trustlets o leitor tem e como o ET320 está ligado |
| 2. Subir o sistema seguro, só leitura | a chamada de informação do TEE, sem carregar trustlet nenhum | o mundo seguro responde a este kernel |
| 3. Abrir os trustlets | carregar da partição do próprio aparelho e abrir e fechar, sem comando e sem alimentar o leitor | o sistema seguro roda o software do fabricante para este kernel |
| 4. Falar com o leitor | alimentar o ET320 e perguntar o tipo e o preparo, com lista vazia de dedos | o leitor responde e fica quieto sem dedo cadastrado |
| 5. Cadastrar | um dedo, com token do gatekeeper se houver um, dado selado no aparelho | cadastro funciona sem guardar imagem em lugar nenhum |
| 6. Desbloquear | reconhecer na tela de bloqueio, com as regras e o custo de segurança declarados | o dedo abre, e só quando as regras deixam |

O que dá para prometer hoje é só a etapa 1. Desbloqueio por dedo neste aparelho depende de o sistema seguro e o
trustlet do fabricante responderem nas etapas 2 a 4; se responderem, o desenho do S9 mostra o caminho inteiro,
incluindo o custo de segurança, que aqui seria declarado do mesmo jeito e nunca escondido. Touch ID de verdade, o
da Apple com Secure Enclave, continua fora do alcance.

## Não sabido

- Qual é o sistema seguro do XT2013-1 e se ele responde a um kernel que não é o do Android.
- O que o vendor traz para o leitor egis: trustlets, gatekeeper, nomes e tamanhos.
- Barramento, endereço, pinos e alimentação do ET320 neste aparelho.
- Se o leitor responde sem o serviço do Android que o acompanha, e se presença de dedo dá para ler sem capturar
  imagem.
- Se o dado selado sobrevive a reinício, que é justamente o problema conhecido aberto no S9.
