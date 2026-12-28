#!/usr/bin/env bash
# Instalador do port no Motorola One Action (troika). Roda no computador. Documento: docs/troika/INSTALACAO.md
#
# Sem --execute é SIMULAÇÃO: confere os arquivos locais e só imprime o que faria; adb/fastboot não são chamados.
#
#   troika-install.sh [opções] <comando>
#
#   manifest BOOT.img [[SYSTEM.apfs] PASTA_USERDATA]   cria o manifesto (-m) a partir das imagens
#   check            fastboot: produto, desbloqueio e slot
#   twrp             fastboot boot do TWRP (só na RAM)
#   check-twrp       TWRP: aparelho, partições, vbmeta; anota userdata e ufs_native_ref_fnv
#   ramboot          fastboot boot da imagem do manifesto (só na RAM, nada gravado)
#   confirm-ramboot  anota que ESSA imagem iniciou como esperado
#   system           TWRP: grava o sistema em system_<slot>
#   userdata         TWRP: grava o volume /private/var em userdata
#   userdata-fastboot  fastboot: o mesmo volume, sem o TWRP (imagem sparse; sem releitura por hash)
#   boot             TWRP: grava o XNU em boot_<slot>
#   restore-boot twrp|twrp-magisk|stock      TWRP: devolve boot_<slot>
#   restore-factory PASTA_EXTRAIDA           fastboot: Android de fábrica no slot a (apaga userdata)
#
# Opções: --execute  -m MANIFESTO (padrão ./troika-build.conf)  --files PASTA (a pasta local troika/)
#         --allow-disk-write (imagem com ufs_native_write=)
#         --slot a|b (padrão b)  --state PASTA (padrão ./troika-state; fora do git)
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
ADB=${ADB:-adb}
FASTBOOT=${FASTBOOT:-fastboot}
CHUNK=${TROIKA_CHUNK:-268435456} # múltiplo de 4096; cabe no /tmp (RAM) do TWRP
EXECUTE=0 MANIFEST=troika-build.conf FILES= SLOT=b STATE=troika-state DISK=

die() { echo "erro: $*" >&2; exit 1; }
say() { echo "$*"; }
py() { python3 -I "$HERE/lib.py" "$@"; }
usage() { sed -n '2,25p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }

while [ $# -gt 0 ]; do
	case $1 in
	--execute) EXECUTE=1 ;;
	--allow-disk-write) DISK=disk-write ;;
	-m) MANIFEST=${2:?}; shift ;;
	--files) FILES=${2:?}; shift ;;
	--slot) SLOT=${2:?}; shift ;;
	--state) STATE=${2:?}; shift ;;
	-h|--help) usage ;;
	-*) die "opção desconhecida: $1" ;;
	*) break ;;
	esac
	shift
done
[ $# -gt 0 ] || usage
CMD=$1; shift
case $SLOT in a|b) ;; *) die "--slot deve ser a ou b" ;; esac

WORK=$(mktemp -d "${TMPDIR:-/tmp}/troika-work.XXXXXX")
trap 'rm -rf "$WORK"' EXIT

# ---- aparelho ---------------------------------------------------------------
# run: qualquer comando que toque no aparelho e mude alguma coisa passa por aqui.
run() {
	if [ "$EXECUTE" = 1 ]; then "$@"; else say "[simulação] $*"; fi
}

confirm() { # confirm FRASE descrição
	[ "$EXECUTE" = 1 ] || { say "[simulação] pediria a frase: $1"; return 0; }
	local answer=
	say "$2"
	printf 'Digite "%s" para continuar: ' "$1"
	read -r answer || true
	[ "$answer" = "$1" ] || die "não confirmado; nada feito"
}

getvar() { "$FASTBOOT" getvar "$1" 2>&1 | sed -n "s/^\(([a-z]*) \)\{0,1\}$1: *//p" | head -n 1 | tr -d '\r'; }

