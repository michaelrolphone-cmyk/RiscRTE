#include "diagnostics/Performance.h"
#include "diagnostics/StageLog.h"
#include "ProviderGraphV2.h"
#include "../../../lib/hal/RuntimeFaultRetention.h"
#include "ProviderOwnedSpecV2.h"
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <new>

namespace RuntimeProviders {
namespace {
template <size_t N>
void copyError(char (&out)[N], const char* input) {
  size_t count = 0;
  if (input) while (count + 1 < N && input[count]) ++count;
  // Both fields may share an enclosing object; do not use restrict-qualified
  // formatting to copy a module diagnostic into its graph's diagnostic.
  if (count) std::memmove(out, input, count);
  out[count] = 0;
}
}

namespace {
bool validName(const char* s) {
  if (!s || !s[0]) return false;
  size_t i = 0;
  while (i < 95 && s[i]) ++i;
  return i && i < 95;
}
}

GraphV2::~GraphV2() {
  risc_runtime_retention_guard();
  // Bound dependency tables may be retained by mapped ELFs and IRQ callbacks.
  // Never destroy those arrays while a provider refuses verified quiescence.
  if (!shutdown()) std::abort();
  for (size_t i = 0; i < count_; ++i) {
    delete nodes_[i].owned;
    nodes_[i].owned = nullptr;
  }
}

int GraphV2::find(const char* capability, uint32_t api) const {
  if (!validName(capability) || !api) return -1;
  int match = -1;
  for (size_t i = 0; i < count_; ++i) {
    if (nodes_[i].retired || nodes_[i].spec.api != api ||
        std::strcmp(nodes_[i].spec.provides, capability) != 0) continue;
    if (match >= 0) return -2;
    match = static_cast<int>(i);
  }
  return match;
}

int GraphV2::findProvider(const char* id, const char* capability, uint32_t api, uint64_t instance) const {
  if (!validName(id) || !validName(capability) || !api) return -1;
  int result=-1;
  for (size_t i=0;i<count_;++i) {
    const auto& s=nodes_[i].spec;
    if (!nodes_[i].retired && s.api==api && !std::strcmp(s.id,id) && !std::strcmp(s.provides,capability) &&
        (!instance || (s.hardware && s.hardware->instance_id==instance))) {
      if (result>=0) return -2;
      result=static_cast<int>(i);
    }
  }
  return result;
}

bool GraphV2::hasProvider(const char* providerId, const char* capability,
                          uint32_t api) const {
  return findProvider(providerId, capability, api) >= 0;
}

bool GraphV2::hasProviderId(const char* providerId) const {
  if (!validName(providerId)) return false;
  for (size_t i = 0; i < count_; ++i)
    if (!nodes_[i].retired && std::strcmp(nodes_[i].spec.id, providerId) == 0) return true;
  return false;
}

bool GraphV2::activeFrom(const char* id,const char* capability,uint32_t api,uint64_t instance) const {
  const int index=findProvider(id,capability,api,instance);
  return index>=0 && nodes_[index].visit==Visit::Active &&
    nodes_[index].module.state()==ModuleV2::State::Active;
}

bool GraphV2::addVerified(const SpecV2& spec) {
  return addChecked(spec, nullptr);
}

bool GraphV2::addManagerValidatedPrivileged(const SpecV2& spec, const NativeProviderPolicyV1& policy) {
  return addChecked(spec, &policy);
}
const NativeProviderPolicyV1* GraphV2::nativePolicyFor(const char* id,const char* capability,
                                                     uint32_t api,uint64_t instance) const {
  const int found=findProvider(id,capability,api,instance);
  if (found<0 || !nodes_[found].owned || !nodes_[found].owned->nativePolicy) return nullptr;
  return &nodes_[found].owned->nativePolicy->policy;
}

bool GraphV2::addChecked(const SpecV2& spec, const NativeProviderPolicyV1* policy) {
  const bool privilegedAdmission=policy!=nullptr;
  if (lifecycleBusy()) return false;
  bool emptyDigest = true;
  for (uint8_t byte : spec.contentSha256)
    if (byte) { emptyDigest = false; break; }
  const bool regular = spec.requiredOsCpuAbi == 0 &&
                       spec.verifiedElfBytes == nullptr &&
                       spec.verifiedElfLength == 0 &&
                       spec.declaredImports == nullptr &&
                       spec.declaredImportCount == 0 && emptyDigest;
  const bool privileged = esp_elf_privileged_os_cpu_abi_supported(spec.requiredOsCpuAbi) &&
                          policy && policy->osCpuAbi == spec.requiredOsCpuAbi &&
                          nativeProviderPolicyValid(*policy) &&
                          spec.verifiedElfBytes != nullptr &&
                          spec.verifiedElfLength > 0 &&
                          spec.verifiedElfLength <= 8u * 1024u * 1024u &&
                          spec.declaredImports != nullptr &&
                          spec.declaredImportCount <= 128;
  if (count_ == kMaxModules || !validName(spec.id) ||
      !validName(spec.provides) || !spec.api ||
      (spec.verifiedElfPath && spec.verifiedElfPath[0] != '/') ||
      (regular && !spec.verifiedElfPath) ||
      (!regular && !privileged) ||
      (privilegedAdmission != privileged) ||
      spec.requirementCount > kMaxRequirements ||
      !spec.lease.valid() ||
      (spec.requirementCount && !spec.requirements)) return false;
  if (privileged) {
    for (size_t i = 0; i < spec.declaredImportCount; ++i) {
      if (!spec.declaredImports[i]) return false;
      char bounded[OwnedNodeV2::kImportName]{};
      if (!OwnedNodeV2::copyString(bounded, sizeof(bounded),
                                   spec.declaredImports[i])) return false;
      if (i && std::strcmp(spec.declaredImports[i - 1], spec.declaredImports[i]) >= 0)
        return false;
    }
  }
  // nodes_ is fixed storage: appending a new absent provider cannot move or
  // invalidate healthy active modules, retained dependency tables, or live
  // grants. Never mutate the graph while a provider is mid-activation or
  // quarantined after failed start/quiesce; those states deliberately retain
  // mapped code and dependency pins until explicit recovery succeeds.
  for (size_t i = 0; i < count_; ++i) {
    if ((std::strcmp(nodes_[i].spec.id, spec.id) == 0 &&
         (!spec.hardware || !nodes_[i].spec.hardware || spec.hardware->instance_id==nodes_[i].spec.hardware->instance_id)) ||
        nodes_[i].visit == Visit::Visiting || nodes_[i].visit == Visit::Releasing ||
        nodes_[i].module.state() == ModuleV2::State::Failed) return false;
  }
  for (size_t i = 0; i < spec.requirementCount; ++i) {
    if (!validName(spec.requirements[i].capability) || !spec.requirements[i].api)
      return false;
    for (size_t j = 0; j < i; ++j)
      if (std::strcmp(spec.requirements[i].capability,
                      spec.requirements[j].capability) == 0) return false;
  }
  if (spec.resourceIdentity.id[0]) {
    const auto& identity = spec.resourceIdentity;
    RuntimePackages::Identity canonical{};
    if (!RuntimePackages::makeIdentity(identity.kind, identity.id, identity.version,
          identity.artifact, false, &canonical) || identity.legacyVersion ||
        identity.kind == RuntimePackages::Kind::Application ||
        std::strcmp(identity.id, spec.id)) return false;
  }
  auto* owned = new (std::nothrow) OwnedNodeV2();
  if (!owned) return false;
  if (!owned->snapshot(spec) || (policy && !owned->snapshotPolicy(*policy))) {
    delete owned;
    return false;
  }
  Node& node = nodes_[count_++];
  node.owned = owned;
  node.spec = owned->spec;
  node.module.bindGraphOwnedImage(node.spec.verifiedElfBytes, node.spec.verifiedElfLength,
      owned->nativePolicy?&owned->nativePolicy->policy:nullptr);
  return true;
}

bool GraphV2::metadataMutable(size_t index) const {
  if(lifecycleBusy() || !activationSafe() || index>=count_)return false;
  const auto& n=nodes_[index];
  if(n.visit!=Visit::Idle || n.module.state()!=ModuleV2::State::Absent || n.acquired || n.dependencyReleasePending)return false;
  for(const auto& g:grants_)if(g.occupied && g.node==index)return false;
  return !n.owned || !n.owned->nativePolicy;
}
bool GraphV2::publishOrdinaryBatch(const SpecV2* specs,const size_t* slots,size_t size,bool checkOnly) {
  if(lifecycleBusy() || !activationSafe() || size>kMaxModules || (size&&(!specs||!slots)))return false;
  size_t next=count_;
  for(size_t i=0;i<size;++i){
    const size_t slot=slots[i];
    for(size_t j=0;j<i;++j)if(slot==slots[j])return false;
    if(slot<count_){if(!metadataMutable(slot))return false;}
    else if(slot!=next++ || slot>=kMaxModules)return false;
    for(size_t j=0;j<count_;++j){
      bool replaced=false;for(size_t k=0;k<size;++k)replaced|=slots[k]==j;
      if(replaced||nodes_[j].retired)continue;
      const auto& old=nodes_[j].spec;
      if(!specs[i].id || (!std::strcmp(old.id,specs[i].id) &&
         (!old.hardware || !specs[i].hardware || old.hardware->instance_id==specs[i].hardware->instance_id)))return false;
    }
  }
  void* memory=OwnedNodeV2::allocate(sizeof(GraphV2));if(!memory)return false;
  auto* staged=new(memory) GraphV2;
  struct Cleanup {GraphV2* value;~Cleanup(){value->~GraphV2();OwnedNodeV2::release(value);}} cleanup{staged};
  for(size_t i=0;i<size;++i)if(!staged->addVerified(specs[i]))return false;
  if(checkOnly)return true;
  // No fallible operation follows the first publication. Live unaffected
  // modules retain their exact fixed node, dependency table and grant slots.
  for(size_t i=0;i<size;++i){
    auto& node=nodes_[slots[i]];delete node.owned;
    node.owned=staged->nodes_[i].owned;node.spec=node.owned->spec;node.retired=false;
    staged->nodes_[i].owned=nullptr;
    node.module.bindGraphOwnedImage(nullptr,0,nullptr);
  }
  count_=next;staged->count_=0;return true;
}

bool GraphV2::releaseDependencies(size_t index) {
  Node& node = nodes_[index];
  while (node.acquired) {
    const size_t dependency = node.dependencies[node.acquired - 1];
    if (!node.dependencyReleasePending) {
      if (!nodes_[dependency].module.unpinConsumer())
        return fail("Dependency unpin rejected", nodes_[dependency].spec.id);
      node.dependencyReleasePending = true;
    }
    // Do not touch an earlier dependency once one has retained custody. The
    // exact edge remains recorded even though its consumer was already unpinned.
    if (!deactivateIfUnused(dependency)) return false;
    --node.acquired;
    node.dependencyReleasePending = false;
  }
  // Never invalidate this table before the provider has safely unloaded.
  for (size_t i = 0; i < node.spec.requirementCount; ++i)
    node.boundDependencies[i] = {};
  return true;
}

bool GraphV2::deactivateIfUnused(size_t index) {
  Node& node = nodes_[index];
  if (node.module.consumers()) return true;
  if (node.visit == Visit::Active) {
    if (!node.module.unload()) {
      if (node.module.lastError()[0]) copyError(error_, node.module.lastError());
      else fail("Provider quiescence rejected", node.spec.id);
      return false;
    }
    node.visit = Visit::Releasing;
  }
  if (node.visit == Visit::Releasing) {
    if (!releaseDependencies(index)) return false;
    node.visit = Visit::Idle;
  }
  return true;
}

bool GraphV2::fail(const char* stage, const char* identity) {
  std::snprintf(error_, sizeof(error_), "%s: %s", stage, identity ? identity : "unknown");
  return false;
}

bool GraphV2::activate(size_t index,bool stageNative) {
  Node& node = nodes_[index];
  if(node.retired)return fail("Provider withdrawn",node.spec.id);
  if(packageMutationId_[0]&&!std::strcmp(packageMutationId_,node.spec.id))return fail("Package mutation in progress",node.spec.id);
  // Recursive dependencies always use false, even within private staging.
  if(node.spec.requiredOsCpuAbi==5 && !stageNative)return fail("Native task requires private staging",node.spec.id);
  if(stageNative && (node.spec.requiredOsCpuAbi!=5 || node.visit!=Visit::Idle ||
      node.module.state()!=ModuleV2::State::Absent))return false;
  if (node.visit == Visit::Visiting) return fail("Dependency cycle", node.spec.id);
  if (node.visit == Visit::Releasing) return fail("Provider dependency cleanup pending", node.spec.id);
  if (node.module.state() == ModuleV2::State::Failed) {
    if (node.module.lastError()[0]) {
      copyError(error_, node.module.lastError());
      return false;
    }
    return fail("Provider failed", node.spec.id);
  }
  if (node.visit == Visit::Active)
    return node.module.state() == ModuleV2::State::Active;
  node.visit = Visit::Visiting;
  for (size_t i = 0; i < node.spec.requirementCount; ++i) {
    const RequirementV2& requirement = node.spec.requirements[i];
    if (!std::strcmp(requirement.capability,"hardware.device")) {
      if (!node.spec.hardware || requirement.api!=1) {
        fail("Missing selected hardware",node.spec.id);
        node.visit=Visit::Releasing;
        (void)deactivateIfUnused(index);
        return false;
      }
      node.boundDependencies[i]={requirement.capability,1,node.spec.hardware};
      continue;
    }
    if (requirement.trustedApi) {
      node.boundDependencies[i]={requirement.capability,requirement.api,requirement.trustedApi};
      continue;
    }
    const int dependency = requirement.providerId
        ? findProvider(requirement.providerId,requirement.capability,requirement.api,requirement.providerInstance)
        : find(requirement.capability, requirement.api);
    if (dependency < 0 ||
        !activate(static_cast<size_t>(dependency)) ||
        !nodes_[dependency].module.pinConsumer()) {
      if (dependency < 0) fail("Dependency missing/ambiguous", requirement.capability);
      else if (!error_[0]) fail("Dependency pin failed", requirement.capability);
      node.visit = Visit::Releasing;
      (void)deactivateIfUnused(index);
      return false;
    }
    node.dependencies[node.acquired++] = static_cast<uint8_t>(dependency);
    node.boundDependencies[i] = {requirement.capability, requirement.api,
                                 nodes_[dependency].module.capability()};
  }
  const void* imageSource=nullptr;
  if(node.spec.imageProvider) {
    const int source=findProvider(node.spec.imageProvider,node.spec.imageCapability?node.spec.imageCapability:"storage.volume",1,node.spec.imageInstance);
    if(source<0 || !activate(size_t(source)) || !nodes_[source].module.pinConsumer()) {
      if(source<0)fail("Image source missing",node.spec.id);
      node.visit=Visit::Releasing;(void)deactivateIfUnused(index);return false;
    }
    node.dependencies[node.acquired++]=uint8_t(source);
    imageSource=nodes_[source].module.capability();
  }
  (void)node.module.setStreamHost(streamHost_);
  (void)node.module.setLease(node.spec.lease);
  (void)node.module.setResourceIdentity(node.spec.resourceIdentity);
  (void)node.module.setPackageAdmission(node.spec.packageManifestSha256, node.spec.packageSourceStamp);
  // The graph owns package identity, singleton admission and consumer counts.
  // Every node needs its own mapping: software and hardware packages may share
  // driver.elf, while ordinary dlopen intentionally rejects duplicate basenames.
#if RISC_STAGE_LOGS
  const auto loadUs=RiscDiagnostics::monotonicUs();
#endif
  RISC_STAGE_LOG("provider load begin id=%s",node.spec.id);
  node.module.nativeTaskStaging_=stageNative;
  const bool loaded = node.spec.requiredOsCpuAbi
      ? node.module.loadVerifiedBytes(node.spec.verifiedElfBytes,
                                      node.spec.verifiedElfLength,
                                      node.spec.contentSha256,
                                      node.spec.declaredImports,
                                      node.spec.declaredImportCount,
                                      node.spec.id, node.spec.provides,
                                      node.spec.api,
                                      node.spec.requirementCount ? node.boundDependencies : nullptr,
                                      node.spec.requirementCount)
      : node.module.load(node.spec.verifiedElfPath, node.spec.id,
                         node.spec.provides, node.spec.api,
                         node.spec.requirementCount ? node.boundDependencies : nullptr,
                         node.spec.requirementCount, true, node.spec.openImage, node.spec.imageContext, imageSource);
  node.module.nativeTaskStaging_=false;
  RISC_STAGE_LOG("provider load end id=%s result=%s elapsed_us=%llu",node.spec.id,loaded?"ok":"failed",
                 (unsigned long long)(RiscDiagnostics::monotonicUs()-loadUs));
  if (!loaded) {
    if (node.module.lastError()[0])
      copyError(error_, node.module.lastError());
    else fail("Provider load/start failed (no diagnostic)", node.spec.id);
    RISC_STAGE_LOG("provider load failed id=%s reason=%s",node.spec.id,error_);
    if (node.module.unload()) {
      node.visit = Visit::Releasing;
      (void)deactivateIfUnused(index);
    } else {
      // A failed start may own live DMA/interrupt state. Never drop the
      // dependencies, clear the interface pointers or regrant the node.
      node.visit = Visit::Active;
    }
    return false;
  }
  node.visit = Visit::Active;
  return true;
}

GrantV2 GraphV2::acquireIndex(size_t index,bool stageNative) {
  if (streamCallback_ || polling_ || nextGeneration_ == UINT32_MAX) return {};
  size_t slot = kMaxGrants;
  for (size_t i = 0; i < kMaxGrants; ++i)
    if (!grants_[i].occupied) { slot = i; break; }
  if (slot == kMaxGrants) { fail("Grant table full", nodes_[index].spec.id); return {}; }
  if (!activate(index,stageNative)) return {};
  if (!nodes_[index].module.pinConsumer()) {
    fail("Provider pin failed", nodes_[index].spec.id);
    (void)deactivateIfUnused(index);
    return {};
  }
  ++nextGeneration_;
  grants_[slot] = {nextGeneration_, static_cast<uint8_t>(index), true};
  const size_t live=liveGrants();
  if(live>peakLiveGrants_)peakLiveGrants_=live;
  return {static_cast<uint32_t>(slot + 1), nextGeneration_};
}

void GraphV2::poll(uint32_t (*nowMs)(), void (*yield)()) {
  if (!nowMs || !count_ || lifecycleBusy() || !dependencyReadSafe()) return;
  RiscPerf::AggregateScope trace(27);
  polling_ = true;
  const uint32_t began = nowMs();
  unsigned calls = 0;
  for (size_t visited = 0; visited < count_; ++visited) {
    const uint32_t elapsed = static_cast<uint32_t>(nowMs() - began);
    if (elapsed >= 10) break;
    const uint32_t remaining = 10 - elapsed;
    const size_t index = nextPoll_;
    nextPoll_ = (nextPoll_ + 1) % count_;
    if (nodes_[index].module.poll(remaining < 8 ? remaining : 8)) ++calls;
    if(!dependencyReadSafe())break;
    if (calls >= 4 || static_cast<uint32_t>(nowMs() - began) >= 10) break;
  }
  if (calls && yield) yield();
  polling_ = false;
}
void GraphV2::service(uint32_t budgetMs) {
  if(!budgetMs || budgetMs>RISC_DRIVER_SERVICE_MAX_MS || !count_ ||
     lifecycleBusy() || !dependencyReadSafe())return;
  polling_=true; // Existing guard fences graph/lifecycle and recursive service.
  for(size_t visited=0;visited<count_;++visited) {
    const size_t index=nextService_;nextService_=(nextService_+1)%count_;
    if(nodes_[index].module.service(budgetMs) || !dependencyReadSafe())break;
  }
  polling_=false;
}


GrantV2 GraphV2::stageNativeTaskOwner(const NativeProviderPolicyV1* policy) {
#if defined(RISC_NATIVE_ESP_IDF) && RISC_NATIVE_ESP_IDF && defined(RISC_CPU_SCOPE_V5_CANDIDATE) && RISC_CPU_SCOPE_V5_CANDIDATE == 1
  if(!policy || lifecycleBusy() || !dependencyReadSafe())return {};
  LifecycleScope scope(lifecycle_);
  for(size_t i=0;i<count_;++i) {
    const auto& node=nodes_[i];
    if(node.owned && node.owned->nativePolicy && &node.owned->nativePolicy->policy==policy &&
       policy->osCpuAbi==5 && node.spec.requiredOsCpuAbi==5)return acquireIndex(i,true);
  }
#else
  (void)policy;
#endif
  return {};
}
bool GraphV2::nativeTaskIdentity(GrantV2 grant,const NativeProviderPolicyV1* policy,size_t& index) const {
  if(!policy || policy->osCpuAbi!=5 || !grant.slot || grant.slot>kMaxGrants || !grant.generation)return false;
  const auto& slot=grants_[grant.slot-1];
  if(!slot.occupied || slot.pendingRelease || slot.generation!=grant.generation || slot.node>=count_)return false;
  const auto& node=nodes_[slot.node];
  if(!node.owned || !node.owned->nativePolicy || &node.owned->nativePolicy->policy!=policy ||
     node.spec.requiredOsCpuAbi!=5 || node.visit!=Visit::Active ||
     node.module.state()!=ModuleV2::State::Active || node.dependencyReleasePending)return false;
  index=slot.node;return true;
}
bool GraphV2::nativeTaskMapping(GrantV2 grant,const NativeProviderPolicyV1* policy,uint64_t* mapping) {
  if(!mapping || lifecycleBusy())return false;
  LifecycleScope scope(lifecycle_);size_t index=0;
  if(!nativeTaskIdentity(grant,policy,index) || !dependencyReadSafe())return false;
  const auto& module=nodes_[index].module;
  const uint64_t value=module.streamContext();
  if(!module.nativeRootReady(policy,value))return false;
  *mapping=value;return true;
}
bool GraphV2::commitNativeTaskOwner(GrantV2 grant,const NativeProviderPolicyV1* policy,uint64_t mapping) {
  if(lifecycleBusy())return false;
  LifecycleScope scope(lifecycle_);size_t index=0;
  if(!nativeTaskIdentity(grant,policy,index) || !dependencyReadSafe())return false;
  auto& module=nodes_[index].module;
  // Invalid input before resident commit is a clean refusal, not lost custody.
  if(module.nativeTaskCommitted_ || !module.nativeRootReady(policy,mapping))return false;
  if(!module.commitNativeTaskOwner(policy,mapping) ||
     !nativeTaskIdentity(grant,policy,index) || !dependencyReadSafe()) {
    module.retainNativeRoot();return false;
  }
  return true;
}

GraphV2::NativeClosePreparation GraphV2::prepareNativeTaskClose(GrantV2 grant,const NativeProviderPolicyV1* policy,
                                    uint64_t mapping,uint32_t budgetMs) {
  if(lifecycleBusy())return NativeClosePreparation::Refused;
  LifecycleScope scope(lifecycle_);size_t index=0;
  if(!nativeTaskIdentity(grant,policy,index) || !dependencyReadSafe())return NativeClosePreparation::Refused;
  auto& module=nodes_[index].module;
  const auto result=module.prepareNativeTaskClose(policy,mapping,budgetMs);
  if(result==ModuleV2::NativeClose::Refused)return NativeClosePreparation::Refused;
  if(result==ModuleV2::NativeClose::Retained)return NativeClosePreparation::Retained;
  if(!nativeTaskIdentity(grant,policy,index) || !dependencyReadSafe() ||
     !module.nativeRootReady(policy,mapping)) {
    module.retainNativeRoot();return NativeClosePreparation::Retained;
  }
  // Includes the absent legacy suffix: acceptance permits only a separate
  // readiness observation. It never certifies retirement or authorizes unmap.
  return NativeClosePreparation::Accepted;
}
GraphV2::NativeCloseReadiness GraphV2::nativeTaskCloseReady(GrantV2 grant,const NativeProviderPolicyV1* policy,uint64_t mapping) {
#if defined(RISC_NATIVE_ESP_IDF) && RISC_NATIVE_ESP_IDF && defined(RISC_CPU_SCOPE_V5_CANDIDATE) && RISC_CPU_SCOPE_V5_CANDIDATE == 1
  if(lifecycleBusy())return NativeCloseReadiness::Retained;
  LifecycleScope scope(lifecycle_);size_t index=0;
  if(!nativeTaskIdentity(grant,policy,index) || !dependencyReadSafe())return NativeCloseReadiness::Retained;
  const auto& module=nodes_[index].module;
  if(!module.nativeTaskCommitted_ || !module.nativeTerminalAttempted_ ||
     !module.nativeRootReady(policy,mapping) || !module.leaseSafe() || !module.streamSafe())
    return NativeCloseReadiness::Retained;
  return module.nativeTaskSafe()?NativeCloseReadiness::Ready:NativeCloseReadiness::Pending;
#else
  (void)grant;(void)policy;(void)mapping;return NativeCloseReadiness::Retained;
#endif
}


GraphV2::NativeClosePreparation GraphV2::prepareNativeStagedClose(GrantV2 grant,const NativeProviderPolicyV1* policy) {
  if(lifecycleBusy())return NativeClosePreparation::Retained;
  LifecycleScope scope(lifecycle_);size_t index=0;
  if(!nativeTaskIdentity(grant,policy,index) || !dependencyReadSafe())return NativeClosePreparation::Retained;
  auto& module=nodes_[index].module;
  const uint64_t mapping=module.streamContext();
  if(module.nativeTaskCommitted_ || !module.nativeRootReady(policy,mapping))return NativeClosePreparation::Retained;
  const auto result=module.prepareNativeStagedClose();
  if(result==ModuleV2::NativeClose::Retained)return NativeClosePreparation::Retained;
  if(!nativeTaskIdentity(grant,policy,index) || !dependencyReadSafe() ||
     !module.nativeRootReady(policy,mapping)) {
    module.retainNativeRoot();return NativeClosePreparation::Retained;
  }
  return result==ModuleV2::NativeClose::Pending || result==ModuleV2::NativeClose::Acknowledged
    ? NativeClosePreparation::Accepted : NativeClosePreparation::Retained;
}

GraphV2::NativeCloseReadiness GraphV2::nativeStagedCloseReady(GrantV2 grant,const NativeProviderPolicyV1* policy) {
  if(lifecycleBusy())return NativeCloseReadiness::Retained;
  LifecycleScope scope(lifecycle_);size_t index=0;
  if(!nativeTaskIdentity(grant,policy,index) || !dependencyReadSafe())return NativeCloseReadiness::Retained;
  auto& module=nodes_[index].module;
  const uint64_t mapping=module.streamContext();
  if(module.nativeTaskCommitted_ || !module.nativeRootReady(policy,mapping))return NativeCloseReadiness::Retained;
  const auto result=module.nativeStagedCloseReady();
  if(result==ModuleV2::NativeClose::Retained)return NativeCloseReadiness::Retained;
  if(!nativeTaskIdentity(grant,policy,index) || !dependencyReadSafe() ||
     !module.nativeRootReady(policy,mapping)) {
    module.retainNativeRoot();return NativeCloseReadiness::Retained;
  }
  if(result==ModuleV2::NativeClose::Pending)return NativeCloseReadiness::Pending;
  return result==ModuleV2::NativeClose::Acknowledged && module.nativeTaskSafe()
    ? NativeCloseReadiness::Ready : NativeCloseReadiness::Retained;
}

GrantV2 GraphV2::acquire(const char* capability, uint32_t api) {
  if(lifecycleBusy())return {};
  LifecycleScope scope(lifecycle_);
  RiscPerf::Scope trace(22,23,RiscPerf::identity(capability));
  error_[0] = 0;
  const int target = find(capability, api);
  if (target < 0) fail("Capability missing/ambiguous", capability);
  return target < 0 ? GrantV2{} : acquireIndex(static_cast<size_t>(target));
}

GrantV2 GraphV2::acquireFrom(const char* providerId, const char* capability,
                           uint32_t api, uint64_t instance) {
  if(lifecycleBusy())return {};
  LifecycleScope scope(lifecycle_);
  RiscPerf::Scope trace(22,23,RiscPerf::identity(providerId));
  error_[0] = 0;
  const int target = findProvider(providerId, capability, api, instance);
  if (target < 0) fail("Provider not admitted", providerId);
  return target < 0 ? GrantV2{} : acquireIndex(static_cast<size_t>(target));
}

const void* GraphV2::interfaceFor(GrantV2 grant) const {
  if (!grant.slot || grant.slot > kMaxGrants || !grant.generation) return nullptr;
  const GrantSlot& slot = grants_[grant.slot - 1];
  if (!slot.occupied || slot.pendingRelease ||
      slot.generation != grant.generation) return nullptr;
  return nodes_[slot.node].module.capability();
}

bool GraphV2::grantStream(GrantV2 grant, uint32_t consumer, uint32_t endpoint, uint32_t rights) {
  if (lifecycleBusy() || !interfaceFor(grant) || !streamHost_ || !streamHost_->grant || !streamHost_->revokeGrant)
    return false;
  const uint64_t context = nodes_[grants_[grant.slot - 1].node].module.streamContext();
  const uint64_t lease = (uint64_t(grant.generation) << 32) | grant.slot;
  return context && streamHost_->grant(context, lease, consumer, endpoint, rights);
}
const risc_stream_session_provider_v1* GraphV2::streamSessionsFor(GrantV2 grant, uint64_t* context) const {
  if (context) *context=0;
  if (!context || !interfaceFor(grant) || !activationSafe()) return nullptr;
  const auto& module=nodes_[grants_[grant.slot-1].node].module;
  *context=module.streamContext();
  return *context ? module.streamSessions() : nullptr;
}
bool GraphV2::revokeStreamGrants(GrantV2 grant) {
  if (lifecycleBusy() || !interfaceFor(grant)) return false;
  const uint64_t context=nodes_[grants_[grant.slot-1].node].module.streamContext();
  if (!context) return true;
  if (!streamHost_ || !streamHost_->revokeGrant) return false;
  const uint64_t lease=(uint64_t(grant.generation)<<32)|grant.slot;
  if (streamHost_->revokeGrantChecked) return streamHost_->revokeGrantChecked(context,lease);
  streamHost_->revokeGrant(context,lease); return true;
}
bool GraphV2::release(GrantV2 grant) {
  if (lifecycleBusy()) return false;
  LifecycleScope scope(lifecycle_);
  if (!grant.slot || grant.slot > kMaxGrants || !grant.generation) return false;
  GrantSlot& slot = grants_[grant.slot - 1];
  if (!slot.occupied || slot.generation != grant.generation) return false;
  if (!slot.pendingRelease && streamHost_ && streamHost_->revokeGrant) {
    const uint64_t context = nodes_[slot.node].module.streamContext();
    if (context) {
      const uint64_t lease=(uint64_t(grant.generation) << 32) | grant.slot;
      if (streamHost_->revokeGrantChecked) {
        if (!streamHost_->revokeGrantChecked(context,lease)) return false;
      } else streamHost_->revokeGrant(context,lease);
    }
  }
  const size_t node = slot.node;
  if (!slot.pendingRelease) {
    // Revoke all future interface access and decrement the consumer exactly
    // once, even if hardware quiescence fails repeatedly.
    if (!nodes_[node].module.unpinConsumer()) return false;
    slot.pendingRelease = true;
  }
  if (!deactivateIfUnused(node)) return false;
  // Only a completed teardown (or another still-live consumer) can retire
  // the slot. Until then retain its original generation for release retries.
  slot.occupied = false;
  slot.pendingRelease = false;
  return true;
}

size_t GraphV2::liveGrants() const {
  size_t total = 0;
  for (const GrantSlot& grant : grants_) if (grant.occupied) ++total;
  return total;
}
bool GraphV2::holdsGrant(GrantV2 grant) const {
  if(!grant.slot || grant.slot>kMaxGrants || !grant.generation)return false;
  const auto& slot=grants_[grant.slot-1];
  return slot.occupied && slot.generation==grant.generation;
}

bool GraphV2::validateKeepSet(const GrantV2* keep, size_t count) const {
  if (lifecycleBusy() || count_ > kMaxModules || count > kMaxGrants ||
      (count && !keep)) return false;
  bool allowed[kMaxGrants]{};
  bool retained[kMaxModules]{};
  uint32_t consumers[kMaxModules]{};
  uint8_t pending[kMaxModules]{};
  size_t pendingCount = 0;
  for (size_t i = 0; i < count; ++i) {
    const GrantV2 grant = keep[i];
    if (!grant.slot || grant.slot > kMaxGrants || !grant.generation)
      return false;
    const size_t slotIndex = grant.slot - 1;
    const GrantSlot& slot = grants_[slotIndex];
    if (allowed[slotIndex] || !slot.occupied || slot.pendingRelease ||
        slot.generation != grant.generation || slot.node >= count_)
      return false;
    allowed[slotIndex] = true;
    ++consumers[slot.node];
    if (!retained[slot.node]) {
      retained[slot.node] = true;
      pending[pendingCount++] = slot.node;
    }
  }
  for (size_t i = 0; i < kMaxGrants; ++i)
    if (grants_[i].occupied != allowed[i] || grants_[i].pendingRelease)
      return false;
  for (size_t i = 0; i < count_; ++i) {
    const Node& node = nodes_[i];
    if (node.visit == Visit::Visiting || node.visit == Visit::Releasing ||
        node.module.state() == ModuleV2::State::Failed ||
        node.dependencyReleasePending || node.acquired > kMaxRequirements + 1 ||
        !node.module.leaseSafe() || !node.module.streamSafe()) return false;
  }
  // Count actual pins, including an image-source edge and repeated edges to
  // the same dependency. A shared provider is expanded once, regardless of
  // how many retained roots or diamond paths reach it.
  for (size_t cursor = 0; cursor < pendingCount; ++cursor) {
    const Node& node = nodes_[pending[cursor]];
    if (node.visit != Visit::Active ||
        node.module.state() != ModuleV2::State::Active) return false;
    for (size_t edge = 0; edge < node.acquired; ++edge) {
      const size_t dependency = node.dependencies[edge];
      if (dependency >= count_) return false;
      ++consumers[dependency];
      if (!retained[dependency]) {
        retained[dependency] = true;
        pending[pendingCount++] = static_cast<uint8_t>(dependency);
      }
    }
  }
  for (size_t i = 0; i < count_; ++i) {
    const Node& node = nodes_[i];
    if (node.module.consumers() != consumers[i]) return false;
    if (!retained[i] && (node.visit != Visit::Idle ||
        node.module.state() != ModuleV2::State::Absent || node.acquired))
      return false;
  }
  return true;
}

bool GraphV2::shutdown() {
  if (lifecycleBusy()) return false;
  LifecycleScope scope(lifecycle_);
  if (liveGrants()) return false;
  for (size_t pass = 0; pass <= count_; ++pass) {
    bool progress = false;
    for (size_t i = 0; i < count_; ++i) {
      Node& node = nodes_[i];
      if (node.module.consumers()) continue;
      if (node.visit == Visit::Active || node.visit == Visit::Releasing ||
          (node.visit == Visit::Idle &&
           node.module.state() == ModuleV2::State::Failed)) {
        if (node.visit == Visit::Idle) {
          if (!node.module.unload()) return false;
          node.visit = Visit::Releasing;
        }
        if (!deactivateIfUnused(i)) return false;
        progress = true;
      }
    }
    if (!progress) break;
  }
  for (size_t i = 0; i < count_; ++i)
    if (nodes_[i].visit != Visit::Idle || nodes_[i].acquired ||
        nodes_[i].module.state() != ModuleV2::State::Absent ||
        nodes_[i].module.consumers()) return false;
  return true;
}
}  // namespace RuntimeProviders

