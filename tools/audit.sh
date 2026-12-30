#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
export LC_ALL=C
file=${1:?executable}
reject() { echo "Files failed dependency verification. $*" >&2; exit 1; }
[[ -x $file ]] || reject "Missing executable"
elf=$(readelf -hlSWd "$file")
[[ $elf == *EXEC* && $elf == *X86-64* ]] || reject "Expected Linux amd64 executable"
for token in INTERP NEEDED .dynamic .init_array .fini_array .preinit_array .plt .dynsym; do
    [[ $elf != *"$token"* ]] || reject "Unexpected $token"
done
[[ -z $(nm --undefined-only "$file") ]] || reject "Unresolved symbols"
[[ $elf != *' RWE '* ]] || reject "Writable executable memory"
echo "ELF passed. No interpreter, imports, shared dependencies or startup arrays."
