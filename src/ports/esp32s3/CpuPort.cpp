#include "CpuPort.h"
#include "NativeInfrastructureRecovery.h"
#if RISC_NATIVE_STILL_CAMERA
#include <RiscStillCameraV1.h>
extern "C" const risc_still_camera_v1* risc_product_still_camera();
#endif
#include "NativeSerialFiles.h"
#include "HciBounds.h"
#if RISC_NATIVE_SETTINGS_LIFECYCLE
#include "NativeSettingsLifecycle.h"
#endif
#if RISC_NATIVE_STORAGE_CUSTODY
#include <RiscStorageSessionAdmissionV1.h>
#endif
#include <cstring>
namespace RiscCpu {
namespace {
// A readiness snapshot cannot exclude the native worker. Hold its existing
// owner-reentrant lease across the complete HCI SDK lifecycle and rollback.
struct HciRadioLease {
  const risc_native_radio_async_v1* api;
  bool held;
  explicit HciRadioLease(const risc_native_radio_async_v1* value):api(value),
    held(!api || (api->tryShared && api->endShared && api->tryShared())){}
  ~HciRadioLease(){if(api && held)api->endShared();}
  HciRadioLease(const HciRadioLease&)=delete;
  HciRadioLease& operator=(const HciRadioLease&)=delete;
};
uint64_t pinBit(int pin){return pin>=0 && pin<=48?uint64_t(1)<<pin:0;}
void pinsFor(const RiscBoot::Board::Device& d,uint64_t& input,uint64_t& output,uint64_t& pullup){
  if(!strcmp(d.type,"display.spi")){
    const auto& c=d.display();input|=pinBit(c.busy);output|=pinBit(c.dc)|pinBit(c.reset)|pinBit(c.backlight);
    for(unsigned i=0;i<c.power_count;++i)output|=pinBit(c.power_pins[i]);
  } else if(!strcmp(d.type,"touch.i2c")){
    const auto& c=d.touch();input|=pinBit(c.irq);output|=pinBit(c.reset);if(c.irq_pull_up)pullup|=pinBit(c.irq);
    if(d.hardware.config_version==2){const auto& v=d.config.touchPowered;output|=pinBit(v.power);if(v.irq_output)output|=pinBit(c.irq);}
  } else if(!strcmp(d.type,"radio.lora")){
    const auto& c=d.lora();input|=pinBit(c.busy)|pinBit(c.irq);output|=pinBit(c.reset);
  } else if(!strcmp(d.type,"peripheral.i2c") || !strcmp(d.type,"power.axp2101")){
    const auto& c=!strcmp(d.type,"peripheral.i2c")?d.config.peripheral:d.config.power.device;
    input|=pinBit(c.irq);if(c.irq_pull_up)pullup|=pinBit(c.irq);
  } else if(!strcmp(d.type,"audio.i2s-standard")){
    output|=pinBit(d.config.standardAudio.enable);
  } else if(!strcmp(d.type,"gpio.bank")){
    const auto& c=d.config.gpio;
    for(unsigned i=0;i<c.count;++i){input|=pinBit(c.pins[i]);output|=pinBit(c.pins[i]);if(c.pull_up)pullup|=pinBit(c.pins[i]);}
  }
}
}
bool Port::reserve(int16_t pin,const void* owner){
  if(pin==-1)return true;
  if(pin<0 || pin>48 || pins_[pin].owner)return false;
  pins_[pin].owner=owner;return true;
}
void Port::unreserve(int16_t pin,const void* owner){if(pin>=0 && pin<=48 && pins_[pin].owner==owner)pins_[pin]={};}
#include "CpuDisplayBackend.inc"
#include "CpuSdmmc.inc"
#include "CpuStorageWork.inc"
#include "CpuTcpListener.inc"
#include "CpuEntropy.inc"
bool Port::radioSharedReady() const {
  for(const auto& c:radios_)if(c.closing)return false;
  if(hw_.radioAsync)return hw_.radioAsync->sharedReady && hw_.radioAsync->sharedReady();
  return !hw_.radioIdle || hw_.radioIdle();
}
bool Port::providerStorageSafe() const {
  if(!residentWorkerIdle()||!dmaIdle())return false;
  if(display_.closing)return false;
  if(nativeStoragePinned())return false;
  if((storageWork_.gpio && !storageWorkBusy() && storageWork_.fault) || sdmmc_.closing || !tcpSafe() || !entropySafe())return false;
  if(hw_.radioAsync && hw_.radioAsync->custodySafe && !hw_.radioAsync->custodySafe())return false;
  if(!available() || sleepRetained_ || transferring_ || iq_.closing || (iq_.token&&!iq_.worker))return false;
  for(size_t i=0;i<syncCount_;++i)for(const auto& lock:syncs_[i].locks)if(lock.held)return false;
  if(hw_.httpSafe && !hw_.httpSafe())return false;
  if(hw_.timeSampleSafe && !hw_.timeSampleSafe())return false;
  for(const auto& pin:pins_)if(pin.held && !pin.retiredHeld)return false;
  for(const auto& c:i2ss_)if(c.closing)return false;
  for(const auto& c:radios_)if(c.closing)return false;
  if(hci_.closing || (hw_.hciSafe && !hw_.hciSafe()))return false;
  return true;
}
bool Port::appExitSafe() const {
  if(storageWorkBusy())return false;
  // Healthy HCI is entirely firmware/provider-owned, with no app callbacks or
  // borrowed app storage; it survives navigation. Restart/sleep still drain it.
  if(!providerStorageSafe() || iq_.token || usb_.token || usb_.closing || (hw_.usbPhyIdle && !hw_.usbPhyIdle()))return false;
  for(const auto& pin:pins_)if(pin.wakeModes)return false;
  if(!tcpIdle() || !entropyIdle())return false;
  if(hw_.httpIdle && !hw_.httpIdle())return false;
  if(hw_.timeSampleIdle && !hw_.timeSampleIdle())return false;
  for(const auto& c:i2ss_)if(c.token)return false;
  for(const auto& c:radios_)if(c.active || c.serviceLease)return false;
  if(hw_.maintenanceIdle && !hw_.maintenanceIdle())return false;
  return true;
}
#if RISC_NATIVE_SETTINGS_LIFECYCLE
bool Port::nativeDiscoveryBusy() const {
  return NativeSettingsLifecycle::continuing()&&nativeStorageAttached()&&nativeDiscoveryProviderSafe();
}
#endif
#if RISC_NATIVE_STORAGE_CUSTODY
bool Port::nativeDiscoveryProviderSafe() const {
  if(!residentWorkerIdle()||!dmaIdle())return false;
  if(!nativeStoragePinned())return providerStorageSafe();
  if(!nativeStorageHeld(nativeStorageLease_))return false;
  if((storageWork_.gpio && !storageWorkBusy() && storageWork_.fault) || sdmmc_.closing || !tcpSafe() || !entropySafe())return false;
  if(hw_.radioAsync && hw_.radioAsync->custodySafe && !hw_.radioAsync->custodySafe())return false;
  if(!available() || sleepRetained_ || transferring_ || iq_.closing || (iq_.token&&!iq_.worker))return false;
  for(size_t i=0;i<syncCount_;++i)for(const auto& lock:syncs_[i].locks)if(lock.held)return false;
  if(hw_.httpSafe && !hw_.httpSafe())return false;
  if(hw_.timeSampleSafe && !hw_.timeSampleSafe())return false;
  for(const auto& pin:pins_)if(pin.held && !pin.retiredHeld)return false;
  for(const auto& c:i2ss_)if(c.closing)return false;
  for(const auto& c:radios_)if(c.closing)return false;
  if(hci_.closing || (hw_.hciSafe && !hw_.hciSafe()))return false;
  return true;
}
bool Port::nativeDiscoveryAppExitSafe() const {
  if(!nativeStoragePinned())return appExitSafe();
  if(!nativeStorageHeld(nativeStorageLease_))return false;
  // Healthy HCI is entirely firmware/provider-owned, with no app callbacks or
  // borrowed app storage; it survives navigation. Restart/sleep still drain it.
  if(!nativeDiscoveryProviderSafe() || iq_.token || usb_.token || usb_.closing || (hw_.usbPhyIdle && !hw_.usbPhyIdle()))return false;
  for(const auto& pin:pins_)if(pin.wakeModes)return false;
  if(!tcpIdle() || !entropyIdle())return false;
  if(hw_.httpIdle && !hw_.httpIdle())return false;
  if(hw_.timeSampleIdle && !hw_.timeSampleIdle())return false;
  for(const auto& c:i2ss_)if(c.token)return false;
  for(const auto& c:radios_)if(c.active || c.serviceLease)return false;
  if(hw_.maintenanceIdle && !hw_.maintenanceIdle())return false;
  return true;
}
#endif
bool Port::restartResourcesSafe() const {
#if RISC_NATIVE_SERIAL_FILES
  if(!NativeSerialFiles::exitSafe())return false;
#endif
  if(display_.token)return false;
  if(runtime_ && !runtime_->residentResetSafe())return false;
  if(storageWork_.gpio || storageWorkBusy() || sdmmc_.token || sdmmc_.closing)return false;
  if(!providerStorageSafe() || iq_.token || usb_.token || usb_.closing || (hw_.usbPhyIdle && !hw_.usbPhyIdle()))return false;
  for(const auto& pin:pins_)if(pin.wakeModes)return false;
  if(!tcpIdle() || !entropyIdle())return false;
  if(hw_.httpIdle && !hw_.httpIdle())return false;
  if(hw_.timeSampleIdle && !hw_.timeSampleIdle())return false;
  for(const auto& c:i2ss_)if(c.token)return false;
  for(const auto& c:radios_)if(c.active || c.serviceLease)return false;
  if(hci_.token || (hw_.hciIdle && !hw_.hciIdle()))return false;
  return true;
}
bool Port::quiescent() const {
  if(!residentWorkerIdle()||!dmaIdle())return false;
  if(storageWork_.gpio || storageWorkBusy() || sdmmc_.token || sdmmc_.closing)return false;
  if(usb_.token || usb_.closing || (hw_.usbPhyIdle && !hw_.usbPhyIdle()))return false;
  if(iq_.token || iq_.closing)return false;
  for(size_t i=0;i<syncCount_;++i)for(const auto& lock:syncs_[i].locks)if(lock.token)return false;
  if(!tcpIdle() || !entropyIdle())return false;
  if(hw_.httpIdle && !hw_.httpIdle())return false;
  if(hw_.timeSampleIdle && !hw_.timeSampleIdle())return false;
  if(hw_.maintenanceIdle && !hw_.maintenanceIdle())return false;
  for(const auto& c:radios_)if(c.token || c.active || c.closing || c.serviceLease)return false;
  if(hci_.token || hci_.closing || (hw_.hciIdle && !hw_.hciIdle()))return false;
  for(const auto& p:pins_)if(p.owner && !p.retiredHeld)return false;
  return !poisoned_;
}
int32_t Port::timeSampleOpen(void* context,const risc_time_sample_request_v1* request,uint64_t* out){
  if(out)*out=0;
  auto& p=*static_cast<Port*>(context);
  if(!p.available() || p.sleepRetained_ || p.transferring_ || !p.hw_.timeSample)return RISC_TIME_SAMPLE_CONTEXT;
#if RISC_NATIVE_SETTINGS_LIFECYCLE
  if(p.nativeDiscoveryBusy())return RISC_TIME_SAMPLE_BUSY;
#endif
  if(!p.providerStorageSafe())return RISC_TIME_SAMPLE_RETAINED;
  p.transferring_=true;const auto result=p.hw_.timeSample->open(p.hw_.timeSample->context,request,out);p.transferring_=false;return result;
}
int32_t Port::timeSampleStep(void* context,uint64_t token,risc_time_sample_v1* out){
  auto& p=*static_cast<Port*>(context);
  if(!p.available() || p.sleepRetained_ || p.transferring_ || !p.hw_.timeSample)return RISC_TIME_SAMPLE_CONTEXT;
#if RISC_NATIVE_SETTINGS_LIFECYCLE
  if(p.nativeDiscoveryBusy())return RISC_TIME_SAMPLE_BUSY;
#endif
  if(!p.providerStorageSafe())return RISC_TIME_SAMPLE_RETAINED;
  p.transferring_=true;const auto result=p.hw_.timeSample->step(p.hw_.timeSample->context,token,out);p.transferring_=false;return result;
}
int32_t Port::timeSampleClose(void* context,uint64_t token){
  auto& p=*static_cast<Port*>(context);
  if(!p.hw_.owner || !p.hw_.owner() || p.sleeping_ || p.sleepRetained_ || p.transferring_ || !p.hw_.timeSample)return RISC_TIME_SAMPLE_CONTEXT;
  p.transferring_=true;const auto result=p.hw_.timeSample->close(p.hw_.timeSample->context,token);p.transferring_=false;return result;
}
int32_t Port::httpOpen(void* context,const risc_http_request_v1* request,uint64_t* out){
  if(out)*out=0;
  auto& p=*static_cast<Port*>(context);
  if(!p.available() || p.sleepRetained_ || p.transferring_ || !p.hw_.httpClient)return RISC_HTTP_CLOSED;
  #if RISC_NATIVE_SETTINGS_LIFECYCLE
  if(p.nativeDiscoveryBusy())return RISC_HTTP_BUSY;
#endif
  if(!p.providerStorageSafe())return RISC_HTTP_RETAINED;
  p.transferring_=true;const auto result=p.hw_.httpClient->open(p.hw_.httpClient->context,request,out);p.transferring_=false;return result;
}
int32_t Port::httpOpenWithTime(void* context,const risc_http_request_v1* request,const char* server,uint64_t* out){
  if(out)*out=0;
  auto& p=*static_cast<Port*>(context);
  if(!p.available() || p.sleepRetained_ || p.transferring_)return RISC_HTTP_CLOSED;
  const auto* api=risc_http_client_time_from_v1(p.hw_.httpClient);
  if(!api)return RISC_HTTP_CLOSED;
  if(!p.providerStorageSafe())return RISC_HTTP_RETAINED;
  p.transferring_=true;const auto result=api->open_with_time(api->base.context,request,server,out);p.transferring_=false;return result;
}
int32_t Port::httpRead(void* context,uint64_t token,void* out,uint32_t size,uint32_t* count){
  if(count)*count=0;
  auto& p=*static_cast<Port*>(context);
  if(!p.available() || p.sleepRetained_ || p.transferring_ || !p.hw_.httpClient)return RISC_HTTP_CLOSED;
  #if RISC_NATIVE_SETTINGS_LIFECYCLE
  if(p.nativeDiscoveryBusy())return RISC_HTTP_BUSY;
#endif
  if(!p.providerStorageSafe())return RISC_HTTP_RETAINED;
  p.transferring_=true;const auto result=p.hw_.httpClient->read(p.hw_.httpClient->context,token,out,size,count);p.transferring_=false;return result;
}
int32_t Port::httpInfo(void* context,uint64_t token,risc_http_response_v1* out){
  auto& p=*static_cast<Port*>(context);
  if(!p.available() || p.sleepRetained_ || p.transferring_ || !p.hw_.httpClient)return RISC_HTTP_CLOSED;
  return p.hw_.httpClient->info(p.hw_.httpClient->context,token,out);
}
int32_t Port::httpClose(void* context,uint64_t token){
  auto& p=*static_cast<Port*>(context);
  if(!p.hw_.owner || !p.hw_.owner() || p.sleeping_ || p.sleepRetained_ || p.transferring_ || !p.hw_.httpClient)return RISC_HTTP_CLOSED;
  p.transferring_=true;const auto result=p.hw_.httpClient->close(p.hw_.httpClient->context,token);p.transferring_=false;return result;
}
int32_t Port::httpOpenV2(void* context,const risc_http_request_v2* request,uint64_t* out){
  if(out)*out=0;
  auto& p=*static_cast<Port*>(context);
  if(!p.available() || p.sleepRetained_ || p.transferring_ || !p.hw_.httpClientV2)return RISC_HTTP_CLOSED;
  #if RISC_NATIVE_SETTINGS_LIFECYCLE
  if(p.nativeDiscoveryBusy())return RISC_HTTP_BUSY;
#endif
  if(!p.providerStorageSafe())return RISC_HTTP_RETAINED;
  p.transferring_=true;const auto result=p.hw_.httpClientV2->open(p.hw_.httpClientV2->context,request,out);p.transferring_=false;return result;
}
int32_t Port::httpReadV2(void* context,uint64_t token,void* out,uint32_t size,uint32_t* count){
  if(count)*count=0;
  auto& p=*static_cast<Port*>(context);
  if(!p.available() || p.sleepRetained_ || p.transferring_ || !p.hw_.httpClientV2)return RISC_HTTP_CLOSED;
  #if RISC_NATIVE_SETTINGS_LIFECYCLE
  if(p.nativeDiscoveryBusy())return RISC_HTTP_BUSY;
#endif
  if(!p.providerStorageSafe())return RISC_HTTP_RETAINED;
  p.transferring_=true;const auto result=p.hw_.httpClientV2->read(p.hw_.httpClientV2->context,token,out,size,count);p.transferring_=false;return result;
}
int32_t Port::httpInfoV2(void* context,uint64_t token,risc_http_response_v2* out){
  auto& p=*static_cast<Port*>(context);
  if(!p.available() || p.sleepRetained_ || p.transferring_ || !p.hw_.httpClientV2)return RISC_HTTP_CLOSED;
  return p.hw_.httpClientV2->info(p.hw_.httpClientV2->context,token,out);
}
int32_t Port::httpCloseV2(void* context,uint64_t token){
  auto& p=*static_cast<Port*>(context);
  if(!p.hw_.owner || !p.hw_.owner() || p.sleeping_ || p.sleepRetained_ || p.transferring_ || !p.hw_.httpClientV2)return RISC_HTTP_CLOSED;
  p.transferring_=true;const auto result=p.hw_.httpClientV2->close(p.hw_.httpClientV2->context,token);p.transferring_=false;return result;
}
int32_t Port::httpAdvanceV2(void* context,uint64_t token){
  auto& p=*static_cast<Port*>(context);
  if(!p.available()||p.sleepRetained_||p.transferring_||!p.hw_.httpClientV2)return RISC_HTTP_CLOSED;
  if(!p.providerStorageSafe())return RISC_HTTP_RETAINED;
  p.transferring_=true;const auto result=p.hw_.httpClientV2->advance(p.hw_.httpClientV2->context,token);p.transferring_=false;return result;
}
bool Port::gpioScope(const RiscBoot::Runtime& runtime,const RiscBoot::Board::Device& selected,Gpio& gpio){
  gpio.port=this;gpio.instance=selected.hardware.instance_id;
  if(!strcmp(selected.type,"controller.gpio")){
    // A GPIO facade is scoped to the selected consumers that explicitly bind it.
    // It cannot claim every CPU pad merely by naming controller0.
    const auto& board=runtime.board();
    for(size_t i=0;i<board.deviceCount();++i){
      const auto& d=*board.deviceAt(i);
      if(!runtime.selected(d.hardware.instance_id))continue;
      for(size_t j=0;j<d.bindingCount;++j)
        if(!strcmp(d.bindings[j].capability,"gpio.bank") && d.bindings[j].instance==gpio.instance)
          pinsFor(d,gpio.input,gpio.output,gpio.pullup);
    }
  } else {
    pinsFor(selected,gpio.input,gpio.output,gpio.pullup);
    if(!strcmp(selected.type,"display.spi") && !runtime.uses(gpio.instance,"spi.bus",1)){
      // Explicit platform.gpio without spi.bus selects one bit-banged owner.
      // Preserve normal SPI scopes; reject selected peers before any I/O.
      const auto& config=selected.display();
      const auto& board=runtime.board();
      for(size_t i=0;i<board.deviceCount();++i){
        const auto& other=*board.deviceAt(i);
        if(other.hardware.instance_id==gpio.instance || !runtime.selected(other.hardware.instance_id))continue;
        const auto* bus=board.bus(board.deviceBus(other.hardware.instance_id));
        if(bus && bus->kind==RISC_HW_BUS_SPI &&
           (bus->instance_id==config.bus.instance_id || board.physicalController(bus->instance_id)==board.physicalController(config.bus.instance_id)))return false;
      }
      gpio.output|=pinBit(config.bus.sclk)|pinBit(config.bus.mosi)|pinBit(config.cs);
      gpio.input|=pinBit(config.bus.mosi)|pinBit(config.bus.miso);
      gpio.pullup|=pinBit(config.bus.mosi); // Owned bidirectional probe input.
    }
  }
  gpio.api.base={1,sizeof(garden_gpio_v1),&gpio,gpioClaim,gpioWrite,gpioRead,gpioPwm,gpioRelease,waveform,gpioLightSleep,gpioDeepSleep,gpioDeepSleepHold,gpioLightSleepFor,gpioDeepSleepFor,gpioWakeSource,gpioLightSleepSet,gpioDeepSleepSet,gpioRetireHeldOutput,gpioReadRetiredOutput};
  if(!strcmp(selected.type,"gpio.bank") && hw_.sdmmcOpen){
    if(!hw_.sdmmcRead || !hw_.sdmmcWrite || !hw_.sdmmcSync || !hw_.sdmmcClose)return false;
    gpio.api.base.struct_size=sizeof(gpio.api);gpio.api.sdmmc_tag=RISC_GPIO_SDMMC_TAG_V1;gpio.api.sdmmc_version=1;
    gpio.api.sdmmc={1,sizeof(gpio.api.sdmmc),&gpio,sdmmcOpen,sdmmcRead,sdmmcWrite,sdmmcSync,sdmmcRelease};
  }
  return true;
}
bool Port::bind(RiscBoot::Runtime& runtime){
  if(bound_ || !available() || !hw_.now || !hw_.sleep || !hw_.gpioOpen || !hw_.gpioWrite || !hw_.gpioRead || !hw_.gpioPwm || !hw_.gpioClose ||
     !hw_.i2cOpen || !hw_.i2cTransfer || !hw_.i2cClose || !hw_.spiOpen || !hw_.spiBegin || !hw_.spiTransfer || !hw_.spiEnd || !hw_.spiClose)return false;
  bound_=true;runtime_=&runtime;
  const auto& board=runtime.board();
#if RISC_NATIVE_ESP_IDF && defined(RISC_ENABLE_RADIO_IQ)
  // Preflight every row before registering any callback. Each selected row
  // also consumes a distinct platform slot, including on multi-role devices.
  size_t workers=0,dmas=0,syncs=0;
  for(size_t n=0;n<board.deviceCount();++n){
    const uint64_t id=board.deviceAt(n)->hardware.instance_id;
    workers+=runtime.uses(id,RISC_RESIDENT_WORKER_CAPABILITY,1);
    dmas+=runtime.uses(id,RISC_DMA_RESERVATION_CAPABILITY,1);
    syncs+=runtime.uses(id,RISC_PROVIDER_SYNC_CAPABILITY,RISC_PROVIDER_SYNC_API_V1);
  }
  if(workers+dmas+syncs>RISC_PLATFORM_CAPACITY || !workers_.prepare(workers) ||
     !dmas_.prepare(dmas) || !syncs_.prepare(syncs))return false;
#endif
  clock_.base={1,sizeof(clock_.base),this,[](void* c)->uint64_t{auto& p=*static_cast<Port*>(c);return p.hw_.owner()?p.hw_.now():0;},
    [](void* c,uint32_t ms){auto& p=*static_cast<Port*>(c);if(p.hw_.owner())p.hw_.sleep(ms>5000?5000:ms);}};
  if(hw_.schedulerWait){
    clock_.base.struct_size=sizeof(clock_);clock_.wait_tag=RISC_PLATFORM_CLOCK_WAIT_TAG_V1;clock_.wait_version=RISC_PLATFORM_CLOCK_WAIT_VERSION_V1;
    clock_.scheduler_wait_ms=[](void* c,uint32_t ms){
      auto& p=*static_cast<Port*>(c);
      return p.hw_.owner && p.hw_.owner() && ms && ms<=RISC_PLATFORM_CLOCK_WAIT_MAX_MS && p.hw_.schedulerWait && p.hw_.schedulerWait(ms);
    };
  }
#if RISC_NATIVE_INFRA_RECOVERY
  if(!runtime.registerPlatform("platform.recovery",1,RiscBoot::Runtime::Scope::Global,0,infrastructureRecovery()))return false;
#endif
#if RISC_NATIVE_STILL_CAMERA
  if(!runtime.registerPlatform(RISC_STILL_CAMERA_CAPABILITY,1,RiscBoot::Runtime::Scope::Global,0,risc_product_still_camera()))return false;
#endif
  if(!runtime.registerPlatform("platform.clock",1,RiscBoot::Runtime::Scope::Global,0,&clock_.base))return false;
  if(hw_.usbPhyIdle || hw_.usbPhySuspend || hw_.usbPhyResume){
    if(!hw_.usbPhyIdle || !hw_.usbPhySuspend || !hw_.usbPhyResume)return false;
    usb_.port=this;
    usb_.api={1,sizeof(usb_.api),&usb_,RISC_USB_PHY_ESP32S3_OTG,0,usbPhyOwner,usbPhyClaim,usbPhyRelease};
    if(!runtime.registerPlatform(RISC_USB_PHY_RESOURCE_CAPABILITY,1,RiscBoot::Runtime::Scope::Global,0,&usb_.api))return false;
  }
  if(hw_.realtimeRead || hw_.realtimeSeed){
    if(!hw_.realtimeRead || !hw_.realtimeSeed)return false;
    realtime_={1,sizeof(realtime_),this,[](void* c,risc_realtime_snapshot_v1* out)->int32_t{
      auto& p=*static_cast<Port*>(c);
      if(!p.available() || p.sleepRetained_ || p.transferring_)return RISC_REALTIME_CONTEXT;
      return p.hw_.realtimeRead(out);
    },[](void* c,int64_t seconds,uint32_t nanos)->int32_t{
      auto& p=*static_cast<Port*>(c);
      if(!p.available() || p.sleepRetained_ || p.transferring_)return RISC_REALTIME_CONTEXT;
      return p.hw_.realtimeSeed(seconds,nanos);
    }};
    if(!runtime.registerRealtime(&realtime_))return false;
  }
  // CPU-owned opt-in resource, registered even before an IQ ELF is selected.
  // This lets a native-first update retain an identical validated board graph.
  // It remains provider-only; appPolicies rejects direct raw platform grants.
  if(hw_.radioIqReady){
    if(!hw_.radioIqPrepare || !hw_.radioIqCleanup || !hw_.radioIdle || !hw_.hciIdle || !hw_.hciSafe)return false;
    ++iqCount_;iq_.port=this;
    iq_.api={{1,sizeof(iq_.api),&iq_,radioIqClaim,radioIqRelease,0x3FCB0000u,65536u},RISC_RADIO_IQ_WORKER_ABI,radioIqWorkerStart,radioIqWorkerStop,radioIqNowUs};
    if(!runtime.registerPlatform(RISC_RADIO_IQ_RESOURCE_CAPABILITY,1,RiscBoot::Runtime::Scope::Global,0,&iq_.api))return false;
  }
  if(hw_.entropy){
    const auto* b=hw_.entropy;
    if(!b->fill || !b->idle || !b->safe)return false;
    entropy_={this,entropyFill,
      [](void* c,uint64_t owner){return static_cast<Port*>(c)->entropyIdle(owner);},
      [](void* c){return static_cast<Port*>(c)->entropySafe();}};
    if(!runtime.registerEntropy(&entropy_))return false;
  }
  if(hw_.tcpListener){
    const auto* b=hw_.tcpListener;
    if(!b->listen || !b->accept || !b->read || !b->write || !b->close || !b->idle || !b->safe)return false;
    tcp_={this,tcpListen,tcpAccept,tcpRead,tcpWrite,tcpClose,
      [](void* c,uint64_t owner){return static_cast<Port*>(c)->tcpIdle(owner);},
      [](void* c){return static_cast<Port*>(c)->tcpSafe();}};
    if(b->connect && b->connected){tcp_.connect=tcpConnect;tcp_.connected=tcpConnected;}
    if(b->datagram_bind && b->datagram_receive && b->datagram_send){tcp_.datagram_bind=udpBind;tcp_.datagram_receive=udpReceive;tcp_.datagram_send=udpSend;}
    if(!runtime.registerTcpListener(&tcp_))return false;
  }
  if(hw_.timeSample){
    const auto* t=hw_.timeSample;
    if(!hw_.timeSampleIdle || !hw_.timeSampleSafe || t->api_version!=1 || t->struct_size<sizeof(*t) || !t->open || !t->step || !t->close)return false;
    timeSample_={1,sizeof(timeSample_),this,timeSampleOpen,timeSampleStep,timeSampleClose};
    if(!runtime.registerPlatform(RISC_TIME_SAMPLE_CAPABILITY,1,RiscBoot::Runtime::Scope::Global,0,&timeSample_))return false;
  }
  if(hw_.httpClient){
    const auto* h=hw_.httpClient;
    if(!hw_.httpIdle || !hw_.httpSafe || h->api_version!=1 || h->struct_size<sizeof(*h) || !h->open || !h->read || !h->info || !h->close)return false;
    http_={};http_.base={1,sizeof(http_.base),this,httpOpen,httpRead,httpInfo,httpClose};
    if(risc_http_client_time_from_v1(h)){
      http_.base.struct_size=sizeof(http_);http_.time_tag=RISC_HTTP_TIME_TAG_V1;
      http_.time_version=RISC_HTTP_TIME_VERSION_V1;http_.open_with_time=httpOpenWithTime;
    }
    if(!runtime.registerPlatform(RISC_HTTP_CLIENT_CAPABILITY,1,RiscBoot::Runtime::Scope::Global,0,&http_.base))return false;
  }
  if(hw_.httpClientV2){
    const auto* h=hw_.httpClientV2;
    if(!hw_.httpIdle||!hw_.httpSafe||h->api_version!=2||h->struct_size<sizeof(*h)||!h->open||!h->advance||!h->read||!h->info||!h->close)return false;
    httpV2_={2,sizeof(httpV2_),this,httpOpenV2,httpAdvanceV2,httpReadV2,httpInfoV2,httpCloseV2};
    if(!runtime.registerPlatform(RISC_HTTP_CLIENT_CAPABILITY,2,RiscBoot::Runtime::Scope::Global,0,&httpV2_))return false;
  }
  for(size_t n=0;n<board.deviceCount();++n){
    const auto& d=*board.deviceAt(n);const uint64_t id=d.hardware.instance_id;
    if(runtime.uses(id,RISC_DMA_RESERVATION_CAPABILITY,1)){
      if(!hw_.dmaReservation||!hw_.dmaRoutes||dmaCount_>=dmas_.capacity())return false;
      const uint32_t routes=hw_.dmaRoutes(d.hardware);
      if(!routes||(routes&~RISC_DMA_ROUTES_ALL))return false;
      auto& c=dmas_[dmaCount_++];c.port=this;c.instance=id;c.routes=routes;
      c.api={1,sizeof(c.api),&c,
        [](void*x){auto&c=*static_cast<DmaScope*>(x);return c.port->available()&&!c.port->sleepRetained_&&!c.port->transferring_&&c.port->hw_.dmaReservation->owner();},
        [](void*x,uint32_t route,uint64_t*out,risc_dma_channel_v1*channel)->int32_t{
          auto&c=*static_cast<DmaScope*>(x);if(out)*out=0;
          if(!c.port->available()||c.port->sleepRetained_||c.port->transferring_)return RISC_DMA_CONTEXT;
          if(route<RISC_DMA_SPI2||route>RISC_DMA_RMT0||!(c.routes&RISC_DMA_ROUTE_BIT(route)))return RISC_DMA_INVALID;
          return c.port->hw_.dmaReservation->reserve(c.instance,route,out,channel);},
        [](void*x,uint64_t t)->int32_t{auto&c=*static_cast<DmaScope*>(x);return c.port->hw_.dmaReservation->release(c.instance,t);},
        [](void*x,uint64_t t,risc_dma_irq_handler_v1 fn,void*arg)->int32_t{
          auto&c=*static_cast<DmaScope*>(x);
          if(!c.port->available()||c.port->sleepRetained_||c.port->transferring_)return RISC_DMA_CONTEXT;
          return c.port->hw_.dmaReservation->irqClaim(c.instance,t,fn,arg);},
        [](void*x,uint64_t t,bool enable)->int32_t{auto&c=*static_cast<DmaScope*>(x);
          if(enable&&(!c.port->available()||c.port->sleepRetained_||c.port->transferring_))return RISC_DMA_CONTEXT;
          return c.port->hw_.dmaReservation->irqEnable(c.instance,t,enable);},
        [](void*x,uint64_t t)->int32_t{auto&c=*static_cast<DmaScope*>(x);return c.port->hw_.dmaReservation->irqRetire(c.instance,t);}};
      if(!runtime.registerPlatform(RISC_DMA_RESERVATION_CAPABILITY,1,RiscBoot::Runtime::Scope::Device,id,&c.api))return false;
    }
    if(runtime.uses(id,RISC_RESIDENT_WORKER_CAPABILITY,1)){
      if(!hw_.residentWorker||workerCount_>=workers_.capacity())return false;
      auto& c=workers_[workerCount_++];c.port=this;c.instance=id;
      c.api={1,sizeof(c.api),&c,
        [](void*x){auto&c=*static_cast<WorkerScope*>(x);return c.port->available()&&!c.port->sleepRetained_&&!c.port->transferring_&&c.port->hw_.residentWorker->owner();},
        [](void*x,risc_worker_entry_v1 fn,void*arg,uint32_t stack,uint32_t priority,int32_t core,uint64_t*out)->int32_t{
          auto&c=*static_cast<WorkerScope*>(x);if(out)*out=0;
          if(!c.port->available()||c.port->sleepRetained_||c.port->transferring_)return RISC_WORKER_CONTEXT;
          return c.port->hw_.residentWorker->start(c.instance,fn,arg,stack,priority,core,out);},
        [](void*x,uint64_t t)->int32_t{auto&c=*static_cast<WorkerScope*>(x);return c.port->hw_.residentWorker->cancel(c.instance,t);},
        [](void*x,uint64_t t,uint32_t ms)->int32_t{auto&c=*static_cast<WorkerScope*>(x);return c.port->hw_.residentWorker->join(c.instance,t,ms);},
        [](void*x,uint64_t t)->int32_t{auto&c=*static_cast<WorkerScope*>(x);return c.port->hw_.residentWorker->release(c.instance,t);}};
      if(!runtime.registerPlatform(RISC_RESIDENT_WORKER_CAPABILITY,1,RiscBoot::Runtime::Scope::Device,id,&c.api))return false;
    }
    if(runtime.uses(id,RISC_PSRAM_CACHE_CAPABILITY,1)){
      const auto* cache=hw_.psramCache;
      if(!cache || cache->api_version!=1 || cache->struct_size<sizeof(*cache) || !cache->cache_line_bytes ||
         cache->cache_line_bytes>4096 || (cache->cache_line_bytes&(cache->cache_line_bytes-1)) || !cache->writeback)return false;
      if(!runtime.registerPlatform(RISC_PSRAM_CACHE_CAPABILITY,1,RiscBoot::Runtime::Scope::Device,id,cache))return false;
    }
    if(runtime.uses(id,RISC_PROVIDER_SYNC_CAPABILITY,RISC_PROVIDER_SYNC_API_V1)){
      if(syncCount_>=syncs_.capacity())return false;
      auto& c=syncs_[syncCount_++];c.port=this;c.instance=id;
      c.api={RISC_PROVIDER_SYNC_API_V1,sizeof(c.api),&c,syncOwner,syncCreate,syncTryLock,syncUnlock,syncDestroy};
      if(!runtime.registerPlatform(RISC_PROVIDER_SYNC_CAPABILITY,RISC_PROVIDER_SYNC_API_V1,RiscBoot::Runtime::Scope::Device,id,&c.api))return false;
    }
    if(runtime.uses(id,"platform.gpio",1)||runtime.uses(id,RISC_STORAGE_WORKER_CAPABILITY,1)){
      if(gpioCount_==16)return false;
      auto& c=gpios_[gpioCount_++];if(!gpioScope(runtime,d,c) || !runtime.registerPlatform("platform.gpio",1,RiscBoot::Runtime::Scope::Device,id,&c.api.base))return false;
      if(runtime.uses(id,RISC_STORAGE_WORKER_CAPABILITY,1) && (!configureStorageWork(c)||!runtime.registerPlatform(RISC_STORAGE_WORKER_CAPABILITY,1,RiscBoot::Runtime::Scope::Device,id,&storageWork_.api)))return false;
    }
    if(runtime.uses(id,"platform.i2c.controller",1)){
      if(i2cCount_==2 || strcmp(d.type,"controller.i2c"))return false;
      auto& c=i2cs_[i2cCount_++];c.port=this;c.bus=d.config.i2cController.bus;
      int physical=board.physicalController(c.bus.instance_id);if(physical<0 || physical>1)return false;c.physical=physical;
      c.api={1,sizeof(c.api),&c,i2cOpen,i2cTransfer,i2cClose};
      if(!runtime.registerPlatform("platform.i2c.controller",1,RiscBoot::Runtime::Scope::Device,id,&c.api))return false;
    }
    if(runtime.uses(id,RISC_I2S_STANDARD_CAPABILITY,1)) {
      if(i2sCount_==2 || strcmp(d.type,"audio.i2s-standard") || !hw_.i2sStandardOpen || !hw_.i2sClose || !hw_.i2sRead || !hw_.i2sWrite)return false;
      auto& c=i2ss_[i2sCount_++];c.port=this;c.standard=true;c.wire=d.config.standardAudio;c.config.controller=c.wire.controller;
      c.standardApi={1,sizeof(c.standardApi),&c,i2sStandardOpen,i2sWrite,i2sRead,i2sClose};
      if(!runtime.registerPlatform(RISC_I2S_STANDARD_CAPABILITY,1,RiscBoot::Runtime::Scope::Device,id,&c.standardApi))return false;
    }
    if(runtime.uses(id,"platform.i2s.controller",1)){
      if(i2sCount_==2 || strcmp(d.type,"audio.i2s") || !hw_.i2sClose ||
         (d.config.audio.pdm_rx ? (!hw_.i2sOpenRx || !hw_.i2sRead) : (!hw_.i2sOpen || !hw_.i2sWrite)))return false;
      auto& c=i2ss_[i2sCount_++];c.port=this;c.config=d.config.audio;
      c.api={1,sizeof(c.api),&c,i2sOpen,i2sWrite,i2sRead,i2sClose};
      if(!runtime.registerPlatform("platform.i2s.controller",1,RiscBoot::Runtime::Scope::Device,id,&c.api))return false;
    }
    if(runtime.uses(id,"platform.hci.controller",1)){
      if(hciCount_ || strcmp(d.type,"radio.integrated") ||
         strcmp(d.compatible,"espressif,esp32s3-ble") || d.config.radio.unit!=0 || d.config.radio.features!=1 ||
         !hw_.hciOpen || !hw_.hciSend || !hw_.hciReceive || !hw_.hciClose || !hw_.hciIdle || !hw_.hciSafe)return false;
      ++hciCount_;hci_.port=this;
      hci_.api={{1,sizeof(hci_.api),&hci_,hciOpen,hciSend,hciReceive,hciClose},hciStatus};
      if(!runtime.registerPlatform("platform.hci.controller",1,RiscBoot::Runtime::Scope::Device,id,&hci_.api))return false;
    }
    if(runtime.uses(id,"platform.radio",1)){
      // Only the selected integrated station radio receives this authority.
      // AP features in the board record do not imply backend AP support.
      if(radioCount_ || strcmp(d.type,"radio.integrated") ||
         strcmp(d.compatible,"espressif,esp32s3-wifi") || d.config.radio.unit!=0 ||
         !(d.config.radio.features&1u) || (d.config.radio.features&~3u) ||
         !hw_.radioJoin || !hw_.radioState || !hw_.radioLeave || !hw_.radioAddresses ||
         !hw_.radioScanStart || !hw_.radioScanPoll || !hw_.radioScanCancel || !hw_.radioIdle)return false;
      auto& c=radios_[radioCount_++];c.port=this;c.config=d.config.radio;
      c.api.base={1,sizeof(c.api.base),&c,radioClaim,radioJoin,radioState,radioLeave,radioRelease,
             radioStartAp,radioStopAp,radioAddresses,radioScanStart,radioScanPoll,radioScanCancel};
      const auto* async=hw_.radioAsync;
      if(async && async->struct_size>=sizeof(*async) && async->tag==RISC_RADIO_ASYNC_TAG && async->version==RISC_RADIO_ASYNC_VERSION &&
         async->begin && async->poll && async->cancel && async->sharedReady && async->custodySafe && async->tryShared && async->endShared){
        // A new native backend that could not allocate its worker must remain
        // explicitly asynchronous/unavailable. Hiding the suffix here would
        // invite new clients to fall back to the blocking legacy entrypoints.
        c.asyncUnavailable=hw_.radioAsyncPrepare && !hw_.radioAsyncPrepare();
        c.api.base.struct_size=sizeof(c.api);c.api.async_tag=RISC_RADIO_ASYNC_TAG;c.api.async_version=RISC_RADIO_ASYNC_VERSION;
        c.api.begin=radioAsyncBegin;c.api.poll=radioAsyncPoll;c.api.cancel=radioAsyncCancel;
        c.api.service_begin=radioServiceBegin;c.api.service_end=radioServiceEnd;
      }else hw_.radioAsync=nullptr;
      if(!runtime.registerPlatform("platform.radio",1,RiscBoot::Runtime::Scope::Device,id,&c.api))return false;
    }
    if(runtime.uses(id,RISC_DISPLAY_BACKEND_CAPABILITY,1)){
      const auto* backend=hw_.displayBackend;
      if(display_.device || strcmp(d.type,"display.spi") || d.hardware.config_version!=2 ||
         runtime.uses(id,"spi.bus",1) || !backend || !backend->accepts || !backend->open ||
         !backend->row || !backend->brightness || !backend->close)return false;
      const int physical=board.physicalController(d.display().bus.instance_id);
      if(physical<2 || physical>3 || !backend->accepts(d.hardware,physical))return false;
      // A native backend owns this complete controller, not a shared SPI device.
      for(size_t j=0;j<board.deviceCount();++j){
        const auto& other=*board.deviceAt(j);
        if(other.hardware.instance_id==id || !runtime.selected(other.hardware.instance_id))continue;
        const auto* b=board.bus(board.deviceBus(other.hardware.instance_id));
        if(b && b->kind==RISC_HW_BUS_SPI && board.physicalController(b->instance_id)==physical)return false;
      }
      display_.port=this;display_.device=&d;display_.physical=physical;
      display_.api={1,sizeof(display_.api),&display_,displayOpen,displayRow,displayBrightness,displayClose};
      if(!runtime.registerPlatform(RISC_DISPLAY_BACKEND_CAPABILITY,1,RiscBoot::Runtime::Scope::Device,id,&display_.api))return false;
    }
    if(runtime.uses(id,"spi.bus",1)){
      // Only explicitly materialized transport types receive their own bus/CS.
      // Other SPI protocols still need their actual operations (e.g. idle clocks).
      const bool radio=!strcmp(d.type,"radio.lora");
      if(spiCount_==8 || (!radio && strcmp(d.type,"display.spi")))return false;
      auto& c=spis_[spiCount_++];c.port=this;
      c.bus=radio?d.lora().bus:d.display().bus;
      c.cs=radio?d.lora().cs:d.display().cs;
      int physical=board.physicalController(c.bus.instance_id);if(physical<2 || physical>3)return false;c.physical=physical;
      c.api.base={1,sizeof(c.api.base),&c,spiClaim,spiBegin,spiTransfer,spiEnd,idleClocks,spiRelease,spiClaimThreeWire};
      if(!radio && d.hardware.config_version==2) {
        c.data2=d.config.displayQuad.data2;c.data3=d.config.displayQuad.data3;
        if(hw_.spiOpenQuad && hw_.spiTransferQuad) {
          c.api.base.struct_size=RISC_SPI_QUAD_RAW_V1_SIZE;c.api.quad_tag=RISC_SPI_QUAD_TAG;c.api.quad_version=RISC_SPI_QUAD_VERSION;
          c.api.claim_quad=spiClaimQuad;c.api.exchange_quad=spiTransferQuad;
          if(hw_.spiTransferFrame){c.api.exchange_frame=spiTransferFrame;c.api.base.struct_size=sizeof(c.api);}
        }
      }
      if(!runtime.registerPlatform("spi.bus",1,RiscBoot::Runtime::Scope::Device,id,&c.api))return false;
    }
  }
  return true;
}
bool Port::usbPhyOwner(void* context){
  if(!context)return false;
  const auto& c=*static_cast<UsbPhy*>(context);
  return c.port && c.port->available() && !c.port->sleepRetained_;
}
bool Port::usbPhyClaim(void* context,uint64_t* out){
  if(out)*out=0;
  if(!context || !out)return false;
  auto& c=*static_cast<UsbPhy*>(context);if(!c.port)return false;auto& p=*c.port;
  if(!usbPhyOwner(context) || p.nativeStoragePinned() || p.transferring_ || c.token || c.closing ||
     !p.hw_.usbPhyIdle || !p.hw_.usbPhySuspend || !p.hw_.usbPhyResume || !p.hw_.usbPhyIdle() ||
     p.pins_[19].owner || p.pins_[20].owner || p.serial_==UINT64_MAX)return false;
  // CPU pin ownership excludes ordinary GPIO/bus clients for the lease.
  // The provider retains SD/SPI access; this is not the storage safety fence.
  if(!p.reserve(19,&c))return false;
  if(!p.reserve(20,&c)){p.unreserve(19,&c);return false;}
  c.token=p.token();*out=c.token;
  p.transferring_=true;const bool ok=p.hw_.usbPhySuspend();p.transferring_=false;
  if(!ok && usbPhyOwner(context) && p.hw_.usbPhyIdle()){
    p.unreserve(19,&c);p.unreserve(20,&c);c.token=0;*out=0;return false;
  }
  c.closing=!ok || !usbPhyOwner(context) || p.hw_.usbPhyIdle();
  return !c.closing;
}
bool Port::usbPhyRelease(void* context,uint64_t token){
  if(!context || !token)return false;
  auto& c=*static_cast<UsbPhy*>(context);if(!c.port)return false;auto& p=*c.port;
  if(!usbPhyOwner(context) || p.transferring_ || c.token!=token || !p.hw_.usbPhyResume || !p.hw_.usbPhyIdle)return false;
  c.closing=true;
  p.transferring_=true;const bool ok=p.hw_.usbPhyResume();p.transferring_=false;
  if(!ok || !usbPhyOwner(context) || !p.hw_.usbPhyIdle())return false;
  p.unreserve(19,&c);p.unreserve(20,&c);c.token=0;c.closing=false;return true;
}
bool Port::i2sStandardOpen(void* context,uint8_t directions,uint32_t rate,uint64_t* out){
  if(out)*out=0;
  auto& c=*static_cast<I2s*>(context);auto& p=*c.port;const auto& w=c.wire;
  if(!out || !c.standard || !p.available() || p.transferring_ || c.token || !directions || directions>3 ||
     ((directions&1)&&w.data_out<0) || ((directions&2)&&w.data_in<0) ||
     (rate!=8000 && rate!=16000 && rate!=22050 && rate!=32000 && rate!=44100 && rate!=48000))return false;
  const int16_t pins[]={w.mclk,w.bclk,w.ws,w.data_out,w.data_in};
  for(auto pin:pins)if(!p.reserve(pin,&c)){for(auto old:pins)p.unreserve(old,&c);return false;}
  uint64_t token=p.token();if(!token){for(auto pin:pins)p.unreserve(pin,&c);return false;}
  p.transferring_=true;bool ok=p.hw_.i2sStandardOpen(w,directions,rate);p.transferring_=false;
  if(!ok){
    p.transferring_=true;bool clean=p.hw_.i2sClose(w.controller);p.transferring_=false;
    if(clean){for(auto pin:pins)p.unreserve(pin,&c);return false;}
  }
  c.token=token;c.closing=!ok;c.directions=directions;*out=token;return ok;
}
bool Port::i2sOpen(void* context,uint8_t unit,bool rx,uint8_t clk,int8_t ws,uint8_t data,uint32_t rate,uint8_t channels,uint64_t* out){
  if(out)*out=0;
  auto& c=*static_cast<I2s*>(context);auto& p=*c.port;
  if(!out || c.standard || !p.available() || p.transferring_ || c.token || rx!=bool(c.config.pdm_rx) || unit!=c.config.controller ||
     clk!=c.config.bclk || ws!=c.config.ws || data!=c.config.data ||
     (rx ? (unit!=0 || ws!=-1 || channels!=1 || (rate!=8000 && rate!=16000) || !p.hw_.i2sOpenRx || !p.hw_.i2sRead) :
           (channels!=2 || (rate!=8000 && rate!=16000 && rate!=22050 && rate!=44100) || !p.hw_.i2sOpen || !p.hw_.i2sWrite)) ||
     !p.hw_.i2sClose)return false;
  if(!p.reserve(clk,&c))return false;
  if(!p.reserve(ws,&c)){p.unreserve(clk,&c);return false;}
  if(!p.reserve(data,&c)){p.unreserve(clk,&c);p.unreserve(ws,&c);return false;}
  const uint64_t t=p.token();
  if(!t){p.unreserve(clk,&c);p.unreserve(ws,&c);p.unreserve(data,&c);return false;}
  p.transferring_=true;
  const bool ok=rx?p.hw_.i2sOpenRx(unit,clk,data,rate):p.hw_.i2sOpen(unit,clk,uint8_t(ws),data,rate);
  p.transferring_=false;
  if(!ok){
    // Preserve a cleanup token even on failure if hardware cannot prove idle.
    p.transferring_=true;const bool clean=p.hw_.i2sClose(unit);p.transferring_=false;
    if(clean){p.unreserve(clk,&c);p.unreserve(ws,&c);p.unreserve(data,&c);return false;}
    p.poisoned_=true;
  }
  c.token=t;c.closing=!ok;*out=t;return ok;
}
bool Port::i2sWrite(void* context,uint64_t token,const int16_t* pcm,size_t frames,size_t* done,uint32_t ms){
  if(done)*done=0;
  auto& c=*static_cast<I2s*>(context);auto& p=*c.port;
  if(!done || !p.available() || p.transferring_ || c.closing || (c.standard?!(c.directions&RISC_I2S_TX):c.config.pdm_rx) || !token || token!=c.token || !pcm || !frames || frames>256 || !ms || ms>40)return false;
  p.transferring_=true;const bool ok=p.hw_.i2sWrite(c.config.controller,pcm,frames,done,ms);p.transferring_=false;
  if(*done>frames){*done=0;p.poisoned_=true;c.closing=true;return false;}
  if(!ok || *done!=frames){c.closing=true;return false;}
  return true;
}
bool Port::i2sRead(void* context,uint64_t token,int16_t* pcm,size_t frames,size_t* done,uint32_t ms){
  if(done)*done=0;
  auto& c=*static_cast<I2s*>(context);auto& p=*c.port;
  if(!done || !p.available() || p.transferring_ || c.closing || (c.standard?!(c.directions&RISC_I2S_RX):!c.config.pdm_rx) || !token || token!=c.token || !pcm || !frames || frames>256 || !ms || ms>40)return false;
  p.transferring_=true;const bool ok=p.hw_.i2sRead(c.config.controller,pcm,frames,done,ms);p.transferring_=false;
  if(*done>frames){*done=0;p.poisoned_=true;c.closing=true;return false;}
  if(!ok){c.closing=true;return false;}
  return true;
}
bool Port::i2sClose(void* context,uint64_t token){
  auto& c=*static_cast<I2s*>(context);auto& p=*c.port;
  // No SPI/display drain: these separately owned controllers can stop even
  // while unrelated display DMA is pending. Poison permits cleanup only.
  if(!p.hw_.owner() || p.sleeping_ || p.sleepRetained_ || p.transferring_ || !token || token!=c.token)return false;
  c.closing=true;
  p.transferring_=true;const bool ok=p.hw_.i2sClose(c.config.controller);p.transferring_=false;
  if(!ok)return false;
  if(c.standard) {for(int16_t pin:{c.wire.mclk,c.wire.bclk,c.wire.ws,c.wire.data_out,c.wire.data_in})p.unreserve(pin,&c);c.directions=0;}
  else {p.unreserve(c.config.bclk,&c);p.unreserve(c.config.ws,&c);p.unreserve(c.config.data,&c);}
  c.token=0;c.closing=false;return true;
}
// HCI is opt-in at open, with a cleanup token retained on partial activation.
bool Port::hciOpen(void* context,uint32_t unit,uint64_t* out){
  if(out)*out=0;
  auto& c=*static_cast<Hci*>(context);auto& p=*c.port;
  if(!out || unit || !p.available() || p.sleepRetained_ || p.transferring_ || c.token || c.closing || p.iq_.token)return false;
  HciRadioLease lease(p.hw_.radioAsync);
  if(!lease.held || !p.radioSharedReady() || !p.hw_.hciIdle())return false;
  const uint64_t token=p.token();if(!token)return false;
  p.transferring_=true;const bool ok=p.hw_.hciOpen();p.transferring_=false;
  if(!ok){
    p.transferring_=true;const bool clean=p.hw_.hciClose();p.transferring_=false;
    if(clean && p.hw_.hciIdle())return false;
  }
  c.token=token;c.closing=!ok;*out=token;return ok;
}
bool Port::hciSend(void* context,uint64_t token,uint8_t type,const uint8_t* data,size_t size,uint32_t ms){
  auto& c=*static_cast<Hci*>(context);auto& p=*c.port;
  if(!p.available() || p.sleepRetained_ || p.transferring_ || c.closing || !token || token!=c.token || ms>HciBounds::MaxWaitMs || !HciBounds::tx(type,data,size))return false;
  p.transferring_=true;const bool ok=p.hw_.hciSend(type,data,size,ms);p.transferring_=false;
  if(!ok)c.closing=true;
  return ok;
}
bool Port::hciReceive(void* context,uint64_t token,uint8_t* type,uint8_t* data,size_t capacity,size_t* size,uint32_t ms){
  if(size)*size=0;
  if(type)*type=0;
  auto& c=*static_cast<Hci*>(context);auto& p=*c.port;
  if(!type || !data || !size || capacity<HciBounds::MaxPayload || ms>HciBounds::MaxWaitMs || !p.available() || p.sleepRetained_ || p.transferring_ || c.closing || !token || token!=c.token)return false;
  p.transferring_=true;const bool ok=p.hw_.hciReceive(type,data,HciBounds::MaxPayload,size,ms);p.transferring_=false;
  if(!ok || (*size && !HciBounds::rx(*type,data,*size))){*size=0;*type=0;c.closing=true;return false;}
  return true;
}
bool Port::hciClose(void* context,uint64_t token){
  auto& c=*static_cast<Hci*>(context);auto& p=*c.port;
  if(!p.hw_.owner || !p.hw_.owner() || p.sleeping_ || p.sleepRetained_ || p.transferring_ || !token || token!=c.token)return false;
  HciRadioLease lease(p.hw_.radioAsync);
  if(!lease.held || !p.radioSharedReady())return false;
  c.closing=true;p.transferring_=true;const bool ok=p.hw_.hciClose();p.transferring_=false;
  if(!ok || !p.hw_.hciIdle())return false;
  c.token=0;c.closing=false;return true;
}
bool Port::hciStatus(void* context,uint64_t token,uint8_t* state){
  if(state)*state=RISC_HCI_CONTROLLER_RETAINED;
  auto& c=*static_cast<Hci*>(context);auto& p=*c.port;
  if(!state || !p.hw_.owner || !p.hw_.owner() || p.sleeping_ || p.sleepRetained_ || p.transferring_ || token!=c.token)return false;
  if(!token){
    if(c.closing || !p.hw_.hciIdle() || !p.hw_.hciSafe())return false;
    *state=RISC_HCI_CONTROLLER_OFF;return true;
  }
  if(c.closing || !p.hw_.hciSafe() || p.hw_.hciIdle()){
    c.closing=true;*state=RISC_HCI_CONTROLLER_RETAINED;return true;
  }
  *state=RISC_HCI_CONTROLLER_ON;return true;
}
// The lease is synchronous and owner-task bound. An existing idle logical
// station claim may coexist; neither native modem may start until release.
bool Port::radioIqClaim(void* context,uint64_t* out){
  if(out)*out=0;
  if(!context || !out)return false;
  auto& c=*static_cast<RadioIq*>(context);auto& p=*c.port;
  if(c.token || c.closing || !p.providerStorageSafe() || p.usb_.token || p.usb_.closing ||
     (p.hw_.usbPhyIdle&&!p.hw_.usbPhyIdle()) || (p.hw_.httpIdle&&!p.hw_.httpIdle()) || (p.hw_.timeSampleIdle&&!p.hw_.timeSampleIdle()) ||
     (p.hw_.maintenanceIdle&&!p.hw_.maintenanceIdle()) ||
     !p.hw_.radioIdle || !p.hw_.radioIdle() || !p.hw_.hciIdle || !p.hw_.hciIdle() || p.hci_.token ||
     !p.hw_.radioIqReady)return false;
  if(!p.tcpIdle() || !p.radioSharedReady())return false;
  for(const auto& radio:p.radios_)if(radio.active || radio.operation || radio.serviceLease)return false;
  for(const auto& input:p.i2ss_)if(input.token&&!input.config.pdm_rx)return false;
  for(const auto& pin:p.pins_)if(pin.wakeModes)return false;
  for(const auto& bus:p.spiBuses_)if(bus.held)return false;
  // First prove the raw block is parked, then let the native Runtime perform
  // the vendor PHY calibration that the ELF is deliberately not authorized to
  // import. A refused prepare never produces a cleanup token.
  p.transferring_=true;
  const bool ready=p.hw_.radioIqReady();
  const bool prepared=ready && p.hw_.radioIqPrepare && p.hw_.radioIqPrepare();
  p.transferring_=false;
  if(!prepared)return false;
  const uint64_t token=p.token();
  if(!token){
    p.transferring_=true;const bool cleaned=p.hw_.radioIqCleanup && p.hw_.radioIqCleanup();p.transferring_=false;
    if(!cleaned)p.poisoned_=true;
    return false;
  }
  c.token=token;*out=token;return true;
}
bool Port::radioIqRelease(void* context,uint64_t token){
  if(!context)return false;
  auto& c=*static_cast<RadioIq*>(context);auto& p=*c.port;
  if(!p.hw_.owner || !p.hw_.owner() || p.sleeping_ || p.sleepRetained_ || p.transferring_ ||
     !token || token!=c.token || c.worker)return false;
  c.closing=true;
  // Failed verification or PHY shutdown retains the exact lease and permits
  // a later retry. The external driver must park and restore before release;
  // native cleanup then returns the calibrated PHY to its prior disabled state.
  p.transferring_=true;
  const bool parked=p.hw_.radioIqReady && p.hw_.radioIqReady();
  const bool cleaned=parked && p.hw_.radioIqCleanup && p.hw_.radioIqCleanup();
  const bool ready=cleaned && p.hw_.radioIqReady && p.hw_.radioIqReady();
  p.transferring_=false;
  if(!ready)return false;
  c.token=0;c.closing=false;return true;
}
bool Port::radioIqWorkerStart(void*context,uint64_t token,uint32_t interval,risc_radio_iq_tick_v1 tick,void*argument){
  if(!context || !tick || interval<1000 || interval>100000)return false;
  auto& c=*static_cast<RadioIq*>(context);auto& p=*c.port;
  if(!p.hw_.owner || !p.hw_.owner() || !token || token!=c.token || c.worker || c.closing ||
     !p.hw_.radioIqWorkerStart || !p.hw_.radioIqWorkerStop || !p.hw_.radioIqNowUs)return false;
  c.worker=p.hw_.radioIqWorkerStart(interval,tick,argument);return c.worker;
}
bool Port::radioIqWorkerStop(void*context,uint64_t token){
  if(!context)return false;
  auto& c=*static_cast<RadioIq*>(context);auto& p=*c.port;
  if(!p.hw_.owner || !p.hw_.owner() || !token || token!=c.token)return false;
  if(!c.worker)return true;
  if(!p.hw_.radioIqWorkerStop || !p.hw_.radioIqWorkerStop()){c.closing=true;return false;}
  c.worker=false;return true;
}
uint64_t Port::radioIqNowUs(void*context){
  if(!context)return 0;
  auto& c=*static_cast<RadioIq*>(context);
  return c.token&&c.port->hw_.radioIqNowUs?c.port->hw_.radioIqNowUs():0;
}
// Radio ownership is logical until the first join/scan. Idle provider claims
// may span app handoffs; native activity and failed cleanup never may.
bool Port::radioClaim(void* context,uint64_t* out){
  if(out)*out=0;
  auto& c=*static_cast<Radio*>(context);auto& p=*c.port;
  if(!out || !p.available() || p.transferring_ || c.token || c.active || c.closing || !p.hw_.radioIdle())return false;
  const uint64_t t=p.token();if(!t)return false;c.token=t;*out=t;return true;
}
bool Port::radioJoin(void* context,uint64_t token,const char* ssid,const char* password){
  auto& c=*static_cast<Radio*>(context);auto& p=*c.port;
  if(!p.available() || p.transferring_ || p.iq_.token || !token || token!=c.token || c.active || c.closing || !ssid || !password)return false;
  const size_t sn=strnlen(ssid,33),pn=strnlen(password,64);
  if(!sn || sn>32 || pn>63 || (pn && pn<8))return false;
  c.active=true;p.transferring_=true;const bool ok=p.hw_.radioJoin(ssid,password);p.transferring_=false;
  if(!ok){c.closing=true;(void)radioLeave(context,token);}return ok;
}
bool Port::radioState(void* context,uint64_t token,uint8_t* state,int8_t* rssi){
  if(state)*state=0;
  if(rssi)*rssi=-127;
  auto& c=*static_cast<Radio*>(context);auto& p=*c.port;
  if(!state || !rssi || !p.available() || p.transferring_ || !token || token!=c.token || c.closing)return false;
  if(c.operation){risc_radio_progress_v1 next{};next.struct_size=sizeof(next);
    const auto result=radioAsyncPoll(context,token,c.operation,&next);
    if(result<0 || result==RISC_RADIO_AGAIN)return false;
    *state=next.station_state;*rssi=next.rssi;return true;}
  if(!c.active || c.scanning)return true;
  p.transferring_=true;const bool ok=p.hw_.radioState(state,rssi);p.transferring_=false;
  if(!ok || *state>2){c.closing=true;*state=0;*rssi=-127;return false;}return true;
}
bool Port::radioLeave(void* context,uint64_t token){
  auto& c=*static_cast<Radio*>(context);auto& p=*c.port;
  // Retained cleanup can be retried, but a terminal sleep failure cannot.
  if(!p.hw_.owner || !p.hw_.owner() || p.sleeping_ || p.sleepRetained_ || p.transferring_ || !token || token!=c.token)return false;
  // Live TCP/TLS sockets depend on the station interface. Drain them first; a
  // rejected out-of-order leave is not itself failed native radio cleanup.
  if(!p.tcpIdle() || !p.entropyIdle())return false;
  if((p.hw_.httpIdle && !p.hw_.httpIdle()) || (p.hw_.timeSampleIdle && !p.hw_.timeSampleIdle()))return false;
  if(c.serviceLease)return false;
  if(c.operation)return radioAsyncCancel(context,token,c.operation)==RISC_RADIO_QUIESCENT;
  if(!c.active && !c.closing)return p.hw_.radioIdle();
  c.closing=true;p.transferring_=true;const bool ok=p.hw_.radioLeave();p.transferring_=false;
  if(!ok || !p.hw_.radioIdle())return false;
  c.active=c.closing=c.scanning=false;return true;
}
bool Port::radioRelease(void* context,uint64_t token){
  auto& c=*static_cast<Radio*>(context);
  if(!radioLeave(context,token))return false;
  c.token=0;return true;
}
bool Port::radioStopAp(void* context,uint64_t token){
  auto& c=*static_cast<Radio*>(context);auto& p=*c.port;
  // Station-only backend can truthfully report no AP is active. Preserve old
  // providers' stop_ap -> leave -> release cleanup sequence.
  return p.hw_.owner && p.hw_.owner() && !p.sleeping_ && !p.sleepRetained_ && !p.transferring_ && token && token==c.token;
}
bool Port::radioAddresses(void* context,uint64_t token,uint8_t* station,uint8_t* ap){
  if(station)memset(station,0,12);
  if(ap)memset(ap,0,12);
  auto& c=*static_cast<Radio*>(context);auto& p=*c.port;
  if(!station || !ap || !p.available() || p.transferring_ || !token || token!=c.token || c.closing)return false;
  if(c.operation){risc_radio_progress_v1 next{};next.struct_size=sizeof(next);
    const auto result=radioAsyncPoll(context,token,c.operation,&next);
    if(result<0 || result==RISC_RADIO_AGAIN)return false;
    memcpy(station,next.station,12);return true;}
  if(!c.active || c.scanning)return true;
  p.transferring_=true;const bool ok=p.hw_.radioAddresses(station,ap);p.transferring_=false;
  if(!ok){c.closing=true;memset(station,0,12);memset(ap,0,12);}return ok;
}
bool Port::radioScanStart(void* context,uint64_t token){
  auto& c=*static_cast<Radio*>(context);auto& p=*c.port;
  if(!p.available() || p.transferring_ || p.iq_.token || !token || token!=c.token || c.active || c.closing)return false;
  c.active=c.scanning=true;p.transferring_=true;const bool ok=p.hw_.radioScanStart();p.transferring_=false;
  if(!ok){c.closing=true;(void)radioLeave(context,token);}return ok;
}
bool Port::radioScanPoll(void* context,uint64_t token,garden_radio_scan_result_v1* out){
  if(!out || out->struct_size<sizeof(*out))return false;
  *out={};out->struct_size=sizeof(*out);
  auto& c=*static_cast<Radio*>(context);auto& p=*c.port;
  if(!p.available() || p.transferring_ || !token || token!=c.token || c.closing)return false;
  if(c.operation)return false;
  if(!c.scanning)return true;
  garden_radio_scan_result_v1 result{};result.struct_size=sizeof(result);
  p.transferring_=true;const bool ok=p.hw_.radioScanPoll(&result);p.transferring_=false;
  if(!ok || result.count>GARDEN_RADIO_SCAN_MAX || result.state>GARDEN_RADIO_SCAN_FAILED || result.reserved ||
     (result.state!=GARDEN_RADIO_SCAN_DONE && result.count)){c.closing=true;return false;}
  for(unsigned i=0;i<result.count;++i){const auto& e=result.entries[i];
    if(strnlen(e.ssid,sizeof(e.ssid))>32 || e.reserved || (e.auth>GARDEN_RADIO_AUTH_WPA2_WPA3_PSK && e.auth!=GARDEN_RADIO_AUTH_UNSUPPORTED)){c.closing=true;return false;}
  }
  *out=result;out->struct_size=sizeof(*out);return true;
}
bool Port::radioScanCancel(void* context,uint64_t token){
  auto& c=*static_cast<Radio*>(context);auto& p=*c.port;
  if(!p.hw_.owner || !p.hw_.owner() || p.sleeping_ || p.sleepRetained_ || p.transferring_ || !token || token!=c.token)return false;
  if(c.serviceLease)return false;
  if(c.operation)return radioAsyncCancel(context,token,c.operation)==RISC_RADIO_QUIESCENT;
  if(!c.scanning)return true;
  c.closing=true;p.transferring_=true;const bool ok=p.hw_.radioScanCancel();p.transferring_=false;
  if(!ok || !p.hw_.radioIdle())return false;
  c.active=c.closing=c.scanning=false;return true;
}
#include "CpuRadioAsync.inc"
bool Port::syncOwner(void* context){
  if(!context)return false;
  auto& c=*static_cast<Sync*>(context);
  if(!c.port || !c.port->available() || c.port->sleepRetained_)return false;
 #if RISC_NATIVE_STORAGE_CUSTODY
  if(c.ownerCalls==UINT64_MAX)return false;
  ++c.ownerCalls;
  auto&p=*c.port;
  return !p.nativeStoragePinned() || !p.storageWork_.gpio || c.instance!=p.storageWork_.gpio->instance ||
         p.nativeStorageCustody_.sync(p.nativeStorageCustody_.context,c.instance);
 #else
  return true;
 #endif
}
bool Port::syncCreate(void* context,uint64_t* out){
  if(out)*out=0;
  if(!context)return false;
  auto& c=*static_cast<Sync*>(context);
  if(!out || !c.port || (c.port->nativeStoragePinned() && c.port->storageWork_.gpio && c.instance==c.port->storageWork_.gpio->instance) || !syncOwner(context))return false;
  for(auto& lock:c.locks)if(!lock.token){
    const uint64_t token=c.port->token();if(!token)return false;
    lock={token,false};*out=token;return true;
  }
  return false;
}
bool Port::syncTryLock(void* context,uint64_t token){
  if(!context)return false;
  auto& c=*static_cast<Sync*>(context);
  if(!token || !c.port || (c.port->nativeStoragePinned() && c.port->storageWork_.gpio && c.instance==c.port->storageWork_.gpio->instance) || !syncOwner(context))return false;
  for(auto& lock:c.locks)if(lock.token==token){
    if(lock.held)return false;
    lock.held=true;return true;
  }
  return false;
}
bool Port::syncUnlock(void* context,uint64_t token){
  if(!context || !token)return false;
  auto& c=*static_cast<Sync*>(context);
  if(!c.port || !c.port->hw_.owner || !c.port->hw_.owner() || c.port->sleeping_ ||
     (c.port->nativeStoragePinned() && c.port->storageWork_.gpio && c.instance==c.port->storageWork_.gpio->instance))return false;
  for(auto& lock:c.locks)if(lock.token==token && lock.held){lock.held=false;return true;}
  return false;
}
bool Port::syncDestroy(void* context,uint64_t token){
  if(!context || !token)return false;
  auto& c=*static_cast<Sync*>(context);
  if(!c.port || !c.port->hw_.owner || !c.port->hw_.owner() || c.port->sleeping_ ||
     (c.port->nativeStoragePinned() && c.port->storageWork_.gpio && c.instance==c.port->storageWork_.gpio->instance))return false;
  for(auto& lock:c.locks)if(lock.token==token && !lock.held){lock={};return true;}
  return false;
}
bool Port::gpioClaim(void* context,uint8_t pin,bool output,bool initial,bool pullup,uint64_t* out){
  if(out)*out=0;
  auto& c=*static_cast<Gpio*>(context);auto& p=*c.port;
  if(!out || !p.available() || !(pinBit(pin)&(output?c.output:c.input)) || (pullup && (!(pinBit(pin)&c.pullup) || output)))return false;
  if(p.pins_[pin].retiredHeld){
    // A retired static hold remains CPU-owned. Only its original scope may
    // replace it; the backend stages the requested level before unholding.
    if(p.pins_[pin].owner!=&c)return false;
    const uint64_t fresh=p.token();if(!fresh)return false;
    if(!p.hw_.gpioOpen(pin,output,initial,pullup)){p.poisoned_=true;return false;}
    p.pins_[pin]={};p.pins_[pin].owner=&c;p.pins_[pin].token=fresh;
    p.pins_[pin].output=output;p.pins_[pin].pullup=pullup;*out=fresh;return true;
  }
  if(!p.reserve(pin,&c))return false;
  uint64_t token=p.token();
  if(!token || !p.hw_.gpioOpen(pin,output,initial,pullup)){
    if(!p.hw_.gpioClose(pin))p.poisoned_=true;else p.unreserve(pin,&c);return false;
  }
  p.pins_[pin].token=token;p.pins_[pin].output=output;p.pins_[pin].pullup=pullup;*out=token;return true;
}
bool Port::gpioWrite(void* context,uint64_t token,bool level){
  auto& c=*static_cast<Gpio*>(context);auto& p=*c.port;if(!p.available() || !token)return false;
  auto& hint=p.gpioWritePins_[token & 63u];
  unsigned i=hint?unsigned(hint-1):49;
  if(i==49 || p.pins_[i].owner!=&c || p.pins_[i].token!=token){
    // A hash collision is only a miss. Opaque tokens retain their original
    // monotonic allocation, including exhaustion and stale-token semantics.
    for(i=0;i<49;++i)if(p.pins_[i].owner==&c && p.pins_[i].token==token)break;
    if(i==49)return false;
    hint=static_cast<uint8_t>(i+1);
  }
  auto& pin=p.pins_[i];
  if(!pin.output || pin.held || !p.hw_.gpioWrite(i,level))return false;
  pin.pwm=false;return true;
}
bool Port::gpioRead(void* context,uint64_t token,bool* level){
  auto& c=*static_cast<Gpio*>(context);auto& p=*c.port;if(!p.available() || !token || !level)return false;
  auto& hint=p.gpioWritePins_[token & 63u];
  unsigned i=hint?unsigned(hint-1):49;
  if(i==49 || p.pins_[i].owner!=&c || p.pins_[i].token!=token){
    // Share the validated pin hint with writes. Full owner/token checks on
    // every hit preserve release, scope, generation and retired-pad rules.
    for(i=0;i<49;++i)if(p.pins_[i].owner==&c && p.pins_[i].token==token)break;
    if(i==49)return false;
    hint=static_cast<uint8_t>(i+1);
  }
  return p.hw_.gpioRead(i,level);
}
bool Port::gpioPwm(void* context,uint64_t token,uint32_t hz,uint16_t duty,uint16_t maximum){
  auto& c=*static_cast<Gpio*>(context);auto& p=*c.port;if(!p.available() || !token || !hz || hz>40000 || !maximum || duty>maximum)return false;
  for(unsigned i=0;i<49;++i)if(p.pins_[i].owner==&c && p.pins_[i].token==token && p.pins_[i].output && !p.pins_[i].held){
    // Failed PWM can still leave a partially configured timer/channel. Only a
    // subsequent successful static write establishes a safe holdable output.
    p.pins_[i].pwm=true;return p.hw_.gpioPwm(i,hz,duty,maximum);
  }
  return false;
}
int32_t Port::gpioLightSleep(void* context,uint64_t token,bool active,risc_light_sleep_result_v1* out){
  return lightSleepImpl(context,token,active,0,out);
}
int32_t Port::gpioLightSleepFor(void* context,uint64_t token,bool active,uint32_t ms,risc_light_sleep_result_v1* out){
  if(!ms || ms>RISC_TIMED_SLEEP_MAX_MS)return RISC_LIGHT_SLEEP_INVALID;
  return lightSleepImpl(context,token,active,ms,out);
}
int32_t Port::lightSleepImpl(void* context,uint64_t token,bool active,uint32_t ms,risc_light_sleep_result_v1* out){
  if(!context || !out || out->struct_size<sizeof(*out))return RISC_LIGHT_SLEEP_INVALID;
  out->wake_cause=RISC_LIGHT_SLEEP_WAKE_NONE;
  auto& c=*static_cast<Gpio*>(context);auto& p=*c.port;
  if(!p.hw_.owner || !p.hw_.owner())return RISC_LIGHT_SLEEP_CONTEXT;
  if(p.poisoned_)return RISC_LIGHT_SLEEP_RETAINED;
#if RISC_NATIVE_SERIAL_FILES
  if(!NativeSerialFiles::custodySafe())return RISC_LIGHT_SLEEP_RETAINED;
#endif
  if(p.iq_.closing || p.usb_.closing || !p.tcpSafe() || !p.entropySafe())return RISC_LIGHT_SLEEP_RETAINED;
  if(!p.tcpIdle() || !p.entropyIdle())return RISC_LIGHT_SLEEP_BUSY;
  if(p.usb_.token || (p.hw_.usbPhyIdle && !p.hw_.usbPhyIdle()))return RISC_LIGHT_SLEEP_BUSY;
  if(p.storageLifecycleBusy() || p.sleeping_ || p.transferring_ || p.iq_.token || (p.hw_.httpIdle && !p.hw_.httpIdle()) || (p.hw_.timeSampleIdle && !p.hw_.timeSampleIdle()) ||
     (p.hw_.maintenanceIdle && !p.hw_.maintenanceIdle()))return RISC_LIGHT_SLEEP_BUSY;
  if(p.display_.token)return RISC_LIGHT_SLEEP_BUSY;
  for(const auto& b:p.spiBuses_)if(b.held)return RISC_LIGHT_SLEEP_BUSY;
  // Failed cleanup outranks healthy activity on either selected I2S unit.
  for(const auto& c:p.i2ss_)if(c.closing)return RISC_LIGHT_SLEEP_RETAINED;
  for(const auto& c:p.i2ss_)if(c.token)return RISC_LIGHT_SLEEP_BUSY;
  for(const auto& c:p.radios_){if(c.closing)return RISC_LIGHT_SLEEP_RETAINED;if(c.active || c.serviceLease)return RISC_LIGHT_SLEEP_BUSY;}
  if(p.hci_.closing || (p.hw_.hciSafe && !p.hw_.hciSafe()))return RISC_LIGHT_SLEEP_RETAINED;
  if(p.hci_.token || (p.hw_.hciIdle && !p.hw_.hciIdle()))return RISC_LIGHT_SLEEP_BUSY;
#if RISC_NATIVE_SERIAL_FILES
  if(!NativeSerialFiles::exitSafe())return RISC_LIGHT_SLEEP_BUSY;
#endif
  int pin=-1;
  for(unsigned i=0;i<49;++i)if(token && p.pins_[i].owner==&c && p.pins_[i].token==token && !p.pins_[i].output)pin=i;
  if(pin<0)return RISC_LIGHT_SLEEP_INVALID;
  if(!p.hw_.wakeValid || !p.hw_.wakeArm || !p.hw_.lightSleep || !p.hw_.wakeClear || !p.hw_.wakeValid(pin) ||
     (ms && (!p.hw_.timerArm || !p.hw_.timerClear)))return RISC_LIGHT_SLEEP_UNSUPPORTED;
  bool level=false;
  if(!p.hw_.gpioRead(pin,&level))return RISC_LIGHT_SLEEP_PLATFORM;
  if(level==active)return RISC_LIGHT_SLEEP_ACTIVE_WAKE;
  p.sleeping_=true;
  int32_t result=RISC_LIGHT_SLEEP_PLATFORM;
  if(p.hw_.wakeArm(pin,active) && (!ms || p.hw_.timerArm(ms))){
    if(p.hw_.gpioRead(pin,&level)){
      if(level==active)result=RISC_LIGHT_SLEEP_ACTIVE_WAKE;
      else {uint32_t cause=RISC_LIGHT_SLEEP_WAKE_NONE;
        if(p.hw_.lightSleep(&cause)){
          // Old callbacks retain their original GPIO/OTHER result vocabulary.
          out->wake_cause=(!ms && cause==RISC_LIGHT_SLEEP_WAKE_TIMER)?uint32_t(RISC_LIGHT_SLEEP_WAKE_OTHER):cause;
          result=RISC_LIGHT_SLEEP_OK;
        }
      }
    }
  }
  // Even a failed arm can leave partial configuration; cleanup is mandatory.
  const bool timerClean=!ms || p.hw_.timerClear();
  const bool inputClean=p.hw_.wakeClear(pin);
  if(!timerClean || !inputClean){p.poisoned_=p.sleepRetained_=true;result=RISC_LIGHT_SLEEP_RETAINED;}
  p.sleeping_=false;
  return result;
}
int32_t Port::gpioDeepSleep(void* context,uint64_t token,bool active){
  return deepSleepImpl(context,token,active,0);
}
int32_t Port::gpioDeepSleepFor(void* context,uint64_t token,bool active,uint32_t ms){
  if(!ms || ms>RISC_TIMED_SLEEP_MAX_MS)return RISC_DEEP_SLEEP_INVALID;
  return deepSleepImpl(context,token,active,ms);
}
int32_t Port::deepSleepImpl(void* context,uint64_t token,bool active,uint32_t ms){
  if(!context)return RISC_DEEP_SLEEP_INVALID;
  auto& c=*static_cast<Gpio*>(context);auto& p=*c.port;
  if(!p.hw_.owner || !p.hw_.owner())return RISC_DEEP_SLEEP_CONTEXT;
  if(p.poisoned_)return RISC_DEEP_SLEEP_RETAINED;
#if RISC_NATIVE_SERIAL_FILES
  if(!NativeSerialFiles::custodySafe())return RISC_DEEP_SLEEP_RETAINED;
#endif
  if(p.iq_.closing || p.usb_.closing || !p.tcpSafe() || !p.entropySafe())return RISC_DEEP_SLEEP_RETAINED;
  if(!p.tcpIdle() || !p.entropyIdle())return RISC_DEEP_SLEEP_BUSY;
  if(p.runtime_ && !p.runtime_->residentResetSafe())return RISC_DEEP_SLEEP_BUSY;
  if(p.usb_.token || (p.hw_.usbPhyIdle && !p.hw_.usbPhyIdle()))return RISC_DEEP_SLEEP_BUSY;
  if(p.storageLifecycleBusy() || p.sleeping_ || p.transferring_ || p.iq_.token || (p.hw_.httpIdle && !p.hw_.httpIdle()) || (p.hw_.timeSampleIdle && !p.hw_.timeSampleIdle()) ||
     (p.hw_.maintenanceIdle && !p.hw_.maintenanceIdle()))return RISC_DEEP_SLEEP_BUSY;
  if(p.display_.token)return RISC_DEEP_SLEEP_BUSY;
  for(const auto& b:p.spiBuses_)if(b.held)return RISC_DEEP_SLEEP_BUSY;
  // Failed cleanup outranks healthy activity on either selected I2S unit.
  for(const auto& c:p.i2ss_)if(c.closing)return RISC_DEEP_SLEEP_RETAINED;
  for(const auto& c:p.i2ss_)if(c.token)return RISC_DEEP_SLEEP_BUSY;
  for(const auto& c:p.radios_){if(c.closing)return RISC_DEEP_SLEEP_RETAINED;if(c.active || c.serviceLease)return RISC_DEEP_SLEEP_BUSY;}
  if(p.hci_.closing || (p.hw_.hciSafe && !p.hw_.hciSafe()))return RISC_DEEP_SLEEP_RETAINED;
  if(p.hci_.token || (p.hw_.hciIdle && !p.hw_.hciIdle()))return RISC_DEEP_SLEEP_BUSY;
  for(const auto& pin:p.pins_)if(pin.pwm)return RISC_DEEP_SLEEP_BUSY;
#if RISC_NATIVE_SERIAL_FILES
  if(!NativeSerialFiles::exitSafe())return RISC_DEEP_SLEEP_BUSY;
#endif
  int pin=-1;
  for(unsigned i=0;i<49;++i)if(token && p.pins_[i].owner==&c && p.pins_[i].token==token && !p.pins_[i].output)pin=i;
  if(pin<0)return RISC_DEEP_SLEEP_INVALID;
  if(!p.hw_.deepWakeValid || !p.hw_.deepReady || !p.hw_.deepWakeArm || !p.hw_.deepWakeClear ||
     !p.hw_.deepSleep || !p.hw_.deepWakeValid(pin) ||
     (bool(p.hw_.deepPrepare)!=bool(p.hw_.deepCancel)) ||
     (ms && (!p.hw_.timerArm || !p.hw_.timerClear)))return RISC_DEEP_SLEEP_UNSUPPORTED;
  if(!p.hw_.deepReady())return RISC_DEEP_SLEEP_BUSY;
  bool level=false;
  if(!p.hw_.gpioRead(pin,&level))return RISC_DEEP_SLEEP_PLATFORM;
  if(level==active)return RISC_DEEP_SLEEP_ACTIVE_WAKE;
  const bool pullup=p.pins_[pin].pullup;
  p.sleeping_=true;
  // Fallible native quiescence belongs before the nonreturning callback. A
  // clean refusal lets the caller restore its prepared display/output holds.
  if(p.hw_.deepPrepare && !p.hw_.deepPrepare()){
    const bool clean=p.hw_.deepCancel();
    if(!clean)p.poisoned_=p.sleepRetained_=true;
    p.sleeping_=false;
    return clean?RISC_DEEP_SLEEP_BUSY:RISC_DEEP_SLEEP_RETAINED;
  }
  int32_t result=RISC_DEEP_SLEEP_PLATFORM;
  if(p.hw_.deepWakeArm(pin,active,pullup) && (!ms || p.hw_.timerArm(ms))){
    if(p.hw_.gpioRead(pin,&level)){
      if(level==active)result=RISC_DEEP_SLEEP_ACTIVE_WAKE;
      else {
        // Successful hardware entry is terminal. It does not resume this stack,
        // app invocation, provider graph or token namespace after wake.
        p.hw_.deepSleep();
        // A returning backend violates that contract; hardware state is unknown.
        p.poisoned_=p.sleepRetained_=true;
        // Preserve the original untimed terminal-return contract. The timed
        // suffix additionally attempts both source cleanups but stays retained.
        if(!ms){p.sleeping_=false;return RISC_DEEP_SLEEP_RETAINED;}
        result=RISC_DEEP_SLEEP_RETAINED;
      }
    }
  }
  // Arm may have changed pulls/domain policy before failing. Cleanup is required
  // even then. Explicit output holds belong to their callers and are not stolen.
  const bool timerClean=!ms || p.hw_.timerClear();
  const bool inputClean=p.hw_.deepWakeClear(pin,pullup);
  // Do not resume a native participant after a terminal-contract violation.
  const bool preparationClean=p.sleepRetained_ || !p.hw_.deepCancel || p.hw_.deepCancel();
  if(!timerClean || !inputClean || !preparationClean){
    p.poisoned_=p.sleepRetained_=true;result=RISC_DEEP_SLEEP_RETAINED;
  }
  p.sleeping_=false;
  return result;
}
int32_t Port::gpioWakeSource(void* context,uint64_t token,bool high,uint32_t modes){
  if(!context || !token || modes&~uint32_t(RISC_WAKE_SET_LIGHT|RISC_WAKE_SET_DEEP))return RISC_LIGHT_SLEEP_INVALID;
  auto& c=*static_cast<Gpio*>(context);auto& p=*c.port;
  if(!p.hw_.owner || !p.hw_.owner())return RISC_LIGHT_SLEEP_CONTEXT;
  if(p.poisoned_ || p.sleepRetained_)return RISC_LIGHT_SLEEP_RETAINED;
  if(p.storageLifecycleBusy() || p.sleeping_ || p.transferring_)return RISC_LIGHT_SLEEP_BUSY;
  unsigned count=0;for(const auto& pin:p.pins_)if(pin.wakeModes)++count;
  for(unsigned i=0;i<49;++i){auto& pin=p.pins_[i];
    if(pin.owner!=&c || pin.token!=token || pin.output)continue;
    if(!modes){pin.wakeModes=0;pin.wakeHigh=false;return 0;}
    if(pin.wakeModes)return pin.wakeModes==modes && pin.wakeHigh==high?0:RISC_LIGHT_SLEEP_INVALID;
    if(count>=RISC_WAKE_SET_MAX)return RISC_LIGHT_SLEEP_BUSY;
    if((modes&RISC_WAKE_SET_LIGHT) && (!p.hw_.wakeValid || !p.hw_.wakeValid(i)))return RISC_LIGHT_SLEEP_UNSUPPORTED;
    if((modes&RISC_WAKE_SET_DEEP) && (!p.hw_.deepWakeValid || !p.hw_.deepWakeValid(i)))return RISC_LIGHT_SLEEP_UNSUPPORTED;
    pin.wakeModes=uint8_t(modes);pin.wakeHigh=high;return 0;
  }
  return RISC_LIGHT_SLEEP_INVALID;
}
int32_t Port::gpioLightSleepSet(void* c,uint64_t t,bool high,uint32_t ms,risc_light_sleep_result_v1* out){
  return sleepSetImpl(c,t,high,ms,false,out);
}
int32_t Port::gpioDeepSleepSet(void* c,uint64_t t,bool high,uint32_t ms){return sleepSetImpl(c,t,high,ms,true,nullptr);}
int32_t Port::sleepSetImpl(void* context,uint64_t token,bool active,uint32_t ms,bool deep,risc_light_sleep_result_v1* out){
  if(!context || !token || ms>RISC_TIMED_SLEEP_MAX_MS || (!deep && (!out || out->struct_size<sizeof(*out))))return RISC_LIGHT_SLEEP_INVALID;
  if(out)out->wake_cause=RISC_LIGHT_SLEEP_WAKE_NONE;
  auto& c=*static_cast<Gpio*>(context);auto& p=*c.port;
  if(!p.hw_.owner || !p.hw_.owner())return RISC_LIGHT_SLEEP_CONTEXT;
  if(p.poisoned_ || p.sleepRetained_)return RISC_LIGHT_SLEEP_RETAINED;
#if RISC_NATIVE_SERIAL_FILES
  if(!NativeSerialFiles::custodySafe())return RISC_LIGHT_SLEEP_RETAINED;
#endif
  if(p.iq_.closing || p.usb_.closing || !p.tcpSafe() || !p.entropySafe())return RISC_LIGHT_SLEEP_RETAINED;
  if(!p.tcpIdle() || !p.entropyIdle())return RISC_LIGHT_SLEEP_BUSY;
  if(deep && p.runtime_ && !p.runtime_->residentResetSafe())return RISC_LIGHT_SLEEP_BUSY;
  if(p.usb_.token || (p.hw_.usbPhyIdle && !p.hw_.usbPhyIdle()))return RISC_LIGHT_SLEEP_BUSY;
  if(p.storageLifecycleBusy() || p.sleeping_ || p.transferring_ || p.iq_.token || (p.hw_.httpIdle && !p.hw_.httpIdle()) || (p.hw_.timeSampleIdle && !p.hw_.timeSampleIdle()) ||
     (p.hw_.maintenanceIdle && !p.hw_.maintenanceIdle()))return RISC_LIGHT_SLEEP_BUSY;
  if(p.display_.token)return RISC_LIGHT_SLEEP_BUSY;
  for(const auto& b:p.spiBuses_)if(b.held)return RISC_LIGHT_SLEEP_BUSY;
  for(const auto& i:p.i2ss_)if(i.closing)return RISC_LIGHT_SLEEP_RETAINED;
  for(const auto& i:p.i2ss_)if(i.token)return RISC_LIGHT_SLEEP_BUSY;
  for(const auto& i:p.radios_){if(i.closing)return RISC_LIGHT_SLEEP_RETAINED;if(i.active || i.serviceLease)return RISC_LIGHT_SLEEP_BUSY;}
  if(p.hci_.closing || (p.hw_.hciSafe && !p.hw_.hciSafe()))return RISC_LIGHT_SLEEP_RETAINED;
  if(p.hci_.token || (p.hw_.hciIdle && !p.hw_.hciIdle()))return RISC_LIGHT_SLEEP_BUSY;
  if(deep)for(const auto& pin:p.pins_)if(pin.pwm)return RISC_LIGHT_SLEEP_BUSY;
#if RISC_NATIVE_SERIAL_FILES
  if(!NativeSerialFiles::exitSafe())return RISC_LIGHT_SLEEP_BUSY;
#endif
  int anchor=-1;for(unsigned i=0;i<49;++i)if(p.pins_[i].owner==&c && p.pins_[i].token==token && !p.pins_[i].output)anchor=i;
  if(anchor<0)return RISC_LIGHT_SLEEP_INVALID;
  uint64_t mask=0,high=0,pulls=0;unsigned count=0;
  const uint8_t mode=deep?RISC_WAKE_SET_DEEP:RISC_WAKE_SET_LIGHT;
  for(unsigned i=0;i<49;++i){const auto& pin=p.pins_[i];
    if(int(i)!=anchor && !(pin.wakeModes&mode))continue;
    if(!pin.owner || !pin.token || pin.output)return RISC_LIGHT_SLEEP_INVALID;
    if(int(i)==anchor && (pin.wakeModes&mode) && pin.wakeHigh!=active)return RISC_LIGHT_SLEEP_INVALID;
    if(++count>RISC_WAKE_SET_MAX)return RISC_LIGHT_SLEEP_BUSY;
    mask|=pinBit(i);if(int(i)==anchor?active:pin.wakeHigh)high|=pinBit(i);if(pin.pullup)pulls|=pinBit(i);
  }
  if(ms && (!p.hw_.timerArm || !p.hw_.timerClear))return RISC_LIGHT_SLEEP_UNSUPPORTED;
  if(deep){
    if(!p.hw_.deepWakeSetValid || !p.hw_.deepWakeSetArm || !p.hw_.deepWakeSetClear || !p.hw_.deepReady || !p.hw_.deepSleep ||
       (bool(p.hw_.deepPrepare)!=bool(p.hw_.deepCancel)) ||
       !p.hw_.deepWakeSetValid(mask,high))return RISC_LIGHT_SLEEP_UNSUPPORTED;
    if(!p.hw_.deepReady())return RISC_LIGHT_SLEEP_BUSY;
  }else{
    if(!p.hw_.wakeValid || !p.hw_.wakeArm || !p.hw_.wakeClear || !p.hw_.lightSleep)return RISC_LIGHT_SLEEP_UNSUPPORTED;
    for(unsigned i=0;i<49;++i)if((mask&pinBit(i)) && !p.hw_.wakeValid(i))return RISC_LIGHT_SLEEP_UNSUPPORTED;
  }
  auto quiet=[&](){for(unsigned i=0;i<49;++i)if(mask&pinBit(i)){bool level=false;
    if(!p.hw_.gpioRead(i,&level))return int32_t(RISC_LIGHT_SLEEP_PLATFORM);
    if(level==bool(high&pinBit(i)))return int32_t(RISC_LIGHT_SLEEP_ACTIVE_WAKE);
  }return int32_t(0);};
  int32_t result=quiet();if(result)return result;
  p.sleeping_=true;uint64_t attempted=0;bool armOk=true,timerAttempted=false;
  if(deep && p.hw_.deepPrepare && !p.hw_.deepPrepare()){
    const bool clean=p.hw_.deepCancel();
    if(!clean)p.poisoned_=p.sleepRetained_=true;
    p.sleeping_=false;
    return clean?RISC_LIGHT_SLEEP_BUSY:RISC_LIGHT_SLEEP_RETAINED;
  }
  if(deep){attempted=mask;armOk=p.hw_.deepWakeSetArm(mask,high,pulls);}
  else for(unsigned i=0;i<49 && armOk;++i)if(mask&pinBit(i)){attempted|=pinBit(i);armOk=p.hw_.wakeArm(i,bool(high&pinBit(i)));}
  if(armOk && ms){timerAttempted=true;armOk=p.hw_.timerArm(ms);}
  result=RISC_LIGHT_SLEEP_PLATFORM;
  if(armOk){result=quiet();if(!result){
    if(deep){p.hw_.deepSleep();p.poisoned_=p.sleepRetained_=true;result=RISC_LIGHT_SLEEP_RETAINED;}
    else{uint32_t cause=RISC_LIGHT_SLEEP_WAKE_NONE;if(p.hw_.lightSleep(&cause)){out->wake_cause=(!ms && cause==RISC_LIGHT_SLEEP_WAKE_TIMER)?uint32_t(RISC_LIGHT_SLEEP_WAKE_OTHER):cause;}else result=RISC_LIGHT_SLEEP_PLATFORM;}
  }}
  bool clean=!timerAttempted || p.hw_.timerClear();
  if(deep){if(!p.hw_.deepWakeSetClear(mask,high,pulls))clean=false;}
  else for(unsigned i=0;i<49;++i)if((attempted&pinBit(i)) && !p.hw_.wakeClear(i))clean=false;
  if(deep && !p.sleepRetained_ && p.hw_.deepCancel && !p.hw_.deepCancel())clean=false;
  if(!clean){p.poisoned_=p.sleepRetained_=true;result=RISC_LIGHT_SLEEP_RETAINED;}
  p.sleeping_=false;return result;
}
int32_t Port::gpioDeepSleepHold(void* context,uint64_t token,bool enable){
  if(!context)return RISC_DEEP_SLEEP_INVALID;
  auto& c=*static_cast<Gpio*>(context);auto& p=*c.port;
  if(!p.hw_.owner || !p.hw_.owner())return RISC_DEEP_SLEEP_CONTEXT;
  if(p.poisoned_)return RISC_DEEP_SLEEP_RETAINED;
  if(p.iq_.closing || p.usb_.closing || !p.tcpSafe() || !p.entropySafe())return RISC_DEEP_SLEEP_RETAINED;
  // This changes one owned static pad, not the CPU sleep state.
  // Unrelated asynchronous app-data, radio or USB work may continue.
  // Keep full-device idleness checks in actual sleep/restart entry.
  if(p.sleepRetained_)return RISC_DEEP_SLEEP_RETAINED;
  if(p.sleeping_ || p.transferring_)return RISC_DEEP_SLEEP_BUSY;
  // A live storage worker still exclusively owns its own pad scope.
  if(p.storageLifecycleBusy() && p.storageWork_.gpio==&c)return RISC_DEEP_SLEEP_BUSY;
  for(unsigned i=0;i<49;++i){
    auto& pin=p.pins_[i];
    if(!token || pin.owner!=&c || pin.token!=token || !pin.output)continue;
    if(!p.hw_.deepHold)return RISC_DEEP_SLEEP_UNSUPPORTED;
    if(pin.pwm)return RISC_DEEP_SLEEP_BUSY;
    if(pin.held==enable)return 0;
    p.sleeping_=true; // Reentrant operations cannot mutate a partially held pad.
    if(p.hw_.deepHold(i,enable)){pin.held=enable;p.sleeping_=false;return 0;}
    if(enable && p.hw_.deepHold(i,false)){p.sleeping_=false;return RISC_DEEP_SLEEP_PLATFORM;}
    pin.held=true;p.poisoned_=p.sleepRetained_=true;p.sleeping_=false;
    return RISC_DEEP_SLEEP_RETAINED;
  }
  return RISC_DEEP_SLEEP_INVALID;
}

bool Port::gpioRetireHeldOutput(void* context,uint64_t token){
  if(!context || !token)return false;
  auto& c=*static_cast<Gpio*>(context);auto& p=*c.port;
  if(!p.available() || p.sleepRetained_ || p.transferring_)return false;
  for(auto& pin:p.pins_)if(pin.owner==&c && pin.token==token && pin.output && pin.held && !pin.pwm && !pin.wakeModes){
    pin.token=0;pin.retiredHeld=true;return true;
  }
  return false;
}
bool Port::gpioReadRetiredOutput(void* context,uint8_t pin,bool* level){
  if(level)*level=false;
  if(!context || !level || pin>48)return false;
  auto& c=*static_cast<Gpio*>(context);if(!c.port)return false;
  auto& p=*c.port;
  // A copied/forged scope cannot acquire read authority by copying its masks.
  bool scoped=false;for(size_t i=0;i<p.gpioCount_;++i)if(&p.gpios_[i]==&c){scoped=true;break;}
  if(!scoped || !p.available() || p.sleepRetained_ || p.transferring_ ||
     !(c.output&pinBit(pin)) || !p.hw_.gpioRead)return false;
  const auto& held=p.pins_[pin];
  if(held.owner!=&c || held.token || !held.output || !held.held ||
     !held.retiredHeld || held.pwm || held.wakeModes)return false;
  // Fence reentry across the physical read. In particular, a nested fresh
  // claim must not unhold/reconfigure the pad while it is being sampled.
  p.sleeping_=true;bool sampled=false;
  const bool ok=p.hw_.gpioRead(pin,&sampled);p.sleeping_=false;
  if(ok)*level=sampled;
  return ok;
}
bool Port::gpioRelease(void* context,uint64_t token){
  auto& c=*static_cast<Gpio*>(context);auto& p=*c.port;if(!p.hw_.owner() || p.sleepRetained_ || p.sleeping_ || !token)return false;
  for(unsigned i=0;i<49;++i)if(p.pins_[i].owner==&c && p.pins_[i].token==token){if(p.pins_[i].held || p.pins_[i].wakeModes || !p.hw_.gpioClose(i))return false;p.unreserve(i,&c);return true;}
  return false;
}
bool Port::i2cOpen(void* context,uint8_t controller,uint8_t sda,uint8_t scl,uint32_t hz,uint64_t* out){
  if(out)*out=0;
  auto& c=*static_cast<I2c*>(context);auto& p=*c.port;
  if(!out || !p.available() || c.token || controller!=c.bus.controller || sda!=c.bus.sda || scl!=c.bus.scl || hz!=c.bus.frequency_hz)return false;
  if(!p.reserve(sda,&c))return false;
  if(!p.reserve(scl,&c)){p.unreserve(sda,&c);return false;}
  uint64_t token=p.token();
  if(!token || !p.hw_.i2cOpen(c.physical,sda,scl,hz)){
    if(!p.hw_.i2cClose(c.physical))p.poisoned_=true;else {p.unreserve(sda,&c);p.unreserve(scl,&c);}return false;
  }
  c.token=token;*out=token;return true;
}
bool Port::i2cTransfer(void* context,uint64_t token,uint8_t address,const uint8_t* tx,size_t tn,uint8_t* rx,size_t rn,uint32_t ms){
  auto& c=*static_cast<I2c*>(context);auto& p=*c.port;
  if(!p.available() || !token || c.token!=token || address<8 || address>119 || (!tn && !rn) || tn>512 || rn>512 || (tn && !tx) || (rn && !rx) || !ms || ms>1000)return false;
  if(p.transferring_)return false;
  p.transferring_=true;const bool ok=p.hw_.i2cTransfer(c.physical,address,tx,tn,rx,rn,ms);p.transferring_=false;return ok;
}
bool Port::i2cClose(void* context,uint64_t token){
  auto& c=*static_cast<I2c*>(context);auto& p=*c.port;if(!p.hw_.owner() || p.sleeping_ || p.sleepRetained_ || !token || token!=c.token || !p.hw_.i2cClose(c.physical))return false;
  p.unreserve(c.bus.sda,&c);p.unreserve(c.bus.scl,&c);c.token=0;return true;
}
bool Port::spiClaim(void* context,uint8_t sclk,uint8_t mosi,int8_t miso,uint8_t cs,uint64_t* out){
  return spiClaimImpl(context,sclk,mosi,miso,cs,out,false);
}
bool Port::spiClaimThreeWire(void* context,uint8_t sclk,uint8_t mosi,uint8_t cs,uint64_t* out){
  return spiClaimImpl(context,sclk,mosi,-1,cs,out,true);
}
bool Port::spiClaimQuad(void* context,uint8_t sclk,uint8_t d0,uint8_t d1,uint8_t d2,uint8_t d3,uint8_t cs,uint64_t* out){
  if(out)*out=0;
  auto& c=*static_cast<Spi*>(context);
  if(c.data2!=d2 || c.data3!=d3 || !c.port->hw_.spiOpenQuad || !c.port->hw_.spiTransferQuad)return false;
  return spiClaimImpl(context,sclk,d0,d1,cs,out,false,true);
}
bool Port::spiClaimImpl(void* context,uint8_t sclk,uint8_t mosi,int8_t miso,uint8_t cs,uint64_t* out,bool threeWire,bool quad){
  if(out)*out=0;
  auto& c=*static_cast<Spi*>(context);auto& p=*c.port;auto& bus=p.spiBuses_[c.physical-2];
  if(p.display_.token && p.display_.physical==c.physical)return false;
  if(!out || !p.available() || c.token || bus.closing || sclk!=c.bus.sclk || mosi!=c.bus.mosi || miso!=c.bus.miso || cs!=c.cs ||
     (quad!=(c.data2>=0 && c.data3>=0)) || (threeWire && !p.hw_.spiBeginThreeWire) || (bus.refs && (bus.instance!=c.bus.instance_id || bus.quad!=quad)) || !p.reserve(cs,&c))return false;
  uint64_t token=p.token();
  if(!token || !p.hw_.gpioOpen(cs,true,true,false)){if(!p.hw_.gpioClose(cs))p.poisoned_=true;else p.unreserve(cs,&c);return false;}
  if(!bus.refs){
    bool reserved=p.reserve(sclk,&bus) && p.reserve(mosi,&bus) && p.reserve(miso,&bus) &&
        (!quad || (p.reserve(c.data2,&bus) && p.reserve(c.data3,&bus)));
    if(!reserved || !(quad?p.hw_.spiOpenQuad(c.physical,sclk,mosi,miso,c.data2,c.data3):p.hw_.spiOpen(c.physical,sclk,mosi,miso))){
      if(reserved && !p.hw_.spiClose(c.physical))p.poisoned_=true;
      if(!p.poisoned_){p.unreserve(sclk,&bus);p.unreserve(mosi,&bus);p.unreserve(miso,&bus);if(quad){p.unreserve(c.data2,&bus);p.unreserve(c.data3,&bus);}}
      if(!p.hw_.gpioClose(cs))p.poisoned_=true;else p.unreserve(cs,&c);return false;
    }
    bus.instance=c.bus.instance_id;bus.quad=quad;
  }
  ++bus.refs;c.threeWire=threeWire;c.quad=quad;c.ready=false;c.closing=false;c.token=token;*out=token;return true;
}
bool Port::spiBegin(void* context,uint64_t token,uint32_t hz,uint8_t mode,uint32_t ms){
  auto& c=*static_cast<Spi*>(context);auto& p=*c.port;auto& bus=p.spiBuses_[c.physical-2];
  if(!p.available() || !token || c.token!=token || c.closing || bus.closing || bus.held || !hz || hz>c.bus.frequency_hz || mode!=c.bus.mode || !ms || ms>1000)return false;
  c.deadline=p.hw_.now()+ms;
  if(c.threeWire || c.quad){
    // Backend mode/pad changes are fallible. Retain the whole transaction
    // before entering it, so even a failed begin has an explicit end path.
    bus.held=&c;c.ready=false;
    c.ready=c.threeWire?p.hw_.spiBeginThreeWire(c.physical,c.cs,hz,mode,ms):p.hw_.spiBegin(c.physical,c.cs,hz,mode,ms);
    return c.ready;
  }
  if(!p.hw_.spiBegin(c.physical,c.cs,hz,mode,ms))return false;
  bus.held=&c;c.ready=true;return true;
}
bool Port::spiTransfer(void* context,uint64_t token,const uint8_t* tx,uint8_t* rx,size_t count){
  auto& c=*static_cast<Spi*>(context);auto& p=*c.port;auto& bus=p.spiBuses_[c.physical-2];
  uint64_t now=p.hw_.now();
  if(!p.available() || !token || c.token!=token || bus.held!=&c || !count || count>512 || now>=c.deadline)return false;
  if((c.threeWire || c.quad) && (!c.ready || bool(tx)==bool(rx)))return false;
  if(c.quad && (!tx || rx))return false;
  uint32_t remaining=uint32_t(c.deadline-now);
  if((c.threeWire || c.quad) && remaining>8)remaining=8;
  const bool result=p.hw_.spiTransfer(c.physical,tx,rx,count,remaining);
  if((c.threeWire || c.quad) && !result)c.ready=false;
  return result;
}
bool Port::spiTransferQuad(void* context,uint64_t token,const uint8_t* tx,size_t count){
  auto& c=*static_cast<Spi*>(context);auto& p=*c.port;auto& bus=p.spiBuses_[c.physical-2];
  const uint64_t now=p.hw_.now();
  if(!p.available() || !token || c.token!=token || !c.quad || !c.ready || bus.held!=&c ||
      !tx || !count || count>512 || now>=c.deadline)return false;
  uint32_t remaining=uint32_t(c.deadline-now);if(remaining>8)remaining=8;
  const bool result=p.hw_.spiTransferQuad(c.physical,tx,count,remaining);
  if(!result)c.ready=false;
  return result;
}
bool Port::spiTransferFrame(void* context,uint64_t token,const risc_spi_frame_v1* frame,const uint8_t* tx,size_t count){
  auto& c=*static_cast<Spi*>(context);auto& p=*c.port;auto& bus=p.spiBuses_[c.physical-2];
  const uint64_t now=p.hw_.now();
  if(!p.available() || !token || c.token!=token || !c.quad || !c.ready || bus.held!=&c ||
      !p.hw_.spiTransferFrame || !risc_spi_frame_valid(frame,count) || (count&&!tx) || now>=c.deadline)return false;
  uint32_t remaining=uint32_t(c.deadline-now);if(remaining>8)remaining=8;
  const bool result=p.hw_.spiTransferFrame(c.physical,frame,tx,count,remaining);
  if(!result)c.ready=false;
  return result;
}
bool Port::spiEnd(void* context,uint64_t token){
  auto& c=*static_cast<Spi*>(context);auto& p=*c.port;auto& bus=p.spiBuses_[c.physical-2];
  if(!p.hw_.owner() || p.sleeping_ || p.sleepRetained_ || !token || c.token!=token || bus.held!=&c)return false;
  uint64_t now=p.hw_.now();uint32_t remaining=now<c.deadline?uint32_t(c.deadline-now):0;
  if(c.threeWire || c.quad){c.ready=false;if(remaining>8)remaining=8;}
  if(!p.hw_.spiEnd(c.physical,c.cs,remaining))return false;
  bus.held=nullptr;c.deadline=0;c.ready=false;return true;
}
bool Port::spiRelease(void* context,uint64_t token){
  auto& c=*static_cast<Spi*>(context);auto& p=*c.port;auto& bus=p.spiBuses_[c.physical-2];
  if(!p.hw_.owner() || p.sleeping_ || p.sleepRetained_ || !token || c.token!=token || bus.held || (bus.closing && bus.closing!=&c))return false;
  if(c.threeWire || c.quad){c.closing=true;bus.closing=&c;}
  if(bus.refs==1 && !p.hw_.spiClose(c.physical))return false;
  if(!p.hw_.gpioClose(c.cs))return false;
  p.unreserve(c.cs,&c);
  if(--bus.refs==0){p.unreserve(c.bus.sclk,&bus);p.unreserve(c.bus.mosi,&bus);p.unreserve(c.bus.miso,&bus);if(c.quad){p.unreserve(c.data2,&bus);p.unreserve(c.data3,&bus);}bus.instance=0;bus.quad=false;}
  if(bus.closing==&c)bus.closing=nullptr;
  c.token=0;c.threeWire=false;c.quad=false;c.ready=false;c.closing=false;return true;
}
}