bool RuntimeProviders::GraphV2::activationSafe() const {
  return !lifecycleBusy() && dependencyReadSafe();
}
bool RuntimeProviders::GraphV2::dependencyReadSafe() const {
  for(size_t i=0;i<count_;++i)
    if(nodes_[i].visit==Visit::Visiting || nodes_[i].visit==Visit::Releasing ||
       (nodes_[i].module.state()==ModuleV2::State::Failed || !nodes_[i].module.leaseSafe() || !nodes_[i].module.streamSafe()))return false;
  for(const auto& grant:grants_)if(grant.occupied && grant.pendingRelease)return false;
  return true;
}

namespace RuntimeProviders {
bool GraphV2::reservePackageMutation(const char*id){
 if(!id||!id[0]||std::strlen(id)>=sizeof(packageMutationId_)||packageMutationId_[0]||lifecycleBusy()||!activationSafe())return false;
 for(size_t i=0;i<count_;++i)if(!std::strcmp(id,nodes_[i].spec.id)&&!metadataMutable(i))return false;
 std::strcpy(packageMutationId_,id);return true;
}
}

namespace RuntimeProviders {
bool GraphV2::retirePackageMutation(){
 if(!packageMutationId_[0]||lifecycleBusy()||!activationSafe())return false;
 for(size_t i=0;i<count_;++i)if(!std::strcmp(packageMutationId_,nodes_[i].spec.id)&&!metadataMutable(i))return false;
 for(size_t i=0;i<count_;++i)if(!std::strcmp(packageMutationId_,nodes_[i].spec.id))nodes_[i].retired=true;
 return true;
}
}
