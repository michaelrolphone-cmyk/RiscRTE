#!/usr/bin/env bash
set -euo pipefail
repo="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
build="$(mktemp -d)"
trap 'rm -rf "$build"' EXIT
python3 "$repo/test/make_scoped_provider_elf.py" "$build"
PYTHONPATH="$repo/test" python3 - "$build" <<'PY2'
import pathlib,sys,struct
from make_scoped_provider_elf import image
out=pathlib.Path(sys.argv[1]);names=['_frxt_setup_switch','esp_log','esp_rom_delay_us','periph_rcc_enter','periph_rcc_exit','xTaskGetCoreID']
(out/'native-six.elf').write_bytes(image(names))
b=image(names,'xTaskGenericNotify');shoff=struct.unpack_from('<I',b,32)[0];offset=struct.unpack_from('<I',b,shoff+6*40+16)[0];b[offset+16+12]=0x20
(out/'native-weak-hidden.elf').write_bytes(b)
PY2
# The inventory's code addresses are linked, not executed. Real test RTOS hooks
# and libc symbols retain their native host definitions.
python3 - "$repo/lib/elf_loader/include/private" "$build/inventory.c" <<'PY'
import pathlib,re,sys
names=sorted(set(re.findall(r'^RISC_OS_CPU_SYMBOL\((\w+)\)', ''.join(p.read_text() for p in pathlib.Path(sys.argv[1]).glob('privileged_os_cpu_symbols_v*.def')), re.M)))
real={'abort','__stack_chk_fail','xTaskGetCurrentTaskHandle','xTaskGetTickCount','vTaskDelay'}
pathlib.Path(sys.argv[2]).write_text(''.join('const unsigned char test_native_'+n+'[] __asm__("'+n+'") = {0};\n' for n in names if n not in real))
PY
flags=(-std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-pointer-to-int-cast
  -Wno-int-to-pointer-cast -Wno-sign-compare -Wno-unused-parameter
  -DELF_LOADER_VER_MAJOR=1 -DELF_LOADER_VER_MINOR=0 -DELF_LOADER_VER_PATCH=0
  -DCONFIG_ELF_DYNAMIC_LOAD_SHARED_OBJECT=1 -DCONFIG_ELF_LOADER_LIBC_SYMBOLS=1
  -DCONFIG_ELF_LOADER_LOAD_PSRAM=1
  -I"$repo/test/scoped_provider_stubs" -I"$repo/test/performance_loader_stubs"
  -I"$repo/test/image_pressure_stubs" -I"$repo/test/support/native_registry/stubs"
  -I"$repo/lib/elf_loader/include")
if [[ "${SANITIZE:-0}" == 1 ]];then flags+=(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer);fi
for cohort in 0 1;do
cc -DRISC_NATIVE_ESP_IDF="$cohort" "${flags[@]}" "$repo/test/scoped_provider_low_level_test.c" "$build/inventory.c" \
  "$repo/lib/elf_loader/src/esp_elf.c" "$repo/lib/elf_loader/src/esp_elf_symbol.c" \
  "$repo/lib/elf_loader/src/esp_elf_validate.c" "$repo/lib/elf_loader/src/esp_privileged_elf.c" \
  "$repo/lib/elf_loader/src/esp_privileged_os_cpu.c" "$repo/lib/elf_loader/src/esp_privileged_imports.c" \
  "$repo/lib/elf_loader/src/esp_privileged_manifest_imports.c" -o "$build/test"
"$build/test" "$build"
done

# Inspect relocations for the Xtensa-only GCC PIC inventory. Host linkers do
# not implement the complete target arithmetic ABI. The native target build
# separately resolves these references against its own compiler runtime.
cc -DRISC_NATIVE_ESP_IDF=1 -D__XTENSA__=1 "${flags[@]}" -c \
  "$repo/lib/elf_loader/src/esp_elf_symbol.c" -o "$build/xtensa-symbols.o"
nm -u "$build/xtensa-symbols.o" | awk '{print $NF}' > "$build/xtensa-imports"
for symbol in __nedf2 __gedf2 __eqdf2 __ledf2 __fixdfdi __fixsfdi __fixunsdfdi __fixunssfdi \
              __udivdi3 __umoddi3 __fixdfsi __floatsidf __floatdidf __floatundidf __extendsfdf2 \
              __adddf3 __muldf3 __subdf3 __truncdfsf2 __bswapsi2 __bswapdi2 __ashldi3 __lshrdi3; do
  grep -Fxq "$symbol" "$build/xtensa-imports" || { echo "missing target helper $symbol" >&2; exit 1; }
done
