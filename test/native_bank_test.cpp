// Execute the real native bank adapter against fake flash/IDF I/O. Format/hash,
// marker, partition admission and boot-state logic remain production code.
#include <cstdio>
static int nativeClose(FILE*);
static FILE* nativeOpen(const char*,const char*);
#define fopen nativeOpen
#define fclose nativeClose
#ifndef RISC_NATIVE_BANK_SOURCE
#define RISC_NATIVE_BANK_SOURCE "ports/esp32s3/NativeBankStore.cpp"
#endif
#include RISC_NATIVE_BANK_SOURCE
#include "ports/esp32s3/NativeBootstrap.cpp"
#undef fclose
#undef fopen
// Metadata admission may inspect checkpoint availability but never boots or
// consumes this detached host RTC model.
namespace RiscCpu { namespace NativeRetainedWake {
RiscRetainedWake::Store* backend(){static RiscRetainedWake::Image image{};static RiscRetainedWake::Store store(image);return &store;}
}}
#include <cassert>
#include <fstream>
#include <iostream>
#include <vector>
#include <filesystem>
#include <map>
#include <memory>
#include <esp_flash.h>
static bool diagnosticSourceAvailable=true;
static unsigned diagnosticSourceLookups=0,diagnosticSourceReads=0;
#if RISC_NATIVE_DIAGNOSTIC_OBSERVER
namespace RiscDiagnostics {
// Binding test double only. Production source copying/owner guards are covered
// by native_diagnostic_observer_test and diagnostic_source_binding_test.
const risc_diagnostic_source_api_v1* nativeSource(){
 ++diagnosticSourceLookups;
 static const risc_diagnostic_source_api_v1 source={1,sizeof(source),nullptr,
  [](void*,uint32_t,char*,uint32_t,uint32_t*,uint64_t*,uint32_t*)->int32_t{++diagnosticSourceReads;assert(false);return -1;}};
 return diagnosticSourceAvailable?&source:nullptr;
}
}
#endif
static const char* unavailableImport=nullptr;
#ifdef RISC_NATIVE_BANK_PROVIDER_TEST
// Resolver availability is the native I/O boundary in this adapter harness.
// The separate scoped-loader suite exercises the real target resolver table.
#if RISC_NATIVE_ESP_IDF
// This bank fixture selects ABI 2. Its resolver has no worker ABI 5
// implementations. Do not alias the ABI 2 import set into a worker policy.
extern "C" bool esp_elf_privileged_selected_import_supported_with_diagnostics_v5(
    const char*,uint32_t){return false;}
