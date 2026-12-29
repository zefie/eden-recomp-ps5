#!/bin/bash
# Links, signs and stages the PS5 title into build/ps5-title/dist/PPSA58411. It has no game code in it: it makes that on
# the console from the player's disc image, with the LLVM libraries of ../super-odyssey-ps5.
# Uses the tools and link recipe of ../super-odyssey-ps5 (GPL-3.0-or-later) and writes nothing there.
set -euo pipefail
# The leaderboard server's address, from .env (.env.example)
[ ! -f "$(dirname "$0")/../.env" ] || source "$(dirname "$0")/../.env"
server=(); [ -z "${EDEN_SERVER_URL:-}" ] || server+=("-DEDEN_SERVER_URL=\"$EDEN_SERVER_URL\"")
P=$(cd "$(dirname "$0")/.." && pwd); O=$(cd "$P/../super-odyssey-ps5" && pwd); G=$P/rexglue-sdk
sdk=$(readlink -f "${PS5_PAYLOAD_SDK:-$O/.deps/ps5/sdk-with-platform}"); export PS5_PAYLOAD_SDK=$sdk
native=$O/ps5/tooling/native; build=$P/build/ps5-title; app=$build/dist/PPSA58411; L=$P/build/ps5-rex/lib
mkdir -p $build/obj $build/stubs
# The engine is a build of its own: without this step its changes would not be in the title.
ninja -C $P/build/ps5-rex > $build/engine.log 2>&1 || { tail -30 $build/engine.log; echo "the engine did not build"; exit 1; }
cc18() { sh $O/ps5/tooling/prospero-clang18 "$@"; }
tool=$build/ps5-native-tool
[ -x $tool ] || clang++-18 -std=c++20 -O2 $native/{native_app_builder,self_container,elf_object,sce_module_writer}.cpp -lz -o $tool
cxx="clang++-22 --target=x86_64-sie-ps5 -fvisibility-nodllstorageclass=default -isysroot $sdk -fno-stack-protector -fno-plt -femulated-tls -DREX_TARGET_PS5=1 -march=znver2 -nostdinc++ -isystem $sdk/target/include/c++/v1 -isystem $sdk/target/include -fexperimental-library -fexceptions -frtti -include $P/ps5/compat/ps5_cxx_compat.h -std=gnu++23 -fPIC -fno-strict-aliasing -ffp-model=strict -fno-char8_t -DNDEBUG -O2 -g1 -fvisibility=hidden -DREX_PHYSICAL_OFFSET_IN_CODE=1 -DEDEN_PROGRESS_TEXT=\"$P/ps5/progress_text.bin\" -DEDEN_PROGRESS_PICTURE=\"$P/ps5/progress_picture.bin\" -DIMGUI_USER_CONFIG=\"rex/ui/imgui_config.h\" -I$P -I$P/ondevice -I$P/ps5 -I$P/generated/default -I$G/include -I$P/build/ps5-rex/include -I$G/thirdparty/imgui -I$G/thirdparty/simde -I$G/thirdparty/simde/simde"
$cxx -c $P/ps5/main_ps5.cpp -o $build/obj/main_ps5.o &
$cxx -c $P/src/eden_hooks.cpp -o $build/obj/eden_hooks.o &
$cxx -DEDEN_LOGO=\"$P/ps5/logo.bin\" -c $P/src/logo.cpp -o $build/obj/logo.o &
$cxx "${server[@]}" -c $P/src/online.cpp -o $build/obj/online.o &
$cxx -c $P/src/online_ps5.cpp -o $build/obj/online_ps5.o &
# mbedTLS (Apache-2.0) from thirdparty: built once, for the leaderboards' HTTPS
M=$P/thirdparty/mbedtls-3.6.7; tls="-I$M/include -I$P/src -DMBEDTLS_USER_CONFIG_FILE=\"mbedtls_config.h\""
$cxx $tls -DEDEN_CACERT=\"$P/src/cacert.pem\" -c $P/src/https.cpp -o $build/obj/https.o &
if [ ! -f $build/libmbedtls.a ] || [ $P/src/mbedtls_config.h -nt $build/libmbedtls.a ]; then
  mkdir -p $build/tls; export -f cc18; export O sdk
  ls $M/library/*.c | xargs -P 8 -I{} bash -c 'cc18 -std=c99 -O2 -ffunction-sections -fdata-sections '"${tls//\"/\\\"}"' -I'$M'/library -c {} -o '$build'/tls/$(basename {} .c).o'
  llvm-ar-18 rcs $build/libmbedtls.a $build/tls/*.o
fi
$cxx -DEDEN_UI=\"$P/ps5/ui.bin\" -c $P/ondevice/ui_files.cpp -o $build/obj/ui_files.o &
llvm=$O/build/ps5/llvm; llvm_src=$llvm/llvm-project-18.1.8.src
[ -f $llvm/target/lib/libclangCodeGen.a ] || { echo "build LLVM first: $O/ps5/tools/build-llvm-ps5.sh"; exit 1; }
for f in ondevice/gamecode_link ondevice/gamecode_build ondevice/disc_image ps5/progress_screen ps5/progress_music ps5/progress_draw; do
  $cxx -c $P/$f.cpp -o $build/obj/$(basename $f).o &
done
$cxx -I$G/thirdparty/FFmpeg -c $P/ondevice/stage_loop.cpp -o $build/obj/gamecode_stage_loop.o &
$cxx -I$G/src -I$G/src/codegen -I$G/thirdparty/tomlplusplus/include -I$G/thirdparty/inja/single_include \
  -I$G/thirdparty/inja/third_party/include -c $P/ondevice/gamecode_generate.cpp -o $build/obj/gamecode_generate.o &
cc18 -I$P/ondevice -I$llvm_src/clang/include -I$llvm/target/tools/clang/include -I$llvm_src/llvm/include -I$llvm/target/include \
  -std=c++20 -O2 -fno-rtti -D__STDC_CONSTANT_MACROS -D__STDC_FORMAT_MACROS -D__STDC_LIMIT_MACROS \
  -c $P/ondevice/gamecode_compile.cpp -o $build/obj/gamecode_compile.o &
cc18 -O2 -c $O/ps5/probe/s8_compat.c -o $build/obj/s8_compat.o &
{ $P/ondevice/make-embedded.sh $build/embed $P/generated/default $P/eden_manifest.toml ${cxx/clang++-22/clang++-18} -g0
  clang-18 --target=x86_64-sie-ps5 -c $build/embed/embedded.S -o $build/obj/embedded.o; } &
cc18 -std=c++20 -O2 -fno-exceptions -fno-rtti -c $native/app_crt.cpp -o $build/obj/app_crt.o &
cc18 -std=c++20 -O2 -fexceptions -fno-rtti -c $native/app_cpp_runtime.cpp -o $build/obj/app_cpp_runtime.o &
failed=; for j in $(jobs -p); do wait $j || failed=1; done; [ ! $failed ]
stub() { cc18 -std=c11 -O2 -fPIC -c $O/ps5/tooling/ps5-stubs/$2 -o $build/obj/$1.o; $sdk/bin/prospero-lld --shared -soname $1.prx -o $build/stubs/$1.so $build/obj/$1.o; }
stub libSceAgc agc_link_stub.c; stub libSceAgcDriver agc_driver_link_stub.c
agc="$build/stubs/libSceAgc.so $build/stubs/libSceAgcDriver.so"
source $O/ps5/tools/link-recipe.sh
link_recipe $sdk $build $O/.deps/ps5/radv/libvulkan_radeon.ps5.a
mods=; for m in rexapu rexapu-ps5 rexhid rexhid-ps5 rexui rexui-ps5 rexkernel rexxam rexxbdm rexfilesystem rexgpu rexgpu-xenos-vulkan; do mods="$mods $L/lib$m.a"; done
python3 $P/ondevice/make-bridge.py llvm-nm-22 $P/ondevice/needs-ps5.txt $build/bridge.S $build/obj/{main_ps5,eden_hooks,logo,online}.o
clang-18 --target=x86_64-sie-ps5 -c $build/bridge.S -o $build/obj/bridge.o
game="$build/obj/bridge.o $(ls $build/obj/{gamecode_,progress_}*.o) $build/obj/disc_image.o $build/obj/ui_files.o $build/obj/embedded.o $build/obj/s8_compat.o $L/librexcodegen.a $llvm/target/lib/*.a"
rest=$(ls $L/*.a | grep -vE "rexcodegen|xenos-null|$(echo $mods | xargs -n1 basename | paste -sd'|')"; find $P/build/ps5-rex -name '*.a' -not -path "$L/*")
$sdk/bin/prospero-lld -T $native/ps5-pie-unwind.ld -L $native --eh-frame-hdr --error-limit=${ERRS:-0} --Map=$build/title.map \
  --version-script $native/app-symbols.map --exclude-libs=ALL "${link_flags[@]}" -e _start -o $build/llvm-pie.elf \
  $build/obj/{app_crt,app_cpp_runtime,main_ps5,eden_hooks,logo,online,online_ps5,https}.o --gc-sections --whole-archive $mods --no-whole-archive \
  --start-group $game $build/libmbedtls.a $rest --end-group "${link_inputs[@]}" $agc --as-needed "${link_stubs[@]}"
names=$(llvm-nm-22 --defined-only $build/llvm-pie.elf | grep -cE ' [tTwWdDrR] _?_?(imp__)?sub_[0-9A-F]{8}$' || true)
[ $names -lt 400 ] || { echo "$names game functions are in the app"; exit 1; }
python3 $O/ps5/tools/check-title-imports.py $build/llvm-pie.elf $native/runtime/api-surface.txt $agc "${link_stubs[@]}"
$tool link --in $build/llvm-pie.elf --out $build/eboot.elf --stub-dir $sdk/target/lib --stub $build/stubs/libSceAgc.so \
  --stub $build/stubs/libSceAgcDriver.so --stub $build/stubs/libSceIme.so --module-sdk 0x02000009 --companion-sdk 0x08050001 --file-name eboot.elf
rm -rf $app; mkdir -p $app/sce_sys $app/sce_module
$tool self --sign --in $build/eboot.elf --out $app/eboot.bin --magic 0x1D3D154F
cp $P/ps5/sce_sys/{param.json,icon0.png} $app/sce_sys/; cp $O/ps5/runtime/libc.prx $app/sce_module/
$tool self --inspect --file $app/eboot.bin > /dev/null
find $app -type f -printf '%s %P\n'; echo $app