check_fastboot() {
	[ "$EXECUTE" = 1 ] || { say "[simulação] conferiria: um só aparelho em fastboot, product=troika, desbloqueado"; return 0; }
	local n product unlocked secure
	n=$("$FASTBOOT" devices | grep -c . || true)
	[ "$n" = 1 ] || die "esperado exatamente um aparelho em fastboot (achados: $n)"
	product=$(getvar product)
	[ "$product" = troika ] || die "product=$product, este instalador é só do troika"
	unlocked=$(getvar unlocked); secure=$(getvar securestate)
	# no troika o bootloader responde "securestate: unlocked" e não tem a variável "unlocked"
	[ "$unlocked" = yes ] || [ "$secure" = flashing_unlocked ] || [ "$secure" = unlocked ] || die "bootloader não aparece como desbloqueado"
	say "fastboot: troika, desbloqueado, slot ativo $(getvar current-slot)"
}

# </dev/null: o adb shell de verdade lê a entrada padrão e engoliria a frase de confirmação
ash_() { "$ADB" shell "$1" </dev/null | tr -d '\r'; }

node() { echo "/dev/block/by-name/$1"; }

check_twrp() {
	[ "$EXECUTE" = 1 ] || { say "[simulação] conferiria: TWRP, ro.product.device=troika, tamanhos das partições"; return 0; }
	local dev p size
	[ "$("$ADB" get-state 2>/dev/null)" = recovery ] || die "o aparelho não está no TWRP (adb em modo recovery)"
	dev=$(ash_ 'getprop ro.product.device')
	case $dev in troika|troika_sprout) ;; *) die "ro.product.device=$dev, esperado troika" ;; esac
	[ -n "$(ash_ 'getprop ro.twrp.version')" ] || die "o recovery não é o TWRP"
	for p in "boot_$SLOT 67108864" "system_$SLOT 3221225472" "userdata 0"; do
		set -- $p
		size=$(ash_ "blockdev --getsize64 $(node "$1")")
		case $size in ''|*[!0-9]*) die "partição $1 não encontrada" ;; esac
		[ "$2" = 0 ] || [ "$size" = "$2" ] || die "$1 tem $size bytes, esperado $2"
		# O port só escreve no LUN 0 (sda). A VERIFICAR no primeiro uso.
		case $(ash_ "readlink -f $(node "$1")") in /dev/block/sda[0-9]*) ;; *) die "$1 não está em sda (LUN 0)" ;; esac
	done
}

unmounted() { # unmounted PARTIÇÃO: desmonta e recusa se continuar em uso
	local real
	real=$(ash_ "readlink -f $(node "$1")")
	if [ "$1" = userdata ]; then ash_ 'umount /sdcard 2>/dev/null; umount /data 2>/dev/null; true' >/dev/null; fi
	ash_ "umount $real 2>/dev/null; true" >/dev/null
	ash_ 'cat /proc/mounts /proc/swaps' | awk '{print $1}' | grep -qxE "$real|$(node "$1")" && die "$1 continua montada"
	# dm-crypt/metadata sobre userdata também prende o bloco
	[ -z "$(ash_ "ls /sys/class/block/${real##*/}/holders 2>/dev/null")" ] || die "$1 está presa por outro dispositivo (dm)"
}

# A lista do que este script pode gravar por dd. Não acrescentar.
writable() {
	case $1 in
	"boot_$SLOT"|"system_$SLOT"|userdata) ;;
	*) die "recusado: este instalador não grava $1" ;;
	esac
}

