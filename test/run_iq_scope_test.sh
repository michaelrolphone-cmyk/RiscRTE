#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT
flags=(-std=c++17 -Wall -Wextra -Werror -Wno-missing-field-initializers
       -DRISC_ENABLE_RADIO_IQ=1 -DRISC_NATIVE_ESP_IDF=1 -DRISC_PROVIDER_CAPACITY=48
       -DRISC_PLATFORM_CAPACITY=32 -Itest/iq_scope_shim -Isrc -Isdk/app -Isdk/driver
       -Isdk/hardware -Ilib/ArduinoJson/src -Itest/drivers/stubs)
if [[ "${SANITIZE:-0}" == 1 ]];then
  flags+=(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -fno-pie -no-pie -g)
fi
objects=()
for source in src/bootstrap/{Json,Board,Runtime}.cpp src/runtime/streams/{AppStreamSessions,ProviderQueueHost}.cpp \
              src/runtime/drivers/{ProviderGraphV2,ProviderModuleV2}.cpp src/ports/esp32s3/CpuPort.cpp; do
  object="$build/$(basename "$source").o"
  "${CXX:-c++}" "${flags[@]}" -c "$source" -o "$object"
  objects+=("$object")
done
for name in provider_sync dma_reservation resident_worker;do
  mkdir "$build/$name"
  "${CXX:-c++}" "${flags[@]}" -rdynamic "${objects[@]}" "test/${name}_binding_test.cpp" -ldl -o "$build/$name/test"
  "$build/$name/test" "$build/$name"
done
