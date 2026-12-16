// Host-only build selection. No product policy is enabled by this fixture.
#pragma once
namespace RiscUpdate {
constexpr NativeProviderKeyPolicyV1 selectedNativeProviderKeyPolicyV1(){
  return {1,{"fixture","1.0.0","fixture/test","aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","0.4.0"},
            {"fixture","1.1.0","fixture/test","bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb","0.4.0"},
            "owner","countdown-control","1.0.0","control.json","control.elf",
            "countdown.control",1,3,"timer_cfg",true};
}
}