extern "C" bool esp_elf_privileged_selected_import_supported_with_diagnostics_v2(
#else
extern "C" bool esp_elf_privileged_selected_import_supported_with_diagnostics_v1(
#endif
const char* name,uint32_t diagnosticAbi){
  if(diagnosticAbi>1)return false;
  if(name && (!strcmp(name,"printf") || !strcmp(name,"puts") || !strcmp(name,"putchar")))
    return diagnosticAbi==1 && (!unavailableImport || strcmp(name,unavailableImport));
 return name && (!unavailableImport || strcmp(name,unavailableImport)) &&
   (RiscBankStore::allowedImport(name) || !strcmp(name,"xTaskGetTickCount") || !strcmp(name,"vTaskDelay"));
}
#endif
static bool modelProvisionFiles=false;
static FILE* nativeOpen(const char* path,const char* mode){return std::fopen(path,mode);}
static bool failAdmissionClose=false,failNextNativeClose=false;
static unsigned failedAdmissionCloses=0;
static int nativeClose(FILE* file){
 const int result=std::fclose(file);
 if(failNextNativeClose){failNextNativeClose=false;++failedAdmissionCloses;return EOF;}
 if(failAdmissionClose && RiscBankStore::candidateCpu){failAdmissionClose=false;++failedAdmissionCloses;return EOF;}
 return result;
}
static std::string modelStageRoot;
extern "C" uintptr_t elf_find_sym_default(const char* name){return unavailableImport && !strcmp(name,unavailableImport)?0:1;}
static std::vector<uint8_t> flash(0x1000000,0xff);
static uint32_t ticks=1,active=0,imageSize=8192,writes=0,rollbacks=0,confirms=0,restarts=0,delayScale=1,delays=0,unsafeAfterDelay=0;
static bool mountFailure=false,unmountFailure=false,writeFailure=false;
static bool compactReadFailure=false;
static unsigned compactMountCalls=0;
static bool ownerEnabled=true,rollbackPossible=true,operationEnabled=true,restartEnabled=true,selectFailure=false;
static esp_ota_img_states_t otaState=ESP_OTA_IMG_PENDING_VERIFY;
static bool rejectedCandidate=false,attemptReadFailure=false;
static unsigned attemptWriteFault=0,selectorCalls=0;
static size_t nativeFlashReads=0,nativeFlashBytes=0,nativePartitionReads=0,nativePartitionBytes=0;
static size_t nativeFirmwareScanReads=0,nativeFirmwareScanBytes=0;
static unsigned nativeImageVerifications=0,nativeImageDescriptions=0;
static esp_partition_t table[]={
 {ESP_PARTITION_TYPE_APP,ESP_PARTITION_SUBTYPE_APP_OTA_0,0x10000,RiscUpdate::FirmwareBytes,"app0",false},
 {ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_SPIFFS,RiscUpdate::StoreOffset[0],RiscUpdate::StoreBytes,"bootfs0",false},
 {ESP_PARTITION_TYPE_APP,esp_partition_subtype_t(17),RiscUpdate::FirmwareOffset[1],RiscUpdate::FirmwareBytes,"app1",false},
 {ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_SPIFFS,RiscUpdate::StoreOffset[1],RiscUpdate::StoreBytes,"bootfs1",false},
 {ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_OTA,0xff0000,0x2000,"otadata",false},
 {ESP_PARTITION_TYPE_DATA,esp_partition_subtype_t(0x40),0xff2000,0x2000,"bank_state",false},
 {ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_NVS,0x9000,0x6000,"nvs",false}
#ifdef RISC_PAIRED_APP_DATA
 ,{ESP_PARTITION_TYPE_DATA,esp_partition_subtype_t(0x41),0x270000,0x80000,"appdata",false}
#endif
 };
FakeEsp ESP;esp_flash_t chip;esp_flash_t* esp_flash_default_chip=&chip;
uint32_t FakeEsp::getFlashChipSize()const{return flash.size();}
void FakeEsp::restart(){++restarts;}
uint32_t millis(){return ticks;}
void vTaskDelay(unsigned n){ticks+=n*delayScale;if(++delays==unsafeAfterDelay)operationEnabled=false;}
unsigned uxTaskGetStackHighWaterMark(void* task){assert(!task);return 1537;}
esp_err_t esp_flash_read(esp_flash_t*,void* out,uint32_t off,uint32_t n){++nativeFlashReads;nativeFlashBytes+=n;if(off+n>flash.size())return -1;memcpy(out,flash.data()+off,n);return 0;}
const esp_partition_t* esp_partition_find_first(esp_partition_type_t t,esp_partition_subtype_t st,const char* label){for(auto& p:table)if(p.type==t && p.subtype==st && !strcmp(label,p.label))return &p;return nullptr;}
esp_err_t esp_partition_read(const esp_partition_t* p,size_t off,void* out,size_t n){
 ++nativePartitionReads;nativePartitionBytes+=n;
 if(p && p->type==ESP_PARTITION_TYPE_APP && nativeImageVerifications){++nativeFirmwareScanReads;nativeFirmwareScanBytes+=n;}
 if(!p || off+n>p->size)return -1;
 if(compactReadFailure&&!strcmp(p->label,"bootfs1"))return -1;
 if(attemptReadFailure&&!strcmp(p->label,"bank_state")&&off==4096+RiscUpdate::AttemptOffset)return -1;
 memcpy(out,flash.data()+p->address+off,n);return 0;
}
esp_err_t esp_partition_write(const esp_partition_t* p,size_t off,const void* in,size_t n){if(!p || off+n>p->size)return -1;++writes;
 if(attemptWriteFault&&!strcmp(p->label,"bank_state")&&off==4096+RiscUpdate::AttemptOffset){
   if(attemptWriteFault==1)return -1;
   if(attemptWriteFault==2){memcpy(flash.data()+p->address+off,in,n/2);return -1;}
   memcpy(flash.data()+p->address+off,in,n);flash[p->address+off+12]^=1;return 0;
 }
 memcpy(flash.data()+p->address+off,in,n);return writeFailure?-1:0;}
esp_err_t esp_partition_erase_range(const esp_partition_t* p,size_t off,size_t n){if(!p || off+n>p->size)return -1;++writes;memset(flash.data()+p->address+off,0xff,n);return 0;}
const esp_partition_t* esp_ota_get_running_partition(){return &table[active*2];}
esp_err_t esp_ota_get_state_partition(const esp_partition_t* p,esp_ota_img_states_t* s){*s=(rejectedCandidate && p->address==RiscUpdate::FirmwareOffset[1])?ESP_OTA_IMG_ABORTED:otaState;return 0;}
const esp_app_desc_t* esp_ota_get_app_description(){static esp_app_desc_t d{};strcpy(d.project_name,"arduino-lib-builder");return &d;}
esp_err_t esp_ota_get_partition_description(const esp_partition_t*,esp_app_desc_t* out){++nativeImageDescriptions;*out=*esp_ota_get_app_description();return 0;}
esp_err_t esp_ota_set_boot_partition(const esp_partition_t*){++selectorCalls;++writes;return selectFailure?-1:0;}
esp_err_t esp_ota_mark_app_valid_cancel_rollback(){++confirms;otaState=ESP_OTA_IMG_VALID;return 0;}
esp_err_t esp_ota_mark_app_invalid_rollback_and_reboot(){++rollbacks;return 0;}
bool esp_ota_check_rollback_is_possible(){return rollbackPossible;}
esp_err_t esp_vfs_spiffs_register(const esp_vfs_spiffs_conf_t* conf){++compactMountCalls;assert(!conf->format_if_mount_failed);return mountFailure?-1:0;}
esp_err_t esp_vfs_spiffs_unregister(const char*){
 if(modelProvisionFiles){
  // Filesystem model only: serialize the closed candidate deterministically
  // into fake inactive flash, so production raw readback sees actual file data.
  std::map<std::string,std::vector<uint8_t>> files;
  for(auto& e:std::filesystem::recursive_directory_iterator(modelStageRoot))if(e.is_regular_file()){
    std::ifstream f(e.path(),std::ios::binary);files[std::filesystem::relative(e.path(),modelStageRoot).generic_string()]={std::istreambuf_iterator<char>(f),{}};}
  size_t at=RiscUpdate::StoreOffset[1];memset(flash.data()+at,0xff,RiscUpdate::StoreBytes);
  for(auto& e:files){memcpy(flash.data()+at,e.first.c_str(),e.first.size()+1);at+=e.first.size()+1;
    memcpy(flash.data()+at,e.second.data(),e.second.size());at+=e.second.size();assert(at<0xff0000);}
 }
 return unmountFailure?-1:0;
}
esp_err_t esp_image_verify(int,const esp_partition_pos_t*,esp_image_metadata_t* out){++nativeImageVerifications;out->image_len=imageSize;return 0;}
static bool own(){return ownerEnabled;}static bool safe(){return operationEnabled;}
static bool restartSafe(){return restartEnabled && operationEnabled;}
static unsigned hardwareCalls=0;
static RiscCpu::Hardware admissionHardware(){
 RiscCpu::Hardware h{};h.owner=own;h.now=[]()->uint64_t{return ticks;};h.sleep=[](uint32_t){++hardwareCalls;};
 h.gpioOpen=[](uint8_t,bool,bool,bool){++hardwareCalls;return false;};h.gpioWrite=[](uint8_t,bool){++hardwareCalls;return false;};
 h.gpioRead=[](uint8_t,bool*){++hardwareCalls;return false;};h.gpioPwm=[](uint8_t,uint32_t,uint16_t,uint16_t){++hardwareCalls;return false;};h.gpioClose=[](uint8_t){++hardwareCalls;return false;};
 h.i2cOpen=[](uint8_t,uint8_t,uint8_t,uint32_t){++hardwareCalls;return false;};h.i2cTransfer=[](uint8_t,uint8_t,const uint8_t*,size_t,uint8_t*,size_t,uint32_t){++hardwareCalls;return false;};h.i2cClose=[](uint8_t){++hardwareCalls;return false;};
 h.spiOpen=[](uint8_t,int16_t,int16_t,int16_t){++hardwareCalls;return false;};h.spiBegin=[](uint8_t,uint8_t,uint32_t,uint8_t,uint32_t){++hardwareCalls;return false;};h.spiTransfer=[](uint8_t,const uint8_t*,uint8_t*,size_t,uint32_t){++hardwareCalls;return false;};h.spiEnd=[](uint8_t,uint8_t,uint32_t){++hardwareCalls;return false;};h.spiClose=[](uint8_t){++hardwareCalls;return false;};return h;
}
static void iqAdmissionHardware(RiscCpu::Hardware& h){
 // Registration needs the complete IQ lifecycle, even though admission must
 // never call it. Keep all callbacks counted so such execution fails tests.
 h.radioIqReady=h.radioIqPrepare=h.radioIqCleanup=[](){++hardwareCalls;return false;};
 h.radioIdle=h.hciIdle=h.hciSafe=[](){++hardwareCalls;return false;};
}
struct BootstrapNetwork {
 std::string mode,profile,descriptor,current;
 std::map<std::string,std::vector<uint8_t>> files;
 bool radio=false,http=false,broken=false;uint64_t token=0;size_t offset=0;
 unsigned joins=0,leaves=0,opens=0,closes=0,polls=0,timeStops=0,reads=0,inputReads=0;
};
static BootstrapNetwork bootNet;
static const risc_http_client_v1 bootstrapHttp{1,sizeof(risc_http_client_v1),nullptr,
 [](void*,const risc_http_request_v1* request,uint64_t* token)->int32_t{
   assert(bootNet.radio&&!bootNet.http&&request->utc_seconds>=RiscCpu::HttpBounds::FirstUtc);++bootNet.opens;
   const std::string prefix="https://example.test/";std::string url=request->url;assert(url.find(prefix)==0);bootNet.current=url.substr(prefix.size());
   assert(bootNet.files.count(bootNet.current));assert(request->max_bytes==bootNet.files[bootNet.current].size());
   bootNet.http=true;bootNet.offset=0;*token=++bootNet.token;
   return bootNet.mode=="bootstrap-http-open-fail"?RISC_HTTP_MEMORY:RISC_HTTP_OK;
 },
 [](void*,uint64_t token,void* out,uint32_t capacity,uint32_t* count)->int32_t{
   assert(bootNet.http&&token==bootNet.token&&capacity<=512);*count=0;++bootNet.reads;
   if(bootNet.mode=="bootstrap-download-fail")return RISC_HTTP_TRANSPORT;
   if(bootNet.mode=="image-interrupt"&&bootNet.offset>=8192)return RISC_HTTP_TRANSPORT;
   if(bootNet.mode=="image-write-fail"&&bootNet.offset>=4096)writeFailure=true;
   const auto& data=bootNet.files[bootNet.current];if(bootNet.offset==data.size())return RISC_HTTP_EOF;
   const size_t n=std::min<size_t>(bootNet.mode=="image-odd-chunks"?37:capacity,data.size()-bootNet.offset);memcpy(out,data.data()+bootNet.offset,n);
   if(bootNet.mode=="bootstrap-corrupt"&&bootNet.offset==0)static_cast<uint8_t*>(out)[0]^=1;
   bootNet.offset+=n;*count=uint32_t(n);return RISC_HTTP_OK;
 },
 [](void*,uint64_t token,risc_http_response_v1* info)->int32_t{assert(bootNet.http&&token==bootNet.token);info->status_code=200;
   info->received_bytes=bootNet.offset;info->content_length=bootNet.files[bootNet.current].size()+(bootNet.mode=="bootstrap-length-mismatch"?1:0);return RISC_HTTP_OK;},
 [](void*,uint64_t token)->int32_t{assert(bootNet.http&&token==bootNet.token);++bootNet.closes;
   if(bootNet.mode=="bootstrap-http-retained"){bootNet.broken=true;return RISC_HTTP_RETAINED;}
   if(bootNet.mode=="image-readback-fail")compactReadFailure=true;
   if(bootNet.mode=="image-readback-corrupt")flash[RiscUpdate::StoreOffset[1]+257]^=1;
   bootNet.http=false;return RISC_HTTP_OK;}
};
static RiscBootstrap::TimeStatus bootstrapTime(void*,RiscBootstrap::TimeSample* sample){
 ++bootNet.polls;
 if(bootNet.mode=="bootstrap-time-unavailable")return RiscBootstrap::TimeStatus::Unavailable;
 if(bootNet.mode=="bootstrap-time-timeout")return RiscBootstrap::TimeStatus::Pending;
 if(bootNet.mode=="bootstrap-time-pending"&&bootNet.polls<3)return RiscBootstrap::TimeStatus::Pending;
 // Synthetic unit-test UTC, never an actual deployment timestamp.
 *sample={1705000000u,ticks,300000};
 if(bootNet.mode=="bootstrap-time-invalid")sample->utc_seconds=0;
 if(bootNet.mode=="bootstrap-time-future")sample->sampled_monotonic_ms=ticks+1;
 if(bootNet.mode=="bootstrap-time-stale"){sample->sampled_monotonic_ms=ticks-1;sample->max_age_ms=1;}
 return RiscBootstrap::TimeStatus::Ready;
}
static RiscProvision::InputStatus bootstrapInput(void*,const char* key,void* out,uint32_t capacity,uint32_t* size){
 ++bootNet.inputReads;*size=0;if(bootNet.mode=="bootstrap-absent")return RiscProvision::InputStatus::Missing;
 const auto& data=!strcmp(key,"descriptor")?bootNet.descriptor:bootNet.profile;
 if(data.size()>capacity)return RiscProvision::InputStatus::Invalid;
 memcpy(out,data.data(),data.size());*size=data.size();return RiscProvision::InputStatus::Ready;
}
static std::vector<uint8_t> elf(const char* imported,const char* entry="app_main"){
 std::vector<uint8_t> data(1024);auto* h=reinterpret_cast<elf32_hdr_t*>(data.data());
 memcpy(h->ident,"\177ELF\1\1\1",7);h->type=3;h->machine=94;h->version=1;
 h->ehsize=sizeof(*h);h->shentsize=sizeof(elf32_shdr_t);h->shoff=64;h->shnum=5;h->shstrndx=1;
 auto* s=reinterpret_cast<elf32_shdr_t*>(data.data()+64);
 const char names[]="\0.shstrtab\0.text\0.dynsym\0.dynstr\0";
 memcpy(data.data()+300,names,sizeof(names));
 s[1].name=1;s[1].type=SHT_STRTAB;s[1].offset=300;s[1].size=sizeof(names);
 s[2].name=11;s[2].type=SHT_PROGBITS;s[2].flags=SHF_ALLOC|SHF_EXECINSTR;s[2].addr=0x100;s[2].offset=400;s[2].size=4;
 s[3].name=17;s[3].type=SHT_SYNSYM;s[3].offset=416;s[3].size=3*sizeof(elf32_sym_t);s[3].link=4;
 s[4].name=25;s[4].type=SHT_STRTAB;s[4].offset=512;s[4].size=128;
 const unsigned importOffset=unsigned(strlen(entry))+2;
 strcpy(reinterpret_cast<char*>(data.data()+513),entry);strcpy(reinterpret_cast<char*>(data.data()+512+importOffset),imported);
 auto* sym=reinterpret_cast<elf32_sym_t*>(data.data()+416);
 sym[1].name=1;sym[1].value=0x100;sym[1].shndx=2;sym[1].info=(STB_GLOBAL<<4)|STT_FUNC;
 sym[2].name=importOffset;sym[2].shndx=SHN_UNDEF;sym[2].info=(STB_GLOBAL<<4)|STT_FUNC;
 return data;
}
static std::vector<uint8_t> hiddenImport(const char* imported){
 auto data=elf("memcpy");auto* h=reinterpret_cast<elf32_hdr_t*>(data.data());h->shnum=6;
 auto* sections=reinterpret_cast<elf32_shdr_t*>(data.data()+h->shoff);
 sections[5].type=SHT_SYMTAB;sections[5].offset=640;sections[5].size=2*sizeof(elf32_sym_t);sections[5].link=4;
 strcpy(reinterpret_cast<char*>(data.data()+560),imported);
 auto* symbols=reinterpret_cast<elf32_sym_t*>(data.data()+640);
 symbols[1].name=48;symbols[1].info=(STB_GLOBAL<<4)|STT_FUNC;
 return data;
}
static std::vector<uint8_t> lifecycle(bool init,bool fini,bool global=true){
 auto data=elf("memcpy");auto* sections=reinterpret_cast<elf32_shdr_t*>(data.data()+64);
 auto* symbols=reinterpret_cast<elf32_sym_t*>(data.data()+416);unsigned count=3;
 for(auto entry:{std::pair<bool,const char*>(init,"app_module_init"),{fini,"app_module_fini"}})if(entry.first){
   unsigned at=count==3?48:68;strcpy(reinterpret_cast<char*>(data.data()+512+at),entry.second);
   symbols[count].name=at;symbols[count].value=0x100;symbols[count].shndx=2;symbols[count].info=(global?STB_GLOBAL<<4:0)|STT_FUNC;++count;
 }
 sections[3].size=count*sizeof(elf32_sym_t);return data;
}
static std::vector<uint8_t> manySymbols(){
 auto data=elf("memcpy");data.resize(4096);auto* sections=reinterpret_cast<elf32_shdr_t*>(data.data()+64);
 memcpy(data.data()+1024,data.data()+416,3*sizeof(elf32_sym_t));sections[3].offset=1024;sections[3].size=130*sizeof(elf32_sym_t);
 auto* symbols=reinterpret_cast<elf32_sym_t*>(data.data()+1024);
 for(unsigned i=3;i<130;++i)symbols[i]=symbols[2];
 return data;
}
static void firmware(unsigned bank,const char* version,const char* abi=nullptr){
 auto* data=flash.data()+table[bank*2].address;memset(data,0,imageSize);
 std::string marker=std::string("RISC_PAIRED_STORE_ABI:")+(abi?abi:std::to_string(RiscUpdate::StoreAbi));
 memcpy(data+100,marker.c_str(),marker.size()+1);
 marker=std::string("RISC_RUNTIME_VERSION:")+version;
 // Exercise a marker split across the read chunk boundary.
 memcpy(data+4087,marker.c_str(),marker.size()+1);
 const char prefix[]="RISC_RUNTIME_VERSION:";memcpy(data+900,prefix,sizeof(prefix));
}
#ifndef RISC_TEST_BOOTLOADER_BYTES
#define RISC_TEST_BOOTLOADER_BYTES 0
#define RISC_TEST_BOOTLOADER_SHA256 ""
#endif
static std::vector<uint8_t> validatedBootloader(const char* path){
 // The runner checks segment structure, checksum and appended ESP digest.
 // Bind this process to those exact validated bytes, not just any image size.
 std::ifstream input(path,std::ios::binary);assert(input);
 std::vector<uint8_t> boot((std::istreambuf_iterator<char>(input)),{});
 assert(RISC_TEST_BOOTLOADER_BYTES>0 && RISC_TEST_BOOTLOADER_BYTES<=0x8000);
 assert(boot.size()==RISC_TEST_BOOTLOADER_BYTES);
 uint8_t digest[32];SHA256(boot.data(),boot.size(),digest);std::string hex;
 for(uint8_t c:digest){hex+="0123456789abcdef"[c>>4];hex+="0123456789abcdef"[c&15];}
 assert(hex==RISC_TEST_BOOTLOADER_SHA256);
 return boot;
}
#include "image_envelope_fixture.h"
#include "cohort_native.inc"
#include "boot_path_native.inc"
#include "compact_image_native.inc"
#include "preserving_profile_native.inc"
#ifdef RISC_NATIVE_BANK_PROVIDER_TEST
#include "native_bank_provider_admission.inc"
#include "native_bank_app_data_export_admission.inc"
#endif
int main(int argc,char** argv){
 risc_memory_heap_snapshot_v1 stack{sizeof(stack),RISC_MEMORY_STACK_HEADROOM,0,0,0};
#if RISC_NATIVE_ESP_IDF
 assert(RiscCpu::memoryHeap(&stack)==RISC_MEMORY_OK);
 assert(stack.total_bytes==1537 && stack.free_bytes==1537 && stack.largest_block==1537);
#else
 assert(RiscCpu::memoryHeap(&stack)==RISC_MEMORY_UNSUPPORTED);
#endif
#ifdef RISC_PAIRED_APP_DATA_EXPANDED
 static_assert(RiscUpdate::StoreAbi==3 && RiscUpdate::StoreBytes==0x550000 && RiscUpdate::FirmwareBytes==0x260000);
 static_assert(RiscUpdate::StoreOffset[0]==0x2f0000 && RiscUpdate::StoreOffset[1]==0xaa0000);
 static_assert(RiscUpdate::FirmwareOffset[0]==0x10000 && RiscUpdate::FirmwareOffset[1]==0x840000);
#endif
 assert(argc>=2);std::string mode=argv[1];
 assert(verifyRollbackLater());
 if(mode=="cohort-envelope"){assert(argc==4);cohortEncoded=true;cohortNative(argv[2],argv[3]);return 0;}
 if(mode=="preserving-native"||mode=="preserving-native-close"){assert(argc==4);preservingNative(argv[2],argv[3],mode=="preserving-native-close");return 0;}
#ifdef RISC_NATIVE_BANK_PROVIDER_TEST
 if(mode=="native-export-admission" || mode=="native-export-close"){assert(argc==3);nativeAppDataExportAdmission(argv[2],mode=="native-export-close");return 0;}
 if(mode=="native-envelope-owner"){assert(argc==3);nativeProviderAdmission(argv[2],0,false,false,1);return 0;}
 if(mode=="native-envelope-unsafe"){assert(argc==3);nativeProviderAdmission(argv[2],0,false,false,3);return 0;}
 if(mode=="native-envelope-close"){assert(argc==3);nativeProviderAdmission(argv[2],0,false,false,4);return 0;}
 if(mode=="native-provider-admission"){assert(argc==3);nativeProviderAdmission(argv[2]);return 0;}
 if(mode=="native-provider-custody-owner"){assert(argc==3);nativeProviderAdmission(argv[2],1);return 0;}
 if(mode=="native-provider-custody-storage"){assert(argc==3);nativeProviderAdmission(argv[2],2);return 0;}
 if(mode=="native-provider-custody-provision"){assert(argc==3);nativeProviderAdmission(argv[2],1,true);return 0;}
 if(mode=="native-provider-second-owner"){assert(argc==3);nativeProviderAdmission(argv[2],1,false,true);return 0;}
 if(mode=="native-provider-second-unsafe"){assert(argc==3);nativeProviderAdmission(argv[2],3,false,true);return 0;}
 if(mode=="native-provider-second-close"){assert(argc==3);nativeProviderAdmission(argv[2],4,false,true);return 0;}
 if(mode=="native-provider-second-provision-owner"){assert(argc==3);nativeProviderAdmission(argv[2],1,true,true);return 0;}
 if(mode=="native-provider-second-provision-unsafe"){assert(argc==3);nativeProviderAdmission(argv[2],3,true,true);return 0;}
 if(mode=="native-provider-second-provision-close"){assert(argc==3);nativeProviderAdmission(argv[2],4,true,true);return 0;}
#endif
 if(mode=="diagnostic-candidate" || mode=="diagnostic-candidate-absent"){
   assert(argc==3);using namespace RiscBankStore;
   const std::string root=argv[2];std::filesystem::create_directories(root);
   const auto file=[&](const char* name,const char* text){std::ofstream(root+"/"+name)<<text;};
   file("board.json",R"({"schema":"riscrte.board-hardware","schema_version":1,"board_id":"test","revision":"unspecified","buses":[],"devices":[]})");
   file("boot.json",R"({"board":"board.json","default_app":"default.elf","provider_activation":"demand-retained","drivers":[{"manifest":"driver.json","boot_start":"cold"}]})");
   file("driver.json",R"({"type":"driver","id":"diagnostic-consumer","version":"1.0.0","driver_abi":2,"architecture":"xtensa-esp32s3","file_name":"driver.elf","requires":[{"capability":"platform.clock","api":1},{"capability":"platform.bank-store","api":1},{"capability":"platform.diagnostic-source","api":1}],"provides":[{"capability":"test.diagnostic-consumer","api":1}]})");
   diagnosticSourceAvailable=mode=="diagnostic-candidate";
   isOwner=own;operationIsSafe=safe;prepared=confirmed=true;
   auto hardware=admissionHardware();RiscCpu::Port metadataCpu(hardware);
   ProvisionState state({},hardware,nullptr,nullptr);provisionState=&state;candidateCpu=&metadataCpu;
   auto* wake=RiscCpu::NativeRetainedWake::backend();assert(!wake->ready());
   RiscBoot::Port port{own,nullptr,nullptr,nullptr,bindProvisioningCandidate};
   port.retainedWake=wake;port.coldBoot=[](){assert(false);return false;};
   RiscTest::FileSources sources({root},own,safe);RiscBoot::Runtime candidate(port);assert(sources.bind(candidate));
   const bool expected=RISC_NATIVE_DIAGNOSTIC_OBSERVER && diagnosticSourceAvailable;
   assert(candidate.prepare(root.c_str())==expected);
   if(expected){
     unsigned images=0;
     assert(candidate.inspectImages([](void* context,const char*,bool){++*static_cast<unsigned*>(context);return true;},&images));
     assert(images==2);
   }else assert(!strcmp(candidate.error(),"missing scoped trusted platform provider"));
   assert(diagnosticSourceLookups==unsigned(bool(RISC_NATIVE_DIAGNOSTIC_OBSERVER)) && !diagnosticSourceReads);
   assert(!wake->ready() && !hardwareCalls && !writes && !selectorCalls && !restarts);
   candidateCpu=nullptr;provisionState=nullptr;
   std::cout<<"Production provisioning candidate diagnostic binding: "<<mode<<" flag="<<RISC_NATIVE_DIAGNOSTIC_OBSERVER<<" metadata-only PASS\n";
   return 0;
 }
 if(mode.find("image-")==0){assert(argc==4);compactNative(mode,argv[2],argv[3]);return 0;}
 if(mode=="boot-cost"){assert(argc==3 || argc==4);bootCost(argv[2],argc==4?argv[3]:nullptr);return 0;}
 if(mode=="boot-records"){assert(argc==2);bootRecords();return 0;}
#ifdef RISC_PAIRED_APP_DATA
 std::fill(flash.begin()+0x270000,flash.begin()+0x2f0000,0x5a);
#endif
 if(mode=="cohort" || mode=="cohort-receipt" || mode=="cohort-legacy-receipt" || mode=="cohort-live-close"){assert(argc==4);cohortLiveClose=mode=="cohort-live-close";receiptMode=mode=="cohort-receipt"?1:mode=="cohort-legacy-receipt"?2:0;cohortNative(argv[2],argv[3]);return 0;}
 const bool bootstrapping=mode.find("bootstrap-")==0;
 const bool provisioning=mode=="provision-seed" || mode=="provision-product" || mode=="provision" || mode=="provision-abort" || mode=="provision-corrupt" || mode=="provision-unknown" || mode=="provision-admission" || mode=="provision-close-retained" || bootstrapping;
 if(mode=="boot" || mode=="unscanned-store" || mode=="bad-layout" || mode=="restart" || mode=="restart-unknown" || provisioning){
   const bool restarting=mode=="restart" || mode=="restart-unknown";
   if(restarting)otaState=ESP_OTA_IMG_VALID; // normal updates require a confirmed source
   assert(argc==(mode=="provision-product"?6:(bootstrapping||mode=="provision-seed")?5:provisioning?4:3));if(provisioning)otaState=(mode=="bootstrap-pending-bank"||mode=="bootstrap-receipt-pending")?ESP_OTA_IMG_PENDING_VERIFY:ESP_OTA_IMG_VALID;const auto boot=validatedBootloader(argv[2]);
   memcpy(flash.data(),boot.data(),boot.size());firmware(0,RISC_BUILD_VERSION);
   if(mode=="provision-product"){
     std::ifstream firmwareInput(argv[5],std::ios::binary);assert(firmwareInput);
     std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(firmwareInput)),{});
     assert(bytes.size()>=32 && bytes.size()<=RiscUpdate::FirmwareBytes);imageSize=bytes.size();
     memcpy(flash.data()+RiscUpdate::FirmwareOffset[0],bytes.data(),bytes.size());
   }
   uint8_t fw[32],store[32];SHA256(flash.data()+0x10000,imageSize,fw);SHA256(flash.data()+RiscUpdate::StoreOffset[0],RiscUpdate::StoreBytes,store);
   auto record=RiscUpdate::makeRecord(0,imageSize,fw,store);memcpy(flash.data()+RiscUpdate::JournalOffset,&record,sizeof(record));
   if(mode=="unscanned-store")flash[RiscUpdate::StoreOffset[0]+16]^=1;
   if(mode=="bad-layout")table[2].size=RiscUpdate::StoreAbi==2?0x300000:0x280000;
   RiscTest::FileSources initialSources({RiscTest::FileSources::Mapping{"/bootfs",std::filesystem::path(argv[2]).parent_path().string()}},own,safe);
   assert(RiscBankStore::prepareBoot(own,restartSafe,safe,initialSources.sources())==(mode!="bad-layout"));
   if(mode!="bad-layout")constantBootCost();
   assert(writes==0 && confirms==0);
   if(mode=="boot"){assert(!strcmp(RiscBankStore::bootLabel(),"bootfs0"));assert(!RiscBankStore::confirmBoot());assert(RiscBankStore::exitSafe());}
   if(provisioning){
     using namespace RiscBankStore;namespace fs=std::filesystem;
     modelStageRoot=argv[3];fs::create_directories(modelStageRoot);stagingRoot=modelStageRoot.c_str();modelProvisionFiles=true;
     static RiscTest::FileSources sources({modelStageRoot,modelStageRoot+"-installed"},own,safe);fileSources=sources.sources();
     if(bootstrapping){
       using namespace RiscBootstrap;bootNet.mode=mode;
       auto text=[](const char* s){return std::vector<uint8_t>(s,s+strlen(s));};
       bootNet.files["boot.json"]=text(R"({"board":"board.json","default_app":"default.elf","drivers":[]})");
       bootNet.files["board.json"]=text(R"({"schema":"riscrte.board-hardware","schema_version":1,"board_id":"test","revision":"unspecified","buses":[],"devices":[]})");
       bootNet.files["default.elf"]=elf("memcpy");
       bootNet.profile=R"({"schema":"riscrte.provisioning","schema_version":1,"wifi":{"ssid":"test-network","password":"test-only-password"},"files":[)";
       bool first=true;for(auto& item:bootNet.files){if(!first)bootNet.profile+=',';first=false;
         uint8_t hash[32];SHA256(item.second.data(),item.second.size(),hash);std::string hex;
         for(auto byte:hash){hex+="0123456789abcdef"[byte>>4];hex+="0123456789abcdef"[byte&15];}
         bootNet.profile+="{\"path\":\""+item.first+"\",\"url\":\"https://example.test/"+item.first+"\",\"bytes\":"+std::to_string(item.second.size())+",\"sha256\":\""+hex+"\"}";
       }bootNet.profile+="]}";
       bootNet.descriptor=R"({"schema":"riscrte.bootstrap","schema_version":1,"profile_key":"profile"})";
       const std::string installed=modelStageRoot+"-installed";fs::create_directories(installed);
       for(auto& item:bootNet.files){std::ofstream f(installed+"/"+item.first,std::ios::binary);f.write(reinterpret_cast<const char*>(item.second.data()),item.second.size());}
       fs::copy_file(argv[4],installed+"/default.elf",fs::copy_options::overwrite_existing);
       if(mode=="bootstrap-invalid")bootNet.descriptor.pop_back();
       if(mode=="bootstrap-profile-invalid")bootNet.profile="{";
       if(mode=="bootstrap-unchanged"||mode=="bootstrap-match-close-retained"){
         uint8_t digest[32];SHA256(reinterpret_cast<const uint8_t*>(bootNet.profile.data()),bootNet.profile.size(),digest);
         std::ofstream f(installed+"/"+RiscProvision::StoreFiles::DigestFile,std::ios::binary);f.write(reinterpret_cast<const char*>(digest),32);
         if(mode=="bootstrap-match-close-retained")failNextNativeClose=true;
       }
       const bool activeReceiptFixture=mode.find("bootstrap-receipt-")==0;
       if(activeReceiptFixture){
         uint8_t digest[32];SHA256(reinterpret_cast<const uint8_t*>(bootNet.profile.data()),bootNet.profile.size(),digest);
         if(mode=="bootstrap-receipt-changed")digest[0]^=1;
         auto previous=record;previous.bank=1;previous.storeSha[0]^=1;previous.crc=RiscUpdate::crc32(&previous,offsetof(RiscUpdate::Record,crc));
         auto receipt=RiscUpdate::makeAttempt(0,digest,record,previous);
         if(mode=="bootstrap-receipt-corrupt")receipt.crc^=1;
         memcpy(flash.data()+RiscUpdate::JournalOffset+RiscUpdate::AttemptOffset,&receipt,sizeof(receipt));
         // The former source bank is absent/overwritten. Receipt completion
         // binds this active Record only and must still suppress old profiles.
         memset(flash.data()+RiscUpdate::JournalOffset+4096,0xff,4096);
         if(mode=="bootstrap-receipt-corrupt"){
           std::ofstream marker(installed+"/"+RiscProvision::StoreFiles::DigestFile,std::ios::binary);
           marker.write(reinterpret_cast<const char*>(digest),32); // must not hide corrupt active trailer
         }
       }
       const bool hasAttemptFixture=mode=="bootstrap-rolled-back"||mode=="bootstrap-changed-profile"||mode=="bootstrap-changed-source"||mode=="bootstrap-legacy-attempt"||
         mode=="bootstrap-attempt-malformed"||mode=="bootstrap-attempt-torn"||mode=="bootstrap-attempt-bank-mismatch"||
         mode=="bootstrap-attempt-store-mismatch"||mode=="bootstrap-attempt-firmware-mismatch"||mode=="bootstrap-attempt-format"||mode=="bootstrap-attempt-read-fail";
       if(hasAttemptFixture){
         // Fresh boot after the prior desired profile failed default health.
         // Active old pair is VALID; inactive candidate is ABORTED and retains
         // the same desired profile identity in its verified stored contents.
         uint8_t digest[32];SHA256(reinterpret_cast<const uint8_t*>(bootNet.profile.data()),bootNet.profile.size(),digest);
         {std::ofstream f(modelStageRoot+"/"+RiscProvision::StoreFiles::DigestFile,std::ios::binary);f.write(reinterpret_cast<const char*>(digest),32);}
         assert(esp_vfs_spiffs_unregister("bootfs1")==ESP_OK);firmware(1,RISC_BUILD_VERSION);
         uint8_t candidateFirmware[32],candidateStore[32];SHA256(flash.data()+RiscUpdate::FirmwareOffset[1],imageSize,candidateFirmware);SHA256(flash.data()+RiscUpdate::StoreOffset[1],RiscUpdate::StoreBytes,candidateStore);
         auto failedRecord=RiscUpdate::makeRecord(1,imageSize,candidateFirmware,candidateStore);memcpy(flash.data()+RiscUpdate::JournalOffset+4096,&failedRecord,sizeof(failedRecord));
         rejectedCandidate=true;
         if(mode=="bootstrap-changed-profile"){
           std::string prior=bootNet.profile;auto pos=prior.find("https://example.test/default.elf");assert(pos!=std::string::npos);
           prior.replace(pos,strlen("https://example.test/default.elf"),"https://example.test/prior-default.elf");
           SHA256(reinterpret_cast<const uint8_t*>(prior.data()),prior.size(),digest);
         }
         auto sourceRecord=record;
         if(mode=="bootstrap-changed-source"){sourceRecord.storeSha[0]^=1;sourceRecord.crc=RiscUpdate::crc32(&sourceRecord,offsetof(RiscUpdate::Record,crc));}
         auto attempt=RiscUpdate::makeAttempt(1,digest,failedRecord,sourceRecord);
         if(mode=="bootstrap-attempt-bank-mismatch")attempt.bank=0;
         if(mode=="bootstrap-attempt-store-mismatch")attempt.storeSha[0]^=1;
         if(mode=="bootstrap-attempt-firmware-mismatch")attempt.firmwareSha[0]^=1;
         if(mode=="bootstrap-attempt-format")attempt.format=2;
         attempt.crc=RiscUpdate::crc32(&attempt,offsetof(RiscUpdate::ProvisionAttempt,crc));
         if(mode=="bootstrap-attempt-malformed")attempt.crc^=1;
         if(mode!="bootstrap-legacy-attempt")memcpy(flash.data()+RiscUpdate::JournalOffset+4096+RiscUpdate::AttemptOffset,&attempt,
           mode=="bootstrap-attempt-torn"?sizeof(attempt)/2:sizeof(attempt));
         if(mode=="bootstrap-attempt-read-fail")attemptReadFailure=true;
       }
       auto hardware=admissionHardware();hardware.sleep=[](uint32_t n){vTaskDelay(n);};
       hardware.radioJoin=[](const char* ssid,const char* password){assert(!strcmp(ssid,"test-network")&&!strcmp(password,"test-only-password"));++bootNet.joins;bootNet.radio=true;return true;};
       hardware.radioState=[](uint8_t* state,int8_t* rssi){*state=bootNet.radio?2:0;*rssi=-30;return true;};
       hardware.radioAddresses=[](uint8_t* station,uint8_t* ap){memset(station,0,12);memset(ap,0,12);station[0]=192;return true;};
       hardware.radioLeave=[](){++bootNet.leaves;if(bootNet.mode=="bootstrap-radio-retained")return false;bootNet.radio=false;return true;};
       hardware.radioIdle=[](){return !bootNet.radio;};hardware.httpClient=&bootstrapHttp;
       hardware.httpIdle=[](){return !bootNet.http;};hardware.httpSafe=[](){return !bootNet.broken;};
       RiscBootstrap::Port port{hardware,nullptr,safe,{nullptr,bootstrapInput},{nullptr,bootstrapTime,[](void*){++bootNet.timeStops;return bootNet.mode!="bootstrap-time-retained";}}};
       port.files=sources.sources();
       if(mode=="bootstrap-no-time"||mode=="bootstrap-unchanged")port.time={};
       if(mode=="bootstrap-metadata-close-retained")metadataClosePath=modelStageRoot+"/boot.json";
       if(mode=="bootstrap-oom")risc_test_psram_fail_after=0;
       if(mode=="bootstrap-native-unsafe")operationEnabled=false;
       if(mode=="bootstrap-selection-unknown")selectFailure=true;
       if(mode=="bootstrap-time-timeout")delayScale=10000;
       if(mode=="bootstrap-attempt-write-fail")attemptWriteFault=1;
       if(mode=="bootstrap-attempt-write-torn")attemptWriteFault=2;
       if(mode=="bootstrap-attempt-write-readback")attemptWriteFault=3;
       const auto result=RiscBootstrap::run(port,installed.c_str());risc_test_psram_fail_after=-1;delayScale=1;operationEnabled=true;
       const bool selected=mode=="bootstrap-success"||mode=="bootstrap-confirmed-bank"||mode=="bootstrap-time-pending"||mode=="bootstrap-selection-unknown"||mode=="bootstrap-changed-profile"||mode=="bootstrap-changed-source"||mode=="bootstrap-legacy-attempt"||mode=="bootstrap-receipt-changed";
       const bool stopped=selected||mode=="bootstrap-time-retained"||mode=="bootstrap-http-retained"||mode=="bootstrap-radio-retained"||mode=="bootstrap-match-close-retained"||mode=="bootstrap-native-unsafe"||mode=="bootstrap-metadata-close-retained";
       if(activeReceiptFixture && mode!="bootstrap-receipt-changed"){
         const auto expected=mode=="bootstrap-receipt-corrupt"?Reason::HistoryUnavailable:mode=="bootstrap-receipt-pending"?Reason::PairUnavailable:Reason::Unchanged;
         assert(result.outcome==Outcome::Installed && result.reason==expected && !bootNet.joins && !bootNet.opens && !writes && !selectorCalls);
       }
       if(mode=="bootstrap-metadata-close-retained"){
         assert(result.reason==Reason::CleanupRetained && provisionReadRetained && metadataFailedCloses==1 && !candidateCpu);
         assert(!selectorCalls && !restarts && !RiscBankStore::exitSafe());
       }
       if(mode=="bootstrap-rolled-back"){
         assert(result.reason==Reason::AttemptHeld&&!bootNet.joins&&!bootNet.opens&&!writes&&!selectorCalls);
         const auto again=RiscBootstrap::run(port,installed.c_str());assert(again.outcome==Outcome::Installed&&again.reason==Reason::AttemptHeld&&!writes);
       }
       if(hasAttemptFixture&&!selected&&mode!="bootstrap-rolled-back")assert(result.reason==Reason::HistoryUnavailable&&!bootNet.joins&&!bootNet.opens&&!writes&&!selectorCalls);
       if(attemptWriteFault){assert(result.reason==Reason::StageFailed&&!selectorCalls&&!restarts);
         RiscUpdate::ProvisionAttempt cleared{};memcpy(&cleared,flash.data()+RiscUpdate::JournalOffset+4096+RiscUpdate::AttemptOffset,sizeof(cleared));assert(RiscUpdate::emptyAttempt(cleared));}
       if(selected){RiscUpdate::Record selectedRecord{};RiscUpdate::ProvisionAttempt attempt{};
         memcpy(&selectedRecord,flash.data()+RiscUpdate::JournalOffset+4096,sizeof(selectedRecord));
         memcpy(&attempt,flash.data()+RiscUpdate::JournalOffset+4096+RiscUpdate::AttemptOffset,sizeof(attempt));
         assert(RiscUpdate::validAttempt(attempt,selectedRecord,1)&&RiscUpdate::sameAttemptSource(attempt,record));uint8_t expected[32];SHA256(reinterpret_cast<const uint8_t*>(bootNet.profile.data()),bootNet.profile.size(),expected);assert(!memcmp(expected,attempt.profileSha,32));}

       if(bootNet.polls&&mode!="bootstrap-http-retained")assert(bootNet.timeStops);
       if(mode=="bootstrap-time-retained")assert(result.reason==Reason::CleanupRetained&&bootNet.radio&&!bootNet.leaves&&!restarts);
       assert((result.outcome==Outcome::Stopped)==stopped);assert(restarts==(selected?1u:0u));
       if(mode=="bootstrap-no-time"||mode=="bootstrap-time-unavailable"||mode=="bootstrap-time-stale"||mode=="bootstrap-time-future"||mode=="bootstrap-time-invalid"||mode=="bootstrap-time-timeout")assert(result.reason==Reason::ClockUnavailable);
       if(mode=="bootstrap-unchanged")assert(result.reason==Reason::Unchanged&&!bootNet.joins&&!bootNet.opens&&!writes);
       if(mode=="bootstrap-absent"||mode=="bootstrap-invalid"||mode=="bootstrap-profile-invalid"||mode=="bootstrap-no-time"||mode=="bootstrap-oom")assert(!bootNet.joins&&!bootNet.opens&&!writes);
       if(!stopped){
         assert(!bootNet.radio&&!bootNet.http&&!provisionFiles&&!provisionToken&&!RiscBootstrap::retainedSession);
         const bool pendingBank=mode=="bootstrap-pending-bank"||mode=="bootstrap-receipt-pending";
         if(pendingBank)assert(result.reason==Reason::PairUnavailable&&!bootNet.inputReads&&!bootNet.joins&&!bootNet.opens&&!writes&&confirms==0);
         RiscBoot::Port fallbackPort{own,[](risc_runtime_health_v1*){return true;},[](uint32_t){},[](const char* line){
           if(!strcmp(line,"RTE_APP phase=entry") || !strcmp(line,"RTE_APP phase=returned"))return true;
           assert(!strcmp(line,"BOOTSTRAP_INSTALLED_DEFAULT"));return true;
         }};
         if(pendingBank){fallbackPort.bindPlatforms=[](RiscBoot::Runtime& rt){return RiscBankStore::bind(rt);};fallbackPort.confirmBoot=RiscBankStore::confirmBoot;}
         RiscBoot::Runtime fallback(fallbackPort);
         assert(sources.bind(fallback));assert(fallback.prepare(installed.c_str())&&fallback.run());
         if(pendingBank)assert(confirms==1&&otaState==ESP_OTA_IMG_VALID&&!provisionAvailable()); // normal health; next boot can provision

       }
       if(mode=="bootstrap-confirmed-bank")assert(bootNet.opens==3&&bootNet.joins==1&&bootNet.leaves==1);
       if(mode=="bootstrap-http-retained")assert(bootNet.radio&&bootNet.http&&bootNet.closes==1&&bootNet.leaves==0);
       if(mode=="bootstrap-radio-retained")assert(bootNet.radio&&!bootNet.http&&bootNet.leaves==1);
       if(mode=="bootstrap-match-close-retained")assert(failedAdmissionCloses==1&&!bootNet.joins&&!writes);
       uint8_t preserved[32];SHA256(flash.data()+RiscUpdate::StoreOffset[0],RiscUpdate::StoreBytes,preserved);assert(!memcmp(preserved,record.storeSha,32));
       SHA256(flash.data()+0x10000,imageSize,preserved);assert(!memcmp(preserved,record.firmwareSha,32));
       assert(hardwareCalls==0);std::cout<<"Production bootstrap setup flow: "<<mode<<" PASS\n";return 0;
     }
     if(mode=="provision-seed" || mode=="provision-product"){
       std::map<std::string,std::vector<uint8_t>> files;
       for(auto& item:fs::recursive_directory_iterator(argv[4]))if(item.is_regular_file()){
         const std::string name=fs::relative(item.path(),argv[4]).generic_string();
         if(mode=="provision-seed" && name!="board.json" && name!="boot.json" && name!="default.elf")continue;
         std::ifstream in(item.path(),std::ios::binary);assert(in);
         files[name]=std::vector<uint8_t>((std::istreambuf_iterator<char>(in)),{});assert(!files[name].empty());
         fs::create_directories(fs::path(modelStageRoot)/fs::path(name).parent_path());
       }
       assert(files.size()>=3 && files.size()<=RiscProvision::MaxFiles);
       auto profile=std::make_unique<RiscProvision::Profile>();profile->count=files.size();size_t index=0;
       for(auto& item:files){auto& file=profile->files[index++];strcpy(file.path,item.first.c_str());file.bytes=item.second.size();SHA256(item.second.data(),item.second.size(),file.sha256);}
       uint8_t digest[32]{};digest[0]=99;uint64_t token=0;
       auto hardware=admissionHardware();
       if(mode=="provision-product"){
         hardware.i2sOpen=[](uint8_t,uint8_t,uint8_t,uint8_t,uint32_t){++hardwareCalls;return false;};
         hardware.i2sWrite=[](uint8_t,const int16_t*,size_t,size_t*,uint32_t){++hardwareCalls;return false;};
         hardware.i2sClose=[](uint8_t){++hardwareCalls;return false;};
         hardware.i2sOpenRx=[](uint8_t,uint8_t,uint8_t,uint32_t){++hardwareCalls;return false;};
         hardware.i2sRead=[](uint8_t,int16_t*,size_t,size_t*,uint32_t){++hardwareCalls;return false;};
         hardware.hciOpen=[](){++hardwareCalls;return false;};
         hardware.hciSend=[](uint8_t,const uint8_t*,size_t,uint32_t){++hardwareCalls;return false;};
         hardware.hciReceive=[](uint8_t*,uint8_t*,size_t,size_t*,uint32_t){++hardwareCalls;return false;};
         hardware.hciClose=hardware.hciIdle=hardware.hciSafe=[](){++hardwareCalls;return false;};
         hardware.radioJoin=[](const char*,const char*){++hardwareCalls;return false;};
         hardware.radioState=[](uint8_t*,int8_t*){++hardwareCalls;return false;};
         hardware.radioLeave=hardware.radioScanStart=hardware.radioScanCancel=hardware.radioIdle=[](){++hardwareCalls;return false;};
         hardware.radioAddresses=[](uint8_t*,uint8_t*){++hardwareCalls;return false;};
         hardware.radioScanPoll=[](garden_radio_scan_result_v1*){++hardwareCalls;return false;};
         iqAdmissionHardware(hardware);
         hardware.httpClient=&bootstrapHttp;hardware.httpIdle=hardware.httpSafe=[](){++hardwareCalls;return false;};
       }
       static const RiscBoot::KeyValueBackend kv{nullptr,
         [](void*,uint32_t,const char*,void*,uint32_t,uint32_t*){++hardwareCalls;return int32_t(RISC_KEY_VALUE_IO);},
         [](void*,uint32_t,const char*,const void*,uint32_t){++hardwareCalls;return int32_t(RISC_KEY_VALUE_IO);},RISC_KEY_VALUE_V2_BLOB_MAX};
       static const RiscBoot::AppDataBackend appData{nullptr,
         [](void*,uint32_t,const char*,uint32_t*,uint64_t*){++hardwareCalls;return int32_t(RISC_APP_DATA_IO);},
         [](void*,uint32_t,const char*,uint64_t,void*,uint32_t,uint32_t*,uint64_t*){++hardwareCalls;return int32_t(RISC_APP_DATA_IO);},
         [](void*,uint32_t,const char*,uint64_t,const void*,uint32_t){++hardwareCalls;return int32_t(RISC_APP_DATA_IO);},
         [](void*){++hardwareCalls;return false;}};
       assert(provisionBegin(*profile,digest,hardware,mode=="provision-product"?&kv:nullptr,&token,mode=="provision-product"?&appData:nullptr)==RISC_BANK_OK);
       risc_bank_status_v1 status{};status.struct_size=sizeof(status);
       for(unsigned i=0;i<5000&&!transaction->stagingStore(token);++i)assert(provisionStep(token,&status)==RISC_BANK_OK);
       assert(transaction->stagingStore(token));index=0;
       for(auto& item:files){for(size_t at=0;at<item.second.size();){uint32_t n=std::min<size_t>(4096,item.second.size()-at);assert(provisionWrite(token,index,item.second.data()+at,n)==RISC_BANK_OK);at+=n;}++index;}
       assert(provisionFinish(token)==RISC_BANK_OK);
       for(unsigned i=0;i<5000;++i){assert(transaction->status(&status));if(status.state==RISC_BANK_READY)break;assert(provisionStep(token,&status)==RISC_BANK_OK);}
       assert(status.state==RISC_BANK_READY&&hardwareCalls==0&&!selectorCalls&&!restarts);
       assert(provisionAbort(token)==RISC_BANK_OK);
       std::cout<<"Provisioning store: "<<files.size()<<" files with actual graph/ELF production native admission PASS; no execution or selection\n";
       return 0;
     }
     if(mode=="provision-admission"){
       using Files=std::map<std::string,std::vector<uint8_t>>;
       auto text=[](const char* s){return std::vector<uint8_t>(s,s+strlen(s));};
       const auto ordinaryBoot=text(R"({"board":"board.json","default_app":"default.elf","drivers":[{"manifest":"driver.json"}],"app_capabilities":[{"manifest":"app.json","grants":[{"capability":"test.probe","api":1,"instance_id":0}]}]})");
       Files base{{"board.json",text(R"({"schema":"riscrte.board-hardware","schema_version":1,"board_id":"test","revision":"unspecified","buses":[],"devices":[]})")},
         {"boot.json",ordinaryBoot},{"default.elf",elf("memcpy")},{"driver.elf",elf("memcpy","t5_driver_get")},
         {"driver.json",text(R"({"type":"driver","id":"provision-probe","version":"1.0.0","driver_abi":2,"architecture":"xtensa-esp32s3","file_name":"driver.elf","requires":[{"capability":"platform.clock","api":1},{"capability":"platform.bank-store","api":1}],"provides":[{"capability":"test.probe","api":1}]})")},
         {"app.json",text(R"({"type":"application","id":"provision-default","version":"1.0.0","architecture":"xtensa-esp32s3","file_name":"default.elf","entry":"app_main","requires":[{"capability":"test.probe","api":1}]})")}};
       static const RiscBoot::KeyValueBackend kv{nullptr,
         [](void*,uint32_t,const char*,void*,uint32_t,uint32_t*){++hardwareCalls;return int32_t(RISC_KEY_VALUE_IO);},
         [](void*,uint32_t,const char*,const void*,uint32_t){++hardwareCalls;return int32_t(RISC_KEY_VALUE_IO);},RISC_KEY_VALUE_V2_BLOB_MAX};
       for(unsigned scenario=0;scenario<27;++scenario){Files files=base;bool expected=scenario==0||scenario==10||scenario==13||scenario==19||scenario==20||scenario==24;
         auto hardware=admissionHardware();const RiscBoot::KeyValueBackend* backend=nullptr;
         const RiscBoot::AppDataBackend* dataBackend=nullptr;
         static const RiscBoot::AppDataBackend metadataAppData{nullptr,
           [](void*,uint32_t,const char*,uint32_t*,uint64_t*){++hardwareCalls;return int32_t(RISC_APP_DATA_IO);},
           [](void*,uint32_t,const char*,uint64_t,void*,uint32_t,uint32_t*,uint64_t*){++hardwareCalls;return int32_t(RISC_APP_DATA_IO);},
           [](void*,uint32_t,const char*,uint64_t,const void*,uint32_t){++hardwareCalls;return int32_t(RISC_APP_DATA_IO);},
           [](void*){++hardwareCalls;return false;}};
         if(scenario==1)files.erase("driver.elf");
         if(scenario==2)files["driver.elf"]=elf("memcpy");
         if(scenario==3)files["default.elf"]=elf("memcpy","t5_driver_get");
         if(scenario==4)files["driver.elf"]=elf("esp_partition_write","t5_driver_get");
         if(scenario==5)files["default.elf"]=hiddenImport("esp_restart");
         if(scenario==6)reinterpret_cast<elf32_hdr_t*>(files["default.elf"].data())->machine=3;
         if(scenario==7)files["board.json"]=text(R"({"schema":"riscrte.board-hardware","schema_version":1,"board_id":"test","revision":"unspecified","buses":[{"instance_id":1,"kind":"spi","controller_namespace":"esp32.peripheral","controller":2,"frequency_hz":10000000,"mode":0,"pins":{"sclk":33,"mosi":5,"miso":6}}],"devices":[]})");
         if(scenario==8)files["boot.json"]=text(R"({"board":"board.json","default_app":"absent.elf","drivers":[]})");
         if(scenario==9)files["extra.elf"]={1,2,3,4};
         if(scenario==10)files["extra.elf"]=elf("memcpy","t5_driver_get");
         if(scenario==11)hardware.spiTransfer=nullptr;
         if(scenario==12||scenario==13){
           files["app.json"]=text(R"({"type":"application","id":"provision-default","version":"1.0.0","architecture":"xtensa-esp32s3","file_name":"default.elf","entry":"app_main","requires":[{"capability":"storage.key-value","api":2}]})");
           files["boot.json"]=text(R"({"board":"board.json","default_app":"default.elf","drivers":[],"app_capabilities":[{"manifest":"app.json","grants":[{"capability":"storage.key-value","api":2,"instance_id":1}]}]})");
           if(scenario==13)backend=&kv;
         }
         if(scenario==14)unavailableImport="memcpy";
         if(scenario==18 || scenario==19){
           files["app.json"]=text(R"({"type":"application","id":"provision-default","version":"1.0.0","architecture":"xtensa-esp32s3","file_name":"default.elf","entry":"app_main","requires":[{"capability":"storage.app-data","api":1}]})");
           files["boot.json"]=text(R"({"board":"board.json","default_app":"default.elf","drivers":[],"app_capabilities":[{"manifest":"app.json","grants":[{"capability":"storage.app-data","api":1,"instance_id":1}]}]})");
           if(scenario==19)dataBackend=&metadataAppData;
         }
         if(scenario>=20){
           JsonDocument cohort;cohort["schema"]="riscrte.cohort";cohort["schema_version"]=1;cohort["product"]="test-product";cohort["version"]="1.0.0";
           cohort["runtime_version"]=scenario==21?"99.0.0":RISC_BUILD_VERSION;cohort["source_repo"]="owner/product";cohort["source_revision"]=std::string(40,'a');
           cohort["layout"]=scenario==23?"wrong-layout":RiscUpdate::Layout;cohort["store_abi"]=RiscUpdate::StoreAbi;cohort["firmware_size"]=imageSize;
           cohort["firmware_sha256"]=scenario==22?std::string(64,'0'):hexNative(record.firmwareSha);
           std::string value;serializeJson(cohort,value);files["cohort.json"]={value.begin(),value.end()};
         }
         if(scenario>=24){
           iqAdmissionHardware(hardware);
           if(scenario==25)hardware.radioIqPrepare=nullptr;
           if(scenario==26)hardware.radioIqCleanup=nullptr;
         }

         auto profile=std::make_unique<RiscProvision::Profile>();profile->count=files.size();size_t index=0;
         for(auto& item:files){auto& file=profile->files[index++];strcpy(file.path,item.first.c_str());file.bytes=item.second.size();SHA256(item.second.data(),item.second.size(),file.sha256);}
         uint8_t digest[32]{};digest[0]=uint8_t(scenario+1);uint64_t token=0;
         assert(provisionBegin(*profile,digest,hardware,backend,&token,dataBackend)==RISC_BANK_OK);
         risc_bank_status_v1 status{};status.struct_size=sizeof(status);
         for(unsigned i=0;i<5000&&!transaction->stagingStore(token);++i)assert(provisionStep(token,&status)==RISC_BANK_OK);
         assert(transaction->stagingStore(token));index=0;
         for(auto& item:files){for(size_t at=0;at<item.second.size();){uint32_t n=std::min<size_t>(4096,item.second.size()-at);assert(provisionWrite(token,index,item.second.data()+at,n)==RISC_BANK_OK);at+=n;}++index;}
         if(scenario>=15 && scenario<=17)risc_test_psram_fail_after=int(scenario-15);
         const int32_t result=provisionFinish(token);risc_test_psram_fail_after=-1;
         assert((result==RISC_BANK_OK)==expected);unavailableImport=nullptr;
         if(expected){for(unsigned i=0;i<5000;++i){assert(transaction->status(&status));if(status.state==RISC_BANK_READY)break;assert(provisionStep(token,&status)==RISC_BANK_OK);}assert(status.state==RISC_BANK_READY);}
         else {assert(provisionActivate(token)==RISC_BANK_STATE);RiscUpdate::Record target{};memcpy(&target,flash.data()+RiscUpdate::JournalOffset+4096,sizeof(target));assert(!RiscUpdate::validRecord(target,1));}
         assert(provisionAbort(token)==RISC_BANK_OK && !candidateCpu && !provisionState && !provisionFiles && hardwareCalls==0);
         uint8_t preserved[32];SHA256(flash.data()+RiscUpdate::StoreOffset[0],RiscUpdate::StoreBytes,preserved);assert(!memcmp(preserved,record.storeSha,32));
       }
       std::cout<<"Production native full-graph/image admission:27 role/import/board/backend/OOM/cohort/IQ lifecycle scenarios PASS; zero provider or hardware execution\n";
       return 0;
     }
     auto profile=std::make_unique<RiscProvision::Profile>();profile->count=3;
     const char* names[]={"boot.json","board.json","default.elf"};
     const char* json[]={R"({"board":"board.json","default_app":"default.elf","drivers":[]})",R"({"schema":"riscrte.board-hardware","schema_version":1,"board_id":"test","revision":"unspecified","buses":[],"devices":[]})"};
     std::vector<uint8_t> payload[3];for(unsigned i=0;i<2;++i)payload[i].assign(json[i],json[i]+strlen(json[i]));payload[2]=elf("memcpy");
     for(unsigned i=0;i<3;++i){strcpy(profile->files[i].path,names[i]);profile->files[i].bytes=payload[i].size();SHA256(payload[i].data(),payload[i].size(),profile->files[i].sha256);}
     uint8_t digest[32]{};digest[0]=0x42;uint64_t token=0;
     auto hardware=admissionHardware();
     assert(provisionBegin(*profile,digest,RiscCpu::Hardware{},nullptr,&token)==RISC_BANK_UNAVAILABLE && !token && writes==0);
     ownerEnabled=false;assert(provisionBegin(*profile,digest,hardware,nullptr,&token)==RISC_BANK_UNAVAILABLE && !token);ownerEnabled=true;
     assert(provisionBegin(*profile,digest,hardware,nullptr,&token)==RISC_BANK_OK && token);
     RiscBoot::Runtime blocked({own,nullptr,nullptr,nullptr});assert(!bind(blocked));
     risc_bank_status_v1 status{};status.struct_size=sizeof(status);
     for(unsigned i=0;i<5000 && !transaction->stagingStore(token);++i)assert(provisionStep(token,&status)==RISC_BANK_OK);
     assert(transaction->stagingStore(token));assert(provisionWrite(token+1,0,payload[0].data(),1)==RISC_BANK_STATE);
     assert(provisionActivate(token)==RISC_BANK_STATE);
     for(size_t i=0;i<3;++i)for(size_t at=0;at<payload[i].size();){size_t n=std::min<size_t>(4096,payload[i].size()-at);
       assert(provisionWrite(token,i,payload[i].data()+at,n)==RISC_BANK_OK);at+=n;}
     if(mode=="provision-abort"){
       assert(provisionAbort(token)==RISC_BANK_OK && exitSafe());assert(!provisionFiles && !provisionProfile && !provisionToken);
       assert(provisionWrite(token,0,payload[0].data(),1)==RISC_BANK_STATE);assert(bind(blocked));
     }else if(mode=="provision-close-retained"){
       failAdmissionClose=true;assert(provisionFinish(token)==RISC_BANK_INTEGRITY);
       assert(provisionReadRetained && candidateCpu && retainedAdmissionRuntime && retainedAdmissionFile && retainedAdmissionBytes && failedAdmissionCloses==1);
       assert(provisionAbort(token)==RISC_BANK_RETAINED && failedAdmissionCloses==1);
       assert(!bind(blocked) && !exitSafe());assert(!provisionRestart(token) && restarts==0);
       assert(provisionActivate(token)==RISC_BANK_UNAVAILABLE);
     }else{
       assert(provisionFinish(token)==RISC_BANK_OK);
       if(mode=="provision-corrupt")flash[RiscUpdate::StoreOffset[1]+1]^=1;
       int32_t result=0;for(unsigned i=0;i<5000;++i){assert(transaction->status(&status));if(status.state==RISC_BANK_READY)break;result=provisionStep(token,&status);if(result)break;}
       if(mode=="provision-corrupt"){assert(result==RISC_BANK_INTEGRITY);assert(provisionActivate(token)==RISC_BANK_STATE);assert(provisionAbort(token)==RISC_BANK_OK);}
       else {assert(status.state==RISC_BANK_READY);selectFailure=mode=="provision-unknown";
         assert(provisionActivate(token)==(selectFailure?RISC_BANK_RETAINED:RISC_BANK_OK));assert(provisionAbort(token)==RISC_BANK_STATE);
         restartEnabled=false;assert(!provisionRestart(token) && restarts==0);restartEnabled=true;
         assert(!provisionRestart(token) && restarts==1);}
     }
     assert(hardwareCalls==0 && bool(candidateCpu)==(mode=="provision-close-retained"));
     uint8_t preserved[32];SHA256(flash.data()+RiscUpdate::StoreOffset[0],RiscUpdate::StoreBytes,preserved);assert(!memcmp(preserved,record.storeSha,32));
     SHA256(flash.data()+0x10000,imageSize,preserved);assert(!memcmp(preserved,record.firmwareSha,32));
   }
   if(restarting){
     using namespace RiscBankStore;
     firmware(1,"0.1.12");std::vector<uint8_t> payload(flash.begin()+RiscUpdate::FirmwareOffset[1],flash.begin()+RiscUpdate::FirmwareOffset[1]+imageSize);
     risc_bank_image_v1 image{};image.struct_size=sizeof(image);image.size=payload.size();image.store_abi=RiscUpdate::StoreAbi;
     memcpy(image.active_store_sha256,record.storeSha,32);SHA256(payload.data(),payload.size(),image.sha256);
     replacingFirmware=true;uint64_t token=0;assert(transaction->begin(false,image,&token)==RISC_BANK_OK);
     assert(!api.restart(nullptr,token) && restarts==0);
     auto advance=[&](uint32_t destination){
       risc_bank_status_v1 status{};status.struct_size=sizeof(status);
       for(unsigned steps=0;steps<4096;++steps){assert(transaction->status(&status));if(status.state==destination)return;assert(transaction->step(token,&status)==RISC_BANK_OK);}
       assert(false);
     };
     advance(RISC_BANK_RECEIVING);
     for(uint32_t at=0;at<payload.size();at+=4096)assert(transaction->write(token,payload.data()+at,std::min(size_t(4096),payload.size()-at))==RISC_BANK_OK);
     assert(transaction->finish(token)==RISC_BANK_OK);advance(RISC_BANK_READY);
     selectFailure=mode=="restart-unknown";
     assert(transaction->activate(token)==(selectFailure?RISC_BANK_RETAINED:RISC_BANK_OK));
     RiscUpdate::ProvisionAttempt ordinaryAttempt{};memcpy(&ordinaryAttempt,flash.data()+RiscUpdate::JournalOffset+4096+RiscUpdate::AttemptOffset,sizeof(ordinaryAttempt));
     assert(RiscUpdate::emptyAttempt(ordinaryAttempt)&&selectorCalls==1); // no provisioning policy added to ordinary updates
     assert(exitSafe()!=selectFailure);assert(!api.restart(nullptr,token+1) && restarts==0);
     restartEnabled=false;assert(!api.restart(nullptr,token) && restarts==0);restartEnabled=true;
     ownerEnabled=false;assert(!api.restart(nullptr,token) && restarts==0);ownerEnabled=true;
     operationEnabled=false;assert(!api.restart(nullptr,token) && restarts==0);operationEnabled=true;
     assert(!api.restart(nullptr,token) && restarts==1); // Fake restart returns; actual ESP restart does not.
     assert(transaction->abort(token)==RISC_BANK_STATE && confirms==0);
   }else if(!provisioning){
     RiscBankStore::rejectBoot();assert(rollbacks==(mode=="bad-layout"?0u:1u) && confirms==0);
   }
 }else if(mode=="blank-record"){
   assert(!RiscBankStore::prepareBoot(own,safe,safe));assert(writes==0 && confirms==0);
 }else{
   using namespace RiscBankStore;
   isOwner=own;operationIsSafe=safe;activeBank=0;
   scratch=new Scratch;
   for(unsigned b=0;b<2;++b)for(unsigned r=0;r<2;++r)parts[b][r]=&table[b*2+r];
   firmware(1,"0.1.12");replacingFirmware=true;assert(validateFirmware(nullptr,1,imageSize));
   for(const char* v:{RISC_BUILD_VERSION,"0.1.10","00.1.12","4294967296.0.0","1.0","1.2.3-rc"}){firmware(1,v);assert(!validateFirmware(nullptr,1,imageSize));}
   firmware(1,"0.1.12",RiscUpdate::StoreAbi==1?"2":"1");assert(!validateFirmware(nullptr,1,imageSize));
   firmware(1,RISC_BUILD_VERSION);replacingFirmware=false;assert(validateFirmware(nullptr,1,imageSize));
   assert(!validateFirmware(nullptr,1,imageSize-1));
   uint8_t byte=0;assert(!write(nullptr,0,0,0,&byte,1));assert(!erase(nullptr,0,1,0));
   assert(!write(nullptr,1,1,RiscUpdate::StoreBytes,&byte,1));
   assert(!write(nullptr,1,0,RiscUpdate::FirmwareBytes,&byte,1));
   activeBank=1;assert(!write(nullptr,0,0,RiscUpdate::FirmwareBytes,&byte,1));assert(!erase(nullptr,0,0,RiscUpdate::FirmwareBytes));activeBank=0;
   ownerEnabled=false;assert(!write(nullptr,1,0,0,&byte,1));ownerEnabled=true;
   operationEnabled=false;
   assert(!write(nullptr,1,0,0,&byte,1) && !erase(nullptr,1,1,0) && !read(nullptr,1,0,0,&byte,1));
   assert(!validateFirmware(nullptr,1,imageSize));operationEnabled=true;
   assert(writes==0);
   assert(allowedImport("memcpy") && allowedImport("risc_runtime_get_api"));
   assert(!allowedImport("esp_partition_write") && !allowedImport("fopen") && !allowedImport("esp_restart"));
   auto goodElf=elf("memcpy");assert(admitElf(goodElf.data(),goodElf.size()));
   auto goodTables=hiddenImport("memcpy");assert(admitElf(goodTables.data(),goodTables.size()));
   unavailableImport="memcpy";assert(!admitElf(goodElf.data(),goodElf.size()));assert(!admitElf(goodTables.data(),goodTables.size()));unavailableImport=nullptr;
   for(bool init:{false,true})for(bool fini:{false,true}){auto hooks=lifecycle(init,fini);assert(admitElf(hooks.data(),hooks.size())==(init==fini));}
   auto localHooks=lifecycle(true,true,false);assert(!admitElf(localHooks.data(),localHooks.size()));
   for(const char* import:{"esp_partition_write","fopen","xTaskCreate","esp_restart","printf","puts","putchar"}){
     auto badElf=elf(import);assert(!admitElf(badElf.data(),badElf.size()));
     badElf=hiddenImport(import);assert(esp_elf_validate_file(badElf.data(),badElf.size()));assert(!admitElf(badElf.data(),badElf.size()));}
   auto localMain=elf("memcpy");reinterpret_cast<elf32_sym_t*>(localMain.data()+416)[1].info=STT_FUNC;
   assert(esp_elf_validate_file(localMain.data(),localMain.size()));assert(!admitElf(localMain.data(),localMain.size()));
   auto unnamedImport=elf("memcpy");reinterpret_cast<elf32_sym_t*>(unnamedImport.data()+416)[2].name=0;
   assert(esp_elf_validate_file(unnamedImport.data(),unnamedImport.size()));assert(!admitElf(unnamedImport.data(),unnamedImport.size()));
   auto duplicateMain=elf("memcpy");reinterpret_cast<elf32_shdr_t*>(duplicateMain.data()+64)[3].size=4*sizeof(elf32_sym_t);
   auto* duplicateSymbols=reinterpret_cast<elf32_sym_t*>(duplicateMain.data()+416);duplicateSymbols[3]=duplicateSymbols[1];
   assert(esp_elf_validate_file(duplicateMain.data(),duplicateMain.size()));assert(!admitElf(duplicateMain.data(),duplicateMain.size()));
   auto staticMain=hiddenImport("app_main");reinterpret_cast<elf32_sym_t*>(staticMain.data()+416)[1].name=0;
   auto* staticSymbols=reinterpret_cast<elf32_sym_t*>(staticMain.data()+640);staticSymbols[1].value=0x100;staticSymbols[1].shndx=2;
   assert(esp_elf_validate_file(staticMain.data(),staticMain.size()));assert(!admitElf(staticMain.data(),staticMain.size()));
   auto many=manySymbols();unsigned before=delays;assert(admitElf(many.data(),many.size()) && delays>=before+2);
   unsafeAfterDelay=delays+2;assert(!admitElf(many.data(),many.size()));operationEnabled=true;unsafeAfterDelay=0;
   delayScale=16000;assert(!admitElf(many.data(),many.size()));delayScale=1;
   goodElf[0]=0;assert(!admitElf(goodElf.data(),goodElf.size()));
   delete scratch;scratch=nullptr;
 }
#ifdef RISC_PAIRED_APP_DATA
 for(size_t at=0x270000;at<0x2f0000;++at)assert(flash[at]==0x5a);
#endif
 std::cout<<"Production native bank adapter: "<<mode<<" PASS\n";
}