# put PARTIÇÃO BLOCO_INICIAL ARQUIVO SHA256   (ARQUIVO .gz é descomprimido no computador)
# Em pedaços: adb push para a RAM do TWRP, confere o hash lá, grava com dd e no fim relê tudo da flash.
# Sem `adb exec-in`, `head -c` nem `dd conv=`: no TWRP 3.7 do troika isso truncava o arquivo (IOS-BOOT.md).
put() {
	local part=$1 seek=$2 src=$3 sha=$4 bytes got n rc i=0
	writable "$part"
	bytes=$(py len "$src")
	[ $((bytes % 4096)) = 0 ] && [ "$bytes" -gt 0 ] || die "$src: $bytes bytes, não é múltiplo de 4096"
	if [ "$EXECUTE" != 1 ]; then
		say "[simulação] gravaria $src em $(node "$part") bs=4096 seek=$seek ($bytes bytes), em pedaços de $CHUNK, e releria: $sha"
		return 0
	fi
	while :; do
		n=$(py chunk "$src" "$i" "$CHUNK" "$WORK/chunk")
		[ "$n" -gt 0 ] || break
		"$ADB" push "$WORK/chunk" /tmp/troika.chunk >/dev/null || die "adb push falhou. NÃO reinicie; repita ou restaure."
		got=$(ash_ 'sha256sum /tmp/troika.chunk' | cut -d' ' -f1)
		[ "$got" = "$(py sha256 "$WORK/chunk")" ] || die "o pedaço $i chegou diferente ao TWRP. NÃO reinicie; repita."
		rc=$(ash_ "dd if=/tmp/troika.chunk of=$(node "$part") bs=4096 seek=$((seek + i * (CHUNK / 4096))) 2>/dev/null; echo \$?")
		[ "$rc" = 0 ] || die "a gravação em $part falhou (dd: ${rc:-sem resposta}). NÃO reinicie; restaure."
		i=$((i + 1))
		say "$part: $((i * CHUNK < bytes ? i * CHUNK : bytes)) de $bytes bytes"
	done
	ash_ 'rm -f /tmp/troika.chunk; sync; echo 3 > /proc/sys/vm/drop_caches' >/dev/null
	got=$(ash_ "dd if=$(node "$part") bs=4096 skip=$seek count=$((bytes / 4096)) 2>/dev/null | sha256sum" | cut -d' ' -f1)
	[ "$got" = "$sha" ] || die "releitura de $part difere. NÃO reinicie; restaure."
	say "$part: gravado e conferido (sha256 $sha)"
}

backup_boot() {
	local out=$STATE/boot_${SLOT}_before_$(date +%Y%m%d-%H%M%S).img want
	if [ "$EXECUTE" != 1 ]; then say "[simulação] salvaria boot_$SLOT atual em $STATE/"; return 0; fi
	mkdir -p "$STATE"
	want=$(ash_ "sha256sum $(node "boot_$SLOT")" | cut -d' ' -f1)
	"$ADB" exec-out "dd if=$(node "boot_$SLOT") bs=1048576 2>/dev/null" > "$out"
	[ "$(py sha256 "$out")" = "$want" ] || die "a cópia de boot_$SLOT não confere; nada gravado"
	say "cópia de boot_$SLOT: $out"
}

# ---- travas -----------------------------------------------------------------
files_ok() { # files_ok caminho... : arquivos da pasta local conferidos pelo SHA256SUMS dela
	[ -n "$FILES" ] || die "informe --files PASTA (a pasta local troika/)"
	local f
	for f in "$@"; do py sums "$FILES/SHA256SUMS" "$f"; done
}

# Sem cópia das partições de fábrica e sem os boots originais, não se grava nada.
backups_ok() {
	files_ok boot/boot_stock.img boot/vbmeta_stock.img "boot/boot_${SLOT}_twrp.img" twrp/twrp-3.7.0_9-0-troika.img
	local f
	for f in efs.img persist.img persist2.img boot_a.img boot_b.img; do
		py sums "$FILES/partitions/SHA256SUMS" "$f"
	done
}

ramboot_seen() { # qualquer imagem já confirmada pela RAM
	[ "$EXECUTE" = 1 ] || { say "[simulação] exigiria um confirm-ramboot anterior"; return 0; }
	[ -s "$STATE/ramboot-ok" ] || die "primeiro faça ramboot + confirm-ramboot"
}

