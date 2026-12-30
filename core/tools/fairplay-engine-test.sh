#!/bin/sh
# Testa no HOST o motor FairPlay vendorizado (core/userland/vendor/iosstore-fairplay, MIT, iOSStore pin
# 9883225cbacb7af257477d009eaa2ef1dda2abba). Nao precisa de Unicorn, CURL, aparelho nem credencial.
# Compila os fontes fairplay/core + testes de host com o clang++ do sistema e roda a suite.
# Resultado esperado: 65 passed, 0 failed (os E2E com IPA real ficam skipped sem amostra/credencial).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
V=$(cd "$here/../userland/vendor/iosstore-fairplay/app/src/main/cpp" && pwd)
CXX=${CXX:-clang++}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
echo "fairplay-engine-test: compilando $V (host, sem Unicorn)" >&2
"$CXX" -std=c++20 -O1 -I"$V" \
	-DIPA_TEST_DATA_DIR="\"$V/tests/data\"" -DIPA_REPO_ROOT='""' \
	-o "$T/ipa_test_fairplay" \
	"$V"/tests/fairplay/*.cpp "$V"/tests/test_main.cpp \
	"$V"/fairplay/*.cpp "$V"/fairplay/current/*.cpp "$V"/core/*.cpp \
	-lz -lpthread
"$T/ipa_test_fairplay" | tee "$T/out" | tail -8
grep -q '0 failed' "$T/out"
