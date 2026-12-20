#pragma once
#include "bootstrap/Runtime.h"
#include <GardenPlatformV1.h>
#include <RiscDisplayBackendV1.h>
#include <RiscSpiQuadV1.h>
#include <RiscI2sStandardV1.h>
#include <GardenRadioAsyncV1.h>
#include <RiscGpioSdmmcV1.h>
#include <TWatchPlatformV1.h>
#include <RiscHciControllerStatusV1.h>
#include <RiscPlatformClockWaitV1.h>
#include <RiscProviderSyncV1.h>
#include <RiscPsramCacheV1.h>
#include "runtime/workers/ResidentWorker.h"
#include "runtime/dma/DmaReservation.h"
#include "runtime/storage/StorageWorker.h"
#include <RiscStorageWorkerAdmissionV1.h>
#include <RiscHttpTimeV1.h>
#include <RiscHttpClientV2.h>
#include <RiscTimeSampleV1.h>
#include <RiscRadioIqResourceV1.h>
#include <RiscUsbPhyResourceV1.h>
#if RISC_NATIVE_ESP_IDF && defined(RISC_ENABLE_RADIO_IQ)
#include <esp_heap_caps.h>
#include <new>
#include <type_traits>
#endif
#ifndef RISC_NATIVE_STORAGE_CUSTODY
#define RISC_NATIVE_STORAGE_CUSTODY 0
#endif
namespace RiscCpu {
struct StorageWorkBackend {
 RiscStorage::Worker*mailbox;
 bool (*prepare)();bool (*isWorker)();void (*delayMs)(uint32_t);
 int32_t (*admitApplication)(const risc_storage_volume_api_v1*,const char*,uint32_t,const uint8_t*,uint32_t*)=nullptr;
 int32_t (*admitDriver)(const risc_storage_volume_api_v1*,const char*,uint32_t,const uint8_t*,uint32_t*)=nullptr;
 int32_t (*validateData)(const risc_storage_volume_api_v1*,const char*,uint32_t,const uint8_t*,uint32_t*)=nullptr;
};
// Lowest hardware boundary. Production uses ESP-IDF; host models emulate only
// pins, controllers and register/byte transfers, not driver/capability behavior.
struct DisplayBackend {
 bool (*accepts)(const risc_hardware_device_v1&,uint8_t);
 bool (*open)(const risc_hardware_device_v1&,uint8_t);
 bool (*row)(uint32_t,const uint16_t*,size_t);
 bool (*brightness)(uint8_t);
 bool (*close)();
};
struct Hardware {
  bool (*owner)(); uint64_t (*now)(); void (*sleep)(uint32_t);
  bool (*gpioOpen)(uint8_t,bool,bool,bool);
  bool (*gpioWrite)(uint8_t,bool); bool (*gpioRead)(uint8_t,bool*);
  bool (*gpioPwm)(uint8_t,uint32_t,uint16_t,uint16_t); bool (*gpioClose)(uint8_t);
  bool (*i2cOpen)(uint8_t,uint8_t,uint8_t,uint32_t);
  bool (*i2cTransfer)(uint8_t,uint8_t,const uint8_t*,size_t,uint8_t*,size_t,uint32_t);
  bool (*i2cClose)(uint8_t);
  bool (*spiOpen)(uint8_t,int16_t,int16_t,int16_t);
  bool (*spiBegin)(uint8_t,uint8_t,uint32_t,uint8_t,uint32_t);
  bool (*spiTransfer)(uint8_t,const uint8_t*,uint8_t*,size_t,uint32_t);
  bool (*spiEnd)(uint8_t,uint8_t,uint32_t); bool (*spiClose)(uint8_t);
  bool (*wakeValid)(uint8_t)=nullptr;
  bool (*wakeArm)(uint8_t,bool)=nullptr;
  bool (*lightSleep)(uint32_t*)=nullptr;
  bool (*wakeClear)(uint8_t)=nullptr;
  bool (*deepWakeValid)(uint8_t)=nullptr;
  bool (*deepReady)()=nullptr;
  bool (*deepWakeArm)(uint8_t,bool,bool)=nullptr;
  bool (*deepWakeClear)(uint8_t,bool)=nullptr;
  void (*deepSleep)()=nullptr;
  bool (*deepHold)(uint8_t,bool)=nullptr;
  bool (*timerArm)(uint32_t)=nullptr;
  bool (*timerClear)()=nullptr;
  // Additive standard signed16 stereo TX; buffers are copied before return.
  bool (*i2sOpen)(uint8_t,uint8_t,uint8_t,uint8_t,uint32_t)=nullptr;
  bool (*i2sWrite)(uint8_t,const int16_t*,size_t,size_t*,uint32_t)=nullptr;
  bool (*i2sClose)(uint8_t)=nullptr;
  // Exclusive station radio, lazily initialized by join/scan. No credentials
  // may persist outside RAM; leave must prove all native activity is stopped.
  bool (*radioJoin)(const char*,const char*)=nullptr;
  bool (*radioState)(uint8_t*,int8_t*)=nullptr;
  bool (*radioLeave)()=nullptr;
  bool (*radioAddresses)(uint8_t*,uint8_t*)=nullptr;
  bool (*radioScanStart)()=nullptr;
  bool (*radioScanPoll)(garden_radio_scan_result_v1*)=nullptr;
  bool (*radioScanCancel)()=nullptr;
  bool (*radioIdle)()=nullptr;
  // Additive mono signed16 PDM RX. Existing TX callback/order stays unchanged.
  bool (*i2sOpenRx)(uint8_t,uint8_t,uint8_t,uint32_t)=nullptr;
  bool (*i2sRead)(uint8_t,int16_t*,size_t,size_t*,uint32_t)=nullptr;
  const risc_http_client_v1* httpClient=nullptr;
  const risc_http_client_v2* httpClientV2=nullptr;
  bool (*httpIdle)()=nullptr;
  bool (*httpSafe)()=nullptr;
  // Generic native mutation exclusion; healthy activity need not revoke KV.
  bool (*maintenanceIdle)()=nullptr;
  // Generic atomic RTC input set: masks contain only validated owned inputs.
  bool (*deepWakeSetValid)(uint64_t,uint64_t)=nullptr;
  bool (*deepWakeSetArm)(uint64_t,uint64_t,uint64_t)=nullptr;
  bool (*deepWakeSetClear)(uint64_t,uint64_t,uint64_t)=nullptr;
  // Explicit integrated BLE controller lifecycle. No host stack or credentials.
  bool (*hciOpen)()=nullptr;
  bool (*hciSend)(uint8_t,const uint8_t*,size_t,uint32_t)=nullptr;
  bool (*hciReceive)(uint8_t*,uint8_t*,size_t,size_t*,uint32_t)=nullptr;
  bool (*hciClose)()=nullptr;
  bool (*hciIdle)()=nullptr;
  bool (*hciSafe)()=nullptr;
  // Opt-in IQ lifecycle: prove parked state, calibrate native PHY before
  // granting raw modem access, then disable PHY after the driver restores it.
  bool (*radioIqReady)()=nullptr;
  bool (*radioIqPrepare)()=nullptr;
  bool (*radioIqCleanup)()=nullptr;
  bool (*radioIqWorkerStart)(uint32_t,risc_radio_iq_tick_v1,void*)=nullptr;
  bool (*radioIqWorkerStop)()=nullptr;
  uint64_t (*radioIqNowUs)()=nullptr;
  int32_t (*realtimeRead)(risc_realtime_snapshot_v1*)=nullptr;
  int32_t (*realtimeSeed)(int64_t,uint32_t)=nullptr; // separately brokered authority
  // Optional explicit shared-MOSI half-duplex mode. On attempted begin failure,
  // spiEnd must remain available to prove cleanup before the claim can release.
  bool (*spiBeginThreeWire)(uint8_t,uint8_t,uint32_t,uint8_t,uint32_t)=nullptr;
  // Optional exclusive internal USB PHY handoff; no USB protocol/SD logic.
  bool (*usbPhyIdle)()=nullptr;
  bool (*usbPhySuspend)()=nullptr;
  bool (*usbPhyResume)()=nullptr;
  // Optional hardware-backed native one-bit SD; no filesystem or board policy.
  bool (*sdmmcOpen)(uint8_t,uint8_t,uint8_t,uint32_t,risc_sdmmc_card_info_v1*)=nullptr;
  bool (*sdmmcRead)(uint64_t,uint32_t,void*)=nullptr;
  bool (*sdmmcWrite)(uint64_t,uint32_t,const void*)=nullptr;
  bool (*sdmmcSync)()=nullptr;
  bool (*sdmmcClose)()=nullptr;
  const RiscBoot::TcpListenerBackend* tcpListener=nullptr; // explicit native opt-in
  const risc_native_radio_async_v1* radioAsync=nullptr; // additive, native-owned lifecycle
  bool (*radioAsyncPrepare)()=nullptr; // owner bind, before exposing admission
  const StorageWorkBackend* storageWork=nullptr; // explicit scoped storage worker opt-in
  const RiscBoot::EntropyBackend* entropy=nullptr; // explicit native opt-in
  bool (*schedulerWait)(uint32_t)=nullptr; // owner-only, bounded, scheduler only
  // Additive raw quad write transport; no controller command knowledge.
  bool (*spiOpenQuad)(uint8_t,int16_t,int16_t,int16_t,int16_t,int16_t)=nullptr;
  bool (*spiTransferQuad)(uint8_t,const uint8_t*,size_t,uint32_t)=nullptr;
  bool (*spiTransferFrame)(uint8_t,const risc_spi_frame_v1*,const uint8_t*,size_t,uint32_t)=nullptr;
  bool (*i2sStandardOpen)(const risc_hw_i2s_standard_v1&,uint8_t,uint32_t)=nullptr;
  // Optional native-only deep-entry preparation transaction. Install both or
  // neither. prepare may refuse before terminal entry; cancel must undo every
  // attempted preparation, including a partial refusal. No app ABI changes.
  // Successful terminal entry and an unexpected terminal return never cancel.
  bool (*deepPrepare)()=nullptr;
  bool (*deepCancel)()=nullptr;
  const DisplayBackend* displayBackend=nullptr;
  RiscWorkers::ResidentWorker* residentWorker=nullptr; // native, explicitly selected per device
  // Selected board policy over the already validated device descriptor. No
  // implicit route authority follows from requesting the capability.
  uint32_t (*dmaRoutes)(const risc_hardware_device_v1&)=nullptr;
  RiscDma::Reservation* dmaReservation=nullptr; // explicitly selected device-scoped SDK authority
  const risc_psram_cache_v1* psramCache=nullptr; // explicit qualified native config only