need_fastboot_boot() { # need_fastboot_boot imagem
	check_fastboot
	run "$FASTBOOT" boot "$1"
}

# ---- comandos ---------------------------------------------------------------
[ "$EXECUTE" = 1 ] || say "== SIMULAÇÃO (use --execute para agir) =="

case $CMD in
manifest)
	[ $# -ge 1 ] && [ $# -le 3 ] || die "uso: manifest BOOT.img [[SYSTEM.apfs] PASTA_USERDATA]"
	py manifest "$MANIFEST" "$@"
	say "manifesto: $MANIFEST"
	;;
check)
	check_fastboot
	;;
twrp)
	files_ok twrp/twrp-3.7.0_9-0-troika.img
	need_fastboot_boot "$FILES/twrp/twrp-3.7.0_9-0-troika.img"
	;;
check-twrp)
	check_twrp
	if [ "$EXECUTE" = 1 ]; then
		mkdir -p "$STATE"
		blocks=$(($(ash_ "blockdev --getsize64 $(node userdata)") / 4096))
		"$ADB" exec-out 'dd if=/dev/block/sda bs=4096 count=2 2>/dev/null' > "$STATE/lun0.bin"
		ref=$(py fnv "$STATE/lun0.bin")
		# bytes 120..123 do cabeçalho vbmeta: flags; 3 = verificação e verity desativadas
		flags=$(ash_ "dd if=$(node "vbmeta_$SLOT") bs=1 skip=123 count=1 2>/dev/null | od -An -tu1" | tr -d ' ')
		say "userdata: $blocks blocos de 4096   (para mkdatavol.py --userdata)"
		say "ufs_native_ref_fnv=$ref"
		if [ "$flags" = 3 ]; then say "vbmeta_$SLOT: verificação desativada"
		else say "AVISO: vbmeta_$SLOT com flags=${flags:-?}; um boot próprio pode ser recusado (GUIA.md, passo 6)"; fi
	fi
	;;
ramboot)
	py verify "$MANIFEST" boot $DISK
	backups_ok
	need_fastboot_boot "$(py get "$MANIFEST" BOOT_IMG)"
	say "Nada foi gravado. Se iniciou como esperado, rode confirm-ramboot."
	;;
confirm-ramboot)
	py verify "$MANIFEST" boot $DISK
	sha=$(py get "$MANIFEST" BOOT_SHA256)
	confirm "INICIOU" "Confirme que VOCÊ viu esta imagem iniciar no aparelho pela RAM."
	if [ "$EXECUTE" = 1 ]; then mkdir -p "$STATE"; echo "$sha" >> "$STATE/ramboot-ok"; fi
	;;
system)
	py verify "$MANIFEST" full disk-write
	backups_ok; ramboot_seen; check_twrp
	img=$(py get "$MANIFEST" SYSTEM_IMG)
	confirm "APAGAR system_$SLOT" "Isto destrói o Android do slot $SLOT."
	[ "$EXECUTE" != 1 ] || unmounted "system_$SLOT"
	put "system_$SLOT" 0 "$img" "$(py get "$MANIFEST" SYSTEM_SHA256)"
	;;
userdata)
	py verify "$MANIFEST" userdata disk-write
	backups_ok; ramboot_seen; check_twrp
	blocks=$(py get "$MANIFEST" USERDATA_BLOCKS)
	if [ "$EXECUTE" = 1 ]; then
		got=$(($(ash_ "blockdev --getsize64 $(node userdata)") / 4096))
		[ "$got" = "$blocks" ] || die "o volume foi feito para $blocks blocos; userdata tem $got"
	fi
	head=$(py get "$MANIFEST" USERDATA_HEAD)
	tail_img=$(py get "$MANIFEST" USERDATA_TAIL)
	confirm "APAGAR userdata" "Isto apaga TODOS os dados do Android."
	[ "$EXECUTE" != 1 ] || unmounted userdata
	put userdata 0 "$head" "$(py get "$MANIFEST" USERDATA_HEAD_SHA256)"
	put userdata "$(py get "$MANIFEST" USERDATA_TAIL_SEEK)" "$tail_img" "$(py get "$MANIFEST" USERDATA_TAIL_SHA256)"
	;;
