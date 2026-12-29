#!/bin/bash
# make-embedded.sh <out folder> <generated folder> <manifest> <clang 18 command...>
# Writes what the app carries to make game code with: the prelude, the compiler's arguments and the manifest.
# The generated folder is only read for the names of the headers that recompiled code includes.
set -euo pipefail
out=$1 generated=$2 manifest=$3; shift 3; mkdir -p "$out"
{ echo '#define REX_CONFIG_H_INCLUDED'; echo '#define REX_SHIM_HEAP 0'
  cat "$generated"/*.h "$generated"/*.cpp | grep '^#include <' | awk '!seen[$0]++'; } > "$out/prelude.h"
"$@" -x c++ -E -dD -P "$out/prelude.h" -o "$out/prelude.all"
# Without what the compiler defines by itself. What the arguments define stays.
bare=(); skip=
for word in "$@"; do
  if [ $skip ]; then skip=; elif [[ $word == -include ]]; then skip=1; elif [[ $word != -D* ]]; then bare+=("$word"); fi
done
"${bare[@]}" -x c++ -E -dM /dev/null | awk '{sub(/\(.*/, "", $2); print $2}' > "$out/own"
awk 'NR == FNR {own[$1]; next} $1 == "#define" {n = $2; sub(/\(.*/, "", n); if (n in own) next} {print}' "$out/own" "$out/prelude.all" > "$out/prelude.ii"
rm "$out/own" "$out/prelude.all"
if grep -qE 'sub_8[0-9A-F]{7}' "$out/prelude.ii"; then echo 'the prelude has names of game functions' >&2; exit 1; fi
sed '/^hook_sources/d; /^# Generated/d' "$manifest" > "$out/manifest.toml"
# The arguments of the compiler proper, without files and folders. The prelude has all includes and defines in it.
echo 'int x;' > "$out/empty.cpp"
"$@" -w -c "$out/empty.cpp" -o "$out/empty.o" '-###' 2>&1 | grep ' "-cc1" ' | python3 -c '
import shlex, sys
a = shlex.split(sys.stdin.read())[2:]
two = {"-dwarf-debug-flags", "-main-file-name", "-o", "-x", "-resource-dir", "-isysroot", "-isystem", "-internal-isystem", "-internal-externc-isystem",
       "-I", "-D", "-include", "-dumpdir", "-dependency-file", "-MT", "-sys-header-deps"}
i, out = 0, []
while i < len(a):
    x = a[i]
    if x in two: i += 2; continue
    if x.startswith(("-fdebug-compilation-dir", "-fcoverage-compilation-dir", "-D", "-I")) or x == "-disable-free" or x.endswith("empty.cpp"): i += 1; continue
    out.append(x); i += 1
print("\n".join(out))' > "$out/arguments"
rm -f "$out"/empty.*
cat > "$out/embedded.S" <<S
.section .rodata
.globl eden_prelude, eden_prelude_end, eden_arguments, eden_arguments_end, eden_manifest, eden_manifest_end
.hidden eden_prelude, eden_prelude_end, eden_arguments, eden_arguments_end, eden_manifest, eden_manifest_end
eden_prelude: .incbin "$out/prelude.ii"
eden_prelude_end: .byte 0
eden_arguments: .incbin "$out/arguments"
eden_arguments_end: .byte 0
eden_manifest: .incbin "$out/manifest.toml"
eden_manifest_end: .byte 0
.section .note.GNU-stack,"",@progbits
S
wc -c "$out/prelude.ii" "$out/arguments" "$out/manifest.toml"