  const risc_time_sample_api_v1* timeSample=nullptr;
  bool (*timeSampleIdle)()=nullptr;
  bool (*timeSampleSafe)()=nullptr;
};
// Compiled-in custody seam only. No SDK export, application grant or default
// selection. Hooks run only on the native owner and must outlive attachment.
struct NativeStorageCustody {
 void* context;
 bool (*sync)(void*,uint64_t);
 bool (*submit)(void*,uint64_t,const void*,uint32_t);
 void (*submitted)(void*,uint64_t,int32_t,uint64_t);
 bool (*collect)(void*,uint64_t,uint64_t);
 bool (*cancel)(void*,uint64_t,uint64_t);
 bool (*releasable)(void*);
};
class Port final {
 public:
  // A device sync table consumes a distinct Runtime platform registration.
  // Explicit provider counts above the old ceiling must not reserve impossible
  // physical tables merely because software-only provider rows were added.
  // Preserve every existing <=40 layout.
  static constexpr size_t SyncCapacity = RuntimeProviders::GraphV2::kMaxModules>40 &&
      RISC_PLATFORM_CAPACITY<RuntimeProviders::GraphV2::kMaxModules ?
      RISC_PLATFORM_CAPACITY : RuntimeProviders::GraphV2::kMaxModules;
  explicit Port(Hardware hardware):hw_(hardware){}
  Port(const Port&)=delete; Port& operator=(const Port&)=delete;
  bool bind(RiscBoot::Runtime&);
  const Hardware& bootstrapHardware() const {return hw_;} // compiled-in boot owner only
  bool quiescent() const;
  // Ordinary live provider claims may survive app handoff. Poison, sleep entry
  // or retained output holds may not outlive the invocation that owns policy.
  bool appExitSafe() const;
  // Hardware/transport drain only. A bank owner may request its narrowly
  // authorized restart while its own durable-selection state retains exit.
  bool restartResourcesSafe() const;
  // Healthy I2S/station/scan activity blocks exit but does not revoke provider KV.
  // Actual native cleanup failure retains the existing storage safety barrier.
  bool providerStorageSafe() const;
  bool radioSharedReady() const;
 #if RISC_NATIVE_STORAGE_CUSTODY
  enum class NativeStorageState {Context,Busy,Healthy,Unavailable,Retained};
  bool nativeStorageAttach(uint64_t,const NativeStorageCustody&,uint64_t*,uint64_t*);
  bool nativeStorageAttachCheckedWarm(uint64_t,const risc_storage_volume_api_v1*,const NativeStorageCustody&,uint64_t*,uint64_t*);
  bool nativeStorageDetach(uint64_t);
  bool nativeStorageHeld(uint64_t) const;
  bool nativeStorageFresh(uint64_t) const;
  bool nativeStorageIdle(uint64_t) const;
  NativeStorageState nativeStorageSnapshot(uint64_t,uint64_t*) const;
  bool nativeStorageOwner() const {return hw_.owner && hw_.owner();}
  bool nativeStorageBoundTo(const RiscBoot::Runtime&r) const {return nativeStorageOwner()&&bound_&&runtime_==&r;}
  bool nativeStorageAttached() const; // out-of-line native/host layout boundary
  // App/UI continuation only during externally verified healthy settings
  // discovery/maintenance. Global shutdown/restart and raw storage keep barriers.
  bool nativeDiscoveryProviderSafe() const;
  bool nativeDiscoveryAppExitSafe() const;
 #endif
 private:
#if RISC_NATIVE_SETTINGS_LIFECYCLE
  bool nativeDiscoveryBusy() const;
#endif
  const RiscBoot::Runtime* runtime_=nullptr;
  // Native IQ targets reserve a fixed internal bank. Allocate only the rows
  // selected by the validated graph, still in internal SRAM. Entries never
  // move after publication and follow the Port's retained-custody lifetime.
  template<class T,size_t Limit> class ScopeTable {
#if RISC_NATIVE_ESP_IDF && defined(RISC_ENABLE_RADIO_IQ)
    T* rows_=nullptr;
    size_t capacity_=0;
   public:
    ScopeTable()=default;
    ScopeTable(const ScopeTable&)=delete;
    ScopeTable& operator=(const ScopeTable&)=delete;
    ~ScopeTable(){if(rows_)heap_caps_free(rows_);}
    bool prepare(size_t count){
      static_assert(std::is_trivially_destructible<T>::value,"Scope rows cannot own external resources");
      static_assert(Limit<=SIZE_MAX/sizeof(T),"Scope allocation overflow");
      if(rows_ || count>Limit)return false;
      if(!count)return true;
      void* storage=heap_caps_aligned_alloc(alignof(T),count*sizeof(T),MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
      if(!storage)return false;
      rows_=new(storage) T[count]();
      capacity_=count;
      return true;
    }
#else
    T rows_[Limit]{};
    static constexpr size_t capacity_=Limit;
   public:
#endif
    size_t capacity()const{return capacity_;}
    T& operator[](size_t i){return rows_[i];}
    const T& operator[](size_t i)const{return rows_[i];}
    T* begin(){return rows_;}
    const T* begin()const{return rows_;}
    T* end(){return capacity_?rows_+capacity_:rows_;}
    const T* end()const{return capacity_?rows_+capacity_:rows_;}
  };
  struct WorkerScope {Port*port=nullptr;uint64_t instance=0;risc_resident_worker_api_v1 api{};};
  ScopeTable<WorkerScope,RuntimeProviders::GraphV2::kMaxModules> workers_;
  size_t workerCount_=0;
  struct DmaScope {Port*port=nullptr;uint64_t instance=0;uint32_t routes=0;risc_dma_reservation_api_v1 api{};};
  ScopeTable<DmaScope,RuntimeProviders::GraphV2::kMaxModules> dmas_;
  size_t dmaCount_=0;
  bool dmaIdle()const{return !hw_.dmaReservation||hw_.dmaReservation->idle();}
  bool residentWorkerIdle()const{return !hw_.residentWorker||hw_.residentWorker->idle();}
  struct Sync {
    Port* port=nullptr; uint64_t instance=0;
 #if RISC_NATIVE_STORAGE_CUSTODY
    uint64_t ownerCalls=0;
 #endif
    struct Lock { uint64_t token=0; bool held=false; } locks[RISC_PROVIDER_SYNC_MAX_LOCKS]{};
    risc_provider_sync_api_v1 api{};
  };
  ScopeTable<Sync,SyncCapacity> syncs_;
  struct Gpio { Port* port=nullptr; uint64_t instance=0,input=0,output=0,pullup=0; risc_gpio_sdmmc_api_v1 api{}; } gpios_[16];
  struct StorageWork {Gpio*gpio=nullptr;risc_storage_work_scope_v1 scope{};
 #if RISC_NATIVE_STORAGE_CUSTODY
    uint64_t serial=0,bindOwnerCalls=0;uint32_t bindings=0;bool submitted=false,touched=false;
 #endif
    risc_storage_work_io_v1 io{};risc_storage_worker_admission_v3 api{};uint64_t sectors=0;bool opened=false,fault=false,powerClaimed=false;} storageWork_;
  bool storageWorkBusy()const {return hw_.storageWork&&hw_.storageWork->mailbox&&!hw_.storageWork->mailbox->idle();}
 #if RISC_NATIVE_STORAGE_CUSTODY
  NativeStorageCustody nativeStorageCustody_{};
  uint64_t nativeStorageLease_=0,storageScopeSerial_=0,storageTransportSerial_=0;
  bool nativeStoragePinned() const {return nativeStorageLease_!=0;}
  Sync* storageSync(uint64_t);
  const Sync* storageSync(uint64_t) const;
  bool nativeStorageAttachImpl(uint64_t,const NativeStorageCustody&,uint64_t*,uint64_t*,bool);
  bool transportChanged();
 #else
  bool nativeStoragePinned() const {return false;}
  bool transportChanged(){return true;}
 #endif
  bool storageLifecycleBusy() const {return nativeStoragePinned() || storageWorkBusy();}
  bool configureStorageWork(Gpio&);
  static bool workIoAllowed(void*);
  static int32_t workClaim(void*,const risc_storage_work_scope_v1*);
  static int32_t workRelease(void*);
  static int32_t workBind(void*,risc_storage_work_execute_v1,void*);
  static int32_t workSubmit(void*,const void*,uint32_t,uint64_t*);
  static int32_t workCollect(void*,uint64_t,void*,uint32_t,uint32_t*,int32_t*);
  static int32_t workCancel(void*,uint64_t);
  static int32_t workUnbind(void*);
  struct Sdmmc { Gpio* owner=nullptr; uint64_t token=0,sectors=0; uint8_t clk=0,cmd=0,dat0=0; bool closing=false; } sdmmc_;
  struct I2c { Port* port=nullptr; risc_hw_bus_v1 bus{}; uint8_t physical=0; uint64_t token=0; twatch_i2c_controller_v1 api{}; } i2cs_[2];
  struct Spi { Port* port=nullptr; risc_hw_bus_v1 bus{}; uint8_t physical=0,cs=0; uint64_t token=0,deadline=0; bool threeWire=false,quad=false,ready=false,closing=false; int16_t data2=-1,data3=-1; risc_spi_quad_v1 api{}; } spis_[8];
  struct Display { Port* port=nullptr; const RiscBoot::Board::Device* device=nullptr;
    uint8_t physical=0;uint64_t token=0;bool closing=false;risc_display_backend_v1 api{};
  } display_;
  static bool displayOpen(void*,uint64_t*);
  static bool displayRow(void*,uint64_t,uint32_t,const uint16_t*,size_t);
  static bool displayBrightness(void*,uint64_t,uint8_t);
  static bool displayClose(void*,uint64_t);
  struct SpiBus { uint64_t instance=0; unsigned refs=0; bool quad=false; Spi* held=nullptr; Spi* closing=nullptr; } spiBuses_[2];
  struct I2s { Port* port=nullptr; tw_hw_audio_v1 config{}; uint64_t token=0; bool closing=false; twatch_i2s_controller_v1 api{}; bool standard=false;uint8_t directions=0;risc_hw_i2s_standard_v1 wire{};risc_i2s_standard_api_v1 standardApi{}; } i2ss_[2];
  struct Radio { Port* port=nullptr; risc_hw_radio_v1 config{}; uint64_t token=0;
    bool active=false,closing=false,scanning=false,asyncUnavailable=false; uint32_t operation=0,completed=0,suspendedOperation=0,serviceLease=0,nextServiceLease=0; garden_radio_async_v1 api{}; } radios_[1];
  struct Hci { Port* port=nullptr; uint64_t token=0; bool closing=false; risc_hci_controller_status_v1 api{}; } hci_;
  struct RadioIq { Port* port=nullptr; uint64_t token=0; bool closing=false,worker=false; risc_radio_iq_worker_resource_v1 api{}; } iq_;
  struct UsbPhy { Port* port=nullptr; uint64_t token=0; bool closing=false; risc_usb_phy_resource_api_v1 api{}; } usb_;
  struct Pin { const void* owner=nullptr; uint64_t token=0; bool output=false,pullup=false,held=false,pwm=false,wakeHigh=false; uint8_t wakeModes=0; bool retiredHeld=false; } pins_[49];
  // Pin-index hints only, never authority. Collisions/stale hints are checked
  // against the current full token and scope before any read/write. Zero is empty.
  uint8_t gpioWritePins_[64]{};
  Hardware hw_; uint64_t serial_=0; bool bound_=false,poisoned_=false,sleeping_=false,sleepRetained_=false,transferring_=false;
 #if RISC_NATIVE_STORAGE_CUSTODY
  bool nativeStorageAttaching_=false;
 #endif
  size_t syncCount_=0,gpioCount_=0,i2cCount_=0,spiCount_=0,i2sCount_=0,radioCount_=0,hciCount_=0,iqCount_=0;
  risc_platform_clock_wait_v1 clock_{};
  risc_realtime_control_api_v1 realtime_{};
  risc_http_client_time_v1 http_{};
  risc_http_client_v2 httpV2_{};
  RiscBoot::EntropyBackend entropy_{};
  static int32_t entropyFill(void*,uint64_t,void*,uint32_t);
  bool entropyIdle(uint64_t owner=0) const;
  bool entropySafe() const;
  RiscBoot::TcpListenerBackend tcp_{};
  static int32_t tcpConnect(void*,uint64_t,const risc_tcp_listen_v1*,uint64_t*);
  static int32_t udpBind(void*,uint64_t,const risc_tcp_listen_v1*,uint64_t*);
  static int32_t udpReceive(void*,uint64_t,uint64_t,void*,uint32_t,uint32_t*,risc_tcp_listen_v1*);
  static int32_t udpSend(void*,uint64_t,uint64_t,const void*,uint32_t,const risc_tcp_listen_v1*);
  static int32_t tcpConnected(void*,uint64_t,uint64_t);
  static int32_t tcpListen(void*,uint64_t,const risc_tcp_listen_v1*,uint64_t*);
  static int32_t tcpAccept(void*,uint64_t,uint64_t,uint64_t*);
  static int32_t tcpRead(void*,uint64_t,uint64_t,void*,uint32_t,uint32_t*);
  static int32_t tcpWrite(void*,uint64_t,uint64_t,const void*,uint32_t,uint32_t*);
  static int32_t tcpClose(void*,uint64_t,uint64_t);
  bool tcpIdle(uint64_t owner=0) const;
  bool tcpSafe() const;
  bool available() const { return hw_.owner && hw_.owner() && !poisoned_ && !sleeping_; }
  uint64_t token(){return serial_==UINT64_MAX?0:++serial_;}
  bool reserve(int16_t,const void*); void unreserve(int16_t,const void*);
  bool gpioScope(const RiscBoot::Runtime&,const RiscBoot::Board::Device&,Gpio&);
  static bool sdmmcOpen(void*,uint8_t,uint8_t,uint8_t,uint32_t,uint64_t*,risc_sdmmc_card_info_v1*);
  static bool sdmmcTransfer(void*,uint64_t,uint64_t,uint32_t,void*,const void*);
  static bool sdmmcRead(void*,uint64_t,uint64_t,uint32_t,void*);
  static bool sdmmcWrite(void*,uint64_t,uint64_t,uint32_t,const void*);
  static bool sdmmcSync(void*,uint64_t);
  static bool sdmmcRelease(void*,uint64_t);
  static bool usbPhyOwner(void*);
  static bool usbPhyClaim(void*,uint64_t*);
  static bool usbPhyRelease(void*,uint64_t);
  static bool syncOwner(void*);
  static bool syncCreate(void*,uint64_t*);
  static bool syncTryLock(void*,uint64_t);
  static bool syncUnlock(void*,uint64_t);
  static bool syncDestroy(void*,uint64_t);
  static bool gpioClaim(void*,uint8_t,bool,bool,bool,uint64_t*);
  static bool gpioWrite(void*,uint64_t,bool); static bool gpioRead(void*,uint64_t,bool*);
  static bool gpioPwm(void*,uint64_t,uint32_t,uint16_t,uint16_t);
  static int32_t gpioLightSleep(void*,uint64_t,bool,risc_light_sleep_result_v1*);
  static int32_t gpioDeepSleep(void*,uint64_t,bool);
  static int32_t gpioDeepSleepHold(void*,uint64_t,bool);
  static int32_t gpioLightSleepFor(void*,uint64_t,bool,uint32_t,risc_light_sleep_result_v1*);
  static int32_t gpioDeepSleepFor(void*,uint64_t,bool,uint32_t);
  static int32_t lightSleepImpl(void*,uint64_t,bool,uint32_t,risc_light_sleep_result_v1*);
  static int32_t deepSleepImpl(void*,uint64_t,bool,uint32_t);
  static int32_t gpioWakeSource(void*,uint64_t,bool,uint32_t);
  static int32_t gpioLightSleepSet(void*,uint64_t,bool,uint32_t,risc_light_sleep_result_v1*);
  static int32_t gpioDeepSleepSet(void*,uint64_t,bool,uint32_t);
  static int32_t sleepSetImpl(void*,uint64_t,bool,uint32_t,bool,risc_light_sleep_result_v1*);
  static bool gpioRetireHeldOutput(void*,uint64_t);
  static bool gpioReadRetiredOutput(void*,uint8_t,bool*);
  static bool gpioRelease(void*,uint64_t); static bool waveform(void*,uint64_t,const uint32_t*,size_t){return false;}
  static bool i2cOpen(void*,uint8_t,uint8_t,uint8_t,uint32_t,uint64_t*);
  static bool i2cTransfer(void*,uint64_t,uint8_t,const uint8_t*,size_t,uint8_t*,size_t,uint32_t);
  static bool i2cClose(void*,uint64_t);
  static bool spiClaim(void*,uint8_t,uint8_t,int8_t,uint8_t,uint64_t*);
  static bool spiClaimThreeWire(void*,uint8_t,uint8_t,uint8_t,uint64_t*);
  static bool spiClaimImpl(void*,uint8_t,uint8_t,int8_t,uint8_t,uint64_t*,bool,bool=false);
  static bool spiClaimQuad(void*,uint8_t,uint8_t,uint8_t,uint8_t,uint8_t,uint8_t,uint64_t*);
  static bool spiTransferQuad(void*,uint64_t,const uint8_t*,size_t);
  static bool spiTransferFrame(void*,uint64_t,const risc_spi_frame_v1*,const uint8_t*,size_t);
  static bool spiBegin(void*,uint64_t,uint32_t,uint8_t,uint32_t);
  static bool spiTransfer(void*,uint64_t,const uint8_t*,uint8_t*,size_t);
  static bool spiEnd(void*,uint64_t); static bool spiRelease(void*,uint64_t);
  static bool i2sStandardOpen(void*,uint8_t,uint32_t,uint64_t*);
  static bool i2sOpen(void*,uint8_t,bool,uint8_t,int8_t,uint8_t,uint32_t,uint8_t,uint64_t*);
  static bool i2sWrite(void*,uint64_t,const int16_t*,size_t,size_t*,uint32_t);
  static bool i2sRead(void*,uint64_t,int16_t*,size_t,size_t*,uint32_t);
  static bool i2sClose(void*,uint64_t);
  static bool hciOpen(void*,uint32_t,uint64_t*);
  static bool hciSend(void*,uint64_t,uint8_t,const uint8_t*,size_t,uint32_t);
  static bool hciReceive(void*,uint64_t,uint8_t*,uint8_t*,size_t,size_t*,uint32_t);
  static bool hciClose(void*,uint64_t);
  static bool hciStatus(void*,uint64_t,uint8_t*);
  static bool radioIqClaim(void*,uint64_t*);
  static bool radioIqRelease(void*,uint64_t);
  static bool radioIqWorkerStart(void*,uint64_t,uint32_t,risc_radio_iq_tick_v1,void*);
  static bool radioIqWorkerStop(void*,uint64_t);
  static uint64_t radioIqNowUs(void*);
  static bool radioClaim(void*,uint64_t*);
  static int32_t radioAsyncBegin(void*,uint64_t,const risc_radio_request_v1*,uint32_t*);
  static int32_t radioAsyncPoll(void*,uint64_t,uint32_t,risc_radio_progress_v1*);
  static int32_t radioAsyncCancel(void*,uint64_t,uint32_t);
  static int32_t radioServiceBegin(void*,uint64_t,uint32_t*);
  static int32_t radioServiceEnd(void*,uint64_t,uint32_t);
  static bool radioJoin(void*,uint64_t,const char*,const char*);
  static bool radioState(void*,uint64_t,uint8_t*,int8_t*);
  static bool radioLeave(void*,uint64_t);
  static bool radioRelease(void*,uint64_t);
  static bool radioStartAp(void*,uint64_t,const char*,const char*,const uint8_t*,const uint8_t*,const uint8_t*){return false;}
  static bool radioStopAp(void*,uint64_t);
  static bool radioAddresses(void*,uint64_t,uint8_t*,uint8_t*);
  static bool radioScanStart(void*,uint64_t);
  static bool radioScanPoll(void*,uint64_t,garden_radio_scan_result_v1*);
  static bool radioScanCancel(void*,uint64_t);
  static int32_t httpOpenV2(void*,const risc_http_request_v2*,uint64_t*);
  static int32_t httpAdvanceV2(void*,uint64_t);
  static int32_t httpReadV2(void*,uint64_t,void*,uint32_t,uint32_t*);
  static int32_t httpInfoV2(void*,uint64_t,risc_http_response_v2*);
  static int32_t httpCloseV2(void*,uint64_t);
  static int32_t timeSampleOpen(void*,const risc_time_sample_request_v1*,uint64_t*);
  static int32_t timeSampleStep(void*,uint64_t,risc_time_sample_v1*);
  static int32_t timeSampleClose(void*,uint64_t);
  risc_time_sample_api_v1 timeSample_{};
  static int32_t httpOpen(void*,const risc_http_request_v1*,uint64_t*);
  static int32_t httpOpenWithTime(void*,const risc_http_request_v1*,const char*,uint64_t*);
  static int32_t httpRead(void*,uint64_t,void*,uint32_t,uint32_t*);
  static int32_t httpInfo(void*,uint64_t,risc_http_response_v1*);
  static int32_t httpClose(void*,uint64_t);
  static bool idleClocks(void*,uint64_t,uint32_t,uint16_t){return false;}
};
Hardware nativeHardware(bool (*owner)());
}