userdata-fastboot)
	py verify "$MANIFEST" userdata disk-write
	backups_ok; ramboot_seen; check_fastboot
	blocks=$(py get "$MANIFEST" USERDATA_BLOCKS)
	if [ "$EXECUTE" = 1 ]; then
		size=$(getvar partition-size:userdata)
		[ -n "$size" ] && [ $((size)) = $((blocks * 4096)) ] || die "o volume foi feito para $blocks blocos; userdata tem ${size:-?} bytes"
	fi
	py sparse "$(py get "$MANIFEST" USERDATA_HEAD)" "$(py get "$MANIFEST" USERDATA_TAIL)" "$blocks" \
		"$(py get "$MANIFEST" USERDATA_TAIL_SEEK)" "$WORK/userdata.simg"
	confirm "APAGAR userdata" "Isto apaga TODOS os dados do Android."
	run "$FASTBOOT" flash userdata "$WORK/userdata.simg"
	;;
boot)
	py verify "$MANIFEST" boot $DISK
	backups_ok
	sha=$(py get "$MANIFEST" BOOT_SHA256)
	if [ "$EXECUTE" = 1 ]; then
		grep -qx "$sha" "$STATE/ramboot-ok" 2>/dev/null || die "ESTA imagem ainda não foi confirmada pela RAM (ramboot + confirm-ramboot)"
	else
		say "[simulação] exigiria confirm-ramboot desta mesma imagem"
	fi
	check_twrp
	img=$(py get "$MANIFEST" BOOT_IMG)
	bytes=$(py size "$img")
	padded=$WORK/boot-padded.img
	# a partição inteira (64 MiB): nada da imagem anterior sobra e a releitura é exata
	cat "$img" > "$padded"
	dd if=/dev/zero bs=1 count=0 seek=67108864 of="$padded" 2>/dev/null
	confirm "GRAVAR boot_$SLOT" "XNU em boot_$SLOT ($bytes bytes). O outro slot fica como está."
	backup_boot
	put "boot_$SLOT" 0 "$padded" "$(py sha256 "$padded")"
	say "Para iniciar, o slot ativo precisa ser $SLOT. O script não reinicia."
	;;
restore-boot)
	case ${1:-} in
	twrp) rel=boot/boot_${SLOT}_twrp.img ;;
	twrp-magisk) [ "$SLOT" = b ] || die "a imagem com Magisk é do boot_b"; rel=boot/boot_b_twrp_magisk.img ;;
	stock) rel=boot/boot_stock.img ;;
	*) die "uso: restore-boot twrp|twrp-magisk|stock" ;;
	esac
	files_ok "$rel"; check_twrp
	img=$FILES/$rel
	confirm "GRAVAR boot_$SLOT" "Devolve $rel a boot_$SLOT."
	backup_boot
	put "boot_$SLOT" 0 "$img" "$(py sha256 "$img")"
	;;
restore-factory)
	[ $# = 1 ] || die "uso: restore-factory PASTA_EXTRAIDA"
	dir=$1
	steps=$(py factory "$dir") # confere todos os MD5 antes de qualquer gravação
	check_fastboot
	confirm "RESTAURAR FABRICA" "Regrava o Android no slot a e APAGA userdata. Bootloader e modem não são tocados."
	while IFS="$(printf '\t')" read -r part name; do
		run "$FASTBOOT" flash "$part" "$dir/$name" </dev/null || die "falhou em $part; repita antes de reiniciar"
	done <<EOF
$steps
EOF
	run "$FASTBOOT" erase userdata
	run "$FASTBOOT" --set-active=a
	;;
*)
	die "comando desconhecido: $CMD"
	;;
esac
