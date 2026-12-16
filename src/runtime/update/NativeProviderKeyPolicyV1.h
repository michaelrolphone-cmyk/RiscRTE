#pragma once
#include "NativeAppDataExportPolicyV1.h"

namespace RiscUpdate {
// Native product selection only. One new software provider, one existing key.
// All strings have static lifetime. No boot, app or provider ABI extension.
struct NativeProviderKeyPolicyV1 {
  uint32_t schemaVersion=1;
  NativeAppDataExportCohortV1 from{},to{};
  const char* owner=nullptr;
  const char* provider=nullptr;
  const char* version=nullptr;
  const char* manifest=nullptr;
  const char* image=nullptr;
  const char* capability=nullptr;
  uint32_t api=0;
  uint32_t nameSpace=0;
  const char* key=nullptr;
  bool writable=false;
};
}
