#pragma once
#include <cassert>
#include <cstdlib>
#include <cstdint>
#define RISC_IQ_SCOPE_HEAP_TEST 1
#define MALLOC_CAP_INTERNAL 1u
#define MALLOC_CAP_8BIT 2u
namespace IqScopeHeap {
inline bool refuse=false;
inline size_t calls=0,live=0,lastBytes=0;
}
inline void* heap_caps_aligned_alloc(size_t alignment,size_t bytes,uint32_t caps){
  assert(caps==(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));
  assert(bytes && alignment && bytes%alignment==0);
  ++IqScopeHeap::calls;
  IqScopeHeap::lastBytes=bytes;
  if(IqScopeHeap::refuse)return nullptr;
  void* p=std::aligned_alloc(alignment,bytes);
  assert(p);++IqScopeHeap::live;
  return p;
}
inline void heap_caps_free(void* p){
  assert(p && IqScopeHeap::live);
  --IqScopeHeap::live;
  std::free(p);
}
