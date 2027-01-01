// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NativeMetal contributors. From AdrenoMetal (https://github.com/UniXNU/AdrenoMetal) at ce5e19e33e05, NativeBridgeMetalFrontend.mm;
// MIT licence, its text in LICENSE.AdrenoMetal beside this file. Adopted for Scion's plug-in (HakiosMetal.bundle with METAL=vk,
// userland/src/metalvk/HakiosMetalVK.mm; changes by the HakiOS authors, MIT, each marked "Scion:").
// Native Metal API frontend over the bridge (bridge/NativeMetalObjects.h): the metal2vulkan runtime on Turnip, on the Adreno 740 through
// NativeAdreno. Same shape as the offline frontend: the device is a dynamically allocated subclass of the target's own _MTLDevice that
// only adds this file's implementations; every other object is an own class answering the Metal protocol methods it implements.
// Every result comes from the runtime and the GPU: a refused call returns nil/NO with the runtime's reason, an encoder call the runtime
// refuses fails its command buffer (status Error, handlers run) instead of being dropped. A selector this frontend does not implement is
// reported through the missing-selector hook before the usual exception, so a hardware run names the gap.
// Shared events work within this process (no cross-process handle yet). Not yet implemented here: heaps, argument buffers, indirect commands, drawables/presentation.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOSurface/IOSurfaceRef.h>
#import <objc/message.h>
#import <objc/runtime.h>
#include <dispatch/dispatch.h>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <pthread.h>
#include <string>
#include <unordered_map>
#include <vector>
#include <sys/mman.h>
#include <CommonCrypto/CommonDigest.h>
#include <dlfcn.h>
#include <execinfo.h>
#include <mach/mach.h>
#include <malloc/malloc.h>
#include <thread>
#include <fcntl.h>
#include <sys/sysctl.h>
#include <unistd.h>
#include "bridge/NativeMetalObjects.h"   // Scion: tools/metal/bridge/ (the build gives -I tools/metal)
#include "bridge/NBStitchGraph.h"   // the stitching decision, shared by both copies and host-tested
#include "bridge/NBMetallibFunction.h"   // where a function module sits in its carried bytes, shared and host-tested
#include "bridge/NBAirReflection.h"   // reflection from the function's own AIR metadata, shared and host-tested
#include "NativeBridgeMetalFrontend.h"
#include "NativeHostAlias.h"

extern "C" void sys_dcache_flush(void *start, size_t length);

static NmbDevice *gDevice;
static id gDeviceObject;
static uint64_t gRegistryID;
static NSString *gName;
static void (*gMissing)(const char *, const char *);

// Scion: Metal's asynchronous compilation must not compile on its caller's
// render/run-loop thread. One process-wide worker serializes compilation rather
// than starting an unbounded number of simultaneous translation attempts.
static void compileAsync(dispatch_block_t work) {
 static dispatch_queue_t queue;
 static dispatch_once_t once;
 dispatch_once(&once,^{queue=dispatch_queue_create("scion.metal.compiler",DISPATCH_QUEUE_SERIAL);});
 dispatch_async(queue,^{@autoreleasepool {work();}});
}

// What this device has been asked and refused, for the plugin's status line (native_bridge_metal_status): commits, render/compute pipelines made,
// refusals, and the last two refusals' texts. Counters only; nothing here changes a result.
static std::atomic<uint64_t> gCommits,gCommitFailures,gPipelines,gProblems,gCompleted;
// What the render server actually asks of the GPU (int-141: 59 commits in 200 s, and a desktop that behaves like CPU compositing): render passes,
// draws, the pixels of their first colour attachment, compute dispatches, blits and the largest pass (pixels).
static std::atomic<uint64_t> gPasses,gDraws,gPassPixels,gDispatches,gBlits,gBiggestPass,gFullScreenPasses;
// Where the time goes on the CPU side of the bridge: pipeline, library and function creation (count, total and slowest, in microseconds), and the
// last commits with what each held and how long the GPU took (commit to completion).
static uint64_t nowUs() {return clock_gettime_nsec_np(CLOCK_UPTIME_RAW)/1000;}
struct Timed {std::atomic<uint64_t> count{0},total{0},slowest{0};
 void add(uint64_t began){const uint64_t took=nowUs()-began;count++;total+=took;uint64_t seen=slowest.load();while(took>seen && !slowest.compare_exchange_weak(seen,took)){}}};
static Timed gTimePipeline,gTimeLibrary,gTimeFunction,gTimeEncodeToCommit;
static Timed gTimeWaitScheduled,gTimeWaitCompleted;
static Timed gTimeResourceWait;
static std::atomic<uint64_t> gResourceChecks,gResourceSkipped;
static Timed gTimeSurfaceFlush;
static std::atomic<uint64_t> gSurfaceFlushBytes,gSurfaceFlushDuplicates;
struct EncodedWork {uint32_t passes,draws,dispatches,blits;uint64_t pixels;};
struct CommitRecord {uint64_t committedUs=0,callbackUs=0,ageUs=0;int64_t scheduledUs=-1;uint32_t index=0;EncodedWork work={};};
static CommitRecord gCommitRing[32];
// Where the time between two render commits goes, by how long that interval was: [0] under 11 ms, [1] to 16.7, [2] to 33, [3] to 200 ms
// (longer ones are idle). pg = the earlier render buffer's commit-to-callback, enc = this buffer's creation-to-commit, res = what is left
// (negative when the two overlapped), kpx = the earlier one's thousands of pixels, hv = how many earlier ones were over 30 Mpx.
// ---- frame trace: one record per command buffer and per wait, appended to a file by a writer thread ----
// The file is read by the kernel's diagnostic export (BootDiagExport.c lists it), so a hang or a reset still leaves everything up to then.
// 72-byte records: type 1 command buffer {idx, t0 created, t1 committed, t2 scheduled (0: unknown), t3 completion callback, a passes, b draws,
// c thousands of pixels, d blits, tid creator thread, cpu0/cpu1 its cumulative CPU microseconds at creation and at commit, tid2 committing
// thread}; type 2 waitUntilCompleted {t0 begin, t1 end, tid, a caller (low 32 bits), cpu0 the thread's CPU time at the start, cpu1 at the end};
// type 3 the same for waitUntilScheduled; type 4 a thread's name {tid, 24 characters in t0..t2}. Times are nowUs().
struct TraceRec {uint32_t type,idx;uint64_t t0,t1,t2,t3;uint32_t a,b,c,d,tid,cpu0,cpu1,tid2;};
static_assert(sizeof(TraceRec)==72,"trace record");
static TraceRec gTrace[16384];
static std::atomic<uint32_t> gTraceHead{0};
static std::atomic<bool> gTraceStarted{false};
static uint32_t threadCpuUs() {
 thread_basic_info_data_t info;mach_msg_type_number_t count=THREAD_BASIC_INFO_COUNT;
 if(thread_info(pthread_mach_thread_np(pthread_self()),THREAD_BASIC_INFO,(thread_info_t)&info,&count)!=KERN_SUCCESS)return 0;
 return (uint32_t)((uint64_t)(info.user_time.seconds+info.system_time.seconds)*1000000ull+(uint64_t)(info.user_time.microseconds+info.system_time.microseconds));
}
static uint32_t threadIdLow() {uint64_t id=0;pthread_threadid_np(NULL,&id);return (uint32_t)id;}
static void tracePush(const TraceRec &rec) {
 const uint32_t at=gTraceHead.fetch_add(1);
 gTrace[at%16384]=rec;
 gTrace[at%16384].idx=rec.type==1?rec.idx:at;
}
static void traceStartWriter();
// type 5 swap served by the scanout client: {idx, t0 offer arrived, t1 GPU copy returned, t2 swap completed, a sequence, b result}
extern "C" void NBTraceSwap(uint64_t offered,uint64_t copied,uint64_t completed,uint32_t sequence,uint32_t result) {
 TraceRec rec={};rec.type=5;rec.t0=offered;rec.t1=copied;rec.t2=completed;rec.a=sequence;rec.b=result;tracePush(rec);
 traceStartWriter();
}
static void traceNote(uint32_t tid) {
 static std::atomic<uint32_t> seen[64];
 for(unsigned i=0;i<64;i++){uint32_t v=seen[i].load();if(v==tid)return;if(!v){uint32_t zero=0;if(seen[i].compare_exchange_strong(zero,tid))break;if(seen[i].load()==tid)return;}}
 TraceRec rec={};rec.type=4;rec.tid=tid;pthread_getname_np(pthread_self(),(char *)&rec.t0,24);tracePush(rec);
}

// ---- sampler: where the render thread's CPU goes between a command buffer's creation and its commit ----
// A thread suspends the render thread every 500 us while it is inside that window and keeps the program counter plus the frame-pointer chain in a
// ring (no allocation, no locks: the suspended thread may hold any). The writer thread resolves the addresses with dladdr and rewrites cpu.profile
// every few seconds: L = samples whose leaf is that symbol, I = samples with that symbol anywhere in the chain.
static std::atomic<mach_port_t> gSampleThread{0};
static std::atomic<uint64_t> gSampleTop{0};
struct StackSample {uint64_t frames[8];};
static StackSample gSamples[8192];
static std::atomic<uint32_t> gSampleHead{0};
static std::atomic<bool> gSamplerStarted{false};
static void sampleWindowOpen() {
#ifndef NB_SAMPLER
 return;   // the sampler suspends the render thread 2000 times a second: off unless asked for
#endif
 char name[32]={};pthread_getname_np(pthread_self(),name,sizeof name);
 if(strncmp(name,"com.apple.coreanimation",23))return;
 gSampleTop.store((uint64_t)pthread_get_stackaddr_np(pthread_self()));
 gSampleThread.store(pthread_mach_thread_np(pthread_self()));
 if(!gSamplerStarted.exchange(true))std::thread([]{
  pthread_setname_np("frame-sampler");
  for(;;) {
   usleep(500);
   const mach_port_t port=gSampleThread.load();
   if(!port)continue;
   if(thread_suspend(port)!=KERN_SUCCESS)continue;
   arm_thread_state64_t state;mach_msg_type_number_t count=ARM_THREAD_STATE64_COUNT;
   StackSample sample={};
   if(thread_get_state(port,ARM_THREAD_STATE64,(thread_state_t)&state,&count)==KERN_SUCCESS) {
    const uint64_t mask=0x0000007fffffffffull,top=gSampleTop.load();
    const uint64_t sp=arm_thread_state64_get_sp(state);
    unsigned n=0;
    sample.frames[n++]=arm_thread_state64_get_pc(state)&mask;
    sample.frames[n++]=arm_thread_state64_get_lr(state)&mask;
    uint64_t fp=arm_thread_state64_get_fp(state)&mask;
    while(n<8 && fp>=sp && fp+16<=top && !(fp&15)) {
     const uint64_t *record=(const uint64_t *)fp;
     sample.frames[n++]=record[1]&mask;
     const uint64_t next=record[0]&mask;
     if(next<=fp)break;
     fp=next;
    }
   }
   thread_resume(port);
   if(sample.frames[0])gSamples[gSampleHead.fetch_add(1)%8192]=sample;
  }
 }).detach();
}
static void sampleWindowClose() {
 if(gSampleThread.load()==pthread_mach_thread_np(pthread_self()))gSampleThread.store(0);
}
static void sampleWriteProfile(uint32_t &consumed,int &fd,const char *const *paths) {
 static std::unordered_map<uint64_t,std::string> names;
 static std::unordered_map<std::string,uint32_t> leaf,inclusive;
 struct AddressCount {uint32_t leaf=0,inclusive=0;};
 static std::unordered_map<uint64_t,AddressCount> addresses;
 static uint32_t total=0,rounds=0;
 const uint32_t head=gSampleHead.load();
 if(head-consumed>8000)consumed=head-8000;
 auto resolve=[&](uint64_t address)->const std::string & {
  auto it=names.find(address);if(it!=names.end())return it->second;
  Dl_info info={};std::string name;
  if(dladdr((const void *)address,&info)){
   const char *image=info.dli_fname?strrchr(info.dli_fname,'/'):NULL;image=image?image+1:(info.dli_fname?info.dli_fname:"?");
   char text[256];
   if(info.dli_sname)snprintf(text,sizeof text,"%s`%s+%llu",image,info.dli_sname,(unsigned long long)(address-(uint64_t)info.dli_saddr));
   else snprintf(text,sizeof text,"%s`+0x%llx",image,(unsigned long long)(address-(uint64_t)info.dli_fbase));
   name=text;
  } else name="?";
  return names[address]=name;
 };
 while(consumed<head) {
  const StackSample &sample=gSamples[consumed%8192];++consumed;++total;
  leaf[resolve(sample.frames[0])]++;
  addresses[sample.frames[0]].leaf++;
  for(unsigned i=0;i<8 && sample.frames[i];i++){bool dup=false;for(unsigned j=0;j<i;j++)if(sample.frames[j]==sample.frames[i])dup=true;if(!dup)addresses[sample.frames[i]].inclusive++;}
  std::string seen[8];unsigned count=0;
  for(unsigned i=0;i<8 && sample.frames[i];i++) {
   std::string name=resolve(sample.frames[i]);
   const size_t plus=name.rfind('+');if(plus!=std::string::npos && i>0)name.resize(plus);
   bool dup=false;for(unsigned j=0;j<count;j++)if(seen[j]==name)dup=true;
   if(!dup){seen[count++]=name;inclusive[name]++;}
  }
 }
 if(++rounds%12)return;
 if(fd<0)for(int i=0;i<2 && fd<0;i++)fd=open(paths[i],O_WRONLY|O_CREAT|O_TRUNC,0644);
 if(fd<0)return;
 auto top=[&](std::unordered_map<std::string,uint32_t> &map,char tag,unsigned limit,std::string &out) {
  std::vector<std::pair<uint32_t,std::string>> rows;
  for(auto &entry:map)rows.push_back({entry.second,entry.first});
  std::sort(rows.rbegin(),rows.rend());
  for(unsigned i=0;i<rows.size() && i<limit;i++){char line[320];snprintf(line,sizeof line,"%c %u %s\n",tag,rows[i].first,rows[i].second.c_str());out+=line;}
 };
 std::string out="samples "+std::to_string(total)+"\n";
 top(leaf,'L',60,out);top(inclusive,'I',90,out);
 {   // exact addresses (image path, offset in the image) for offline symbolization, the busiest ones
  std::vector<std::pair<uint32_t,uint64_t>> rows;
  for(auto &entry:addresses)rows.push_back({entry.second.inclusive,entry.first});
  std::sort(rows.rbegin(),rows.rend());
  for(unsigned i=0;i<rows.size() && i<1500;i++){
   Dl_info info={};if(!dladdr((const void *)rows[i].second,&info) || !info.dli_fname)continue;
   char line[400];snprintf(line,sizeof line,"A %u %u %s 0x%llx\n",rows[i].first,addresses[rows[i].second].leaf,info.dli_fname,(unsigned long long)(rows[i].second-(uint64_t)info.dli_fbase));
   out+=line;
  }
 }
 ftruncate(fd,0);lseek(fd,0,SEEK_SET);
 if(write(fd,out.data(),out.size())<0)return;
}
static void traceStartWriter() {
 // Scion: the frame trace (a thread writing frames.trace and cpu.profile under backboardd's caches every 0.4 s) only when asked for.
 static const bool wanted=getenv("HAKIOS_METAL_TRACE")!=nullptr;
 if(!wanted)return;
 bool expected=false;
 if(!gTraceStarted.compare_exchange_strong(expected,true))return;
 std::thread([]{
  pthread_setname_np("frame-trace");
  int fd=-1;
  static const char *const paths[]={"/private/var/mobile/Library/Caches/com.apple.backboardd/m2v/frames.trace","/private/var/root/Library/Caches/com.apple.backboardd/m2v/frames.trace"};
  uint32_t written=0,sampled=0;int profileFd=-1;
  static const char *const profilePaths[]={"/private/var/mobile/Library/Caches/com.apple.backboardd/m2v/cpu.profile","/private/var/root/Library/Caches/com.apple.backboardd/m2v/cpu.profile"};
  for(;;) {
   usleep(400000);
   sampleWriteProfile(sampled,profileFd,profilePaths);
   if(fd<0)for(const char *path:paths){fd=open(path,O_WRONLY|O_CREAT|O_TRUNC,0644);if(fd>=0)break;}
   if(fd<0)continue;
   uint32_t head=gTraceHead.load();
   if(head<written+4)continue;
   head-=4;                                   // records still being filled stay for the next round
   if(head-written>16000)written=head-16000;   // the ring lapped the writer: the oldest are gone
   while(written<head){
    uint32_t n=head-written;const uint32_t room=16384-written%16384;if(n>room)n=room;
    if(write(fd,&gTrace[written%16384],n*sizeof(TraceRec))<0)break;
    written+=n;
   }
  }
 }).detach();
}

struct FrameAttribution {
 uint64_t prevCommitUs=0,prevCtcUs=0,prevKpx=0;
 struct Bin {uint32_t n=0,heavy=0;uint64_t sumI=0,sumPg=0,sumEnc=0,sumKpx=0;int64_t sumRes=0;} bins[4];
};
static FrameAttribution gAttribution;
// Who calls waitUntilCompleted: the caller's return address (the 36 low bits) and its caller's, with a count and the total wait.
struct WaitCaller {std::atomic<uint64_t> lr{0},lr2{0};std::atomic<uint32_t> n{0};std::atomic<uint64_t> us{0};char thread[24]={0},symbol[28]={0};};
static WaitCaller gWaitCallers[8];
static void noteWaitCaller(uint64_t lr,uint64_t lr2,uint64_t us) {
 for(unsigned i=0;i<8;i++) {
  uint64_t seen=gWaitCallers[i].lr.load();
  if(!seen){uint64_t zero=0;if(gWaitCallers[i].lr.compare_exchange_strong(zero,lr)){
   gWaitCallers[i].lr2=lr2;pthread_getname_np(pthread_self(),gWaitCallers[i].thread,sizeof gWaitCallers[i].thread);
   Dl_info info;if(dladdr((void*)(uintptr_t)lr2,&info)&&info.dli_sname)strlcpy(gWaitCallers[i].symbol,info.dli_sname,sizeof gWaitCallers[i].symbol);
  }seen=gWaitCallers[i].lr.load();}
  if(seen==lr){gWaitCallers[i].n++;gWaitCallers[i].us+=us;return;}
 }
}
static std::mutex gCommitLock;
// Command buffers committed in the last windowUs microseconds (at most the ring's 32): shader priming waits while the render server animates.
extern "C" unsigned native_bridge_metal_recent_commits(uint64_t windowUs) {
 const uint64_t now=nowUs();unsigned n=0;
 std::lock_guard<std::mutex> lock(gCommitLock);
 for(const CommitRecord &r: gCommitRing)if(r.index && r.committedUs<=now && now-r.committedUs<=windowUs)n++;
 return n;
}
static std::mutex gProblemLock;
static char gLastProblems[2][200];
// The process's first problem, kept: a client process has no telemetry table, and its first refusal is usually the cause of the rest.
static char gFirstProblem[200];
// Called once with the first problem, on the thread that hit it: a polling reader missed WidgetRenderer's, which crashed within its first second.
void (*native_bridge_metal_problem_hook)(const char *);
static void noteProblem(NSString *what) {
 gProblems++;
 std::lock_guard<std::mutex> lock(gProblemLock);
 // A device answer the runtime lacks is reported at creation in every process and is harmless: the first problem is the next one.
 if(!gFirstProblem[0] && ![what hasPrefix:@"native-metal: no device answer"]) {
  strlcpy(gFirstProblem,what.UTF8String?:"?",sizeof gFirstProblem);
  if(native_bridge_metal_problem_hook)native_bridge_metal_problem_hook(gFirstProblem);
 }
 memcpy(gLastProblems[1],gLastProblems[0],sizeof gLastProblems[0]);
 strlcpy(gLastProblems[0],what.UTF8String?:"?",sizeof gLastProblems[0]);
}
#define NBLOG(...) do{NSString *nbText=[NSString stringWithFormat:__VA_ARGS__];NSLog(@"%@",nbText);noteProblem(nbText);}while(0)

// The perf bracket: metal.perf only counts as a measurement with clock and temperature during
// the measured stretch (glmetal10 measured 2.30 ms hot and 8.00 ms cold with no DVFS line
// inside the stretch, so the exact clock stayed unisolated). The kernel says its DVFS summary
// -- clock, cap, load, GPU temperature and milliseconds per MHz -- every ten seconds on the
// console, without a timestamp of its own. This heartbeat brackets it: while command buffers
// keep committing, one timestamped line every two seconds with the commit and pass counts and
// the hottest thermal sensor the kernel publishes, so a DVFS line falling between two
// heartbeat lines is inside the measured stretch by construction, and a stretch with no DVFS
// line inside its bracket is not a measurement and is not repeated until it is. Idle processes
// say nothing: the line only goes out when commits moved since the last one.
static void nbPerfHeartbeatStart() {
 static std::atomic<bool> started;
 if(started.exchange(true))return;
 std::thread([]{
  uint64_t saidCommits=0,saidAt=0;
  for(;;) {
   usleep(500000);
   const uint64_t commits=gCommits.load(),now=nowUs();
   if(commits==saidCommits || now-saidAt<2000000)continue;
   int thermalMc=0;size_t size=sizeof thermalMc;
   const bool thermal=sysctlbyname("kern.hakios.thermal_max_mc",&thermalMc,&size,nullptr,0)==0;
   NSLog(@"native-metal: perf bracket t=%llu ms commits=%llu passes=%llu thermal=%@",
       (unsigned long long)(now/1000),(unsigned long long)commits,
       (unsigned long long)gPasses.load(),
       thermal?[NSString stringWithFormat:@"%d.%d C",thermalMc/1000,thermalMc%1000/100]:@"unreported");
   saidCommits=commits;saidAt=now;
  }
 }).detach();
}
// Large allocations, censused with the live and peak totals this frontend is holding, and a
// memory-pressure source that hands the allocator's free pages back and logs the footprint it
// saw. The glmetal11 respring followed metal.mem.room passing at a 2567 MB footprint: the
// test's own 32 buffers of 48 MB are 1536 MB of that, and the rest was never separated from
// the tab's accumulated work. Nothing here hides or shrinks an allocation: the census names
// what is live when pressure arrives, and the relief only returns pages already free.
static std::atomic<uint64_t> gLargeLiveBytes,gLargePeakBytes;
static uint64_t nbFootprintBytes() {
 task_vm_info_data_t info;mach_msg_type_number_t count=TASK_VM_INFO_COUNT;
 if(task_info(mach_task_self(),TASK_VM_INFO,(task_info_t)&info,&count)!=KERN_SUCCESS)return 0;
 return info.phys_footprint;
}
static void nbNoteLargeAlloc(const char *kind,uint64_t bytes,uint64_t options,NSString *caller) {
 if(bytes<(16ull<<20))return;
 const uint64_t live=gLargeLiveBytes.fetch_add(bytes)+bytes;
 uint64_t peak=gLargePeakBytes.load();
 while(live>peak && !gLargePeakBytes.compare_exchange_weak(peak,live)){}
 NSLog(@"native-metal: large alloc %s %llu MB options 0x%llx storage %llu live %llu MB peak %llu MB footprint %llu MB caller %@",
     kind,(unsigned long long)(bytes>>20),(unsigned long long)options,(unsigned long long)((options>>4)&0xf),(unsigned long long)(live>>20),
     (unsigned long long)(gLargePeakBytes.load()>>20),
     (unsigned long long)(nbFootprintBytes()>>20),caller);
}
static void nbNoteLargeFree(uint64_t bytes) {
 if(bytes<(16ull<<20))return;
 uint64_t live=gLargeLiveBytes.load();
 while(live && !gLargeLiveBytes.compare_exchange_weak(live,live>bytes?live-bytes:0)){}
 NSLog(@"native-metal: large free %llu MB live %llu MB footprint %llu MB",
     (unsigned long long)(bytes>>20),(unsigned long long)(gLargeLiveBytes.load()>>20),
     (unsigned long long)(nbFootprintBytes()>>20));
}
static void nbMemoryPressureStart() {
 static std::atomic<bool> started;
 if(started.exchange(true))return;
 dispatch_source_t source=dispatch_source_create(DISPATCH_SOURCE_TYPE_MEMORYPRESSURE,0,
     DISPATCH_MEMORYPRESSURE_WARN|DISPATCH_MEMORYPRESSURE_CRITICAL,
     dispatch_get_global_queue(QOS_CLASS_UTILITY,0));
 if(!source)return;
 dispatch_source_set_event_handler(source,^{
  const unsigned long level=dispatch_source_get_data(source);
  const uint64_t before=nbFootprintBytes();
  const size_t relieved=malloc_zone_pressure_relief(nullptr,0);
  NSLog(@"native-metal: memory pressure level %lu footprint %llu MB relieved %llu MB large live %llu MB peak %llu MB",
      level,(unsigned long long)(before>>20),(unsigned long long)(relieved>>20),
      (unsigned long long)(gLargeLiveBytes.load()>>20),
      (unsigned long long)(gLargePeakBytes.load()>>20));
 });
 dispatch_resume(source);
}
// The MPSMatrix default.metallib the system image does not carry (glmetal11 metal.mps abort):
// the boot image carries that one file, taken from the same IPSW the system image is selected
// from, at /redwood/lib/mpsmatrix/default.metallib, and a bundle lookup for default.metallib
// in the MPSMatrix bundle that comes back empty is answered with it. Nothing else is
// redirected: any other bundle, name or extension, and any lookup the system answers itself,
// goes through untouched. The permanent fix stays in sysimage/select-system.py, which keeps
// the file in the next system image; this bridge exists because writing that image to its
// partition is outside this front's limits.
static NSURL *(*gOrigURLForResource)(id,SEL,NSString *,NSString *);
static NSString *(*gOrigPathForResource)(id,SEL,NSString *,NSString *);
static bool nbIsMPSMatrixDefault(id bundle,NSString *name,NSString *ext) {
 return [name isEqualToString:@"default"] && [ext isEqualToString:@"metallib"] &&
     [[(NSBundle *)bundle bundleIdentifier] containsString:@"MPSMatrix"] &&
     [[NSFileManager defaultManager] fileExistsAtPath:@"/redwood/lib/mpsmatrix/default.metallib"];
}
static NSURL *nbURLForResource(id self,SEL _cmd,NSString *name,NSString *ext) {
 NSURL *url=gOrigURLForResource(self,_cmd,name,ext);
 if(!url && nbIsMPSMatrixDefault(self,name,ext)) {
  NSLog(@"native-metal: MPSMatrix default.metallib answered from /redwood/lib/mpsmatrix (system image does not carry it)");
  return [NSURL fileURLWithPath:@"/redwood/lib/mpsmatrix/default.metallib"];
 }
 return url;
}
static NSString *nbPathForResource(id self,SEL _cmd,NSString *name,NSString *ext) {
 NSString *path=gOrigPathForResource(self,_cmd,name,ext);
 if(!path && nbIsMPSMatrixDefault(self,name,ext)) {
  NSLog(@"native-metal: MPSMatrix default.metallib answered from /redwood/lib/mpsmatrix (system image does not carry it)");
  return @"/redwood/lib/mpsmatrix/default.metallib";
 }
 return path;
}
static void nbMPSMatrixLibraryBridgeStart() {
 static std::atomic<bool> started;
 if(started.exchange(true))return;
 Method url=class_getInstanceMethod([NSBundle class],@selector(URLForResource:withExtension:));
 Method path=class_getInstanceMethod([NSBundle class],@selector(pathForResource:ofType:));
 if(url)gOrigURLForResource=(NSURL *(*)(id,SEL,NSString *,NSString *))
     method_setImplementation(url,(IMP)nbURLForResource);
 if(path)gOrigPathForResource=(NSString *(*)(id,SEL,NSString *,NSString *))
     method_setImplementation(path,(IMP)nbPathForResource);
}
// The pixel formats textures were asked for (first eight distinct), with how many were refused: native_bridge_metal_formats.
static uint32_t gFormats[8];static unsigned gFormatCount;static std::atomic<uint64_t> gTextureRefusals;
// Textures over IOSurfaces: made, refused, and how many of the requests named a planar surface.
static std::atomic<uint64_t> gSurfaceTextures,gSurfaceRefusals,gSurfacePlanar;
// The last refused surface texture: the check that refused it (1 plane, 2 base, 3 plane range, 4 import, 5 texture), the surface's format,
// planes, requested plane, plane offset, plane row bytes and allocation, and the descriptor's size and pixel format.
struct SurfaceRefusal {uint32_t step,format,planes,plane,pixelFormat;uint64_t offset,row,allocation,width,height;};
static SurfaceRefusal gSurfaceLastRefusal;
// Shader priming's progress (PrimeShaders.h, in the plugin), for the PR row.
extern "C" volatile uint32_t native_prime_compiling,native_prime_libraries_done,native_prime_libraries_total,native_prime_made,native_prime_rate;
static void refuseSurface(uint32_t step,IOSurfaceRef surface,MTLTextureDescriptor *d,NSUInteger plane,uint64_t offset,uint64_t row) {
 gSurfaceRefusals++;
 SurfaceRefusal r={step,surface?IOSurfaceGetPixelFormat(surface):0,surface?(uint32_t)IOSurfaceGetPlaneCount(surface):0,(uint32_t)plane,
                   d?(uint32_t)d.pixelFormat:0,offset,row,surface?IOSurfaceGetAllocSize(surface):0,d?d.width:0,d?d.height:0};
 std::lock_guard<std::mutex> lock(gProblemLock);gSurfaceLastRefusal=r;
}
static void noteFormat(uint32_t format,bool made) {
 std::lock_guard<std::mutex> lock(gProblemLock);
 if(!made)gTextureRefusals++;
 for(unsigned i=0;i<gFormatCount;i++)if(gFormats[i]==format)return;
 if(gFormatCount<8)gFormats[gFormatCount++]=format;
}
static NSError *nbError(NSString *why) {
 return [NSError errorWithDomain:@"org.blu-sharky.native-metal" code:-1 userInfo:@{NSLocalizedDescriptionKey:why?:@"refused"}];
}
static NSString *lastError() {return [NSString stringWithUTF8String:nmb_last_error()];}
// The render pipeline journal: one line per render pipeline creation (when, on which thread, how long, the outcome, both functions with
// every constant value, the attachments, blending and vertex descriptor) appended to pipelines.log in the runtime's cache directory, which
// the board log exports with the caches (CacheExport.h): every pipeline a boot made, or was refused, can be made again on the host.
static std::mutex gJournalLock;
static std::string gJournalPath;
static uint64_t gJournalBegan;
static void journal(const std::string &line) {
 if(gJournalPath.empty())return;
 std::lock_guard<std::mutex> lock(gJournalLock);
 if(FILE *f=fopen(gJournalPath.c_str(),"a")){fwrite(line.data(),1,line.size(),f);fputc('\n',f);fclose(f);}
}

static NSString *nbCallerName(void *address);
static void nbCensusLog(NSString *line);
static bool nbCensusOnce(NSString *key);
static NSString *nbFirstForeignCaller();
static void nbProbeMissingSelector(const char *where,SEL selector);
@interface NBObject : NSObject
@property(atomic,copy) NSString *label;
@property(nonatomic) uint64_t resourceIDValue;   // gpuResourceID, assigned once below
@end
@implementation NBObject
- (id<MTLDevice>)device {return gDeviceObject;}
// A stable identity for this object, assigned from one counter and never reused in the
// process: frameworks key caches by gpuResourceID, and zero or a changing value would alias
// distinct resources. It names the object only; it claims no GPU capability.
- (uint64_t)gpuResourceID {
 static std::atomic<uint64_t> next{1};
 if(!_resourceIDValue)_resourceIDValue=next.fetch_add(1);
 return _resourceIDValue;
}
- (BOOL)respondsToSelector:(SEL)selector {
 const BOOL answer=[super respondsToSelector:selector];
 if(!answer&&selector)nbProbeMissingSelector(class_getName(object_getClass(self)),selector);
 return answer;
}
- (void)doesNotRecognizeSelector:(SEL)selector {
 if(gMissing)gMissing(class_getName(object_getClass(self)),sel_getName(selector));
 noteProblem([NSString stringWithFormat:@"missing %s %s",class_getName(object_getClass(self)),sel_getName(selector)]);
 [super doesNotRecognizeSelector:selector];
}
@end

// Every object class declares the Metal protocol it answers. Frameworks check conformance, not just
// selectors: Core Image's stitched-library path rejected NBFunction with "descriptor.functions[0]
// does not conform to MTLFunction" (glmetal8, 2026-12-30) although the selectors it needed were
// implemented, and SceneKit/MPS may likewise drop objects they do not recognise as Metal's.
// ---- resources ----
// The wait takes a strong snapshot of already-committed buffers, tracked from commit, not
// from submission: a buffer committed behind an enqueued predecessor on its queue has not
// submitted yet, and a resource wait that cannot see it returns before its work runs, so a
// readback on another queue can overtake the draw that fills the texture (the intermittent
// spritekit.texture of glmetal31-35: identical bindings and values, magenta or the clear).
// New commits require the caller's usual resource synchronization. Storage dependency
// checks are in the runtime.
static NSMutableSet *gInFlight;
static void waitForResource(id resource);
// Resource SPI the runtime has no state for: no protected content (Metal's default options), and no owner transfer
// (memory attribution is the kernel driver's, by the importing task), refused as not supported.
// makeAliasable is the selector MPS sent a temporary texture on glmetal10 (mps.blur and
// mps.probe died on it as an unrecognized selector). The semantics the backend sustains: the
// allocation stays the dedicated one the runtime made, and marking it aliasable permits the
// caller (MPS's temporary-image cache) to reuse this resource's memory for another temporary
// once it is done with it, which is safe at the object level because reuse goes through the
// same allocation and the caller's own lifetime tracking. No heap placement aliasing is
// claimed: isAliasable answers the flag makeAliasable set, and nothing else changes.
#define NB_RESOURCE_SPI \
- (uint64_t)protectionOptions {return 0;} \
- (id<MTLHeap>)heap {return _parentHeap;} \
- (BOOL)isAliasable {return _aliasableFlag;} \
- (void)makeAliasable { \
 _aliasableFlag=YES; \
 if(nbCensusOnce([NSString stringWithFormat:@"makeAliasable %s",class_getName(object_getClass(self))])) \
  nbCensusLog([NSString stringWithFormat:@"native-metal: makeAliasable answered: %s marked aliasable, allocation unchanged, caller %@", \
      class_getName(object_getClass(self)),nbCallerName(__builtin_return_address(0))]); \
} \
- (id)rootResource {return self;} \
- (BOOL)isShareable {return NO;} \
- (int)setOwnerWithIdentity:(unsigned)identity {(void)identity;return 46; /* KERN_NOT_SUPPORTED */} \
- (void)waitUntilComplete { \
 NSString *caller=nbFirstForeignCaller(); \
 if(nbCensusOnce([NSString stringWithFormat:@"waitUntilComplete %s %@",class_getName(object_getClass(self)),caller])) \
  nbCensusLog([NSString stringWithFormat:@"native-metal: waitUntilComplete on %s id%llu caller %@", \
      class_getName(object_getClass(self)),(unsigned long long)[(NBObject *)self gpuResourceID],caller]); \
 waitForResource(self);}
@interface NBBuffer : NBObject <MTLBuffer>
@property(nonatomic) NmbBuffer *handle;
@property(nonatomic) MTLResourceOptions options;
@property(nonatomic) void *wrapped;
@property(nonatomic,strong) id<MTLHeap> parentHeap;   // the heap that made the buffer, nil otherwise
@property(nonatomic) NSUInteger heapOffset;
@property(nonatomic) BOOL aliasableFlag;
@property(nonatomic,copy) NSString *probeCaller;
@property(nonatomic,copy) NSString *probeKind;
@end
@interface NBTexture : NBObject <MTLTexture>
@property(nonatomic) NmbTexture *handle;
@property(nonatomic) NmbTextureDescriptor descriptor;
@property(nonatomic,strong) NBBuffer *buffer;
@property(nonatomic) IOSurfaceRef surface;
@property(nonatomic) NSUInteger offset,rowBytes;
@property(nonatomic,strong) id<MTLTexture> parent;
@property(nonatomic) NSUInteger parentLevel,parentSlice;
@property(nonatomic,strong) id<MTLHeap> parentHeap;
@property(nonatomic) NSUInteger heapOffset;
@property(nonatomic) BOOL aliasableFlag;
@property(nonatomic,copy) NSString *probeCaller;
@end
// A no-copy import keeps its pages until the runtime frees it, which can be after the buffer object goes (a command buffer still using
// it). The owner's release (Metal's deallocator, an IOSurface's mapping) waits for that, as Metal's does: run earlier, the owner could
// unmap or reuse pages the GPU still reads or writes.
static std::atomic<uint64_t> gNoCopyAll,gNoCopyMade,gNoCopyReleased,gSurfaceImportsMade,gSurfaceImportsReleased;
// Scion: the copy fallback must keep the original pages, rather than revisit an
// address the caller can detach/reuse while asynchronous completion still runs.
// vm_remap(copy=FALSE) creates another view of those pages, without copying RAM.
@interface NBPinnedHost : NSObject
@property(nonatomic) NBHostAlias alias;
@property(nonatomic) void *original;
@property(nonatomic) NSUInteger length;
@property(nonatomic,copy) void (^deallocator)(void *,NSUInteger);
@property(nonatomic) IOSurfaceRef surface;
@property(nonatomic) BOOL armed;
@end
@implementation NBPinnedHost
- (void)dealloc {
 NBHostAlias alias=_alias;NBHostAliasDestroy(&alias);
 if(_armed && _deallocator){gNoCopyReleased++;_deallocator(_original,_length);}
 if(_surface){if(_armed)gSurfaceImportsReleased++;CFRelease(_surface);}
}
@end
static void releasePinnedHost(void *context,void *,uint64_t) {
 NBPinnedHost *owner=(__bridge_transfer NBPinnedHost *)context;(void)owner;
}
static NmbBuffer *pinnedNoCopyBuffer(void *pointer,NSUInteger length,MTLResourceOptions options,
                                    void (^deallocator)(void *,NSUInteger),IOSurfaceRef surface) {
 NBPinnedHost *owner=[NBPinnedHost new];NBHostAlias alias={};
 const kern_return_t status=NBHostAliasCreate(pointer,length,&alias);
 if(status!=KERN_SUCCESS){NBLOG(@"native-metal: host page alias refused: %d",status);return nullptr;}
 owner.alias=alias;owner.original=pointer;owner.length=length;owner.deallocator=deallocator;
 if(surface)owner.surface=(IOSurfaceRef)CFRetain(surface);
 void *context=(__bridge_retained void *)owner;
 NmbBuffer *handle=nmb_buffer_new_no_copy_releasing(gDevice,alias.bytes,length,options,releasePinnedHost,context);
 if(!handle){(void)CFBridgingRelease(context);return nullptr;}
 owner.armed=YES;
 return handle;
}
@implementation NBBuffer
- (void)dealloc {
 nbNoteLargeFree(nmb_buffer_length(_handle));
 nmb_buffer_release(_handle);
}
- (NSUInteger)length {return nmb_buffer_length(_handle);}
- (void *)contents {
 void *result=_wrapped?:nmb_buffer_contents(_handle);
 if([self length]<=4096 && ([_probeCaller hasPrefix:@"Jet+"] || [self length]==120)) {
  static std::atomic<uint64_t> seen;
  if(seen.fetch_add(1)<64)nbCensusLog([NSString stringWithFormat:
      @"native-metal: jet probe buffer contents id%llu len%lu kind=%@ alloc=%@ caller %@",
      (unsigned long long)[self gpuResourceID],(unsigned long)[self length],_probeKind?:@"-",_probeCaller?:@"-",nbFirstForeignCaller()]);
 }
 return result;
}
- (uint64_t)gpuAddress {
 uint64_t result=nmb_buffer_gpu_address(_handle);
 if([self length]<=4096 && ([_probeCaller hasPrefix:@"Jet+"] || [self length]==120)) {
  static std::atomic<uint64_t> seen;
  if(seen.fetch_add(1)<64)nbCensusLog([NSString stringWithFormat:
      @"native-metal: jet probe buffer gpuAddress id%llu len%lu kind=%@ alloc=%@ caller %@",
      (unsigned long long)[self gpuResourceID],(unsigned long)[self length],_probeKind?:@"-",_probeCaller?:@"-",nbFirstForeignCaller()]);
 }
 return result;
}
- (MTLResourceOptions)resourceOptions {return _options;}
- (MTLStorageMode)storageMode {return (MTLStorageMode)((_options&MTLResourceStorageModeMask)>>MTLResourceStorageModeShift);}
- (MTLCPUCacheMode)cpuCacheMode {return (MTLCPUCacheMode)((_options&MTLResourceCPUCacheModeMask)>>MTLResourceCPUCacheModeShift);}
- (MTLHazardTrackingMode)hazardTrackingMode {return (MTLHazardTrackingMode)((_options&MTLResourceHazardTrackingModeMask)>>MTLResourceHazardTrackingModeShift);}
- (void)didModifyRange:(NSRange)range {
 if([self length]<=4096 && ([_probeCaller hasPrefix:@"Jet+"] || [self length]==120)) {
  static std::atomic<uint64_t> seen;
  if(seen.fetch_add(1)<64)nbCensusLog([NSString stringWithFormat:
      @"native-metal: jet probe buffer didModify id%llu len%lu range%lu+%lu kind=%@ alloc=%@ caller %@",
      (unsigned long long)[self gpuResourceID],(unsigned long)[self length],(unsigned long)range.location,
      (unsigned long)range.length,_probeKind?:@"-",_probeCaller?:@"-",nbFirstForeignCaller()]);
 }
}
- (MTLPurgeableState)setPurgeableState:(MTLPurgeableState)state {
 const uint64_t answer=nmb_buffer_set_purgeable_state(_handle,state);
 if(!answer)NBLOG(@"native-metal: buffer setPurgeableState refused: %@",lastError());
 return (MTLPurgeableState)answer;
}
- (NSUInteger)allocatedSize {return nmb_buffer_length(_handle);}
- (IOSurfaceRef)iosurface {return nullptr;}   // a buffer is never the backing of a surface here (surfaces back textures)
// Debug markers name ranges for tools; they change nothing the GPU computes here.
- (void)addDebugMarker:(NSString *)marker range:(NSRange)range {(void)marker;(void)range;}
- (void)removeAllDebugMarkers {}
NB_RESOURCE_SPI
@end
// Reuse only an import still held by a texture/view or pending command. Weak
// values never extend a GPU allocation's lifetime. The strong buffer snapshot
// and its retained surface prevent object/address reuse during a hit. A new
// mapping, allocation identity or size needs a separate import; ordinary
// caller-owned no-copy buffers do not enter this cache.
static NSMapTable<NSValue *,NBBuffer *> *gSurfaceImports;
static std::mutex gSurfaceImportLock;
static NBBuffer *surfaceBuffer(IOSurfaceRef surface,void *base,size_t bytes) {
 struct Key {uint64_t identity,address,bytes;};
 const Key value={IOSurfaceGetID(surface),(uintptr_t)base,bytes};
 NSValue *key=value.identity?[NSValue valueWithBytes:&value objCType:@encode(Key)]:nil;
 std::lock_guard<std::mutex> lock(gSurfaceImportLock);
 if(!gSurfaceImports)gSurfaceImports=[NSMapTable strongToWeakObjectsMapTable];
 NBBuffer *buffer=key?[gSurfaceImports objectForKey:key]:nil;
 if(buffer)return buffer;
 // The surface keeps its CPU mapping (the imported pages) until the import is freed.
 NmbBuffer *handle=pinnedNoCopyBuffer(base,bytes,MTLResourceStorageModeShared,nil,surface);
 if(!handle){NBLOG(@"native-metal: surface import refused: %@",lastError());return nil;}
 gSurfaceImportsMade++;buffer=[NBBuffer new];buffer.handle=handle;buffer.options=MTLResourceStorageModeShared;buffer.wrapped=base;
 if(key) {
  // Bound metadata without retaining old frames. Evicting an association is
  // harmless: its owners still retain the actual import until their own end.
  if(gSurfaceImports.count>=256) {
   for(NSValue *old in gSurfaceImports.keyEnumerator.allObjects)
    if(![gSurfaceImports objectForKey:old])[gSurfaceImports removeObjectForKey:old];
   if(gSurfaceImports.count>=256)[gSurfaceImports removeObjectForKey:gSurfaceImports.keyEnumerator.nextObject];
  }
  [gSurfaceImports setObject:buffer forKey:key];
 }
 return buffer;
}
static bool textureDescriptor(MTLTextureDescriptor *d,NmbTextureDescriptor *out) {
 if(!d)return false;
 *out={(uint64_t)d.textureType,(uint64_t)d.pixelFormat,d.width,d.height,d.depth,d.mipmapLevelCount,d.sampleCount,d.arrayLength,(uint64_t)d.usage,(uint64_t)d.resourceOptions,{(uint32_t)d.swizzle.red,(uint32_t)d.swizzle.green,(uint32_t)d.swizzle.blue,(uint32_t)d.swizzle.alpha}};
 return true;
}
@implementation NBTexture
- (void)dealloc {nmb_texture_release(_handle);if(_surface)CFRelease(_surface);}
- (MTLTextureType)textureType {return (MTLTextureType)_descriptor.type;}
- (MTLPixelFormat)pixelFormat {return (MTLPixelFormat)_descriptor.format;}
- (NSUInteger)width {return _descriptor.width;}
- (NSUInteger)height {return _descriptor.height;}
- (NSUInteger)depth {return _descriptor.depth;}
- (NSUInteger)mipmapLevelCount {return _descriptor.levels;}
- (NSUInteger)sampleCount {return _descriptor.samples;}
- (NSUInteger)arrayLength {return _descriptor.array_length;}
- (MTLTextureUsage)usage {return (MTLTextureUsage)_descriptor.usage;}
- (MTLResourceOptions)resourceOptions {return (MTLResourceOptions)_descriptor.options;}
- (MTLTextureSwizzleChannels)swizzle {MTLTextureSwizzleChannels s;s.red=(MTLTextureSwizzle)_descriptor.swizzle[0];s.green=(MTLTextureSwizzle)_descriptor.swizzle[1];s.blue=(MTLTextureSwizzle)_descriptor.swizzle[2];s.alpha=(MTLTextureSwizzle)_descriptor.swizzle[3];return s;}
- (MTLStorageMode)storageMode {return (MTLStorageMode)((_descriptor.options&MTLResourceStorageModeMask)>>MTLResourceStorageModeShift);}
- (MTLCPUCacheMode)cpuCacheMode {return (MTLCPUCacheMode)((_descriptor.options&MTLResourceCPUCacheModeMask)>>MTLResourceCPUCacheModeShift);}
- (BOOL)isFramebufferOnly {return NO;}
- (IOSurfaceRef)iosurface {return _surface;}
- (NSUInteger)iosurfacePlane {return 0;}
- (id<MTLBuffer>)buffer {return _surface?nil:(id<MTLBuffer>)_buffer;}
- (NSUInteger)bufferOffset {return _offset;}
- (NSUInteger)bufferBytesPerRow {return _rowBytes;}
- (id<MTLTexture>)parentTexture {return _parent;}
- (NSUInteger)parentRelativeLevel {return _parentLevel;}
- (NSUInteger)parentRelativeSlice {return _parentSlice;}
- (NSUInteger)rotation {return 0;}
// The rest of the MTLTexture surface the metal.api census named missing on glmetal10, answered
// from the descriptor or refused by name, so MPS's next ask after makeAliasable cannot die on
// an unrecognised selector: hazard tracking from the resource options, no sparse or shareable
// texture is offered, no tail, lossless compression naming, and no shared handle across
// processes. allocatedSize is not reported by the bridge, so it answers zero named once
// instead of an invented tiling size.
- (MTLHazardTrackingMode)hazardTrackingMode {return (MTLHazardTrackingMode)((_descriptor.options&MTLResourceHazardTrackingModeMask)>>MTLResourceHazardTrackingModeShift);}
- (BOOL)isSparse {return NO;}
- (NSUInteger)firstMipmapInTail {return 0;}
- (NSUInteger)tailSizeInBytes {return 0;}
- (MTLTextureCompressionType)compressionType {return MTLTextureCompressionTypeLossless;}
- (BOOL)allowGPUOptimizedContents {return NO;}
- (void)setAllowGPUOptimizedContents:(BOOL)allow {
 if(nbCensusOnce(@"allowGPUOptimizedContents"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: setAllowGPUOptimizedContents:%d answered: contents stay as made, caller %@",
     (int)allow,nbCallerName(__builtin_return_address(0))]);
}
- (NSUInteger)allocatedSize {
 if(nbCensusOnce(@"texture allocatedSize"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: texture allocatedSize answered 0: the bridge does not report it, caller %@",
     nbCallerName(__builtin_return_address(0))]);
 return 0;
}
- (id)newSharedTextureHandle {
 if(nbCensusOnce(@"shared texture handle"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: newSharedTextureHandle refused: no cross-process texture handle on this GPU caller %@",
     nbCallerName(__builtin_return_address(0))]);
 return nil;
}
- (MTLPurgeableState)setPurgeableState:(MTLPurgeableState)state {
 const uint64_t answer=nmb_texture_set_purgeable_state(_handle,state);
 if(!answer)NBLOG(@"native-metal: texture setPurgeableState refused: %@",lastError());
 return (MTLPurgeableState)answer;
}
NB_RESOURCE_SPI
- (id<MTLTexture>)view:(NmbTexture *)handle {
 if(!handle){NBLOG(@"native-metal: texture view refused: %@",lastError());return nil;}
 NBTexture *view=[NBTexture new];view.handle=handle;NmbTextureDescriptor descriptor;nmb_texture_describe(handle,&descriptor);view.descriptor=descriptor;
 view.parent=(id<MTLTexture>)self;view.buffer=_buffer;view.offset=_offset;view.rowBytes=_rowBytes;
 if(_surface)view.surface=(IOSurfaceRef)CFRetain(_surface);
 return (id<MTLTexture>)view;
}
- (id<MTLTexture>)newTextureViewWithPixelFormat:(MTLPixelFormat)format {
 return [self view:nmb_texture_new_view(_handle,format,0,nullptr,nullptr,true)];
}
- (id<MTLTexture>)newTextureViewWithPixelFormat:(MTLPixelFormat)format textureType:(MTLTextureType)type levels:(NSRange)levels slices:(NSRange)slices {
 const uint64_t l[2]={levels.location,levels.length},s[2]={slices.location,slices.length};
 id<MTLTexture> result=[self view:nmb_texture_new_view(_handle,format,type,l,s,false)];
 if([(id)result isKindOfClass:[NBTexture class]]){NBTexture *texture=(NBTexture *)result;texture.parentLevel=levels.location;texture.parentSlice=slices.location;}
 return result;
}
- (id<MTLTexture>)newTextureViewWithPixelFormat:(MTLPixelFormat)format textureType:(MTLTextureType)type levels:(NSRange)levels slices:(NSRange)slices swizzle:(MTLTextureSwizzleChannels)swizzle {
 const uint64_t l[2]={levels.location,levels.length},s[2]={slices.location,slices.length};
 const uint32_t w[4]={(uint32_t)swizzle.red,(uint32_t)swizzle.green,(uint32_t)swizzle.blue,(uint32_t)swizzle.alpha};
 id<MTLTexture> result=[self view:nmb_texture_new_view_swizzle(_handle,format,type,l,s,w)];
 if([(id)result isKindOfClass:[NBTexture class]]){NBTexture *texture=(NBTexture *)result;texture.parentLevel=levels.location;texture.parentSlice=slices.location;}
 return result;
}
- (void)replaceRegion:(MTLRegion)r mipmapLevel:(NSUInteger)level slice:(NSUInteger)slice withBytes:(const void *)bytes bytesPerRow:(NSUInteger)row bytesPerImage:(NSUInteger)image {
 const uint64_t region[6]={r.origin.x,r.origin.y,r.origin.z,r.size.width,r.size.height,r.size.depth};
 const uint64_t length=(r.size.depth>1?image*(r.size.depth-1):0)+row*r.size.height;
 if([_probeCaller hasPrefix:@"Jet+"]) {
  static std::atomic<uint64_t> seen;
  NSMutableString *head=[NSMutableString string];
  for(uint64_t i=0;bytes && i<length && i<16;i++)[head appendFormat:@"%02x",((const uint8_t *)bytes)[i]];
  if(seen.fetch_add(1)<32)nbCensusLog([NSString stringWithFormat:
      @"native-metal: jet probe texture replace head=%@ id%llu fmt%lu %lux%lu region%lux%lu row%lu image%lu alloc=%@ caller %@",
      head,(unsigned long long)[(NBObject *)self gpuResourceID],(unsigned long)_descriptor.format,
      (unsigned long)_descriptor.width,(unsigned long)_descriptor.height,
      (unsigned long)r.size.width,(unsigned long)r.size.height,(unsigned long)row,(unsigned long)image,
      _probeCaller?:@"-",nbFirstForeignCaller()]);
 }
 // CPU write into shared storage: work already committed against this texture must land
 // first, or the GPU can read the new bytes in the old frame (or overwrite them).
 waitForResource(self);
 if(!nmb_texture_replace(_handle,region,level,slice,bytes,row,image,length))NBLOG(@"native-metal: replaceRegion refused: %@",lastError());
}
- (void)replaceRegion:(MTLRegion)r mipmapLevel:(NSUInteger)level withBytes:(const void *)bytes bytesPerRow:(NSUInteger)row {
 [self replaceRegion:r mipmapLevel:level slice:0 withBytes:bytes bytesPerRow:row bytesPerImage:row*r.size.height];
}
- (void)getBytes:(void *)bytes bytesPerRow:(NSUInteger)row bytesPerImage:(NSUInteger)image fromRegion:(MTLRegion)r mipmapLevel:(NSUInteger)level slice:(NSUInteger)slice {
 // CPU readback of shared storage: wait for committed work using this texture, including
 // a draw still held behind an enqueued predecessor, instead of reading the clear colour
 // it has not replaced yet. The caller is named once, so a session separates a readback
 // that waited here from one synchronised by the framework itself.
 {NSString *caller=nbFirstForeignCaller();
  if(nbCensusOnce([NSString stringWithFormat:@"getBytes %@",caller]))
   nbCensusLog([NSString stringWithFormat:@"native-metal: getBytes id%llu fmt%lu %lux%lu caller %@",
       (unsigned long long)[(NBObject *)self gpuResourceID],(unsigned long)_descriptor.format,
       (unsigned long)_descriptor.width,(unsigned long)_descriptor.height,caller]);}
 waitForResource(self);
 const uint64_t region[6]={r.origin.x,r.origin.y,r.origin.z,r.size.width,r.size.height,r.size.depth};
 const uint64_t length=(r.size.depth>1?image*(r.size.depth-1):0)+row*r.size.height;
 if(!nmb_texture_get_bytes(_handle,bytes,row,image,length,region,level,slice))NBLOG(@"native-metal: getBytes refused: %@",lastError());
}
- (void)getBytes:(void *)bytes bytesPerRow:(NSUInteger)row fromRegion:(MTLRegion)r mipmapLevel:(NSUInteger)level {
 [self getBytes:bytes bytesPerRow:row bytesPerImage:row*r.size.height fromRegion:r mipmapLevel:level slice:0];
}
@end
// A command can use many independent imports/views of one IOSurface. Their
// owners keep the mapping live through this phase. Maintain each exact CPU
// range once; no address identity or decision is carried into another phase
// or command, and distinct/partially overlapping ranges retain their calls.
static void flushSurfaces(NSMutableSet *surfaces) {
 if(!surfaces.count)return;
 std::vector<std::pair<uintptr_t,size_t>> ranges;
 ranges.reserve(surfaces.count);
 for(NBTexture *texture in surfaces)if(texture.surface)
  ranges.emplace_back(reinterpret_cast<uintptr_t>(IOSurfaceGetBaseAddress(texture.surface)),IOSurfaceGetAllocSize(texture.surface));
 std::sort(ranges.begin(),ranges.end());
 const auto last=std::unique(ranges.begin(),ranges.end());
 gSurfaceFlushDuplicates+=(uint64_t)(ranges.end()-last);
 for(auto it=ranges.begin();it!=last;++it) {
  const uint64_t began=nowUs();
  sys_dcache_flush(reinterpret_cast<void *>(it->first),it->second);
  gSurfaceFlushBytes+=it->second;gTimeSurfaceFlush.add(began);
 }
}
// Coherence probe (glmetal43): Jet/SpriteKit fills its vertex, colour, texcoord and index
// buffers through `contents` and never calls didModifyRange (none in the glmetal42 log), and
// the fresh FastSingle draw reads back as the clear colour while the same draw later in the
// process, after the view's draws and a longer path to readback, draws magenta. Own draws
// into the same fmt80 64x64 usage5 target without depth or viewport pass, but they hand the
// runtime bytes or inline constants, not contents-written buffers. If this host memory is
// not coherent with the GPU, the CPU's writes can still sit in cache at submit and the GPU
// reads the zeros the buffers were made with: degenerate indices/positions or a black
// colour, exactly the clear that survives. Clean the bound small buffers' contents before
// submitting, the same sys_dcache_flush the surface path already uses; the 256 KiB bound
// keeps mem.room-scale buffers out of this probe and is named as a bound, not a claim that
// larger contents-written buffers are coherent. Private storage has no CPU contents to
// clean. If the fresh draw still reads black with this line in the log, buffer coherence
// is refuted and what remains is the sampled texture's first use (usage23, replaceRegion)
// or the target's layout, not the buffers.
static void flushBoundBuffers(NSSet *owners) {
 uint64_t buffers=0,bytes=0;
 for(id owner in owners) {
  if(![owner isKindOfClass:[NBBuffer class]])continue;
  NBBuffer *buffer=(NBBuffer *)owner;
  const NSUInteger length=[buffer length];
  if(!length || length>262144)continue;
  if([buffer storageMode]==MTLStorageModePrivate)continue;
  void *contents=buffer.wrapped?:nmb_buffer_contents(buffer.handle);
  if(!contents)continue;
  sys_dcache_flush(contents,length);
  buffers++;bytes+=length;
 }
 if(buffers && nbCensusOnce(@"bound buffer flush"))
  nbCensusLog([NSString stringWithFormat:
   @"native-metal: bound buffers flushed before submit: %llu buffers %llu bytes (contents coherence probe, 256 KiB bound)",
   (unsigned long long)buffers,(unsigned long long)bytes]);
}
static NBTexture *textureOnBuffer(NBBuffer *buffer,MTLTextureDescriptor *d,NSUInteger offset,NSUInteger row,bool surface) {
 NmbTextureDescriptor descriptor;if(!buffer || !textureDescriptor(d,&descriptor))return nil;
 NmbTexture *handle=nmb_texture_new_on_buffer(buffer.handle,&descriptor,offset,row,surface);
 if(!handle){NBLOG(@"native-metal: texture over buffer refused: %@",lastError());return nil;}
 NBTexture *texture=[NBTexture new];texture.handle=handle;nmb_texture_describe(handle,&descriptor);texture.descriptor=descriptor;
 texture.buffer=buffer;texture.offset=offset;texture.rowBytes=row;return texture;
}
// A texture over a two-plane surface: the runtime reads plane 1 from the surface's own layout (two-plane RGB and YCbCr formats).
static NBTexture *textureOnSurface(NBBuffer *buffer,MTLTextureDescriptor *d,IOSurfaceRef surface,NSUInteger plane,NSUInteger offset,NSUInteger row) {
 NmbTextureDescriptor descriptor;if(!buffer || !textureDescriptor(d,&descriptor))return nil;
 const uint64_t base=(uintptr_t)IOSurfaceGetBaseAddress(surface),chroma=(uintptr_t)IOSurfaceGetBaseAddressOfPlane(surface,1);
 NmbTexture *handle=nmb_texture_new_on_surface(buffer.handle,&descriptor,offset,row,IOSurfaceGetPixelFormat(surface),plane,
  IOSurfaceGetWidth(surface),IOSurfaceGetHeight(surface),chroma>=base?chroma-base:0,IOSurfaceGetBytesPerRowOfPlane(surface,1));
 if(!handle){NBLOG(@"native-metal: texture over surface refused: %@",lastError());return nil;}
 NBTexture *texture=[NBTexture new];texture.handle=handle;nmb_texture_describe(handle,&descriptor);texture.descriptor=descriptor;
 texture.buffer=buffer;texture.offset=offset;texture.rowBytes=row;return texture;
}
@implementation NBBuffer (Textures)
- (id<MTLTexture>)newTextureWithDescriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)offset bytesPerRow:(NSUInteger)row {
 return (id<MTLTexture>)textureOnBuffer(self,d,offset,row,false);
}
- (id<MTLTexture>)newLinearTextureWithDescriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)offset bytesPerRow:(NSUInteger)row bytesPerImage:(NSUInteger)image {
 NmbTextureDescriptor descriptor;if(!textureDescriptor(d,&descriptor))return nil;
 NmbTexture *handle=nmb_texture_new_linear(self.handle,&descriptor,offset,row,image);
 if(!handle){NBLOG(@"native-metal: linear texture refused: %@",lastError());return nil;}
 NBTexture *texture=[NBTexture new];texture.handle=handle;nmb_texture_describe(handle,&descriptor);texture.descriptor=descriptor;
 texture.buffer=self;texture.offset=offset;texture.rowBytes=row;return (id<MTLTexture>)texture;
}
@end

// ---- libraries, functions, states ----
@interface NBLibrary : NBObject <MTLLibrary>
@property(nonatomic) NmbLibrary *handle;
@property(nonatomic,strong) NSData *libraryDataBytes;   // the bytes this library was made from, for -[NBFunction libraryData]
@property(nonatomic,copy) NSString *libraryDataKind;    // @"metallib", @"air" or @"air-bitcode": what those bytes are, said in the log
@property(nonatomic,strong) NSArray<NSString *> *stitchedNames;      // a stitched library: its composed names, in descriptor order
@property(nonatomic,strong) NSDictionary *stitchedSources;          // composed name -> the NBFunction it is made again from
@end
@interface NBFunction : NBObject <MTLFunction>
@property(nonatomic) NmbFunction *handle;
@property(nonatomic) NmbLibrary *ownedLibrary;
@property(nonatomic,strong) NSData *libraryDataBytes;   // the real bytes this function was made from (its library's, or its own AIR)
@property(nonatomic,copy) NSString *libraryDataKind;
@property(nonatomic,copy) NSString *libraryDataFunctionName;   // the name inside those bytes (a composed function carries its source name)
@property(nonatomic,copy) NSString *name;
@property(nonatomic) MTLFunctionType functionType;
@property(nonatomic) std::string constantsText;   // name:type:hex of each constant value it was specialized with (the journal's)
- (BOOL)nb_moduleOffset:(NSUInteger *)offset length:(NSUInteger *)length;
@end
static NSString *nbCallerName(void *address) {
 Dl_info info={};
 if(!address || !dladdr(address,&info) || !info.dli_fname)return @"?";
 const char *image=strrchr(info.dli_fname,'/');
 return [NSString stringWithFormat:@"%s+%llx",image?image+1:info.dli_fname,
     (unsigned long long)((uintptr_t)address-(uintptr_t)info.dli_fbase)];
}
// One census line per distinct answer, so a framework asking every frame does not flood the log and
// a session still names every function, kind and caller that asked.
static void nbCensusLog(NSString *line) {
 NBLOG(@"%@",line);
 journal(std::string("CENSUS t=")+std::to_string(gJournalBegan?(nowUs()-gJournalBegan)/1000:0)+" "+(line.UTF8String?:"?"));
}
static bool nbCensusOnce(NSString *key) {
 static NSMutableSet *seen;
 @synchronized([NBFunction class]) {
  if(!seen)seen=[NSMutableSet set];
  if([seen containsObject:key])return false;
  [seen addObject:key];return true;
 }
}

// The first caller outside this frontend (and outside the objc_msgSend trampoline), as image+offset:
// the framework that asked, for the censuses below. A session names MPSCore or SceneKit from it
// instead of guessing which query or pipeline request preceded a crash or a nil.
static NSString *nbFirstForeignCaller() {
 void *frames[16];const int n=backtrace(frames,16);
 Dl_info own{};dladdr((void *)&nbFirstForeignCaller,&own);
 for(int i=1;i<n;i++) {
  Dl_info info{};
  if(!dladdr(frames[i],&info) || !info.dli_fname)continue;
  if(info.dli_fbase==own.dli_fbase)continue;
  const char *base=strrchr(info.dli_fname,'/');
  if(base && strstr(base,"libobjc"))continue;
  return nbCallerName(frames[i]);
 }
 return @"?";
}
// Jet/SpriteKit window (glmetal30): reflection was delivered naming buffer0/1/2
// and texture/sampler, and Jet still bound nothing, so the missing piece is
// whatever Jet checks between receiving reflection and binding. The probe
// below names that window without changing any answer: reads of the FastSingle
// reflection objects, device capability queries asked by Jet/SpriteKit while
// their activity is recent, and every selector asked of a frontend object (or
// of the device, or of a reflection object) that this frontend does not answer
// itself -- a base-class answer is as much a gate as a missing selector, and
// both were silent before. Nothing here claims a capability.
static std::atomic<uint64_t> gJetActivityUs;
static bool nbIsJetCaller(NSString *caller) {
 return [caller hasPrefix:@"Jet+"] || [caller hasPrefix:@"SpriteKit+"];
}
static void nbNoteJetActivity(NSString *caller) {
 if(nbIsJetCaller(caller))gJetActivityUs.store(nowUs());
}
static bool nbJetWindowOpen() {
 const uint64_t last=gJetActivityUs.load();
 return last && nowUs()-last<2000000;
}
static void nbProbeMissingSelector(const char *where,SEL selector) {
 static std::atomic<unsigned> lines;
 if(lines.load()>=256)return;
 NSString *caller=nbFirstForeignCaller();
 if(nbCensusOnce([NSString stringWithFormat:@"missing selector %s %s %@",where,sel_getName(selector),caller])) {
  lines.fetch_add(1);
  nbCensusLog([NSString stringWithFormat:
      @"native-metal: jet probe missing selector %s %s caller %@",where,sel_getName(selector),caller]);
 }
}
// A descriptor field this frontend does not carry to the bridge, read by KVC so newer SDK fields
// stay optional: 0 where the descriptor has no such field. The censuses name every non-default
// dropped field once, so a wrong-pixel pass can be tied to state the bridge never saw.
static uint64_t nbDroppedField(id descriptor,const char *key) {
 NSString *name=[NSString stringWithUTF8String:key];
 if(![descriptor respondsToSelector:NSSelectorFromString(name)])return 0;
 id value=[descriptor valueForKey:name];
 return [value respondsToSelector:@selector(unsignedLongLongValue)]?[value unsignedLongLongValue]:0;
}
static uint64_t nbDroppedLinkedCount(id descriptor,const char *key) {
 NSString *name=[NSString stringWithUTF8String:key];
 if(![descriptor respondsToSelector:NSSelectorFromString(name)])return 0;
 id linked=[descriptor valueForKey:name];
 id functions=[linked respondsToSelector:@selector(functions)]?[linked valueForKey:@"functions"]:nil;
 id privates=[linked respondsToSelector:@selector(privateFunctions)]?[linked valueForKey:@"privateFunctions"]:nil;
 return (uint64_t)[functions count]+(uint64_t)[privates count];
}
// Jet probe (glmetal27): one line per allocation site, so a session names whether a framework
// that draws with empty bindings ever allocated the buffer or texture it should have bound.
static void nbProbeAlloc(const char *kind,uint64_t bytes,NSString *caller) {
 if(nbCensusOnce([NSString stringWithFormat:@"alloc %s %@",kind,caller]))
  nbCensusLog([NSString stringWithFormat:@"native-metal: binding probe alloc %s %llu bytes caller %@",
      kind,(unsigned long long)bytes,caller]);
}
// glmetal28: the allocation census above is once per site, so a site reused for an
// index buffer and for the data FastSingle should bind looks like one 120-byte buffer.
// Every small allocation, and every Jet allocation, now gets its stable id in the log,
// so the draw's indexBuffer id can be tied to exactly one allocation and its use.
static void nbProbeAllocObject(const char *kind,uint64_t bytes,NSString *caller,id object,uint64_t options) {
 nbNoteJetActivity(caller);
 if(bytes>4096 && ![caller hasPrefix:@"Jet+"])return;
 static std::atomic<uint64_t> seen;
 if(seen.fetch_add(1)>=256)return;
 nbCensusLog([NSString stringWithFormat:
     @"native-metal: jet probe alloc %s id%llu %llu bytes options%llu caller %@",
     kind,(unsigned long long)[(NBObject *)object gpuResourceID],(unsigned long long)bytes,
     (unsigned long long)options,caller]);
}
static void nbCensusDropped(NSString *what,NSString *fields) {
 if(!fields.length)return;
 if(nbCensusOnce([NSString stringWithFormat:@"dropped %@ %@",what,fields]))
  nbCensusLog([NSString stringWithFormat:@"native-metal: %@ descriptor fields not carried to the bridge: %@ caller %@",
      what,fields,nbFirstForeignCaller()]);
}

// Emulated MTLLibraryData (glmetal16: refusing with NULL segfaulted the caller at the same
// pc as answering an NSData, so the caller dereferences the object without a NULL check).
// The base layout is the iOS 16 runtime-header one, read not guessed: vtable pointer,
// 32-byte hash, atomic refcount, then two object pointers. The derived class the caller
// expects has more fields and a large vtable (the archive reader's setPosition/readBytes/
// getFileSize sit at vtable offsets 0xb8/0xc0/0xc8 in published reverse engineering of the
// metallib format), so the object is oversized and zeroed past the base, and every vtable
// slot is a distinct stub that logs its slot and arguments once and answers from the real
// carried bytes: a read-shaped call (buffer, size within the bytes) copies from the
// recorded position and returns the size, a position-shaped call records it, anything
// else returns the bytes base. This is diagnostic emulation named as such in the log: the
// next session names which slots the stitching caller actually uses, and only those get
// exact semantics. Nothing here fakes a stitched library; the bytes are the function's own.
struct NBLibraryDataObject {
 void **vtable;
 unsigned char hash[32];
 std::atomic<int> refcount;
 int reserved;
 void *bytesObject;   // retained NSData of the carried bytes
 void *nameObject;    // retained NSString of the function name inside the bytes
 uint64_t position;
 uint64_t bytesLength;
 const uint8_t *bytes;
 uint64_t lastSpan;uint64_t lastSpanSize;uint64_t lastQ2;uint64_t lastQ3;uint64_t lastQ4;
 unsigned char tail[256];
};
// Exact semantics for the slots evidence names, never classified by register shape, because
// registers past a slot's arity are caller garbage and a guessed memcpy can corrupt the
// caller. Slots 23/24/25 are setPosition/readBytes/getFileSize in published reverse
// engineering of the metallib format (YuAo/MetalLibraryArchive, MIT, no code copied).
// Slot 21 is the positioned read the stitching caller actually uses (glmetal18, twenty
// calls): a is exactly the bitCodeOffset answered just before, b exactly the
// bitCodeFileSize, c the destination buffer, so it copies bytes[a..a+b] bounded by the
// carried length and returns the bytes copied. Slot 22 follows every slot 21 call with
// zeroed arguments (glmetal18, twenty calls): a close/release-shaped call with no state
// this emulation must change, since the bytes stay retained by the function; answered 0
// and logged, its real name still not proven. Every other slot is logged and answered 0.
// Every call is logged twice, entered before any copy and returned after it, with position
// before/after and the return value, so one session can close the semantics instead of only
// naming first use. The stub never walks the stack: glmetal19 hung in coreimage.software
// after libraryData was delivered with no slot line at all, against glmetal18 where slots
// 21/22 were called twenty times each, and the only stub changes were the slot 21 copy and
// the foreign-caller walk in the completion log. Entered-without-returned names the copy or
// the completion log, returned names the caller after the return, and no entered line names
// the stretch between libraryData delivery and the first slot call. glmetal20 separated it
// that far: entered once (a=44044, b=6704) and no returned in over two minutes, so the hang
// is inside slot 21, between the entered line and the returned line. That stretch still held
// three points the log did not separate: the source bytes, the destination the caller handed
// over, and the completion log itself -- nbCensusLog writes through NSLog and then takes the
// problem and journal mutexes, and the entered line is visible as soon as its NSLog lands,
// before either mutex, so a block on one of them would look exactly like a hung copy. The
// stub therefore logs by NSLog alone now, outside both mutexes, and slot 21 separates its
// points with distinct stage lines: entered, a read-only pass over the source range
// (source-ok with its checksum), the copy in logged 512-byte blocks, copy-done, and only
// then returned. Source-ok without block 1 names the destination write; blocks stopping
// mid-copy name the destination range; copy-done without returned names the return path;
// and a copy that now completes names the census-log mutexes the stub no longer takes. The
// semantics are unchanged: same bounded range, same position, same return value.
// glmetal21 named the point: source-ok, blocks 1-7 copied (3584 of 6704 bytes) and
// SIGSEGV in block 8, in all three falls -- the destination the caller handed over ends
// 3840 bytes before a page boundary, so c is not a buffer that holds b bytes and the
// full-copy reading of slot 21 is disproven. Neither the source nor the census mutexes
// were the glmetal19/glmetal20 hang; it was this same write dying with no stage line.
// What fits the evidence now: slot 21/22 are an acquire/release pair around the module
// bytes (glmetal18: twenty pairs, return 0 tolerated every time, the caller moving to
// the next function), and c points at a caller structure, not at b bytes of room. The
// next probe therefore writes nothing to c: it logs c's page offset and its first eight
// qwords read-only (zero, small integer, or pointer with its page offset, so no address
// reaches the log), and returns a pointer to the real carried bytes at a, bounded by
// the carried length, with the position recorded at a+take. If the caller parses the
// returned bytes and slot 22 releases them, the graph can finally appear; if it wanted
// a count or a partial read into c, the qword log names what c actually is and the
// partial-read probe is next. Nothing is faked: the pointer is to the function's own
// bytes, retained by the function, and the refusal case (a past the end) returns 0.
// glmetal22 named what c is: in all twenty slot 21 calls c sat at page offset 256 with
// q0=q1=0 and q2/q3/q4 pointers constant within each test, the returned pointer changed
// nothing (no graph, CoreImage black fast in software, HUNG 30.2 s in default after the
// slots, not inside them), and c is writable (glmetal21 wrote 3584 bytes into it before
// the page boundary). That is an out-structure to fill, pointer plus size in q0/q1, with
// the slot return ignored and the caller moving on with empty data. This probe fills
// exactly q0/q1, only when both arrive zero, with the real bytes at a and their bounded
// size, and keeps the glmetal22 return value so one variable changes. If the caller then
// parses the module, the graph can appear; if q0/q1 are not pointer/size, the fall or
// the unchanged black names it. Nothing is faked: same retained bytes, refusal returns 0.
// glmetal23 filled q0/q1 in all twenty calls, tolerated with no graph and the same
// numbers as glmetal22 -- but slot 22 changed shape: zeroed arguments in glmetal18/22,
// and in glmetal23 a=pointer, b=pointer, c=module size every time. The caller read the
// fill and built the slot 22 call from it, so total tolerance is not total ignorance:
// slot 22 is the confirmation/validation/release of the delivered span, and answering
// 0 may be read as failure, discarding the module before any graph. This probe keeps
// the q0/q1 fill, logs how slot 22's arguments relate to the delivered span and to
// q2/q3/q4 (relations and page offsets only, no addresses), and answers 1 only when
// the span handed back matches the span delivered -- a named confirmation of real
// bytes, not a faked capability. Order swap (size/pointer) and a third field stay
// untested: q2/q3/q4 arrive as constant pointers, not empty fields, and swapping
// would hand the caller a small integer where it now demonstrably reads a pointer.
// glmetal24 confirmed the span in all twenty slot 22 calls (b is the delivered span,
// c its size, a another pointer that is not q2/q3/q4) and still no graph appeared,
// CoreImage black fast with no pipeline or draw census after the slots. What a is
// fits a destination buffer: its page offset is always a multiple of 512
// (512/1024/2560/3072/3584) and constant within each test after the first call,
// the shape of a reused scratch allocation, not of a small context structure at
// arbitrary alignment. If slot 22 is the copy of the span into a -- the libraryData
// materializing its bytes into the caller's buffer -- answering 1 without copying
// leaves the caller parsing an empty destination, which fits the silent black and
// the HUNG after the slots. This probe logs a's first eight qwords read-only
// (shape only, no addresses), then copies b to a in logged 512-byte blocks, only
// when the span handed back matches the span delivered, and keeps the return at 1
// so one variable changes. A fall names a's extent block by block; a completed copy
// with the graph appearing names the copy; a completed copy with the same black
// names the drawing path after the slots. Nothing is faked: the bytes copied are
// the function's own module bytes, exactly the span slot 21 delivered.
static uintptr_t nbLibraryDataStub(int slot,void *self,uintptr_t a,uintptr_t b,uintptr_t c) {
 NBLibraryDataObject *object=(NBLibraryDataObject *)self;
 uint64_t before=object->position;uintptr_t result=0;
 NSLog(@"native-metal: libraryData vtable slot %d (offset 0x%x) entered a=0x%llx b=0x%llx c=0x%llx position %llu of %llu bytes",
     slot,slot*8,(unsigned long long)a,(unsigned long long)b,(unsigned long long)c,
     (unsigned long long)before,(unsigned long long)object->bytesLength);
 if(slot==21) {
  uint64_t avail=a<object->bytesLength?object->bytesLength-a:0;
  uint64_t take=b<avail?b:avail;
  if(c>0x10000) {
   NSMutableString *shape=[NSMutableString string];
   for(int i=0;i<8;i++) {
    uint64_t q=((const uint64_t *)c)[i];
    if(q==0)[shape appendFormat:@" q%d=0",i];
    else if(q<0x100000)[shape appendFormat:@" q%d=%llu",i,(unsigned long long)q];
    else [shape appendFormat:@" q%d=ptr+%llu",i,(unsigned long long)(q&0xfff)];
   }
   NSLog(@"native-metal: libraryData slot 21 c page-offset %llu shape:%@",
       (unsigned long long)(c&0xfff),shape);
  }
  if(take) {
   uint64_t sum=0;for(uint64_t i=0;i<take;i++)sum+=object->bytes[a+i];
   NSLog(@"native-metal: libraryData slot 21 source-ok %llu bytes at %llu sum %llu first 0x%x last 0x%x returning bytes pointer, filling c q0/q1 when both zero",
       (unsigned long long)take,(unsigned long long)a,(unsigned long long)sum,
       object->bytes[a],object->bytes[a+take-1]);
   if(c>0x10000) {object->lastQ2=((uint64_t *)c)[2];object->lastQ3=((uint64_t *)c)[3];object->lastQ4=((uint64_t *)c)[4];}
   // glmetal25: copying the module span into the caller's reused buffer completed in all
   // twenty calls and the HUNGs became fast FAILs, but library creation was then refused
   // with "incompatible module, module was built for '_ci_early_out' which is not
   // compatible with the target (air64-apple-ios16.5.0)". The span starts with the LLVM
   // bitcode wrapper (0x0B17C0DE, then the inner bitcode's offset and size), so the
   // caller/compiler may expect the inner bitcode, not the wrapper: reading the wrapper
   // as a bitcode stream would name the module identifier where the target triple belongs.
   // This probe delivers the inner span when the wrapper header validates inside the
   // module, and logs the wrapper and whether the delivered span carries "air64" at all,
   // so a repeated refusal separates span form from target announcement. Nothing is
   // faked: the bytes are the function's own module, unwrapped by its own header.
   uint64_t spanAt=a,spanSize=take;
   if(take>=16 && object->bytes[a]==0xde && object->bytes[a+1]==0xc0 &&
      object->bytes[a+2]==0x17 && object->bytes[a+3]==0x0b) {
    uint32_t innerAt=0,innerSize=0;
    memcpy(&innerAt,object->bytes+a+8,4);memcpy(&innerSize,object->bytes+a+12,4);
    NSLog(@"native-metal: libraryData slot 21 wrapper inner offset %u size %u of module %llu",
        innerAt,innerSize,(unsigned long long)take);
    if(innerAt>=16 && innerSize && (uint64_t)innerAt+innerSize<=take) {
     spanAt=a+innerAt;spanSize=innerSize;
    } else {
     NSLog(@"native-metal: libraryData slot 21 wrapper does not validate, delivering whole module");
    }
   }
   {
    long air64At=-1;
    for(uint64_t i=0;i+5<=spanSize;i++)
     if(!memcmp(object->bytes+spanAt+i,"air64",5)){air64At=(long)i;break;}
    NSLog(@"native-metal: libraryData slot 21 span first 0x%x 0x%x 0x%x 0x%x air64-at %ld of %llu",
        object->bytes[spanAt],spanSize>1?object->bytes[spanAt+1]:0,
        spanSize>2?object->bytes[spanAt+2]:0,spanSize>3?object->bytes[spanAt+3]:0,
        air64At,(unsigned long long)spanSize);
   }
   if(c>0x10000 && ((uint64_t *)c)[0]==0 && ((uint64_t *)c)[1]==0) {
    ((uint64_t *)c)[0]=(uint64_t)(uintptr_t)(object->bytes+spanAt);
    ((uint64_t *)c)[1]=spanSize;
    object->lastSpan=(uint64_t)(uintptr_t)(object->bytes+spanAt);object->lastSpanSize=spanSize;
    NSLog(@"native-metal: libraryData slot 21 c filled q0=bytes+%llu q1=%llu",
        (unsigned long long)spanAt,(unsigned long long)spanSize);
   } else if(c>0x10000) {
    NSLog(@"native-metal: libraryData slot 21 c not filled: q0/q1 not both zero");
   }
   object->position=a+take;result=(uintptr_t)(object->bytes+spanAt);
  }
 }
 else if(slot==22) {
  BOOL spanBack=(a==object->lastSpan||b==object->lastSpan)&&c==object->lastSpanSize&&object->lastSpanSize!=0;
  NSLog(@"native-metal: libraryData slot 22 relations a-is-span %d b-is-span %d b-minus-a-is-size %d c-is-size %d a-is-q2 %d a-is-q3 %d a-is-q4 %d b-is-q2 %d b-is-q3 %d b-is-q4 %d a-page-offset %llu b-page-offset %llu confirming %d",
      a==object->lastSpan,b==object->lastSpan,object->lastSpanSize!=0&&b>a&&b-a==object->lastSpanSize,
      c==object->lastSpanSize,a==object->lastQ2,a==object->lastQ3,a==object->lastQ4,
      b==object->lastQ2,b==object->lastQ3,b==object->lastQ4,
      (unsigned long long)(a&0xfff),(unsigned long long)(b&0xfff),spanBack);
  if(spanBack && b==object->lastSpan && a>0x10000 && a!=b) {
   NSMutableString *shape=[NSMutableString string];
   for(int i=0;i<8;i++) {
    uint64_t q=((const uint64_t *)a)[i];
    if(q==0)[shape appendFormat:@" q%d=0",i];
    else if(q<0x100000)[shape appendFormat:@" q%d=%llu",i,(unsigned long long)q];
    else [shape appendFormat:@" q%d=ptr+%llu",i,(unsigned long long)(q&0xfff)];
   }
   NSLog(@"native-metal: libraryData slot 22 a shape:%@ copying span %llu bytes in blocks",shape,(unsigned long long)c);
   uint64_t done=0;int block=0;
   while(done<c) {
    uint64_t n=c-done<512?c-done:512;block++;
    memmove((void *)(a+done),(const void *)(b+done),(size_t)n);done+=n;
    NSLog(@"native-metal: libraryData slot 22 copy block %d done %llu of %llu",block,(unsigned long long)done,(unsigned long long)c);
   }
   NSLog(@"native-metal: libraryData slot 22 copy-done %llu bytes", (unsigned long long)done);
  }
  result=spanBack?1:0;
 }
 else if(slot==23) {object->position=a<=object->bytesLength?a:object->bytesLength;}
 else if(slot==24) {
  uint64_t want=b,avail=object->position<object->bytesLength?object->bytesLength-object->position:0;
  uint64_t take=want<avail?want:avail;
  if(a>0x10000 && take) {memcpy((void *)a,object->bytes+object->position,(size_t)take);object->position+=take;result=(uintptr_t)take;}
 }
 else if(slot==25) {result=(uintptr_t)object->bytesLength;}
 NSLog(@"native-metal: libraryData vtable slot %d (offset 0x%x) returned a=0x%llx b=0x%llx c=0x%llx position %llu->%llu of %llu bytes returned 0x%llx",
     slot,slot*8,(unsigned long long)a,(unsigned long long)b,(unsigned long long)c,
     (unsigned long long)before,(unsigned long long)object->position,
     (unsigned long long)object->bytesLength,(unsigned long long)result);
 return result;
}
template<int Slot> static uintptr_t nbLibraryDataSlot(void *self,uintptr_t a,uintptr_t b,uintptr_t c) {
 return nbLibraryDataStub(Slot,self,a,b,c);
}
static void **nbLibraryDataVtable() {
 static void *slots[64];
 static dispatch_once_t once;
 dispatch_once(&once,^{
  slots[0]=(void *)&nbLibraryDataSlot<0>;slots[1]=(void *)&nbLibraryDataSlot<1>;
  slots[2]=(void *)&nbLibraryDataSlot<2>;slots[3]=(void *)&nbLibraryDataSlot<3>;
  slots[4]=(void *)&nbLibraryDataSlot<4>;slots[5]=(void *)&nbLibraryDataSlot<5>;
  slots[6]=(void *)&nbLibraryDataSlot<6>;slots[7]=(void *)&nbLibraryDataSlot<7>;
  slots[8]=(void *)&nbLibraryDataSlot<8>;slots[9]=(void *)&nbLibraryDataSlot<9>;
  slots[10]=(void *)&nbLibraryDataSlot<10>;slots[11]=(void *)&nbLibraryDataSlot<11>;
  slots[12]=(void *)&nbLibraryDataSlot<12>;slots[13]=(void *)&nbLibraryDataSlot<13>;
  slots[14]=(void *)&nbLibraryDataSlot<14>;slots[15]=(void *)&nbLibraryDataSlot<15>;
  slots[16]=(void *)&nbLibraryDataSlot<16>;slots[17]=(void *)&nbLibraryDataSlot<17>;
  slots[18]=(void *)&nbLibraryDataSlot<18>;slots[19]=(void *)&nbLibraryDataSlot<19>;
  slots[20]=(void *)&nbLibraryDataSlot<20>;slots[21]=(void *)&nbLibraryDataSlot<21>;
  slots[22]=(void *)&nbLibraryDataSlot<22>;slots[23]=(void *)&nbLibraryDataSlot<23>;
  slots[24]=(void *)&nbLibraryDataSlot<24>;slots[25]=(void *)&nbLibraryDataSlot<25>;
  slots[26]=(void *)&nbLibraryDataSlot<26>;slots[27]=(void *)&nbLibraryDataSlot<27>;
  slots[28]=(void *)&nbLibraryDataSlot<28>;slots[29]=(void *)&nbLibraryDataSlot<29>;
  slots[30]=(void *)&nbLibraryDataSlot<30>;slots[31]=(void *)&nbLibraryDataSlot<31>;
  slots[32]=(void *)&nbLibraryDataSlot<32>;slots[33]=(void *)&nbLibraryDataSlot<33>;
  slots[34]=(void *)&nbLibraryDataSlot<34>;slots[35]=(void *)&nbLibraryDataSlot<35>;
  slots[36]=(void *)&nbLibraryDataSlot<36>;slots[37]=(void *)&nbLibraryDataSlot<37>;
  slots[38]=(void *)&nbLibraryDataSlot<38>;slots[39]=(void *)&nbLibraryDataSlot<39>;
  slots[40]=(void *)&nbLibraryDataSlot<40>;slots[41]=(void *)&nbLibraryDataSlot<41>;
  slots[42]=(void *)&nbLibraryDataSlot<42>;slots[43]=(void *)&nbLibraryDataSlot<43>;
  slots[44]=(void *)&nbLibraryDataSlot<44>;slots[45]=(void *)&nbLibraryDataSlot<45>;
  slots[46]=(void *)&nbLibraryDataSlot<46>;slots[47]=(void *)&nbLibraryDataSlot<47>;
  slots[48]=(void *)&nbLibraryDataSlot<48>;slots[49]=(void *)&nbLibraryDataSlot<49>;
  slots[50]=(void *)&nbLibraryDataSlot<50>;slots[51]=(void *)&nbLibraryDataSlot<51>;
  slots[52]=(void *)&nbLibraryDataSlot<52>;slots[53]=(void *)&nbLibraryDataSlot<53>;
  slots[54]=(void *)&nbLibraryDataSlot<54>;slots[55]=(void *)&nbLibraryDataSlot<55>;
  slots[56]=(void *)&nbLibraryDataSlot<56>;slots[57]=(void *)&nbLibraryDataSlot<57>;
  slots[58]=(void *)&nbLibraryDataSlot<58>;slots[59]=(void *)&nbLibraryDataSlot<59>;
  slots[60]=(void *)&nbLibraryDataSlot<60>;slots[61]=(void *)&nbLibraryDataSlot<61>;
  slots[62]=(void *)&nbLibraryDataSlot<62>;slots[63]=(void *)&nbLibraryDataSlot<63>;
 });
 return slots;
}

// Reflection from the function's own AIR metadata (bridge/NBAirReflection.h,
// host-tested): glmetal29 showed Jet allocating and filling FastSingle's
// buffers, asking for pipeline reflection with options=3 and for the
// function's attributes/constants, getting nil/empty, and drawing with no
// bindings. The answers below are read from the module the function already
// carries -- argument indices are Metal's [[buffer(n)]] slots from
// air.location_index, never invented -- and a module that does not parse is
// refused by name in the census, with the empty answer kept. The objects
// handed back are dynamic subclasses of Metal's own reflection classes
// (MTLArgument, MTLVertexAttribute, MTLAttribute, MTLFunctionConstant,
// MTLRenderPipelineReflection, MTLComputePipelineReflection) with this
// file's getters copied on, values in an associated dictionary, so a
// caller checking isKindOfClass: or conformsToProtocol: sees the real
// class. A struct buffer's bufferStructType is answered from the
// module's air.struct_type_info member table (glmetal34: SceneKit read
// scn_node's bufferDataType and bufferStructType, got nil, and bound no
// vertex uniform, while the fragment argument it does bind never asks
// for a struct type); bufferPointerType is not derived yet and answers
// nil. A struct buffer whose module carries no member table keeps the
// nil, named in the census line and in the extractor's notes.
@interface NBReflectionHolder : NSObject {
 @public
 nb_reflection::FunctionReflection reflection;
 BOOL tried;
}
@end
@implementation NBReflectionHolder
@end
static const char nbReflectionHolderKey=0;
static const nb_reflection::FunctionReflection *nbFunctionReflection(NBFunction *function) {
 const char *key=&nbReflectionHolderKey;
 NBReflectionHolder *holder=objc_getAssociatedObject(function,key);
 if(holder && holder->tried)return holder->reflection.ok?&holder->reflection:nullptr;
 if(!holder){holder=[NBReflectionHolder new];objc_setAssociatedObject(function,key,holder,OBJC_ASSOCIATION_RETAIN_NONATOMIC);}
 holder->tried=YES;
 NSUInteger offset=0,length=0;
 const uint8_t *bytes=(const uint8_t *)function.libraryDataBytes.bytes;
 NSUInteger moduleLength=function.libraryDataBytes.length;
 if([function nb_moduleOffset:&offset length:&length] && length && offset+length<=moduleLength) {
  bytes+=offset;moduleLength=length;
 } else if([function.libraryDataKind isEqualToString:@"metallib"]) {
  holder->reflection.ok=false;holder->reflection.error="no module slice in the carried metallib";
  if(nbCensusOnce([NSString stringWithFormat:@"reflection refused %@ slice",function.name?:@"?"]))
   nbCensusLog([NSString stringWithFormat:@"native-metal: reflection refused: %@ carries a metallib with no module slice for it caller %@",
       function.name?:@"?",nbFirstForeignCaller()]);
  return nullptr;
 }
 NSString *inside=function.libraryDataFunctionName.length?function.libraryDataFunctionName:function.name;
 holder->reflection=nb_reflection::extract(bytes,moduleLength,inside.UTF8String?:"");
 if(!holder->reflection.ok) {
  if(nbCensusOnce([NSString stringWithFormat:@"reflection refused %@ %@",function.name?:@"?",[NSString stringWithUTF8String:holder->reflection.error.c_str()]]))
   nbCensusLog([NSString stringWithFormat:@"native-metal: reflection refused: %@ module %lu bytes: %s caller %@",
       function.name?:@"?",(unsigned long)moduleLength,holder->reflection.error.c_str(),nbFirstForeignCaller()]);
  return nullptr;
 }
 if(nbCensusOnce([NSString stringWithFormat:@"reflection answered %@ %lu",function.name?:@"?",(unsigned long)moduleLength])) {
  NSMutableString *args=[NSMutableString string];
  for(const auto &a:holder->reflection.arguments) {
   const char *kind=a.kind==0?"buffer":a.kind==1?"threadgroup":a.kind==2?"texture":"sampler";
   [args appendFormat:@" %s%u:%s:%s access%u size%llu align%llu dataType%u textureType%u array%u%s",
       kind,a.index,a.name.c_str(),a.typeName.c_str(),a.access,
       (unsigned long long)a.bufferDataSize,(unsigned long long)a.bufferAlignment,
       a.bufferDataType,a.textureType,a.arrayLength,a.active?"":"(unused)"];
   if(a.kind==0 && a.bufferDataType==1) {
    if(a.structTypeKnown) {
     [args appendFormat:@"(structType members%lu[",(unsigned long)a.structMembers.size()];
     for(const auto &member:a.structMembers)
      [args appendFormat:@" %s@%llu:%s",member.name.c_str(),
          (unsigned long long)member.offset,member.typeName.c_str()];
     [args appendString:@"])"];
    } else [args appendString:@"(structType-nil)"];
   }
  }
  NSMutableString *attrs=[NSMutableString string];
  for(const auto &at:holder->reflection.stageInputAttributes)
   [attrs appendFormat:@" %u:%s:%s%s",at.index,at.name.c_str(),at.typeName.c_str(),at.active?"":"(unused)"];
  NSMutableString *notes=[NSMutableString string];
  for(const auto &note:holder->reflection.notes)[notes appendFormat:@" [%s]",note.c_str()];
  nbCensusLog([NSString stringWithFormat:@"native-metal: reflection answered: %@ %s module %lu bytes arguments%lu[%@] attributes%lu[%@] constants%lu%@ caller %@",
      function.name?:@"?",holder->reflection.stage.c_str(),(unsigned long)moduleLength,
      (unsigned long)holder->reflection.arguments.size(),args,
      (unsigned long)holder->reflection.stageInputAttributes.size(),attrs,
      (unsigned long)holder->reflection.constants.size(),notes,nbFirstForeignCaller()]);
 }
 return &holder->reflection;
}
static const char nbReflectionValuesKey=0;
static id nbReflectionValue(id object,NSString *key) {
 NSDictionary *values=objc_getAssociatedObject(object,&nbReflectionValuesKey);
 return values[key];
}
static NSString *nbReflectionString(id object,NSString *key) {
 id value=nbReflectionValue(object,key);return [value isKindOfClass:[NSString class]]?value:@"";
}
static NSUInteger nbReflectionUnsigned(id object,NSString *key) {
 id value=nbReflectionValue(object,key);return [value respondsToSelector:@selector(unsignedIntegerValue)]?[value unsignedIntegerValue]:0;
}
static BOOL nbReflectionBool(id object,NSString *key) {
 id value=nbReflectionValue(object,key);return [value respondsToSelector:@selector(boolValue)]?[value boolValue]:NO;
}
static bool nbReflectionProbeWanted(id object) {
 NSDictionary *values=objc_getAssociatedObject(object,&nbReflectionValuesKey);
 for(id value in values.allValues)
  // glmetal33: SceneKit's commonprofile reflection is answered now, but it still binds no
  // vertex uniform (only fragment idx0 and the vertex-descriptor idx18), and this probe only
  // watched FastSingle, so whether SceneKit reads vertexArguments at all was invisible.
  if([value isKindOfClass:[NSString class]] &&
     ([value containsString:@"FastSingle"] || [value containsString:@"commonprofile"]))return true;
 return false;
}
static NSString *nbReflectionProbeDetail(id object) {
 NSUInteger size=nbReflectionValue(object,@"size")?nbReflectionUnsigned(object,@"size")
     :nbReflectionUnsigned(object,@"bufferDataSize");
 return [NSString stringWithFormat:@"function=%@ name=%@ type%lu index%lu access%lu active%d size%lu align%lu dataType%lu textureType%lu array%lu offset%lu",
     nbReflectionString(object,@"function"),nbReflectionString(object,@"name"),
     (unsigned long)nbReflectionUnsigned(object,@"type"),
     (unsigned long)nbReflectionUnsigned(object,@"index"),
     (unsigned long)nbReflectionUnsigned(object,@"access"),
     (int)nbReflectionBool(object,@"active"),
     (unsigned long)size,
     (unsigned long)nbReflectionUnsigned(object,@"bufferAlignment"),
     (unsigned long)nbReflectionUnsigned(object,@"bufferDataType"),
     (unsigned long)nbReflectionUnsigned(object,@"textureType"),
     (unsigned long)nbReflectionUnsigned(object,@"arrayLength"),
     (unsigned long)nbReflectionUnsigned(object,@"offset")];
}
static void nbProbeReflectionRead(id object,const char *what) {
 if(!nbReflectionProbeWanted(object))return;
 NSString *caller=nbFirstForeignCaller();
 nbNoteJetActivity(caller);
 NSString *detail=nbReflectionProbeDetail(object);
 if(nbCensusOnce([NSString stringWithFormat:@"reflection read %s %@ %@",what,detail,caller]))
  nbCensusLog([NSString stringWithFormat:
      @"native-metal: jet probe reflection read %s %@ caller %@",what,detail,caller]);
}
static BOOL nbProbeReflectionSelector(id object,SEL selector) {
 Class cls=object_getClass(object);
 const BOOL answer=class_getInstanceMethod(cls,selector)!=NULL;
 if(selector && nbReflectionProbeWanted(object)) {
  Class superCls=class_getSuperclass(cls);
  const bool own=answer && superCls &&
      class_getMethodImplementation(cls,selector)!=class_getMethodImplementation(superCls,selector);
  if(!answer || !own) {
   NSString *caller=nbFirstForeignCaller();
   if(nbCensusOnce([NSString stringWithFormat:@"reflection selector %s %s %d %@",
       class_getName(cls),sel_getName(selector),(int)answer,caller]))
    nbCensusLog([NSString stringWithFormat:
        @"native-metal: jet probe reflection selector %s %s answered%d own%d caller %@",
        class_getName(cls),sel_getName(selector),(int)answer,(int)own,caller]);
  }
 }
 return answer;
}
#define NB_REFLECTION_RESPONDS \
- (BOOL)respondsToSelector:(SEL)selector {return nbProbeReflectionSelector(self,selector);}
@interface NBStructTypeMethods : NSObject @end
@implementation NBStructTypeMethods
NB_REFLECTION_RESPONDS
- (NSArray *)members {nbProbeReflectionRead(self,"structType.members");return nbReflectionValue(self,@"members")?:@[];}
@end
@interface NBStructMemberMethods : NSObject @end
@implementation NBStructMemberMethods
NB_REFLECTION_RESPONDS
- (NSString *)name {nbProbeReflectionRead(self,"structMember.name");return nbReflectionString(self,@"name");}
- (MTLDataType)dataType {nbProbeReflectionRead(self,"structMember.dataType");return (MTLDataType)nbReflectionUnsigned(self,@"dataType");}
- (NSUInteger)offset {nbProbeReflectionRead(self,"structMember.offset");return nbReflectionUnsigned(self,@"offset");}
- (MTLArrayType *)arrayType {nbProbeReflectionRead(self,"structMember.arrayType");id value=nbReflectionValue(self,@"arrayType");return value==[NSNull null]?nil:value;}
- (MTLStructType *)structType {nbProbeReflectionRead(self,"structMember.structType");id value=nbReflectionValue(self,@"structType");return value==[NSNull null]?nil:value;}
- (MTLPointerType *)pointerType {nbProbeReflectionRead(self,"structMember.pointerType");return nil;}
- (NSUInteger)argumentIndex {nbProbeReflectionRead(self,"structMember.argumentIndex");return nbReflectionValue(self,@"argumentIndex")?nbReflectionUnsigned(self,@"argumentIndex"):NSUIntegerMax;}
@end
@interface NBArrayTypeMethods : NSObject @end
@implementation NBArrayTypeMethods
NB_REFLECTION_RESPONDS
- (NSUInteger)arrayLength {nbProbeReflectionRead(self,"arrayType.arrayLength");return nbReflectionUnsigned(self,@"arrayLength");}
- (MTLDataType)elementType {nbProbeReflectionRead(self,"arrayType.elementType");return (MTLDataType)nbReflectionUnsigned(self,@"elementType");}
- (MTLStructType *)elementStructType {nbProbeReflectionRead(self,"arrayType.elementStructType");id value=nbReflectionValue(self,@"elementStructType");return value==[NSNull null]?nil:value;}
- (MTLPointerType *)elementPointerType {nbProbeReflectionRead(self,"arrayType.elementPointerType");return nil;}
- (NSUInteger)stride {nbProbeReflectionRead(self,"arrayType.stride");return nbReflectionUnsigned(self,@"stride");}
@end
@interface NBArgumentMethods : NSObject @end
@implementation NBArgumentMethods
NB_REFLECTION_RESPONDS
- (NSString *)name {nbProbeReflectionRead(self,"argument.name");return nbReflectionString(self,@"name");}
- (MTLArgumentType)type {nbProbeReflectionRead(self,"argument.type");return (MTLArgumentType)nbReflectionUnsigned(self,@"type");}
- (MTLArgumentAccess)access {nbProbeReflectionRead(self,"argument.access");return (MTLArgumentAccess)nbReflectionUnsigned(self,@"access");}
- (NSUInteger)index {nbProbeReflectionRead(self,"argument.index");return nbReflectionUnsigned(self,@"index");}
- (BOOL)isActive {nbProbeReflectionRead(self,"argument.isActive");return nbReflectionBool(self,@"active");}
- (BOOL)isUsed {nbProbeReflectionRead(self,"argument.isUsed");return nbReflectionBool(self,@"active");}
- (BOOL)isArgument {nbProbeReflectionRead(self,"argument.isArgument");return YES;}
- (NSUInteger)bufferAlignment {nbProbeReflectionRead(self,"argument.bufferAlignment");return nbReflectionUnsigned(self,@"bufferAlignment");}
- (NSUInteger)bufferDataSize {nbProbeReflectionRead(self,"argument.bufferDataSize");return nbReflectionUnsigned(self,@"bufferDataSize");}
- (MTLDataType)bufferDataType {nbProbeReflectionRead(self,"argument.bufferDataType");return (MTLDataType)nbReflectionUnsigned(self,@"bufferDataType");}
- (MTLStructType *)bufferStructType {nbProbeReflectionRead(self,"argument.bufferStructType");id value=nbReflectionValue(self,@"structType");return value==[NSNull null]?nil:value;}
- (MTLPointerType *)bufferPointerType {nbProbeReflectionRead(self,"argument.bufferPointerType");return nil;}
- (NSUInteger)threadgroupMemoryAlignment {nbProbeReflectionRead(self,"argument.threadgroupMemoryAlignment");return nbReflectionUnsigned(self,@"bufferAlignment");}
- (NSUInteger)threadgroupMemoryDataSize {nbProbeReflectionRead(self,"argument.threadgroupMemoryDataSize");return nbReflectionUnsigned(self,@"bufferDataSize");}
- (MTLTextureType)textureType {nbProbeReflectionRead(self,"argument.textureType");return (MTLTextureType)nbReflectionUnsigned(self,@"textureType");}
- (MTLDataType)textureDataType {nbProbeReflectionRead(self,"argument.textureDataType");return (MTLDataType)nbReflectionUnsigned(self,@"textureDataType");}
- (BOOL)isDepthTexture {nbProbeReflectionRead(self,"argument.isDepthTexture");return nbReflectionBool(self,@"depthTexture");}
- (BOOL)depthTexture {nbProbeReflectionRead(self,"argument.depthTexture");return nbReflectionBool(self,@"depthTexture");}
- (NSUInteger)arrayLength {nbProbeReflectionRead(self,"argument.arrayLength");return nbReflectionUnsigned(self,@"arrayLength");}
@end
@interface NBAttributeMethods : NSObject @end
@implementation NBAttributeMethods
NB_REFLECTION_RESPONDS
- (NSString *)name {nbProbeReflectionRead(self,"attribute.name");return nbReflectionString(self,@"name");}
- (NSUInteger)attributeIndex {return nbReflectionUnsigned(self,@"index");}
- (MTLDataType)attributeType {return (MTLDataType)nbReflectionUnsigned(self,@"dataType");}
- (BOOL)isActive {return nbReflectionBool(self,@"active");}
- (BOOL)isPatchData {return NO;}
- (BOOL)isPatchControlPointData {return NO;}
@end
@interface NBFunctionConstantMethods : NSObject @end
@implementation NBFunctionConstantMethods
NB_REFLECTION_RESPONDS
- (NSString *)name {return nbReflectionString(self,@"name");}
- (MTLDataType)type {return (MTLDataType)nbReflectionUnsigned(self,@"dataType");}
- (NSUInteger)index {return nbReflectionUnsigned(self,@"index");}
- (BOOL)required {return nbReflectionBool(self,@"required");}
@end
@interface NBRenderPipelineReflectionMethods : NSObject @end
@implementation NBRenderPipelineReflectionMethods
NB_REFLECTION_RESPONDS
- (NSArray *)vertexBindings {nbProbeReflectionRead(self,"reflection.vertexBindings");return nbReflectionValue(self,@"vertexArguments")?:@[];}
- (NSArray *)fragmentBindings {nbProbeReflectionRead(self,"reflection.fragmentBindings");return nbReflectionValue(self,@"fragmentArguments")?:@[];}
- (NSArray *)tileBindings {return @[];}
- (NSArray *)objectBindings {return @[];}
- (NSArray *)meshBindings {return @[];}
- (NSArray *)vertexArguments {nbProbeReflectionRead(self,"reflection.vertexArguments");return nbReflectionValue(self,@"vertexArguments")?:@[];}
- (NSArray *)fragmentArguments {nbProbeReflectionRead(self,"reflection.fragmentArguments");return nbReflectionValue(self,@"fragmentArguments")?:@[];}
- (NSArray *)tileArguments {return @[];}
@end
@interface NBComputePipelineReflectionMethods : NSObject @end
@implementation NBComputePipelineReflectionMethods
NB_REFLECTION_RESPONDS
- (NSArray *)bindings {nbProbeReflectionRead(self,"reflection.bindings");return nbReflectionValue(self,@"arguments")?:@[];}
- (NSArray *)arguments {nbProbeReflectionRead(self,"reflection.arguments");return nbReflectionValue(self,@"arguments")?:@[];}
@end
static id nbReflectionObject(const char *baseName,const char *subclassName,Class methodsClass,NSDictionary *values) {
 static NSMutableDictionary<NSString *,NSValue *> *classes;
 static dispatch_once_t once;
 dispatch_once(&once,^{classes=[NSMutableDictionary dictionary];});
 Class cls=nil;
 @synchronized(classes) {
  NSValue *held=classes[@(subclassName)];
  if(held)cls=(Class)held.pointerValue;
  else {
   Class base=objc_getClass(baseName)?:[NSObject class];
   cls=objc_allocateClassPair(base,subclassName,0);
   if(cls) {
    unsigned count=0;Method *methods=class_copyMethodList(methodsClass,&count);
    for(unsigned i=0;i<count;i++)class_addMethod(cls,method_getName(methods[i]),method_getImplementation(methods[i]),method_getTypeEncoding(methods[i]));
    free(methods);
    for(const char *protocolName:{"MTLBinding","MTLBufferBinding","MTLTextureBinding","MTLThreadgroupBinding"})
     if(Protocol *protocol=objc_getProtocol(protocolName))class_addProtocol(cls,protocol);
    objc_registerClassPair(cls);
   }
   classes[@(subclassName)]=[NSValue valueWithPointer:(void *)cls];
  }
 }
 if(!cls)return nil;
 id object=[cls new];
 objc_setAssociatedObject(object,&nbReflectionValuesKey,values,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
 return object;
}
static NSString *nbReflectionFunctionName(id function) {
 if([function isKindOfClass:[NBFunction class]])return [(NBFunction *)function name]?:@"?";
 if(function && [function respondsToSelector:@selector(name)]) {
  id name=[function name];
  if([name isKindOfClass:[NSString class]])return name;
 }
 return function?NSStringFromClass([function class]):@"nil";
}
static NSString *nbReflectionRefusalReason(id function) {
 if(!function)return @"no function";
 if(![function isKindOfClass:[NBFunction class]])
  return [NSString stringWithFormat:@"foreign function class %@, no carried module read in this frontend",
      NSStringFromClass([function class])];
 NBReflectionHolder *holder=objc_getAssociatedObject(function,&nbReflectionHolderKey);
 if(holder && holder->tried && !holder->reflection.ok && !holder->reflection.error.empty())
  return [NSString stringWithUTF8String:holder->reflection.error.c_str()];
 return @"extraction refused without a recorded reason";
}
static void nbLogReflectionRefused(const char *stage,id function) {
 NSString *name=nbReflectionFunctionName(function);
 NSString *reason=nbReflectionRefusalReason(function);
 if(nbCensusOnce([NSString stringWithFormat:@"reflection refused stage %s %@ %@",stage,name,reason]))
  nbCensusLog([NSString stringWithFormat:
      @"native-metal: reflection refused: %s %@ reason %@ caller %@",
      stage,name,reason,nbFirstForeignCaller()]);
}
static id nbStructTypeObject(const std::vector<nb_reflection::StructMember> &members,
                             NSString *typeName,NSString *functionName) {
 NSMutableArray *objects=[NSMutableArray array];
 for(const auto &member:members) {
  id nested=!member.hasStructInfo?[NSNull null]
      :nbStructTypeObject(member.members,
          [NSString stringWithUTF8String:member.typeName.c_str()],functionName);
  id arrayType=[NSNull null];
  if(member.dataType==2) /* MTLDataTypeArray */
   arrayType=nbReflectionObject("MTLArrayType","NativeBridgeMetalArrayType",
       [NBArrayTypeMethods class],@{
    @"function":functionName?:@"?",
    @"name":[NSString stringWithUTF8String:member.name.c_str()],
    @"arrayLength":@((NSUInteger)member.elementCount),
    @"elementType":@(member.elementDataType),
    @"elementStructType":member.elementDataType==1?nested:[NSNull null],
    @"stride":@((NSUInteger)member.size)})?:[NSNull null];
  NSMutableDictionary *values=[@{
   @"function":functionName?:@"?",
   @"name":[NSString stringWithUTF8String:member.name.c_str()],
   @"dataType":@(member.dataType),@"offset":@((NSUInteger)member.offset),
   @"size":@((NSUInteger)member.size),
   @"structType":member.dataType==1?nested:[NSNull null],
   @"arrayType":arrayType} mutableCopy];
  if(member.hasArgumentIndex)values[@"argumentIndex"]=@(member.argumentIndex);
  id object=nbReflectionObject("MTLStructMember","NativeBridgeMetalStructMember",
      [NBStructMemberMethods class],values);
  if(object)[objects addObject:object];
 }
 return nbReflectionObject("MTLStructType","NativeBridgeMetalStructType",
     [NBStructTypeMethods class],@{
  @"function":functionName?:@"?",@"name":typeName?:@"",@"members":objects});
}
static NSArray *nbArgumentObjects(const nb_reflection::FunctionReflection *reflection,NSString *functionName) {
 if(!reflection)return @[];
 NSMutableArray *objects=[NSMutableArray array];
 for(const auto &a:reflection->arguments) {
  id object=nbReflectionObject("MTLArgument","NativeBridgeMetalArgument",[NBArgumentMethods class],@{
   @"function":functionName?:@"?",
   @"name":[NSString stringWithUTF8String:a.name.c_str()],
   @"type":@(a.kind),@"access":@(a.access),@"index":@(a.index),@"active":@(a.active),
   @"bufferAlignment":@((NSUInteger)a.bufferAlignment),@"bufferDataSize":@((NSUInteger)a.bufferDataSize),
   @"bufferDataType":@(a.bufferDataType),@"textureType":@(a.textureType),
   @"textureDataType":@(a.textureDataType),@"depthTexture":@(a.depthTexture),
   @"arrayLength":@(a.arrayLength),
   @"structType":a.structTypeKnown
       ?nbStructTypeObject(a.structMembers,
           [NSString stringWithUTF8String:a.typeName.c_str()],functionName)?:[NSNull null]
       :[NSNull null]});
  if(object)[objects addObject:object];
 }
 return objects;
}
static NSArray *nbAttributeObjects(const std::vector<nb_reflection::Attribute> &attributes,bool vertex,NSString *functionName) {
 NSMutableArray *objects=[NSMutableArray array];
 for(const auto &at:attributes) {
  id object=nbReflectionObject(vertex?"MTLVertexAttribute":"MTLAttribute",
      vertex?"NativeBridgeMetalVertexAttribute":"NativeBridgeMetalAttribute",
      [NBAttributeMethods class],@{
   @"function":functionName?:@"?",
   @"name":[NSString stringWithUTF8String:at.name.c_str()],
   @"index":@(at.index),@"dataType":@(at.dataType),@"active":@(at.active)});
  if(object)[objects addObject:object];
 }
 return objects;
}
static NSDictionary *nbConstantObjects(const nb_reflection::FunctionReflection *reflection,NSString *functionName) {
 if(!reflection)return @{};
 NSMutableDictionary *objects=[NSMutableDictionary dictionary];
 for(const auto &c:reflection->constants) {
  id object=nbReflectionObject("MTLFunctionConstant","NativeBridgeMetalFunctionConstant",
      [NBFunctionConstantMethods class],@{
   @"function":functionName?:@"?",
   @"name":[NSString stringWithUTF8String:c.name.c_str()],
   @"dataType":@(c.dataType),@"index":@(c.index),@"required":@(c.required)});
  if(object)objects[[NSString stringWithUTF8String:c.name.c_str()]]=object;
 }
 return objects;
}
static NBFunction *nbFunctionFrom(id function,std::vector<id> &keep,NSError **error);
// glmetal31/32 SceneKit: commonprofile_vert/frag arrive as _MTLFunctionInternal (Apple's
// compiler), the pipeline is made by wrapping their bitcodeData in nbFunctionFrom, but the
// reflection was read from the raw descriptor functions and refused as foreign -- so SceneKit
// bound only the vertex-descriptor buffer (idx18) and no uniforms, and drew white. Wrap the
// same way here; the reflection objects are plain values, so keep only has to outlive this call.
static id nbReflectionFunction(id function,std::vector<id> &keep) {
 if(!function || [function isKindOfClass:[NBFunction class]])return function;
 return nbFunctionFrom(function,keep,nil)?:function;
}
static MTLRenderPipelineReflection *nbRenderReflection(id vertexFunction,id fragmentFunction) {
 std::vector<id> keep;
 id vertexWrapped=nbReflectionFunction(vertexFunction,keep);
 id fragmentWrapped=nbReflectionFunction(fragmentFunction,keep);
 const nb_reflection::FunctionReflection *vertex=
     [vertexWrapped isKindOfClass:[NBFunction class]]?nbFunctionReflection((NBFunction *)vertexWrapped):nullptr;
 const nb_reflection::FunctionReflection *fragment=
     [fragmentWrapped isKindOfClass:[NBFunction class]]?nbFunctionReflection((NBFunction *)fragmentWrapped):nullptr;
 if(vertexFunction && !vertex)nbLogReflectionRefused("vertex",vertexFunction);
 if(fragmentFunction && !fragment)nbLogReflectionRefused("fragment",fragmentFunction);
 if(vertexFunction && !vertex && fragmentFunction && !fragment)return nil;
 return nbReflectionObject("MTLRenderPipelineReflection","NativeBridgeMetalRenderPipelineReflection",
     [NBRenderPipelineReflectionMethods class],@{
  @"function":[NSString stringWithFormat:@"%@/%@",
      nbReflectionFunctionName(vertexFunction),nbReflectionFunctionName(fragmentFunction)],
  @"vertexArguments":nbArgumentObjects(vertex,nbReflectionFunctionName(vertexFunction)),
  @"fragmentArguments":nbArgumentObjects(fragment,nbReflectionFunctionName(fragmentFunction))});
}
static MTLComputePipelineReflection *nbComputeReflection(id function) {
 std::vector<id> keep;
 id wrapped=nbReflectionFunction(function,keep);
 const nb_reflection::FunctionReflection *reflection=
     [wrapped isKindOfClass:[NBFunction class]]?nbFunctionReflection((NBFunction *)wrapped):nullptr;
 if(!reflection){nbLogReflectionRefused("compute",function);return nil;}
 return nbReflectionObject("MTLComputePipelineReflection","NativeBridgeMetalComputePipelineReflection",
     [NBComputePipelineReflectionMethods class],@{
  @"function":nbReflectionFunctionName(function),
  @"arguments":nbArgumentObjects(reflection,nbReflectionFunctionName(function))});
}
@implementation NBFunction
- (void)dealloc {if(_handle)nmb_function_release(_handle);if(_ownedLibrary)nmb_library_release(_ownedLibrary);}
// The SPI selector Core Image and SpriteKit send before mounting a stitched descriptor (glmetal9:
// -[NBFunction libraryData] unrecognized selector, after ci_stdlib/ci_filters/ci_filters_stitchable
// failed to load, so the graph was never observed). The answer is the real data this function was
// made from -- the metallib bytes of its library, or its own AIR module when it was wrapped from
// Apple's compiler -- never a faked stitched library. NSData, as bitcodeData answers; whether the
// caller accepts that type is what the next session proves, and the caller is logged either way. A
// function carrying no bytes is refused by name (nil, logged), not by exception.
- (void *)libraryData {
 if(!_libraryDataBytes.length) {
  if(nbCensusOnce([NSString stringWithFormat:@"libraryData refused %@ none",_name?:@"?"]))
   nbCensusLog([NSString stringWithFormat:
       @"native-metal: libraryData refused: %@ carries no bytes caller %@",
       _name?:@"?",nbCallerName(__builtin_return_address(0))]);
  return NULL;
 }
 static const char key=0;
 NSValue *held=objc_getAssociatedObject(self,&key);
 if(held)return held.pointerValue;
 NBLibraryDataObject *object=(NBLibraryDataObject *)calloc(1,sizeof(NBLibraryDataObject));
 object->vtable=nbLibraryDataVtable();
 NSUInteger offset=0,length=0;
 const uint8_t *module=(const uint8_t *)_libraryDataBytes.bytes;
 NSUInteger moduleLength=_libraryDataBytes.length;
 if([self nb_moduleOffset:&offset length:&length] && length && offset+length<=moduleLength) {
  module+=offset;moduleLength=length;
 }
 CC_SHA256(module,(CC_LONG)moduleLength,object->hash);
 object->refcount=1;
 object->bytesObject=(void *)CFBridgingRetain(_libraryDataBytes);
 // glmetal26: inner span carrying air64 was still refused as built for '_ci_early_out',
 // the first function name, so the caller reads this field where the module target
 // belongs. Announce the carried module's true target instead of the function name.
 object->nameObject=(void *)CFBridgingRetain(@"air64-apple-ios16.5.0");
 object->bytesLength=_libraryDataBytes.length;
 object->bytes=(const uint8_t *)_libraryDataBytes.bytes;
 objc_setAssociatedObject(self,&key,[NSValue valueWithPointer:object],OBJC_ASSOCIATION_RETAIN_NONATOMIC);
 if(nbCensusOnce([NSString stringWithFormat:@"libraryData answered %@ %@",_name?:@"?",_libraryDataKind?:@"none"]))
  nbCensusLog([NSString stringWithFormat:
      @"native-metal: libraryData answered: %@ carries %@ %lu bytes, emulated MTLLibraryData object with logging vtable, caller %@",
      _name?:@"?",_libraryDataKind?:@"none",(unsigned long)_libraryDataBytes.length,
      nbCallerName(__builtin_return_address(0))]);
 return object;
}
// The hash Core Image keys its kernel cache on, read without a NULL check by the caller
// (published port notes): the SHA-256 of the function's own module, the same digest the
// container's HASH tag carries. Answered from the carried bytes, never invented; a
// function with no bytes gets the digest of nothing, still a valid 32-byte answer.
- (const void *)bitCodeHash {
 static const char key=0;
 NSData *held=objc_getAssociatedObject(self,&key);
 if(held)return held.bytes;
 unsigned char digest[CC_SHA256_DIGEST_LENGTH];
 NSUInteger offset=0,length=0;
 const uint8_t *module=(const uint8_t *)_libraryDataBytes.bytes;
 NSUInteger moduleLength=_libraryDataBytes.length;
 if(module && [self nb_moduleOffset:&offset length:&length] && length && offset+length<=moduleLength) {
  module+=offset;moduleLength=length;
 }
 CC_SHA256(module,(CC_LONG)moduleLength,digest);
 NSData *answer=[NSData dataWithBytes:digest length:sizeof(digest)];
 objc_setAssociatedObject(self,&key,answer,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
 if(nbCensusOnce([NSString stringWithFormat:@"bitCodeHash %@",_name?:@"?"]))
  nbCensusLog([NSString stringWithFormat:
      @"native-metal: bitCodeHash answered: %@ module %lu bytes caller %@",
      _name?:@"?",(unsigned long)moduleLength,nbCallerName(__builtin_return_address(0))]);
 return answer.bytes;
}
- (NSArray<NSString *> *)externFunctionNames {return @[];}
// Only a function wrapped from Apple's compiler carries its own AIR module. A metallib function
// carries the whole library, which is not its bitcode, so that case is refused by name instead of
// faked; the bridge does not expose one function's module out of a metallib yet.
- (NSData *)bitcodeData {
 if([_libraryDataKind isEqualToString:@"air-bitcode"] && _libraryDataBytes.length)return _libraryDataBytes;
 NSUInteger offset=0,length=0;
 if([self nb_moduleOffset:&offset length:&length] && length &&
    offset+length<=_libraryDataBytes.length) {
  if(nbCensusOnce([NSString stringWithFormat:@"bitcodeData %@ %lu %lu",_name?:@"?",
      (unsigned long)offset,(unsigned long)length]))
   nbCensusLog([NSString stringWithFormat:
       @"native-metal: bitcodeData answered: %@ %lu bytes at offset %lu caller %@",
       _name?:@"?",(unsigned long)length,(unsigned long)offset,
       nbCallerName(__builtin_return_address(0))]);
  return [_libraryDataBytes subdataWithRange:NSMakeRange(offset,length)];
 }
 if(nbCensusOnce([NSString stringWithFormat:@"bitcodeData refused %@ %@",_name?:@"?",_libraryDataKind?:@"none"]))
  nbCensusLog([NSString stringWithFormat:@"native-metal: bitcodeData refused: %@ carries %@, no module slice, caller %@",
     _name?:@"?",_libraryDataKind?:@"none",nbCallerName(__builtin_return_address(0))]);
 return nil;
}
// The selector after libraryData on the stitched-library path (glmetal10: libraryData accepted,
// then -[NBFunction bitCodeOffset] unrecognized selector killed CoreImage and SpriteKit before
// any descriptor was mounted). The answer is derived from the carried bytes, never invented:
// a metallib function's module offset/length come from its NAME/OFFT/MDSZ entry
// (bridge/NBMetallibFunction.h, host-tested on synthetic containers), and a function carrying
// its own AIR module (air-bitcode, or bare air) is that module at offset 0. A name the
// container does not carry, or no bytes at all, is refused by name in the census and answered
// NSUIntegerMax, a value no real offset takes, instead of a plausible zero pointing at the
// container header. bitCodeLength answers the same module's size; bitcodeLength is the same
// answer under the other spelling, so whichever the caller sends next is answered honestly.
- (BOOL)nb_moduleOffset:(NSUInteger *)offset length:(NSUInteger *)length {
 if([_libraryDataKind isEqualToString:@"metallib"] && _libraryDataBytes.length) {
  NSString *inside=_libraryDataFunctionName.length?_libraryDataFunctionName:_name;
  const nb_metallib::FunctionModule module=nb_metallib::find(
      (const uint8_t *)_libraryDataBytes.bytes,_libraryDataBytes.length,inside.UTF8String?:"");
  if(module.found){*offset=(NSUInteger)module.offset;*length=(NSUInteger)module.length;return YES;}
  NSString *key=[NSString stringWithFormat:@"bitCodeOffset refused %@ %@",_name?:@"?",inside?:@"?"];
  if(nbCensusOnce(key))nbCensusLog([NSString stringWithFormat:
      @"native-metal: bitCodeOffset refused: %@ (inside %@) %s caller %@",
      _name?:@"?",inside?:@"?",module.why,nbCallerName(__builtin_return_address(0))]);
  return NO;
 }
 if(_libraryDataBytes.length){*offset=0;*length=_libraryDataBytes.length;return YES;}
 NSString *key=[NSString stringWithFormat:@"bitCodeOffset refused %@ none",_name?:@"?"];
 if(nbCensusOnce(key))nbCensusLog([NSString stringWithFormat:
     @"native-metal: bitCodeOffset refused: %@ carries no library bytes caller %@",
     _name?:@"?",nbCallerName(__builtin_return_address(0))]);
 return NO;
}
- (NSUInteger)bitCodeOffset {
 NSUInteger offset=NSUIntegerMax,length=0;
 if([self nb_moduleOffset:&offset length:&length]) {
  NSString *key=[NSString stringWithFormat:@"bitCodeOffset %@ %lu %lu",_name?:@"?",
      (unsigned long)offset,(unsigned long)length];
  if(nbCensusOnce(key))nbCensusLog([NSString stringWithFormat:
      @"native-metal: bitCodeOffset answered: %@ offset %lu length %lu of %@ %lu bytes caller %@",
      _name?:@"?",(unsigned long)offset,(unsigned long)length,_libraryDataKind?:@"?",
      (unsigned long)_libraryDataBytes.length,nbCallerName(__builtin_return_address(0))]);
  return offset;
 }
 return NSUIntegerMax;
}
- (NSUInteger)bitCodeLength {
 NSUInteger offset=0,length=NSUIntegerMax;
 return [self nb_moduleOffset:&offset length:&length]?length:NSUIntegerMax;
}
- (NSUInteger)bitcodeLength {return [self bitCodeLength];}
// The selector after bitCodeOffset on the same path (glmetal13: offset answered and accepted,
// then -[NBFunction bitCodeFileSize] killed CoreImage and SpriteKit). The file the function
// came from is the carried bytes, so its size is their length, answered with a census line;
// no bytes is refused by name with NSUIntegerMax, never a plausible zero.
- (NSUInteger)bitCodeFileSize {
 // The size of the bitcode file embedded at bitCodeOffset, not of the whole library:
 // glmetal14 answered the whole 1256560-byte metallib and the caller segfaulted on the
 // next instruction inside Metal, copying offset+size past the end of the bytes. The
 // module length is the same answer bitCodeLength gives, derived from the container.
 NSUInteger offset=0,length=NSUIntegerMax;
 if(![self nb_moduleOffset:&offset length:&length]) {
  if(nbCensusOnce([NSString stringWithFormat:@"bitCodeFileSize refused %@",_name?:@"?"]))
   nbCensusLog([NSString stringWithFormat:
       @"native-metal: bitCodeFileSize refused: %@ carries no module caller %@",
       _name?:@"?",nbCallerName(__builtin_return_address(0))]);
  return NSUIntegerMax;
 }
 if(nbCensusOnce([NSString stringWithFormat:@"bitCodeFileSize %@ %lu %lu",_name?:@"?",
     (unsigned long)offset,(unsigned long)length]))
  nbCensusLog([NSString stringWithFormat:
      @"native-metal: bitCodeFileSize answered: %@ %lu bytes at offset %lu of %@ %lu bytes caller %@",
      _name?:@"?",(unsigned long)length,(unsigned long)offset,_libraryDataKind?:@"?",
      (unsigned long)_libraryDataBytes.length,nbCallerName(__builtin_return_address(0))]);
 return length;
}
- (NSUInteger)bitcodeFileSize {return [self bitCodeFileSize];}
// The rest of the MTLFunction surface a stitching caller can ask next, answered honestly or
// refused by name: no tessellation patch (patchType none, no control points), and no argument
// encoder, because argument buffers are tier 0 on this device and an encoder object that
// cannot encode would be a faked capability.
- (MTLPatchType)patchType {return MTLPatchTypeNone;}
- (NSUInteger)patchControlPointCount {return 0;}
- (id<MTLArgumentEncoder>)newArgumentEncoderWithBufferIndex:(NSUInteger)index {
 NSString *caller=nbCallerName(__builtin_return_address(0));
 nbNoteJetActivity(caller);
 if(nbCensusOnce([NSString stringWithFormat:@"argument encoder %@ %lu",caller,(unsigned long)index]))
  nbCensusLog([NSString stringWithFormat:
     @"native-metal: newArgumentEncoderWithBufferIndex:%lu refused: argument buffers are tier 0 on this device caller %@",
     (unsigned long)index,caller]);
 return nil;
}
- (id<MTLArgumentEncoder>)newArgumentEncoderWithBufferIndex:(NSUInteger)index reflection:(MTLAutoreleasedArgument *)reflection {
 if(reflection)*reflection=nil;
 return [self newArgumentEncoderWithBufferIndex:index];
}
- (MTLFunctionOptions)options {return MTLFunctionOptionNone;}
// Reflection read from the function's own AIR metadata
// (bridge/NBAirReflection.h): attributes and constants exactly as the
// module declares them, empty only when the module does not parse or
// declares none, with the refusal named in the census either way.
- (NSArray<MTLVertexAttribute *> *)vertexAttributes {
 const nb_reflection::FunctionReflection *reflection=nbFunctionReflection(self);
 NSArray *answer=reflection?nbAttributeObjects(reflection->vertexAttributes,true,_name):@[];
 if([_name containsString:@"FastSingle"] && nbCensusOnce([NSString stringWithFormat:@"FastSingle vertexAttributes %@",nbFirstForeignCaller()]))
  nbCensusLog([NSString stringWithFormat:@"native-metal: jet probe function %@ vertexAttributes asked, answering %lu caller %@",
      _name,(unsigned long)answer.count,nbFirstForeignCaller()]);
 return answer;
}
- (NSArray<MTLAttribute *> *)stageInputAttributes {
 const nb_reflection::FunctionReflection *reflection=nbFunctionReflection(self);
 NSArray *answer=reflection?nbAttributeObjects(reflection->stageInputAttributes,false,_name):@[];
 if([_name containsString:@"FastSingle"] && nbCensusOnce([NSString stringWithFormat:@"FastSingle stageInput %@",nbFirstForeignCaller()]))
  nbCensusLog([NSString stringWithFormat:@"native-metal: jet probe function %@ stageInputAttributes asked, answering %lu caller %@",
      _name,(unsigned long)answer.count,nbFirstForeignCaller()]);
 return answer;
}
- (NSDictionary<NSString *,MTLFunctionConstant *> *)functionConstantsDictionary {
 const nb_reflection::FunctionReflection *reflection=nbFunctionReflection(self);
 NSDictionary *answer=nbConstantObjects(reflection,_name);
 if([_name containsString:@"FastSingle"] && nbCensusOnce([NSString stringWithFormat:@"FastSingle constants %@",nbFirstForeignCaller()]))
  nbCensusLog([NSString stringWithFormat:@"native-metal: jet probe function %@ functionConstantsDictionary asked, answering %lu caller %@",
      _name,(unsigned long)answer.count,nbFirstForeignCaller()]);
 return answer;
}
@end
// A function that came from Apple's compiler (newLibraryWithSource: or a library Metal made
// from it) is an _MTLFunction, not ours. Its AIR is in -bitcodeData; make an NBFunction over
// that module, so a pipeline descriptor can take it like any function of a metallib.
static NBFunction *nbFunctionFrom(id function,std::vector<id> &keep,NSError **error) {
 if(!function)return nil;
 if([function isKindOfClass:[NBFunction class]])return (NBFunction *)function;
 static SEL bitcode;
 if(!bitcode)bitcode=sel_getUid("bitcodeData");
 if(![function respondsToSelector:bitcode]){if(error)*error=nbError(@"foreign function");NBLOG(@"native-metal: function refused: %@ has no bitcodeData",NSStringFromClass([function class]));return nil;}
 NSData *data=((NSData *(*)(id,SEL))objc_msgSend)(function,bitcode);
 if(!data || data.length<4){if(error)*error=nbError(@"foreign function has no AIR");NBLOG(@"native-metal: function refused: %@ has no AIR (%lu bytes)",NSStringFromClass([function class]),(unsigned long)data.length);return nil;}
 NmbLibrary *library=nmb_library_new(gDevice,data.bytes,data.length,true);
 if(!library){if(error)*error=nbError([NSString stringWithFormat:@"foreign function: %@",lastError()]);NBLOG(@"native-metal: function AIR refused: %@ (%@)",lastError(),NSStringFromClass([function class]));return nil;}
 NSString *name=[function respondsToSelector:@selector(name)]?[function name]:nil;
 NmbFunction *handle=name?nmb_function_new(library,name.UTF8String):NULL;
 if(!handle && nmb_library_function_count(library)>0) {
  char only[256]={};nmb_library_function_name(library,0,only,sizeof only);
  handle=nmb_function_new(library,only);
  if(handle && !name)name=[NSString stringWithUTF8String:only];
 }
 if(!handle){if(error)*error=nbError([NSString stringWithFormat:@"foreign function %@: %@",name?:@"?",lastError()]);NBLOG(@"native-metal: function handle refused: %@ (%@)",lastError(),name?:@"?");nmb_library_release(library);return nil;}
 NBFunction *wrapped=[NBFunction new];wrapped.handle=handle;wrapped.ownedLibrary=library;wrapped.name=name?:@"";
 wrapped.functionType=(MTLFunctionType)nmb_function_type(handle);
 wrapped.libraryDataBytes=data;wrapped.libraryDataKind=@"air-bitcode";wrapped.libraryDataFunctionName=name;
 keep.push_back(wrapped);
 return wrapped;
}
// A stitched library has no bridge handle of its own: the bridge makes a library from one blob
// of bytes, so each composed function is made again from the bytes its source function carries
// (its library's metallib, or its own AIR), in a fresh bridge library the function owns. The
// composed function is that source function under the graph's name, which is exactly what the
// graph asks for when NBStitchGraph.h composes it; anything else was refused by name there.
static NmbLibrary *nbLibraryFromCarriedBytes(NBFunction *source) {
 if(!source.libraryDataBytes.length)return nullptr;
 const bool air=![source.libraryDataKind isEqualToString:@"metallib"];
 return nmb_library_new(gDevice,source.libraryDataBytes.bytes,source.libraryDataBytes.length,air);
}
static NBFunction *nbStitchedSource(NBLibrary *library,NSString *name) {
 return library.stitchedSources?(NBFunction *)library.stitchedSources[name?:@""]:nil;
}
// The target's own accessors of MTLFunctionConstantValues (as the offline frontend reads them); their ABI is checked before any call.
@interface MTLFunctionConstantValues (NBOriginalConstantAccess)
- (NSArray *)newIndexedConstantArray;
- (NSArray *)newNamedConstantArray;
@end
@protocol NBOriginalConstantValue
- (NSUInteger)dataType;
- (void *)data;
- (NSUInteger)index;
- (NSString *)name;
@end
static bool methodABI(id object,SEL selector,const char *encoding) {
 Method method=class_getInstanceMethod(object_getClass(object),selector);
 return method && !strcmp(method_getTypeEncoding(method),encoding);
}
// Packed bytes of a function constant, matching NativeMetalObjects.rs::constant_bytes.
// SIMD three-vectors have padded storage in host structs, but the constant bridge
// consumes only the three logical lanes (uchar3: 3 bytes, float3: 12 bytes).
static uint64_t constantBytes(uint64_t type) {
 const struct {uint64_t first,scalar;} families[]={{3,4},{16,2},{29,4},{33,4},{37,2},{41,2},{45,1},{49,1},{53,1},{81,8},{85,8},{121,2}};
 for(unsigned i=0;i<sizeof families/sizeof families[0];i++) {
  if(type>=families[i].first && type-families[i].first<4)
   return (type-families[i].first+1)*families[i].scalar;
 }
 return 0;
}
static std::string quartzCoreCallers();
@implementation NBLibrary
- (void)dealloc {nmb_library_release(_handle);}
- (id<MTLFunction>)newFunctionWithName:(NSString *)name constantValues:(MTLFunctionConstantValues *)values error:(NSError **)error {
 if(!name || !values || !methodABI(values,@selector(newIndexedConstantArray),"@16@0:8") || !methodABI(values,@selector(newNamedConstantArray),"@16@0:8")) {
  if(error)*error=nbError(@"unqualified function constant values");return nil;
 }
 MTLFunctionConstantValues *snapshot=[values copy];
 NSArray *indexed=[snapshot newIndexedConstantArray],*named=[snapshot newNamedConstantArray];
 std::vector<NmbConstant> constants;
 for(unsigned group=0;group<2;group++)for(id value in (group?named:indexed)) {
  if(!methodABI(value,@selector(dataType),"Q16@0:8") || !methodABI(value,@selector(data),"^v16@0:8") ||
     !methodABI(value,group?@selector(name):@selector(index),group?"@16@0:8":"Q16@0:8")) {
   if(error)*error=nbError(@"unqualified constant value ABI");return nil;
  }
  id<NBOriginalConstantValue> v=value;
  const uint64_t bytes=constantBytes(v.dataType);
  if(!bytes || !v.data){if(error)*error=nbError([NSString stringWithFormat:@"constant type %lu is not qualified",(unsigned long)v.dataType]);return nil;}
  constants.push_back({v.dataType,group?0:v.index,group?v.name.UTF8String:nullptr,v.data,bytes});
 }
 NBFunction *stitched=nbStitchedSource(self,name);
 if(self.stitchedSources && !stitched){if(error)*error=nbError([NSString stringWithFormat:@"stitched library has no function %@",name?:@"?"]);return nil;}
 std::string text;
 for(const NmbConstant &c:constants) {
  char head[32];if(!c.name)snprintf(head,sizeof head,"#%llu",(unsigned long long)c.index);
  text+=text.empty()?"":" ";text+=c.name?c.name:head;snprintf(head,sizeof head,":%llu:",(unsigned long long)c.type);text+=head;
  for(uint64_t i=0;i<c.length;i++){snprintf(head,sizeof head,"%02x",((const uint8_t *)c.bytes)[i]);text+=head;}
 }
 const uint64_t functionBegan=nowUs();
 NmbLibrary *owned=stitched?nbLibraryFromCarriedBytes(stitched):nullptr;
 NmbFunction *handle=(stitched && !owned)?nullptr:nmb_function_new_specialized(owned?:_handle,(stitched?stitched.name:name).UTF8String,constants.data(),(uint32_t)constants.size());gTimeFunction.add(functionBegan);
 // One S line per specialization (int-155: every QuartzCore pipeline was made on its draw, and a refused generic function would leave its
 // generic pipeline unmade without a word): the function, its constants, the time, the refusal and QuartzCore's callers.
 if(!gJournalPath.empty()) {
  char head[96];snprintf(head,sizeof head,"S t=%llu us=%llu ok=%d name=",(unsigned long long)((functionBegan-gJournalBegan)/1000),
      (unsigned long long)(nowUs()-functionBegan),handle?1:0);
  journal(head+std::string(name.UTF8String?:"?")+" k="+text+(handle?std::string():" err="+std::string(lastError().UTF8String?:"?"))+" | "+quartzCoreCallers());
 }
 if(!handle){
  noteProblem([NSString stringWithFormat:@"specialized function %@: %@",name,lastError()]);
  if(owned)nmb_library_release(owned);
  if(error)*error=nbError([NSString stringWithFormat:@"specialized function: %@",lastError()]);return nil;
 }
 NBFunction *function=[NBFunction new];function.handle=handle;function.ownedLibrary=owned;function.name=name;function.functionType=(MTLFunctionType)nmb_function_type(handle);
 function.libraryDataBytes=stitched?stitched.libraryDataBytes:self.libraryDataBytes;function.libraryDataKind=stitched?stitched.libraryDataKind:self.libraryDataKind;function.libraryDataFunctionName=stitched?(stitched.libraryDataFunctionName.length?stitched.libraryDataFunctionName:stitched.name):name;
 function.constantsText=text;if(error)*error=nil;return (id<MTLFunction>)function;
}
- (void)newFunctionWithName:(NSString *)name constantValues:(MTLFunctionConstantValues *)values completionHandler:(void (^)(id<MTLFunction>,NSError *))handler {
 NSString *nameSnapshot=[name copy];
 MTLFunctionConstantValues *constantsSnapshot=[values copy];
 compileAsync(^{
  NSError *error=nil;id<MTLFunction> function=[self newFunctionWithName:nameSnapshot constantValues:constantsSnapshot error:&error];
  if(handler)dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{handler(function,error);});
 });
}
- (MTLLibraryType)type {return MTLLibraryTypeExecutable;}
// No install name is carried for a library made from bytes, a file or a URL here: nil, named
// once, instead of an invented path a stitching caller might try to reopen.
- (NSString *)installName {
 if(nbCensusOnce(@"library installName"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: library installName answered nil: no install name carried caller %@",
     nbCallerName(__builtin_return_address(0))]);
 return nil;
}
// The descriptor's name and constants; its specialized name only labels Metal's function and its options ask for compile-time work the
// runtime does when the function is made.
- (id<MTLFunction>)newFunctionWithDescriptor:(MTLFunctionDescriptor *)d error:(NSError **)error {
 if(!d.name){if(error)*error=nbError(@"a function name is required");return nil;}
 if(d.constantValues)return [self newFunctionWithName:d.name constantValues:d.constantValues error:error];
 id<MTLFunction> function=[self newFunctionWithName:d.name];
 if(!function){if(error)*error=nbError([NSString stringWithFormat:@"function %@: %@",d.name,lastError()]);return nil;}
 if(error)*error=nil;return function;
}
- (NSArray<NSString *> *)functionNames {
 if(_stitchedNames)return _stitchedNames;
 NSMutableArray *names=[NSMutableArray array];
 for(uint32_t i=0,n=nmb_library_function_count(_handle);i<n;i++) {
  char name[256];nmb_library_function_name(_handle,i,name,sizeof name);[names addObject:[NSString stringWithUTF8String:name]];
 }
 return names;
}
- (id<MTLFunction>)newFunctionWithName:(NSString *)name {
 const uint64_t functionBegan=nowUs();
 NBFunction *stitched=nbStitchedSource(self,name);
 if(self.stitchedSources && !stitched){gTimeFunction.add(functionBegan);NBLOG(@"native-metal: stitched library has no function %@",name?:@"?");return nil;}
 NmbLibrary *owned=stitched?nbLibraryFromCarriedBytes(stitched):nullptr;
 const char *sourceName=(stitched?stitched.name:name).UTF8String;
 NmbFunction *handle=(stitched && !owned)?nullptr:(name?nmb_function_new_zero_constants(owned?:_handle,sourceName):nullptr);
 if(!handle && name && (!stitched || owned))handle=nmb_function_new(owned?:_handle,sourceName);
 gTimeFunction.add(functionBegan);
 if(!handle){if(owned)nmb_library_release(owned);static std::atomic<int> logged;if(logged.fetch_add(1)<32)NBLOG(@"native-metal: function %@ refused: %@",name?:@"?",lastError());return nil;}
 NBFunction *function=[NBFunction new];function.handle=handle;function.ownedLibrary=owned;function.name=name;function.functionType=(MTLFunctionType)nmb_function_type(handle);
 function.libraryDataBytes=stitched?stitched.libraryDataBytes:self.libraryDataBytes;function.libraryDataKind=stitched?stitched.libraryDataKind:self.libraryDataKind;function.libraryDataFunctionName=stitched?(stitched.libraryDataFunctionName.length?stitched.libraryDataFunctionName:stitched.name):name;
 return (id<MTLFunction>)function;
}
// Shader priming (PrimeShaders.h): the function with each of its function constants set to zero, or nil.
- (id<MTLFunction>)nb_newFunctionWithZeroConstants:(NSString *)name {
 NBFunction *stitched=nbStitchedSource(self,name);
 if(self.stitchedSources && !stitched)return nil;
 NmbLibrary *owned=stitched?nbLibraryFromCarriedBytes(stitched):nullptr;
 NmbFunction *handle=(name && (!stitched || owned))?nmb_function_new_zero_constants(owned?:_handle,(stitched?stitched.name:name).UTF8String):nullptr;
 if(!handle){if(owned)nmb_library_release(owned);return nil;}
 NBFunction *function=[NBFunction new];function.handle=handle;function.ownedLibrary=owned;function.name=name;function.functionType=(MTLFunctionType)nmb_function_type(handle);
 function.libraryDataBytes=stitched?stitched.libraryDataBytes:self.libraryDataBytes;function.libraryDataKind=stitched?stitched.libraryDataKind:self.libraryDataKind;function.libraryDataFunctionName=stitched?(stitched.libraryDataFunctionName.length?stitched.libraryDataFunctionName:stitched.name):name;
 return (id<MTLFunction>)function;
}
@end
// Pipeline identity, for the SceneKit question glmetal10 left open: a render pipeline was made
// for SceneKit and, in the same window, nil was handed to the encoder with SceneKit callers,
// and the snapshot stayed white. Creation, first use in an encoder and destruction without use
// each log the same id, so the next session separates made-and-used, made-but-discarded and a
// variant asked by another path, instead of lining up anonymous lines by time alone.
static std::atomic<uint64_t> gPipelineIDs;
static uint64_t nbNextPipelineID() {return gPipelineIDs.fetch_add(1)+1;}
static void nbLogPipelineObject(NSString *line) {
 static std::atomic<unsigned> lines;
 if(lines.fetch_add(1)<1024)nbCensusLog(line);
 else if(nbCensusOnce(@"pipeline object census cap"))
  nbCensusLog(@"native-metal: pipeline object census cap reached, later objects suppressed");
}
@interface NBComputePipeline : NBObject <MTLComputePipelineState>
@property(nonatomic) NmbComputePipeline *handle;
@property(nonatomic) uint64_t pipelineID;
@property(nonatomic) BOOL usedInEncoder;
@end
@implementation NBComputePipeline
- (void)dealloc {
 if(_pipelineID && !_usedInEncoder)nbLogPipelineObject([NSString stringWithFormat:
     @"native-metal: compute pipeline object id=%llu discarded unused label=%@",
     (unsigned long long)_pipelineID,self.label?:@"-"]);
 nmb_compute_pipeline_release(_handle);
}
- (NSUInteger)maxTotalThreadsPerThreadgroup {return nmb_compute_pipeline_max_threads(_handle);}
- (NSUInteger)threadExecutionWidth {return nmb_compute_pipeline_execution_width(_handle);}
// The MTLComputePipelineState surface the metal.api census named missing, answered honestly or
// refused by name: no imageblock, no static threadgroup memory reported, no indirect command
// buffers, and no function tables or additional binary functions on this path.
- (NSUInteger)imageblockMemoryLengthForDimensions:(MTLSize)dimensions {(void)dimensions;return 0;}
- (NSUInteger)staticThreadgroupMemoryLength {return 0;}
- (BOOL)supportIndirectCommandBuffers {return NO;}
- (id)functionHandleWithFunction:(id<MTLFunction>)function {
 (void)function;
 if(nbCensusOnce(@"compute function handle"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: compute functionHandleWithFunction refused: function pointers are not offered caller %@",
     nbCallerName(__builtin_return_address(0))]);
 return nil;
}
- (id)newIntersectionFunctionTableWithDescriptor:(id)descriptor {
 (void)descriptor;
 if(nbCensusOnce(@"compute intersection table"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: compute newIntersectionFunctionTable refused: ray tracing is not offered caller %@",
     nbCallerName(__builtin_return_address(0))]);
 return nil;
}
- (id)newVisibleFunctionTableWithDescriptor:(id)descriptor {
 (void)descriptor;
 if(nbCensusOnce(@"compute visible table"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: compute newVisibleFunctionTable refused: function pointers are not offered caller %@",
     nbCallerName(__builtin_return_address(0))]);
 return nil;
}
- (id)newComputePipelineStateWithAdditionalBinaryFunctions:(NSArray *)functions error:(NSError **)error {
 (void)functions;
 if(nbCensusOnce(@"compute additional binary"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: newComputePipelineStateWithAdditionalBinaryFunctions refused: dynamic libraries are not offered caller %@",
     nbCallerName(__builtin_return_address(0))]);
 if(error)*error=[NSError errorWithDomain:@"HakiosMetal" code:1
     userInfo:@{NSLocalizedDescriptionKey:@"additional binary functions are not offered on this GPU"}];
 return nil;
}
@end
@interface NBRenderPipeline : NBObject <MTLRenderPipelineState>
@property(nonatomic) NmbRenderPipeline *handle;
@property(nonatomic) uint64_t pipelineID;
@property(nonatomic) BOOL usedInEncoder;
@property(nonatomic,copy) NSString *descriptorSummary;
@property(nonatomic,copy) NSString *blendSummary;   // color0 blend factors/operations as raw Metal values, for the draw census
@property(nonatomic) NSUInteger color0Format,sampleCount,depthFormat,stencilFormat;
@end
@implementation NBRenderPipeline
- (void)dealloc {
 if(_pipelineID && !_usedInEncoder)nbLogPipelineObject([NSString stringWithFormat:
     @"native-metal: render pipeline object id=%llu discarded unused %@",
     (unsigned long long)_pipelineID,_descriptorSummary?:@"label=-"]);
 nmb_render_pipeline_release(_handle);
}
// The threadgroup size a tile dispatch of this pipeline could use: the device's limit (no tile shaders are offered).
- (NSUInteger)maxTotalThreadsPerThreadgroup {
 uint64_t s[3]={};if(!nmb_device_max_threads_per_threadgroup(gDevice,s))return 0;
 return s[0];
}
// The MTLRenderPipelineState surface the metal.api census named missing, answered honestly or
// refused by name: no mesh or object stage, no imageblock, no tile-size match, no indirect
// command buffers, and no function tables or additional binary functions on this path. A
// framework that checks for these before keeping the pipeline (the SceneKit discard
// hypothesis) now gets an answer instead of an absent selector to drop the object over.
- (NSUInteger)imageblockMemoryLengthForDimensions:(MTLSize)dimensions {(void)dimensions;return 0;}
- (NSUInteger)imageblockSampleLength {return 0;}
- (MTLSize)maxTotalThreadgroupsPerMeshGrid {return MTLSizeMake(0,0,0);}
- (NSUInteger)maxTotalThreadsPerMeshThreadgroup {return 0;}
- (NSUInteger)maxTotalThreadsPerObjectThreadgroup {return 0;}
- (NSUInteger)meshThreadExecutionWidth {return 0;}
- (NSUInteger)objectThreadExecutionWidth {return 0;}
- (BOOL)supportIndirectCommandBuffers {return NO;}
- (BOOL)threadgroupSizeMatchesTileSize {return NO;}
- (id)functionHandleWithFunction:(id<MTLFunction>)function stage:(MTLRenderStages)stage {
 (void)function;(void)stage;
 if(nbCensusOnce(@"render function handle"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: render functionHandleWithFunction refused: function pointers are not offered caller %@",
     nbCallerName(__builtin_return_address(0))]);
 return nil;
}
- (id)newIntersectionFunctionTableWithDescriptor:(id)descriptor stage:(MTLRenderStages)stage {
 (void)descriptor;(void)stage;
 if(nbCensusOnce(@"render intersection table"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: render newIntersectionFunctionTable refused: ray tracing is not offered caller %@",
     nbCallerName(__builtin_return_address(0))]);
 return nil;
}
- (id)newVisibleFunctionTableWithDescriptor:(id)descriptor stage:(MTLRenderStages)stage {
 (void)descriptor;(void)stage;
 if(nbCensusOnce(@"render visible table"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: render newVisibleFunctionTable refused: function pointers are not offered caller %@",
     nbCallerName(__builtin_return_address(0))]);
 return nil;
}
- (id)newRenderPipelineStateWithAdditionalBinaryFunctions:(NSArray *)functions error:(NSError **)error {
 (void)functions;
 if(nbCensusOnce(@"render additional binary"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: newRenderPipelineStateWithAdditionalBinaryFunctions refused: dynamic libraries are not offered caller %@",
     nbCallerName(__builtin_return_address(0))]);
 if(error)*error=[NSError errorWithDomain:@"HakiosMetal" code:1
     userInfo:@{NSLocalizedDescriptionKey:@"additional binary functions are not offered on this GPU"}];
 return nil;
}
@end
@interface NBSampler : NBObject <MTLSamplerState>
@property(nonatomic) NmbSampler *handle;
@end
@implementation NBSampler
- (void)dealloc {nmb_sampler_release(_handle);}
- (NSUInteger)pixelFormat {return MTLPixelFormatInvalid;}   // SPI: a sampler built from a plain descriptor names no format
@end
@interface NBDepthStencil : NBObject <MTLDepthStencilState>
@property(nonatomic) NmbDepthStencil *handle;
@property(nonatomic,copy) NSString *summary;   // compare/write, for the draw census (SceneKit white)
@end
@implementation NBDepthStencil
- (void)dealloc {nmb_depth_stencil_release(_handle);}
@end

// ---- events and fences ----
@interface NBEvent : NBObject <MTLEvent>
@property(nonatomic) NmbEvent *handle;
@end
@implementation NBEvent
- (void)dealloc {nmb_event_release(_handle);}
@end
// Metal's MTLSharedEventListener is a class cluster: -alloc gives an internal subclass whose -initWithDispatchQueue:
// asks the GPU kernel service and returns nil on this port. +allocWithZone: on the public class returns our object, which
// keeps the queue; the bridge's shared event delivers notifications on it (the runtime supplies the listener thread).
@interface NBSharedEventListener : NSObject
@property(nonatomic,strong) dispatch_queue_t dispatchQueue;
- (instancetype)initWithDispatchQueue:(dispatch_queue_t)queue;
@end
@implementation NBSharedEventListener
- (instancetype)initWithDispatchQueue:(dispatch_queue_t)queue {
 if((self=[super init])&&queue)_dispatchQueue=queue;
 return self;
}
@end
static id __attribute__((ns_returns_retained)) hakios_listener_allocWithZone(id self,SEL _cmd,NSZone *zone) {
 (void)self;(void)_cmd;
 return [NBSharedEventListener allocWithZone:zone];
}
@interface MTLSharedEventListener (HakiosMetalListener)
@end
@implementation MTLSharedEventListener (HakiosMetalListener)
+ (void)load {
 Class cls=NSClassFromString(@"MTLSharedEventListener");
 if(!cls)return;
 Method alloc=class_getClassMethod(cls,@selector(allocWithZone:));
 if(!alloc)return;
 class_replaceMethod(object_getClass(cls),@selector(allocWithZone:),(IMP)hakios_listener_allocWithZone,method_getTypeEncoding(alloc));
 }
@end
@interface NBSharedEvent : NBEvent <MTLSharedEvent>
@end
static void notified(void *context,uint64_t value);
@implementation NBSharedEvent
- (uint64_t)signaledValue {return nmb_shared_event_value(self.handle);}
- (void)setSignaledValue:(uint64_t)value {nmb_shared_event_set_value(self.handle,value);}
- (BOOL)waitUntilSignaledValue:(uint64_t)value timeoutMS:(uint64_t)milliseconds {return nmb_shared_event_wait(self.handle,value,milliseconds);}
// The block runs on the listener's dispatch queue (Metal's contract); the bridge's listener thread only forwards it there.
- (void)notifyListener:(MTLSharedEventListener *)listener atValue:(uint64_t)value block:(MTLSharedEventNotificationBlock)block {
 if(!block)return;
 dispatch_queue_t queue=listener.dispatchQueue?:dispatch_get_global_queue(QOS_CLASS_DEFAULT,0);
 NSArray *job=@[self,queue,[block copy]];
 if(!nmb_shared_event_notify(self.handle,value,notified,(__bridge_retained void *)job)) {
  (void)(__bridge_transfer NSArray *)(__bridge void *)job;
  NBLOG(@"native-metal: notifyListener refused: %@",lastError());
 }
}
// A handle for another process needs a kernel-backed event this bridge does not have yet: refused, never a handle that could not work.
- (MTLSharedEventHandle *)newSharedEventHandle {
 if(gMissing)gMissing("NBSharedEvent","newSharedEventHandle (cross-process)");
 return nil;
}
@end
static void notified(void *context,uint64_t value) {
 NSArray *job=(__bridge_transfer NSArray *)context;
 id<MTLSharedEvent> event=job[0];MTLSharedEventNotificationBlock block=job[2];
 dispatch_async(job[1],^{block(event,value);});
}
@interface NBFence : NBObject <MTLFence>
@property(nonatomic) NmbFence *handle;
@end
@implementation NBFence
- (void)dealloc {nmb_fence_release(_handle);}
@end

// ---- command buffers and encoders ----
@class NBCommandBuffer;
@interface NBQueue : NBObject <MTLCommandQueue>
@property(nonatomic) NmbQueue *handle;
@property(nonatomic,strong) NSMutableArray *orderedBuffers;
@property(nonatomic,strong) NSCondition *orderCondition;
@property(atomic,strong) dispatch_queue_t completionQueue;   // SPI: where command buffers' handlers run (nil: the runtime's thread)
- (void)enqueueBuffer:(NBCommandBuffer *)buffer;
- (void)commitBuffer:(NBCommandBuffer *)buffer;
- (void)bufferDidScheduleOrFinish:(NBCommandBuffer *)buffer;
- (void)waitForSubmission:(NBCommandBuffer *)buffer;
@end
@interface NBCommandBuffer : NBObject <MTLCommandBuffer> {
@public
 EncodedWork encodedWork;   // the command buffer's single encoder thread, not global counter deltas
 uint64_t createdUs;
 uint32_t createCpu,createTid,commitCpu,commitTid;
 BOOL earlyEligible;   // made by the render server's thread: its completed handlers may run at submission (see fireEarly)
}
@property(nonatomic) NmbCommandBuffer *handle;
@property(nonatomic,strong) NBQueue *queue;
@property(atomic,copy) NSString *encodeFailure;
@property(atomic) BOOL committed,failedLocally,enqueued,submitted;
@property(nonatomic) uint64_t committedUs;
@property(nonatomic) uint32_t commitIndex;
@property(nonatomic,strong) NSMutableArray *scheduledHandlers,*completedHandlers;
@property(nonatomic,strong) NSMutableSet *surfaces;
@property(nonatomic,strong) NSMutableDictionary *userDictionary;
// Runtime handles retain GPU storage, but only the Objective-C owner retains
// a no-copy deallocator, its memory owner and texture/heap ancestry.
@property(nonatomic,strong) NSMutableSet *resourceOwners;
@property(nonatomic,strong) dispatch_group_t handlers;
@property(nonatomic,strong) dispatch_group_t schedulingHandlers;
@property(nonatomic) BOOL schedulingDelivered;
- (void)refuse:(NSString *)what;
- (id<MTLRenderCommandEncoder>)renderCommandEncoderWithDescriptor:(MTLRenderPassDescriptor *)d;
@end
@interface NBEncoder : NBObject
@property(nonatomic) NmbEncoder *handle;
@property(nonatomic,strong) NBCommandBuffer *commandBuffer;
@property(nonatomic,copy) NSString *bindingSummary;   // last buffer/texture/sampler bound, for the draw census
@property(nonatomic,strong) NSMutableDictionary *probeBoundBuffers;
@end
static void waitForResource(id resource) {
 const uint64_t began=nowUs();
 NSArray *pending;@synchronized(gInFlight){pending=gInFlight.allObjects;}
 for(NBCommandBuffer *commandBuffer in pending) {
  int dependency=-1;
  if([resource isKindOfClass:[NBBuffer class]])dependency=nmb_command_buffer_uses_buffer(commandBuffer.handle,[(NBBuffer *)resource handle]);
  else if([resource isKindOfClass:[NBTexture class]])dependency=nmb_command_buffer_uses_texture(commandBuffer.handle,[(NBTexture *)resource handle]);
  gResourceChecks++;
  // glmetal38: the fresh metal.spritekit read its 64x64 target back black about 5 ms after the
  // only FastSingle draw, while the same texture/sampler/functions drew magenta later in the
  // process. The runtime's used_resources is the only witness this wait consulted, and whether
  // it references a render pass's attachments (never bound as shader inputs) is not named
  // anywhere in this tree: if it does not, a getBytes on the target skipped the wait and read
  // the clear colour while the first draw, whose VkPipeline is made at draw time, was still
  // landing. The frontend knows the attachments itself (resourceOwners retains them, the
  // resolve textures and every bound owner), so an owner match waits too, in either view
  // direction; the census names the first buffer where the runtime said no reference and the
  // owner set said yes, which is the gap itself if it exists.
  NSSet *owners;@synchronized(commandBuffer){owners=[commandBuffer.resourceOwners copy];}
  bool owned=false;
  for(id owner in owners) {
   for(id at=owner;at && !owned;at=[at isKindOfClass:[NBTexture class]]?[(NBTexture *)at parent]:nil)owned=at==resource;
   for(id at=resource;at && !owned;at=[at isKindOfClass:[NBTexture class]]?[(NBTexture *)at parent]:nil)owned=at==owner;
   if(owned)break;
  }
  if(dependency==0 && owned &&
     nbCensusOnce([NSString stringWithFormat:@"resource wait owner %s %llu",class_getName(object_getClass(resource)),
         (unsigned long long)[(NBObject *)resource gpuResourceID]]))
   nbCensusLog([NSString stringWithFormat:
       @"native-metal: resource wait on %s id%llu: the runtime references no such resource in a committed buffer that owns it, waiting anyway caller %@",
       class_getName(object_getClass(resource)),(unsigned long long)[(NBObject *)resource gpuResourceID],nbFirstForeignCaller()]);
  // An unknown result retains the old conservative wait. False with no owner match means no
  // matching storage (or GPU work already completed), not a fabricated completion.
  if(dependency!=0 || owned)[(id<MTLCommandBuffer>)commandBuffer waitUntilCompleted];else gResourceSkipped++;
 }
 gTimeResourceWait.add(began);
}
@implementation NBEncoder
// SpriteKit/Jet probe (glmetal27): the FastSingle draw arrived with a valid pipeline and no
// buffer, texture, sampler or bytes bound on this encoder, while other frameworks' draws in
// the same log carry bindings, so the census works and Jet delivers its bindings somewhere
// else, or nowhere. The first calls of each binding kind, every useResource/useHeap shape and
// every selector a caller asks this encoder for and does not get are censused with the caller,
// bounded, so the next session names the path Jet actually takes. Nothing here changes a
// result: bindings still go to the bridge exactly as before, useResource/useHeap stay the
// no-ops they were (resources are retained by the command buffer), and a missing selector
// still answers NO.
- (void)probeBinding:(const char *)kind stage:(uint32_t)stage index:(NSUInteger)index {
 static std::atomic<uint64_t> seen[8][4];
 const unsigned k=kind[0]=='b'&&kind[1]=='u'?0:kind[0]=='t'?1:kind[0]=='s'?2:kind[0]=='b'?3:4;
 if(seen[k][stage<4?stage:3].fetch_add(1)<8)
  nbCensusLog([NSString stringWithFormat:@"native-metal: binding probe %s stage%u idx%lu caller %@",
      kind,stage,(unsigned long)index,nbFirstForeignCaller()]);
}
- (void)probeUse:(const char *)what resource:(id)resource detail:(NSString *)detail {
 static std::atomic<uint64_t> seen;
 if(seen.fetch_add(1)<16)
  nbCensusLog([NSString stringWithFormat:@"native-metal: binding probe %s %@ class=%s id%llu caller %@",
      what,detail,resource?object_getClassName(resource):"nil",
      resource&&[resource isKindOfClass:[NBObject class]]?(unsigned long long)[(NBObject *)resource gpuResourceID]:0,
      nbFirstForeignCaller()]);
}
- (BOOL)respondsToSelector:(SEL)selector {
 const BOOL answer=[super respondsToSelector:selector];
 if(!answer&&selector)nbProbeMissingSelector(class_getName(object_getClass(self)),selector);
 return answer;
}
- (void)dealloc {if(_handle)nmb_encoder_discard(_handle);}
- (bool)check:(bool)ok what:(const char *)what {
 if(!ok)[_commandBuffer refuse:[NSString stringWithFormat:@"%s: %@",what,lastError()]];
 return ok;
}
- (void)endEncoding {
 NmbEncoder *handle=_handle;_handle=nullptr;
 if(!handle){[_commandBuffer refuse:@"endEncoding twice"];return;}
 [self check:nmb_encoder_end(handle) what:"endEncoding"];
}
- (void)insertDebugSignpost:(NSString *)s {(void)s;}
- (void)pushDebugGroup:(NSString *)s {(void)s;}
- (void)popDebugGroup {}
// Stage 0 compute, 1 vertex, 2 fragment (the bridge's numbering).
- (void)buffer:(id<MTLBuffer>)buffer offset:(NSUInteger)offset index:(NSUInteger)index stage:(uint32_t)stage {
 [self probeBinding:"buffer" stage:stage index:index];
 if(buffer && ![(id)buffer isKindOfClass:[NBBuffer class]]){[_commandBuffer refuse:@"foreign buffer"];return;}
 if(buffer)[_commandBuffer.resourceOwners addObject:buffer];
 self.bindingSummary=[NSString stringWithFormat:@"%@ buffer stage%u idx%lu id%llu len%lu off%lu",
     self.bindingSummary?:@"-",stage,(unsigned long)index,
     buffer?(unsigned long long)[(NBObject *)buffer gpuResourceID]:0,
     buffer?(unsigned long)[(id<MTLBuffer>)buffer length]:0,(unsigned long)offset];
 if(stage==1 && buffer && [(id<MTLBuffer>)buffer length]<=4096) {
  if(!self.probeBoundBuffers)self.probeBoundBuffers=[NSMutableDictionary dictionary];
  self.probeBoundBuffers[@(index)]=buffer;
 }
 [self check:nmb_encoder_set_buffer(_handle,stage,buffer?[(NBBuffer *)buffer handle]:nullptr,offset,(uint32_t)index) what:"setBuffer"];
}
- (void)texture:(id<MTLTexture>)texture index:(NSUInteger)index stage:(uint32_t)stage {
 [self probeBinding:"texture" stage:stage index:index];
 if(texture && ![(id)texture isKindOfClass:[NBTexture class]]){[_commandBuffer refuse:@"foreign texture"];return;}
 if(texture)[_commandBuffer.resourceOwners addObject:texture];
 if(texture && [(NBTexture *)texture surface])[_commandBuffer.surfaces addObject:texture];
 self.bindingSummary=[NSString stringWithFormat:@"%@ texture stage%u idx%lu id%llu fmt%lu %lux%lu s%lu usage%lu",
     self.bindingSummary?:@"-",stage,(unsigned long)index,
     texture?(unsigned long long)[(NBObject *)texture gpuResourceID]:0,
     texture?(unsigned long)[(id<MTLTexture>)texture pixelFormat]:0,
     texture?(unsigned long)[(id<MTLTexture>)texture width]:0,
     texture?(unsigned long)[(id<MTLTexture>)texture height]:0,
     texture?(unsigned long)[(id<MTLTexture>)texture sampleCount]:0,
     texture?(unsigned long)[(id<MTLTexture>)texture usage]:0];
 [self check:nmb_encoder_set_texture(_handle,stage,texture?[(NBTexture *)texture handle]:nullptr,(uint32_t)index) what:"setTexture"];
}
- (void)sampler:(id<MTLSamplerState>)sampler index:(NSUInteger)index stage:(uint32_t)stage {
 [self probeBinding:"sampler" stage:stage index:index];
 if(sampler && ![(id)sampler isKindOfClass:[NBSampler class]]){[_commandBuffer refuse:@"foreign sampler"];return;}
 self.bindingSummary=[NSString stringWithFormat:@"%@ sampler stage%u idx%lu",self.bindingSummary?:@"-",stage,(unsigned long)index];
 [self check:nmb_encoder_set_sampler(_handle,stage,sampler?[(NBSampler *)sampler handle]:nullptr,(uint32_t)index) what:"setSamplerState"];
}
- (void)bytes:(const void *)bytes length:(NSUInteger)length index:(NSUInteger)index stage:(uint32_t)stage {
 [self probeBinding:"bytes" stage:stage index:index];
 self.bindingSummary=[NSString stringWithFormat:@"%@ bytes stage%u idx%lu len%lu",self.bindingSummary?:@"-",stage,(unsigned long)index,(unsigned long)length];
 [self check:nmb_encoder_set_bytes(_handle,stage,bytes,length,(uint32_t)index) what:"setBytes"];
}
- (void)fence:(id<MTLFence>)fence stages:(uint64_t)stages update:(bool)update {
 if(![(id)fence isKindOfClass:[NBFence class]]){[_commandBuffer refuse:@"foreign fence"];return;}
 NmbFence *handle=[(NBFence *)fence handle];
 [self check:update?nmb_encoder_update_fence(_handle,handle,stages):nmb_encoder_wait_fence(_handle,handle,stages) what:update?"updateFence":"waitForFence"];
}
- (void)updateFence:(id<MTLFence>)fence {[self fence:fence stages:0 update:true];}
- (void)waitForFence:(id<MTLFence>)fence {[self fence:fence stages:0 update:false];}
- (void)offset:(NSUInteger)offset index:(NSUInteger)index stage:(uint32_t)stage {
 [self probeBinding:"offset" stage:stage index:index];
 [self check:nmb_encoder_set_buffer_offset(_handle,stage,offset,(uint32_t)index) what:"setBufferOffset"];
}
- (uint64_t)globalTraceObjectID {return (uint64_t)(uintptr_t)self;}
- (void)setGlobalTraceObjectID:(uint64_t)value {(void)value;}
- (void)useHeap:(id<MTLHeap>)heap {[self probeUse:"useHeap" resource:heap detail:@""];}
- (void)useHeaps:(const id<MTLHeap> __unsafe_unretained [])heaps count:(NSUInteger)count {
 [self probeUse:"useHeaps" resource:count?heaps[0]:nil
     detail:[NSString stringWithFormat:@"count%lu",(unsigned long)count]];}
@end

@interface NBComputeEncoder : NBEncoder <MTLComputeCommandEncoder>
@end
@implementation NBComputeEncoder
- (MTLDispatchType)dispatchType {return MTLDispatchTypeSerial;}
- (void)setComputePipelineState:(id<MTLComputePipelineState>)state {
 if(![(id)state isKindOfClass:[NBComputePipeline class]]){[self.commandBuffer refuse:@"foreign compute pipeline"];return;}
 [self check:nmb_compute_set_pipeline(self.handle,[(NBComputePipeline *)state handle]) what:"setComputePipelineState"];
}
- (void)setBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o atIndex:(NSUInteger)i {[self buffer:b offset:o index:i stage:0];}
- (void)setBufferOffset:(NSUInteger)o atIndex:(NSUInteger)i {[self offset:o index:i stage:0];}
- (void)setBuffers:(const id<MTLBuffer> __unsafe_unretained [])b offsets:(const NSUInteger [])o withRange:(NSRange)r {
 for(NSUInteger k=0;k<r.length;k++)[self buffer:b[k] offset:o[k] index:r.location+k stage:0];
}
- (void)setBytes:(const void *)p length:(NSUInteger)n atIndex:(NSUInteger)i {[self bytes:p length:n index:i stage:0];}
- (void)setTexture:(id<MTLTexture>)t atIndex:(NSUInteger)i {[self texture:t index:i stage:0];}
- (void)setTextures:(const id<MTLTexture> __unsafe_unretained [])t withRange:(NSRange)r {
 for(NSUInteger k=0;k<r.length;k++)[self texture:t[k] index:r.location+k stage:0];
}
- (void)setSamplerState:(id<MTLSamplerState>)s atIndex:(NSUInteger)i {[self sampler:s index:i stage:0];}
- (void)setThreadgroupMemoryLength:(NSUInteger)n atIndex:(NSUInteger)i {
 [self check:nmb_compute_set_threadgroup_memory(self.handle,(uint32_t)n,(uint32_t)i) what:"setThreadgroupMemoryLength"];
}
- (void)dispatch:(MTLSize)size group:(MTLSize)group threads:(bool)threads {
 gDispatches++;self.commandBuffer->encodedWork.dispatches++;
 const uint64_t s[3]={size.width,size.height,size.depth},g[3]={group.width,group.height,group.depth};
 [self check:nmb_compute_dispatch(self.handle,s,g,threads) what:"dispatch"];
}
- (void)dispatchThreads:(MTLSize)t threadsPerThreadgroup:(MTLSize)g {[self dispatch:t group:g threads:true];}
- (void)dispatchThreadgroups:(MTLSize)t threadsPerThreadgroup:(MTLSize)g {[self dispatch:t group:g threads:false];}
- (void)dispatchThreadgroupsWithIndirectBuffer:(id<MTLBuffer>)indirectBuffer indirectBufferOffset:(NSUInteger)offset threadsPerThreadgroup:(MTLSize)g {
 if(![(id)indirectBuffer isKindOfClass:[NBBuffer class]]){[self.commandBuffer refuse:@"foreign indirect buffer"];return;}
 const uint64_t per_group[3]={g.width,g.height,g.depth};
 [self check:nmb_compute_dispatch_indirect(self.handle,[(NBBuffer *)indirectBuffer handle],offset,per_group) what:"dispatchThreadgroupsWithIndirectBuffer:indirectBufferOffset:threadsPerThreadgroup:"];
}
- (void)setSamplerState:(id<MTLSamplerState>)s lodMinClamp:(float)lodMin lodMaxClamp:(float)lodMax atIndex:(NSUInteger)i {
 if(s && ![(id)s isKindOfClass:[NBSampler class]]){[self.commandBuffer refuse:@"foreign sampler"];return;}
 [self check:nmb_compute_set_sampler_lod_clamps(self.handle,s?[(NBSampler *)s handle]:nullptr,lodMin,lodMax,(uint32_t)i) what:"setSamplerState:lodMinClamp:lodMaxClamp:atIndex:"];
}
- (void)useResource:(id<MTLResource>)r usage:(MTLResourceUsage)u {
 [self probeUse:"useResource-compute" resource:r
     detail:[NSString stringWithFormat:@"usage%lu",(unsigned long)u]];}
- (void)memoryBarrierWithScope:(MTLBarrierScope)s {(void)s;}
@end

@interface NBRenderEncoder : NBEncoder <MTLRenderCommandEncoder>
@property(nonatomic,copy) NSString *passSummary;
@property(nonatomic) NSUInteger passColor0Format,passSampleCount,passDepthFormat,passStencilFormat;
@property(nonatomic) uint64_t currentPipelineID,passTargetID;
@property(nonatomic) BOOL pipelineInvalid;   // nil/foreign pipeline set: draws skip until a valid one, buffer not refused
@property(nonatomic,copy) NSString *currentPipelineSummary;
@property(nonatomic,copy) NSString *currentBlendSummary;   // blend of the pipeline last set, for the draw census
@property(nonatomic,copy) NSString *depthStencilSummary;   // depth/stencil state last set; nil means never set: the runtime then uses Metal's default descriptor (compare Always, no depth write), named as such in the census
@property(nonatomic,copy) NSString *stateSummary;   // viewport/scissor/raster/depth/blend as last set, for the draw census
@property(nonatomic) NSUInteger drawCount;
- (void)censusDraw:(NSString *)what;
@end

// Who handed the encoder a pipeline that is not ours (SceneKit's nil on glmetal8): the first such
// call per process logs its callers as image+offset, so a device run names the framework path that
// lost the pipeline instead of only counting refusals. Later calls stay with the refusal line alone.
static std::atomic<uint64_t> gNilPipelines;
static std::atomic<bool> gNilRecoveryLogged;
static void logForeignPipelineCallers() {
 const uint64_t count=++gNilPipelines;
 // Every nil handed to the encoder is journalled with its time (capped), so a session can line the
 // nil draws up against pipeline creation and async completion in the same pipelines.log: nils that
 // stop when a completion lands are the async hypothesis, nils with no creation ask at all are the
 // family/variant gate, and a refusal line between them is ours.
 if(count<=64)journal(std::string("NILPIPELINE t=")+std::to_string(gJournalBegan?(nowUs()-gJournalBegan)/1000:0)+
     " count="+std::to_string(count));
 static std::atomic<bool> logged;
 if(logged.exchange(true))return;
 void *frames[16];const int n=backtrace(frames,16);
 std::string out="native-metal: foreign render pipeline callers:";
 char item[160];
 for(int i=2;i<n;i++) {
  Dl_info info{};
  if(!dladdr(frames[i],&info) || !info.dli_fname)continue;
  const char *base=strrchr(info.dli_fname,'/');
  snprintf(item,sizeof item," %s+%lx",base?base+1:info.dli_fname,
      (unsigned long)((uintptr_t)frames[i]-(uintptr_t)info.dli_fbase));
  out+=item;
 }
 NBLOG(@"%s",out.c_str());
}
@implementation NBRenderEncoder
// The white SceneKit draw of glmetal11: pipeline made and used, snapshot white, and nothing in
// the log tied that pipeline to a draw, its encoder state, its bindings or its target. The
// first draw of each pipeline into each pass shape is censused with all of that, and the
// encoder's draw total is censused at endEncoding, so the next session separates never-drew,
// drew-with-empty-state, drew-into-another-target and drew-and-the-backend-wrote-white.
- (void)censusDraw:(NSString *)what {
 self.drawCount++;
 NSString *key=[NSString stringWithFormat:@"draw %llu %@ %@",(unsigned long long)self.currentPipelineID,
     self.passSummary?:@"-",what];
 NSString *state=self.stateSummary?:@"default";
 if(![state containsString:@"viewport="])state=[state stringByAppendingString:@" viewport=unset"];
 if(nbCensusOnce(key))nbCensusLog([NSString stringWithFormat:
     @"native-metal: draw census pipeline id=%llu %@ target id%llu pass %@ state %@ depthStencil=%@ blend=%@ bindings %@ caller %@",
     (unsigned long long)self.currentPipelineID,what,(unsigned long long)self.passTargetID,
     self.passSummary?:@"-",state,
     self.depthStencilSummary?:@"unset(default-compare7-write0)",self.currentBlendSummary?:@"-",self.bindingSummary?:@"-",
     nbFirstForeignCaller()]);
}
- (void)endEncoding {
 if(self.drawCount && nbCensusOnce([NSString stringWithFormat:@"draw total %llu %@",
     (unsigned long long)self.currentPipelineID,self.passSummary?:@"-"]))
  nbCensusLog([NSString stringWithFormat:
      @"native-metal: draw total pipeline id=%llu draws%lu target id%llu pass %@",
      (unsigned long long)self.currentPipelineID,(unsigned long)self.drawCount,
      (unsigned long long)self.passTargetID,self.passSummary?:@"-"]);
 [super endEncoding];
}
- (void)setRenderPipelineState:(id<MTLRenderPipelineState>)state {
 if(![(id)state isKindOfClass:[NBRenderPipeline class]]) {
  // glmetal31/32 scenekit.default: every frame sets a valid pipeline, draws, then sets nil and
  // draws again. Refusing the command buffer here discarded the valid draws too (submitNow
  // never submits an encodeFailure buffer), so the pass never landed. Skip only the draws made
  // while no valid pipeline is set, named once; the rest of the buffer executes.
  logForeignPipelineCallers();self.pipelineInvalid=YES;self.currentPipelineID=0;self.currentPipelineSummary=nil;self.currentBlendSummary=nil;
  if(nbCensusOnce(@"render pipeline nil skip"))nbCensusLog([NSString stringWithFormat:
      @"native-metal: render pipeline %s set: draws skipped until a valid pipeline is set, command buffer not refused caller %@",
      state?object_getClassName(state):"nil",nbFirstForeignCaller()]);
  return;
 }
 self.pipelineInvalid=NO;
 if(gNilPipelines.load() && !gNilRecoveryLogged.exchange(true))
  nbCensusLog([NSString stringWithFormat:@"native-metal: render pipeline valid after %llu nil, t=%llu ms caller %@",
      (unsigned long long)gNilPipelines.load(),
      (unsigned long long)(gJournalBegan?(nowUs()-gJournalBegan)/1000:0),nbFirstForeignCaller()]);
 NBRenderPipeline *pipeline=(NBRenderPipeline *)state;self.currentPipelineID=pipeline.pipelineID;self.currentPipelineSummary=pipeline.descriptorSummary;self.currentBlendSummary=pipeline.blendSummary;
 // The sRGB/MSAA defect glmetal10 left: the sRGB pass drew uniform magenta where the resolved
 // scene belonged, with the dropped-field hypothesis switched off. A pipeline whose colour
 // format or sample count does not match the pass it draws into is named here once per
 // combination, beside the pass census, so the session ties the wrong pass to a mismatch or
 // clears that hypothesis too and points at the bridge and backend.
 if(self.passSummary && ((self.passColor0Format && pipeline.color0Format!=self.passColor0Format) ||
     (self.passColor0Format && pipeline.sampleCount!=self.passSampleCount) ||
     (self.passDepthFormat && pipeline.depthFormat && pipeline.depthFormat!=self.passDepthFormat) ||
     (self.passStencilFormat && pipeline.stencilFormat && pipeline.stencilFormat!=self.passStencilFormat))) {
  NSString *key=[NSString stringWithFormat:@"pipeline pass mismatch %lu %lu %lu %lu %lu %lu %lu %lu",
      (unsigned long)pipeline.color0Format,(unsigned long)pipeline.sampleCount,
      (unsigned long)self.passColor0Format,(unsigned long)self.passSampleCount,
      (unsigned long)pipeline.depthFormat,(unsigned long)pipeline.stencilFormat,
      (unsigned long)self.passDepthFormat,(unsigned long)self.passStencilFormat];
  if(nbCensusOnce(key))nbCensusLog([NSString stringWithFormat:
      @"native-metal: pipeline/pass mismatch: pipeline id=%llu %@ into pass %@ caller %@",
      (unsigned long long)pipeline.pipelineID,pipeline.descriptorSummary?:@"label=-",
      self.passSummary,nbFirstForeignCaller()]);
 }
 if(!pipeline.usedInEncoder){pipeline.usedInEncoder=YES;
  nbLogPipelineObject([NSString stringWithFormat:
      @"native-metal: render pipeline object id=%llu first used in encoder %@ caller %@",
      (unsigned long long)pipeline.pipelineID,pipeline.descriptorSummary?:@"label=-",nbFirstForeignCaller()]);}
 [self check:nmb_render_set_pipeline(self.handle,[pipeline handle]) what:"setRenderPipelineState"];
}
- (void)setVertexBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o atIndex:(NSUInteger)i {[self buffer:b offset:o index:i stage:1];}
- (void)setFragmentBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o atIndex:(NSUInteger)i {[self buffer:b offset:o index:i stage:2];}
- (void)setVertexBufferOffset:(NSUInteger)o atIndex:(NSUInteger)i {[self offset:o index:i stage:1];}
- (void)setFragmentBufferOffset:(NSUInteger)o atIndex:(NSUInteger)i {[self offset:o index:i stage:2];}
- (void)setVertexBuffers:(const id<MTLBuffer> __unsafe_unretained [])b offsets:(const NSUInteger [])o withRange:(NSRange)r {
 for(NSUInteger k=0;k<r.length;k++)[self buffer:b[k] offset:o[k] index:r.location+k stage:1];
}
- (void)setFragmentBuffers:(const id<MTLBuffer> __unsafe_unretained [])b offsets:(const NSUInteger [])o withRange:(NSRange)r {
 for(NSUInteger k=0;k<r.length;k++)[self buffer:b[k] offset:o[k] index:r.location+k stage:2];
}
- (void)setVertexBytes:(const void *)p length:(NSUInteger)n atIndex:(NSUInteger)i {[self bytes:p length:n index:i stage:1];}
- (void)setFragmentBytes:(const void *)p length:(NSUInteger)n atIndex:(NSUInteger)i {[self bytes:p length:n index:i stage:2];}
- (void)setVertexTexture:(id<MTLTexture>)t atIndex:(NSUInteger)i {[self texture:t index:i stage:1];}
- (void)setFragmentTexture:(id<MTLTexture>)t atIndex:(NSUInteger)i {[self texture:t index:i stage:2];}
- (void)setFragmentTextures:(const id<MTLTexture> __unsafe_unretained [])t withRange:(NSRange)r {
 for(NSUInteger k=0;k<r.length;k++)[self texture:t[k] index:r.location+k stage:2];
}
- (void)setVertexSamplerState:(id<MTLSamplerState>)s atIndex:(NSUInteger)i {[self sampler:s index:i stage:1];}
- (void)setFragmentSamplerState:(id<MTLSamplerState>)s atIndex:(NSUInteger)i {[self sampler:s index:i stage:2];}
- (void)setDepthStencilState:(id<MTLDepthStencilState>)state {
 if(state && ![(id)state isKindOfClass:[NBDepthStencil class]]){[self.commandBuffer refuse:@"foreign depth/stencil state"];return;}
 self.depthStencilSummary=state?([(NBDepthStencil *)state summary]?:@"set"):@"nil";
 self.stateSummary=[NSString stringWithFormat:@"%@ depthStencil=%@",self.stateSummary?:@"-",self.depthStencilSummary];
 [self check:nmb_render_set_depth_stencil(self.handle,state?[(NBDepthStencil *)state handle]:nullptr) what:"setDepthStencilState"];
}
- (void)setViewport:(MTLViewport)v {
 const double values[6]={v.originX,v.originY,v.width,v.height,v.znear,v.zfar};
 self.stateSummary=[NSString stringWithFormat:@"%@ viewport=%.0f,%.0f %.0fx%.0f z=%.3f..%.3f",
     self.stateSummary?:@"-",v.originX,v.originY,v.width,v.height,v.znear,v.zfar];
 [self check:nmb_render_set_viewport(self.handle,values) what:"setViewport"];
}
- (void)setScissorRect:(MTLScissorRect)r {
 const uint64_t values[4]={r.x,r.y,r.width,r.height};
 self.stateSummary=[NSString stringWithFormat:@"%@ scissor=%lu,%lu %lux%lu",self.stateSummary?:@"-",
     (unsigned long)r.x,(unsigned long)r.y,(unsigned long)r.width,(unsigned long)r.height];
 [self check:nmb_render_set_scissor(self.handle,values) what:"setScissorRect"];
}
// The runtime takes cull mode, winding and fill mode together; this encoder keeps Metal's defaults until each is set.
// glmetal39: the only draws in the log whose final raster triple is the Metal default itself
// (cull none, clockwise winding, fill: 0,0,0) are the two fresh metal.spritekit draws, black;
// every other raster draw ends at winding 1, and the spritekit.texture PASS and the view never
// call a raster setter at all, drawing the same counter-clockwise quad (a back face under the
// default clockwise winding, which cull none must still draw) on the runtime's untouched
// default. Format 80 and the unset viewport are refuted as causes by the fmt80 64x64 draws
// that pass with state default in the same process, so the explicit default triple is the
// remaining named separator. A setter that only restates the defaults on an encoder that has
// sent no raster state yet is therefore not forwarded: semantically the same state, and the
// census line names the skip, so the next session separates the runtime's explicit-default
// raster path (magenta) from everything downstream of it (still black, skip named). Once any
// non-default triple has been sent, a later return to 0,0,0 is forwarded as before.
- (void)raster {
 NSNumber *cull=objc_getAssociatedObject(self,"cull"),*winding=objc_getAssociatedObject(self,"winding"),*fill=objc_getAssociatedObject(self,"fill");
 const uint64_t c=cull.unsignedLongLongValue,w=winding.unsignedLongLongValue,f=fill.unsignedLongLongValue;
 if(!c && !w && !f && !objc_getAssociatedObject(self,"rasterSent")) {
  self.stateSummary=[NSString stringWithFormat:@"%@ cull=0 winding=0 fill=0(default-not-sent)",self.stateSummary?:@"-"];
  if(nbCensusOnce(@"raster default not sent"))nbCensusLog([NSString stringWithFormat:
      @"native-metal: raster state cull0 winding0 fill0 is the Metal default and was not sent to the runtime caller %@",
      nbFirstForeignCaller()]);
  return;
 }
 self.stateSummary=[NSString stringWithFormat:@"%@ cull=%llu winding=%llu fill=%llu",self.stateSummary?:@"-",c,w,f];
 objc_setAssociatedObject(self,"rasterSent",@YES,OBJC_ASSOCIATION_RETAIN);
 [self check:nmb_render_set_raster(self.handle,c,w,f) what:"raster state"];
}
- (void)setCullMode:(MTLCullMode)m {objc_setAssociatedObject(self,"cull",@(m),OBJC_ASSOCIATION_RETAIN);[self raster];}
- (void)setFrontFacingWinding:(MTLWinding)w {objc_setAssociatedObject(self,"winding",@(w),OBJC_ASSOCIATION_RETAIN);[self raster];}
- (void)setTriangleFillMode:(MTLTriangleFillMode)f {objc_setAssociatedObject(self,"fill",@(f),OBJC_ASSOCIATION_RETAIN);[self raster];}
- (void)setDepthBias:(float)bias slopeScale:(float)slope clamp:(float)clamp {
 [self check:nmb_render_set_depth_bias(self.handle,bias,slope,clamp) what:"setDepthBias"];
}
- (void)setLineWidth:(float)width {[self check:nmb_render_set_line_width(self.handle,width) what:"setLineWidth"];}
- (void)setDepthClipMode:(MTLDepthClipMode)mode {[self check:nmb_render_set_depth_clip_mode(self.handle,mode) what:"setDepthClipMode"];}
- (void)setVisibilityResultMode:(MTLVisibilityResultMode)mode offset:(NSUInteger)offset {
 [self check:nmb_render_set_visibility_mode(self.handle,mode,offset) what:"setVisibilityResultMode"];
}
// Store actions set on the encoder (iOS 16) and programmable sample positions are not carried to
// the bridge: refused by name on the command buffer, with the caller, instead of dying on an
// unrecognised selector or silently drawing with the pass descriptor's actions.
- (void)setColorStoreAction:(MTLStoreAction)action atIndex:(NSUInteger)index {
 (void)action;(void)index;
 if(nbCensusOnce(@"setColorStoreAction"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: setColorStoreAction:atIndex: is not carried to the bridge caller %@",nbFirstForeignCaller()]);
 [self.commandBuffer refuse:@"encoder store actions are not supported"];
}
- (void)setDepthStoreAction:(MTLStoreAction)action {
 (void)action;
 if(nbCensusOnce(@"setDepthStoreAction"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: setDepthStoreAction: is not carried to the bridge caller %@",nbFirstForeignCaller()]);
 [self.commandBuffer refuse:@"encoder store actions are not supported"];
}
- (void)setStencilStoreAction:(MTLStoreAction)action {
 (void)action;
 if(nbCensusOnce(@"setStencilStoreAction"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: setStencilStoreAction: is not carried to the bridge caller %@",nbFirstForeignCaller()]);
 [self.commandBuffer refuse:@"encoder store actions are not supported"];
}
- (void)setSamplePositions:(const MTLSamplePosition *)positions count:(NSUInteger)count {
 (void)positions;(void)count;
 if(nbCensusOnce(@"setSamplePositions"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: setSamplePositions:count: is not carried to the bridge caller %@",nbFirstForeignCaller()]);
 [self.commandBuffer refuse:@"programmable sample positions are not supported"];
}
- (void)setFragmentTexture:(id<MTLTexture>)t atTextureIndex:(NSUInteger)ti samplerState:(id<MTLSamplerState>)s atSamplerIndex:(NSUInteger)si {
 [self texture:t index:ti stage:2];[self sampler:s index:si stage:2];
}
// Tile shaders and imageblock tile memory (Apple GPU families 4 and up) are not offered: supportsTileShaders answers no, and a call that
// reaches one anyway fails its command buffer.
- (NSUInteger)tileWidth {return 0;}
- (NSUInteger)tileHeight {return 0;}
- (void)setTileTexture:(id<MTLTexture>)t atIndex:(NSUInteger)i {(void)t;(void)i;[self.commandBuffer refuse:@"tile shaders are not supported"];}
- (void)setTileBytes:(const void *)p length:(NSUInteger)n atIndex:(NSUInteger)i {(void)p;(void)n;(void)i;[self.commandBuffer refuse:@"tile shaders are not supported"];}
- (void)dispatchThreadsPerTile:(MTLSize)size {(void)size;[self.commandBuffer refuse:@"tile shaders are not supported"];}
- (void)dispatchThreadsPerTile:(MTLSize)size inRegion:(MTLRegion)region {(void)size;(void)region;[self.commandBuffer refuse:@"tile shaders are not supported"];}
- (void)setStencilReferenceValue:(uint32_t)v {[self check:nmb_render_set_stencil_reference(self.handle,v,v) what:"setStencilReferenceValue"];}
- (void)setStencilFrontReferenceValue:(uint32_t)f backReferenceValue:(uint32_t)b {
 [self check:nmb_render_set_stencil_reference(self.handle,f,b) what:"setStencilReferenceValues"];
}
- (void)setBlendColorRed:(float)r green:(float)g blue:(float)b alpha:(float)a {
 const float c[4]={r,g,b,a};
 self.stateSummary=[NSString stringWithFormat:@"%@ blend=%.3f,%.3f,%.3f,%.3f",self.stateSummary?:@"-",r,g,b,a];
 [self check:nmb_render_set_blend_color(self.handle,c) what:"setBlendColor"];
}
- (void)drawPrimitives:(MTLPrimitiveType)t vertexStart:(NSUInteger)s vertexCount:(NSUInteger)n instanceCount:(NSUInteger)i baseInstance:(NSUInteger)b {
 if(self.pipelineInvalid) {
  if(nbCensusOnce(@"draw skipped nil pipeline"))nbCensusLog([NSString stringWithFormat:
      @"native-metal: draw skipped: no valid render pipeline set caller %@",nbFirstForeignCaller()]);
  return;
 }
 gDraws++;self.commandBuffer->encodedWork.draws++;
 [self censusDraw:[NSString stringWithFormat:@"prim%lu start%lu count%lu inst%lu base%lu",
     (unsigned long)t,(unsigned long)s,(unsigned long)n,(unsigned long)i,(unsigned long)b]];
 [self check:nmb_render_draw(self.handle,t,(uint32_t)s,(uint32_t)n,(uint32_t)i,(uint32_t)b) what:"drawPrimitives"];
}
- (void)drawPrimitives:(MTLPrimitiveType)t vertexStart:(NSUInteger)s vertexCount:(NSUInteger)n instanceCount:(NSUInteger)i {
 [self drawPrimitives:t vertexStart:s vertexCount:n instanceCount:i baseInstance:0];
}
- (void)drawPrimitives:(MTLPrimitiveType)t vertexStart:(NSUInteger)s vertexCount:(NSUInteger)n {
 [self drawPrimitives:t vertexStart:s vertexCount:n instanceCount:1 baseInstance:0];
}
- (void)drawIndexedPrimitives:(MTLPrimitiveType)t indexCount:(NSUInteger)n indexType:(MTLIndexType)k indexBuffer:(id<MTLBuffer>)b indexBufferOffset:(NSUInteger)o
                instanceCount:(NSUInteger)i baseVertex:(NSInteger)v baseInstance:(NSUInteger)bi {
 if(self.pipelineInvalid) {
  if(nbCensusOnce(@"draw skipped nil pipeline"))nbCensusLog([NSString stringWithFormat:
      @"native-metal: draw skipped: no valid render pipeline set caller %@",nbFirstForeignCaller()]);
  return;
 }
 if(![(id)b isKindOfClass:[NBBuffer class]]){[self.commandBuffer refuse:@"foreign index buffer"];return;}
 [self.commandBuffer.resourceOwners addObject:b];
 gDraws++;self.commandBuffer->encodedWork.draws++;
 if(!self.bindingSummary || [(id<MTLBuffer>)b length]<=4096) {
  NSString *key=[NSString stringWithFormat:@"jet index %llu %llu %lu",
      (unsigned long long)self.currentPipelineID,
      (unsigned long long)[(NBObject *)b gpuResourceID],(unsigned long)o];
  if(nbCensusOnce(key)) {
   NBBuffer *indexBuffer=(NBBuffer *)b;
   const uint16_t *words=(const uint16_t *)[indexBuffer contents];
   NSUInteger wordsAvailable=words?MIN((NSUInteger)60,[(id<MTLBuffer>)b length]/2):0;
   NSMutableString *values=[NSMutableString string];NSUInteger nonzero=0;uint16_t maximum=0;
   for(NSUInteger i=0;i<wordsAvailable;i++) {
    [values appendFormat:@"%s%u",i?",":"",words[i]];
    if(words[i])nonzero++;if(words[i]>maximum)maximum=words[i];
   }
   nbCensusLog([NSString stringWithFormat:
       @"native-metal: jet probe draw index pipeline%llu id%llu len%lu options%lu kind=%@ alloc=%@ off%lu bindings=%@ words[%@] nonzero%lu max%u caller %@",
       (unsigned long long)self.currentPipelineID,(unsigned long long)[(NBObject *)b gpuResourceID],
       (unsigned long)[(id<MTLBuffer>)b length],(unsigned long)indexBuffer.options,
       indexBuffer.probeKind?:@"-",indexBuffer.probeCaller?:@"-",(unsigned long)o,
       self.bindingSummary?:@"-",values,(unsigned long)nonzero,maximum,nbFirstForeignCaller()]);
  }
 }
 // glmetal31 vs 32 spritekit.texture: identical FastSingle bindings, order and contents calls,
 // magenta once and transparent once, so what differs is after the draw or in the values Jet
 // wrote. Name the values of each bound vertex buffer, capped. glmetal33: idx0 is a_color
 // uchar4 (reflection dataType52; 160 bytes = 40 vertices x 4), so reading it as float named
 // orange (255,165,0,255) -1.71e38 and magenta/white nan -- the values were right and the
 // probe was wrong; decode idx0 as bytes, idx1/idx2 stay float. The cap is per colour format:
 // the view (fmt80) spent the old global cap of 8 before spritekit.texture (fmt70, 96x96)
 // drew, so the failing draw itself was never probed.
 if([self.currentPipelineSummary containsString:@"FastSingle"]) {
  static NSMutableDictionary *fastDrawsByFormat;
  static dispatch_once_t fastOnce;
  dispatch_once(&fastOnce,^{fastDrawsByFormat=[NSMutableDictionary dictionary];});
  NSNumber *formatKey=@(self.passColor0Format);
  NSUInteger fastSeen=0;
  @synchronized(fastDrawsByFormat) {
   fastSeen=[fastDrawsByFormat[formatKey] unsignedIntegerValue];
   fastDrawsByFormat[formatKey]=@(fastSeen+1);
  }
  if(fastSeen<8) {
   NSMutableString *values=[NSMutableString string];
   NSDictionary *bound=self.probeBoundBuffers;
   for(NSNumber *slot in [bound.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
    NBBuffer *boundBuffer=bound[slot];
    NSUInteger length=[(id<MTLBuffer>)boundBuffer length];
    if([slot unsignedIntegerValue]==0) {
     const uint8_t *bytes=(const uint8_t *)[boundBuffer contents];
     NSUInteger quads=length/4,nonzero=0;
     for(NSUInteger k=0;k<quads;k++)
      if(bytes && (bytes[4*k]||bytes[4*k+1]||bytes[4*k+2]||bytes[4*k+3]))nonzero++;
     NSMutableString *head=[NSMutableString string];
     for(NSUInteger k=0;k<MIN(quads,(NSUInteger)8);k++)
      [head appendFormat:@"%s%u,%u,%u,%u",k?" ":"",
          bytes?bytes[4*k]:0,bytes?bytes[4*k+1]:0,bytes?bytes[4*k+2]:0,bytes?bytes[4*k+3]:0];
     [values appendFormat:@" idx%@ len%lu nonzero%lu uchar4[%@]",
         slot,(unsigned long)length,(unsigned long)nonzero,head];
     continue;
    }
    const float *floats=(const float *)[boundBuffer contents];
    NSUInteger count=length/4,nonzero=0;
    for(NSUInteger k=0;k<count;k++)if(floats && floats[k]!=0)nonzero++;
    [values appendFormat:@" idx%@ len%lu nonzero%lu head[%.3g %.3g %.3g %.3g %.3g %.3g %.3g %.3g]",
        slot,(unsigned long)length,(unsigned long)nonzero,
        floats&&count>7?floats[0]:0,floats&&count>7?floats[1]:0,floats&&count>7?floats[2]:0,floats&&count>7?floats[3]:0,
        floats&&count>7?floats[4]:0,floats&&count>7?floats[5]:0,floats&&count>7?floats[6]:0,floats&&count>7?floats[7]:0];
   }
   nbCensusLog([NSString stringWithFormat:
       @"native-metal: jet probe FastSingle draw values t=%llu ms target id%llu fmt%lu%@ caller %@",
       (unsigned long long)(gJournalBegan?(nowUs()-gJournalBegan)/1000:0),
       (unsigned long long)self.passTargetID,(unsigned long)self.passColor0Format,
       values,nbFirstForeignCaller()]);
  }
 }
 [self censusDraw:[NSString stringWithFormat:@"indexed prim%lu count%lu type%lu indexBuffer id%llu off%lu inst%lu baseVertex%ld base%lu",
     (unsigned long)t,(unsigned long)n,(unsigned long)k,
     (unsigned long long)[(NBObject *)b gpuResourceID],(unsigned long)o,(unsigned long)i,(long)v,(unsigned long)bi]];
 [self check:nmb_render_draw_indexed(self.handle,t,(uint32_t)n,k,[(NBBuffer *)b handle],o,(uint32_t)i,(int32_t)v,(uint32_t)bi) what:"drawIndexedPrimitives"];
}
- (void)drawIndexedPrimitives:(MTLPrimitiveType)t indexCount:(NSUInteger)n indexType:(MTLIndexType)k indexBuffer:(id<MTLBuffer>)b indexBufferOffset:(NSUInteger)o
                instanceCount:(NSUInteger)i {
 [self drawIndexedPrimitives:t indexCount:n indexType:k indexBuffer:b indexBufferOffset:o instanceCount:i baseVertex:0 baseInstance:0];
}
- (void)drawIndexedPrimitives:(MTLPrimitiveType)t indexCount:(NSUInteger)n indexType:(MTLIndexType)k indexBuffer:(id<MTLBuffer>)b indexBufferOffset:(NSUInteger)o {
 [self drawIndexedPrimitives:t indexCount:n indexType:k indexBuffer:b indexBufferOffset:o instanceCount:1 baseVertex:0 baseInstance:0];
}
- (void)drawPrimitives:(MTLPrimitiveType)t indirectBuffer:(id<MTLBuffer>)indirect indirectBufferOffset:(NSUInteger)offset {
 if(self.pipelineInvalid) {
  if(nbCensusOnce(@"draw skipped nil pipeline"))nbCensusLog([NSString stringWithFormat:
      @"native-metal: draw skipped: no valid render pipeline set caller %@",nbFirstForeignCaller()]);
  return;
 }
 if(![(id)indirect isKindOfClass:[NBBuffer class]]){[self.commandBuffer refuse:@"foreign indirect buffer"];return;}
 [self.commandBuffer.resourceOwners addObject:indirect];
 gDraws++;self.commandBuffer->encodedWork.draws++;
 [self censusDraw:[NSString stringWithFormat:@"indirect prim%lu buffer id%llu off%lu",
     (unsigned long)t,(unsigned long long)[(NBObject *)indirect gpuResourceID],(unsigned long)offset]];
 [self check:nmb_render_draw_indirect(self.handle,t,[(NBBuffer *)indirect handle],offset) what:"drawPrimitives:indirectBuffer:indirectBufferOffset:"];
}
- (void)drawIndexedPrimitives:(MTLPrimitiveType)t indexType:(MTLIndexType)k indexBuffer:(id<MTLBuffer>)b indexBufferOffset:(NSUInteger)o
                indirectBuffer:(id<MTLBuffer>)indirect indirectBufferOffset:(NSUInteger)io {
 if(self.pipelineInvalid) {
  if(nbCensusOnce(@"draw skipped nil pipeline"))nbCensusLog([NSString stringWithFormat:
      @"native-metal: draw skipped: no valid render pipeline set caller %@",nbFirstForeignCaller()]);
  return;
 }
 if(![(id)b isKindOfClass:[NBBuffer class]] || ![(id)indirect isKindOfClass:[NBBuffer class]]){[self.commandBuffer refuse:@"foreign indirect or index buffer"];return;}
 [self.commandBuffer.resourceOwners addObject:b];[self.commandBuffer.resourceOwners addObject:indirect];
 gDraws++;self.commandBuffer->encodedWork.draws++;
 [self censusDraw:[NSString stringWithFormat:@"indexed-indirect prim%lu type%lu indexBuffer id%llu off%lu indirect id%llu off%lu",
     (unsigned long)t,(unsigned long)k,(unsigned long long)[(NBObject *)b gpuResourceID],(unsigned long)o,
     (unsigned long long)[(NBObject *)indirect gpuResourceID],(unsigned long)io]];
 [self check:nmb_render_draw_indexed_indirect(self.handle,t,k,[(NBBuffer *)b handle],o,[(NBBuffer *)indirect handle],io) what:"drawIndexedPrimitives:indexType:indexBuffer:indexBufferOffset:indirectBuffer:indirectBufferOffset:"];
}
- (void)useResource:(id<MTLResource>)r usage:(MTLResourceUsage)u stages:(MTLRenderStages)s {
 [self probeUse:"useResource-render" resource:r
     detail:[NSString stringWithFormat:@"usage%lu stages%lu",(unsigned long)u,(unsigned long)s]];}
- (void)useResources:(const id<MTLResource> __unsafe_unretained [])resources count:(NSUInteger)count usage:(MTLResourceUsage)u stages:(MTLRenderStages)s {
 [self probeUse:"useResources-render" resource:count?resources[0]:nil
     detail:[NSString stringWithFormat:@"count%lu usage%lu stages%lu",
         (unsigned long)count,(unsigned long)u,(unsigned long)s]];}
// Public binding selectors this encoder did not answer before the Jet probe: a caller that
// gates its binding on respondsToSelector: would skip silently instead of falling back, which
// is one shape of the empty-bindings draw. Each forwards to the same bridge call as its
// singular form, so answering them claims nothing new.
- (void)setVertexTextures:(const id<MTLTexture> __unsafe_unretained [])t withRange:(NSRange)r {
 for(NSUInteger k=0;k<r.length;k++)[self texture:t[k] index:r.location+k stage:1];}
- (void)setVertexSamplerStates:(const id<MTLSamplerState> __unsafe_unretained [])s withRange:(NSRange)r {
 for(NSUInteger k=0;k<r.length;k++)[self sampler:s[k] index:r.location+k stage:1];}
- (void)setFragmentSamplerStates:(const id<MTLSamplerState> __unsafe_unretained [])s withRange:(NSRange)r {
 for(NSUInteger k=0;k<r.length;k++)[self sampler:s[k] index:r.location+k stage:2];}
- (void)setVertexSamplerState:(id<MTLSamplerState>)s lodMinClamp:(float)lodMin lodMaxClamp:(float)lodMax atIndex:(NSUInteger)i {
 (void)lodMin;(void)lodMax;[self sampler:s index:i stage:1];}
- (void)setFragmentSamplerState:(id<MTLSamplerState>)s lodMinClamp:(float)lodMin lodMaxClamp:(float)lodMax atIndex:(NSUInteger)i {
 (void)lodMin;(void)lodMax;[self sampler:s index:i stage:2];}
- (void)setVertexBuffers:(const id<MTLBuffer> __unsafe_unretained [])b offsets:(const NSUInteger [])o attributeStrides:(const NSUInteger [])strides withRange:(NSRange)r {
 (void)strides;
 for(NSUInteger k=0;k<r.length;k++)[self buffer:b[k] offset:o[k] index:r.location+k stage:1];}
- (void)updateFence:(id<MTLFence>)fence afterStages:(MTLRenderStages)stages {[self fence:fence stages:stages update:true];}
- (void)waitForFence:(id<MTLFence>)fence beforeStages:(MTLRenderStages)stages {[self fence:fence stages:stages update:false];}
@end

@interface NBBlitEncoder : NBEncoder <MTLBlitCommandEncoder>
@end
@implementation NBBlitEncoder
// The arguments are passed as a plain array: an NSArray literal raises on a nil element, and a nil resource (a refused allocation) must fail the
// command buffer like any invalid argument, not abort the host process.
#define NB_OBJECTS(...) ((__unsafe_unretained id[]){__VA_ARGS__})
- (bool)buffers:(__unsafe_unretained id *)objects count:(size_t)count {
 for(size_t i=0;i<count;i++)if(![objects[i] isKindOfClass:[NBBuffer class]]){[self.commandBuffer refuse:@"missing or foreign blit buffer"];return false;}
 for(size_t i=0;i<count;i++)[self.commandBuffer.resourceOwners addObject:objects[i]];
 return true;
}
- (bool)textures:(__unsafe_unretained id *)objects count:(size_t)count {
 for(size_t i=0;i<count;i++) {
  id o=objects[i];
  if(![o isKindOfClass:[NBTexture class]]){[self.commandBuffer refuse:@"missing or foreign blit texture"];return false;}
  [self.commandBuffer.resourceOwners addObject:o];
  if([(NBTexture *)o surface])[self.commandBuffer.surfaces addObject:o];
 }
 return true;
}
- (void)copyFromBuffer:(id<MTLBuffer>)s sourceOffset:(NSUInteger)so toBuffer:(id<MTLBuffer>)d destinationOffset:(NSUInteger)dO size:(NSUInteger)n {
 if(![self buffers:NB_OBJECTS(s,d) count:2])return;
 [self check:nmb_blit_copy_buffer(self.handle,[(NBBuffer *)s handle],so,[(NBBuffer *)d handle],dO,n) what:"copyFromBuffer:toBuffer:"];
}
- (void)fillBuffer:(id<MTLBuffer>)b range:(NSRange)r value:(uint8_t)v {
 if(![self buffers:NB_OBJECTS(b) count:1])return;
 [self check:nmb_blit_fill_buffer(self.handle,[(NBBuffer *)b handle],r.location,r.location+r.length,v) what:"fillBuffer"];
}
- (void)copyFromTexture:(id<MTLTexture>)s sourceSlice:(NSUInteger)ss sourceLevel:(NSUInteger)sl sourceOrigin:(MTLOrigin)so sourceSize:(MTLSize)z
              toTexture:(id<MTLTexture>)d destinationSlice:(NSUInteger)ds destinationLevel:(NSUInteger)dl destinationOrigin:(MTLOrigin)dO {
 if(![self textures:NB_OBJECTS(s,d) count:2])return;
 const uint64_t a[3]={so.x,so.y,so.z},size[3]={z.width,z.height,z.depth},b[3]={dO.x,dO.y,dO.z};
 [self check:nmb_blit_copy_texture(self.handle,[(NBTexture *)s handle],ss,sl,a,size,[(NBTexture *)d handle],ds,dl,b) what:"copyFromTexture:toTexture:"];
}
- (void)copyFromTexture:(id<MTLTexture>)s toTexture:(id<MTLTexture>)d {
 if(![self textures:NB_OBJECTS(s,d) count:2])return;
 const NSUInteger levels=MIN(s.mipmapLevelCount,d.mipmapLevelCount),slices=MIN(s.arrayLength,d.arrayLength);
 for(NSUInteger slice=0;slice<slices;slice++)for(NSUInteger level=0;level<levels;level++) {
  MTLSize size=MTLSizeMake(MAX(s.width>>level,(NSUInteger)1),MAX(s.height>>level,(NSUInteger)1),MAX(s.depth>>level,(NSUInteger)1));
  [self copyFromTexture:s sourceSlice:slice sourceLevel:level sourceOrigin:MTLOriginMake(0,0,0) sourceSize:size toTexture:d destinationSlice:slice
       destinationLevel:level destinationOrigin:MTLOriginMake(0,0,0)];
 }
}
- (void)copyFromBuffer:(id<MTLBuffer>)s sourceOffset:(NSUInteger)o sourceBytesPerRow:(NSUInteger)row sourceBytesPerImage:(NSUInteger)image
            sourceSize:(MTLSize)z toTexture:(id<MTLTexture>)d destinationSlice:(NSUInteger)slice destinationLevel:(NSUInteger)level
     destinationOrigin:(MTLOrigin)dO {
 if(![self buffers:NB_OBJECTS(s) count:1] || ![self textures:NB_OBJECTS(d) count:1])return;
 const uint64_t size[3]={z.width,z.height,z.depth},b[3]={dO.x,dO.y,dO.z};
 [self check:nmb_blit_buffer_to_texture(self.handle,[(NBBuffer *)s handle],o,row,image,size,[(NBTexture *)d handle],slice,level,b,0) what:"copyFromBuffer:toTexture:"];
}
- (void)copyFromTexture:(id<MTLTexture>)s sourceSlice:(NSUInteger)slice sourceLevel:(NSUInteger)level sourceOrigin:(MTLOrigin)so sourceSize:(MTLSize)z
               toBuffer:(id<MTLBuffer>)d destinationOffset:(NSUInteger)o destinationBytesPerRow:(NSUInteger)row destinationBytesPerImage:(NSUInteger)image {
 if(![self textures:NB_OBJECTS(s) count:1] || ![self buffers:NB_OBJECTS(d) count:1])return;
 const uint64_t a[3]={so.x,so.y,so.z},size[3]={z.width,z.height,z.depth};
 [self check:nmb_blit_texture_to_buffer(self.handle,[(NBTexture *)s handle],slice,level,a,size,[(NBBuffer *)d handle],o,row,image,0) what:"copyFromTexture:toBuffer:"];
}
- (void)copyFromBuffer:(id<MTLBuffer>)s sourceOffset:(NSUInteger)o sourceBytesPerRow:(NSUInteger)row sourceBytesPerImage:(NSUInteger)image
            sourceSize:(MTLSize)z toTexture:(id<MTLTexture>)d destinationSlice:(NSUInteger)slice destinationLevel:(NSUInteger)level
     destinationOrigin:(MTLOrigin)dO options:(MTLBlitOption)options {
 if(![self buffers:NB_OBJECTS(s) count:1] || ![self textures:NB_OBJECTS(d) count:1])return;
 const uint64_t size[3]={z.width,z.height,z.depth},b[3]={dO.x,dO.y,dO.z};
 [self check:nmb_blit_buffer_to_texture(self.handle,[(NBBuffer *)s handle],o,row,image,size,[(NBTexture *)d handle],slice,level,b,(uint64_t)options) what:"copyFromBuffer:toTexture:options:"];
}
- (void)copyFromTexture:(id<MTLTexture>)s sourceSlice:(NSUInteger)slice sourceLevel:(NSUInteger)level sourceOrigin:(MTLOrigin)so sourceSize:(MTLSize)z
               toBuffer:(id<MTLBuffer>)d destinationOffset:(NSUInteger)o destinationBytesPerRow:(NSUInteger)row destinationBytesPerImage:(NSUInteger)image options:(MTLBlitOption)options {
 if(![self textures:NB_OBJECTS(s) count:1] || ![self buffers:NB_OBJECTS(d) count:1])return;
 const uint64_t a[3]={so.x,so.y,so.z},size[3]={z.width,z.height,z.depth};
 [self check:nmb_blit_texture_to_buffer(self.handle,[(NBTexture *)s handle],slice,level,a,size,[(NBBuffer *)d handle],o,row,image,(uint64_t)options) what:"copyFromTexture:toBuffer:options:"];
}
- (void)generateMipmapsForTexture:(id<MTLTexture>)t {
 if(![self textures:NB_OBJECTS(t) count:1])return;
 [self check:nmb_blit_generate_mipmaps(self.handle,[(NBTexture *)t handle]) what:"generateMipmapsForTexture"];
}
- (void)synchronizeResource:(id<MTLResource>)r {(void)r;}
@end

static void completed(void *context);
static void scheduled(void *context);
// Early completed handlers. The render server starts its next frame from the completed handler of the previous one, so a frame's encoding
// waited for the GPU of the frame before it (interval = GPU time + encode time). The handlers of the server's own render buffers run at submission
// instead; the swap offered by them is held back by the scanout client until the GPU finished everything committed before the offer
// (NBWaitInFlight), and waitUntilCompleted, the resource waits and the real completion work (surface flushes, release) are unchanged.
static bool earlyOn() {return false;}   // reverted: with the handlers early the blur passes read frames that were not finished (i343, i344)
static bool onRenderServerThread() {
 char name[32]={};pthread_getname_np(pthread_self(),name,sizeof name);
 return !strncmp(name,"com.apple.coreanimation",23);
}
extern "C" void NBWaitInFlight(uint64_t beforeUs);
// A parallel encoder whose sub-encoders record calls for replay in creation order when the parent ends. Metal orders
// sub-encoders by creation, not by how their threads encode; one real render encoder receives the calls in that order.
@interface NBParallelCommandRecorder : NSObject <MTLRenderCommandEncoder>
@property(nonatomic,copy) NSString *label;
@property(nonatomic,strong) NSMutableArray *calls;
@end
@implementation NBParallelCommandRecorder
- (instancetype)init {if((self=[super init]))_calls=[NSMutableArray array];return self;}
- (id<MTLDevice>)device {return gDeviceObject;}
- (void)insertDebugSignpost:(NSString *)s {(void)s;}
- (void)pushDebugGroup:(NSString *)s {(void)s;}
- (void)popDebugGroup {}
- (NSMethodSignature *)methodSignatureForSelector:(SEL)sel {
 Class cls=objc_getClass("NBRenderEncoder");
 NSMethodSignature *sig=cls?[cls instanceMethodSignatureForSelector:sel]:nil;
 if(!sig)sig=[NSObject instanceMethodSignatureForSelector:sel];
 return sig;
}
- (void)endEncoding {}
- (void)forwardInvocation:(NSInvocation *)invocation {
 NSMethodSignature *sig=invocation.methodSignature;
 NSInvocation *copy=[NSInvocation invocationWithMethodSignature:sig];
 [copy setSelector:invocation.selector];
 const NSUInteger n=sig.numberOfArguments;
 for(NSUInteger i=2;i<n;i++) {
  const char *type=[sig getArgumentTypeAtIndex:i];
  NSUInteger size=0;NSGetSizeAndAlignment(type,&size,NULL);
  void *buf=calloc(1,size?size:1);
  [invocation getArgument:buf atIndex:i];
  [copy setArgument:buf atIndex:i];
  free(buf);
 }
 [copy retainArguments];
 @synchronized(self.calls){[_calls addObject:copy];}
}
@end
@interface NBParallelEncoder : NSObject <MTLParallelRenderCommandEncoder>
@property(nonatomic,copy) NSString *label;
@property(nonatomic,strong) NBCommandBuffer *commandBuffer;
@property(nonatomic,strong) MTLRenderPassDescriptor *passDescriptor;
@property(nonatomic,strong) NSMutableArray *recorders;
@property(nonatomic) BOOL ended;
@end
@implementation NBParallelEncoder
- (instancetype)init {if((self=[super init]))_recorders=[NSMutableArray array];return self;}
- (id<MTLDevice>)device {return gDeviceObject;}
- (void)insertDebugSignpost:(NSString *)s {(void)s;}
- (void)pushDebugGroup:(NSString *)s {(void)s;}
- (void)popDebugGroup {}
- (id<MTLRenderCommandEncoder>)renderCommandEncoder {
 if(self.ended)return nil;
 NBParallelCommandRecorder *r=[NBParallelCommandRecorder new];[self.recorders addObject:r];return (id<MTLRenderCommandEncoder>)r;
}
- (void)endEncoding {
 if(self.ended)return;self.ended=YES;
 if(!self.commandBuffer)return;
 id<MTLRenderCommandEncoder> real=[self.commandBuffer renderCommandEncoderWithDescriptor:self.passDescriptor];
 if(!real)return;
 for(NBParallelCommandRecorder *r in self.recorders) {
  NSArray *calls;@synchronized(r.calls){calls=[r.calls copy];}
  for(NSInvocation *inv in calls)[inv invokeWithTarget:real];
 }
 [real endEncoding];
}
@end
@implementation NBCommandBuffer
- (instancetype)init {
 if((self=[super init])){_scheduledHandlers=[NSMutableArray array];_completedHandlers=[NSMutableArray array];_surfaces=[NSMutableSet set];_resourceOwners=[NSMutableSet set];_userDictionary=[NSMutableDictionary dictionary];_handlers=dispatch_group_create();_schedulingHandlers=dispatch_group_create();}
 if(self){createdUs=nowUs();createCpu=threadCpuUs();createTid=threadIdLow();earlyEligible=onRenderServerThread();sampleWindowOpen();}
 return self;
}
- (void)dealloc {nmb_command_buffer_release(_handle);}
- (id<MTLCommandQueue>)commandQueue {return (id<MTLCommandQueue>)_queue;}
- (BOOL)retainedReferences {return YES;}
// Protected content is not supported (the runtime's AppleOnlyCall::SetProtectionOptions takes Metal's default only): any other option fails
// the command buffer.
- (uint64_t)protectionOptions {return 0;}
- (void)setProtectionOptions:(uint64_t)options {if(options)[self refuse:[NSString stringWithFormat:@"protection options 0x%llx",options]];}
- (void)refuse:(NSString *)what {
 if(!self.encodeFailure){self.encodeFailure=what;NBLOG(@"native-metal: command buffer refused: %@",what);}
}
- (MTLCommandBufferStatus)status {
 if(self.failedLocally)return MTLCommandBufferStatusError;
 return (MTLCommandBufferStatus)nmb_command_buffer_status(_handle);
}
- (NSError *)error {
 if(self.failedLocally)return nbError(self.encodeFailure);
 if(self.status!=MTLCommandBufferStatusError)return nil;
 char text[512]={};nmb_command_buffer_error(_handle,text,sizeof text);
 return nbError([NSString stringWithUTF8String:text]);
}
// SceneKit's completed handler reads the command buffer's logs (it does so when the buffer failed); the runtime collects none, so an
// empty container is the answer. NSArray is NSFastEnumeration and answers count, objectAtIndex: and the rest of NSObject.
- (id<MTLLogContainer>)logs {return (id<MTLLogContainer>)[NSArray array];}
// Debug groups and cache hints name work for tools and the driver's caches; they change nothing the GPU computes here.
- (void)pushDebugGroup:(NSString *)name {(void)name;}
- (void)popDebugGroup {}
- (void)encodeCacheHintTag:(uint64_t)tag resourceGroups:(const id __unsafe_unretained [])groups count:(NSUInteger)count {(void)tag;(void)groups;(void)count;}
- (void)encodeCacheHintFinalize:(uint64_t)tag resourceGroups:(const id __unsafe_unretained [])groups count:(NSUInteger)count {(void)tag;(void)groups;(void)count;}
// The kernel driver's own submission times are not recorded: 0 is Metal's answer where they are unavailable.
- (CFTimeInterval)kernelStartTime {return nmb_command_buffer_kernel_time(_handle,false);}
- (CFTimeInterval)kernelEndTime {return nmb_command_buffer_kernel_time(_handle,true);}
- (BOOL)commitAndWaitUntilSubmitted {[(id<MTLCommandBuffer>)self commit];[self waitUntilScheduled];return !self.failedLocally;}
- (CFTimeInterval)GPUStartTime {return nmb_command_buffer_gpu_time(_handle,false);}
- (CFTimeInterval)GPUEndTime {return nmb_command_buffer_gpu_time(_handle,true);}
- (id)encoder:(NBEncoder *)encoder handle:(NmbEncoder *)handle what:(NSString *)what {
 if(self.committed){[self refuse:[what stringByAppendingString:@" after commit"]];return nil;}
 /* A refused encoder is still an object: its calls fail on the null handle and the buffer completes with an error. RenderBox caches the
  * encoder's IMPs with methodForSelector:, and on nil it called address 0 (i568: WidgetRenderer_Default crashed eight launches running, then
  * hit its open cap and lost the device). */
 if(!handle){[self refuse:[NSString stringWithFormat:@"%@: %@",what,lastError()]];encoder.commandBuffer=self;return encoder;}
 encoder.handle=handle;encoder.commandBuffer=self;return encoder;
}
- (id<MTLComputeCommandEncoder>)computeCommandEncoderWithDescriptor:(MTLComputePassDescriptor *)d {(void)d;return [self computeCommandEncoder];}
- (id<MTLComputeCommandEncoder>)computeCommandEncoder {
 return [self encoder:[NBComputeEncoder new] handle:self.committed?nullptr:nmb_compute_encoder_new(_handle) what:@"computeCommandEncoder"];
}
- (id<MTLComputeCommandEncoder>)computeCommandEncoderWithDispatchType:(MTLDispatchType)type {
 if(type!=MTLDispatchTypeSerial){[self refuse:@"concurrent compute dispatch"];return nil;}
 return [self computeCommandEncoder];
}
- (id<MTLBlitCommandEncoder>)blitCommandEncoderWithDescriptor:(MTLBlitPassDescriptor *)d {(void)d;return [self blitCommandEncoder];}
- (id<MTLBlitCommandEncoder>)blitCommandEncoder {
 gBlits++;encodedWork.blits++;
 return [self encoder:[NBBlitEncoder new] handle:self.committed?nullptr:nmb_blit_encoder_new(_handle) what:@"blitCommandEncoder"];
}
- (id<MTLParallelRenderCommandEncoder>)parallelRenderCommandEncoderWithDescriptor:(MTLRenderPassDescriptor *)d {
 if(self.committed)return nil;
 NBParallelEncoder *par=[NBParallelEncoder new];par.commandBuffer=self;par.passDescriptor=d;return (id<MTLParallelRenderCommandEncoder>)par;
}
- (id<MTLRenderCommandEncoder>)renderCommandEncoderWithDescriptor:(MTLRenderPassDescriptor *)d {
 NmbRenderPassDescriptor pass={};
 {
  id<MTLTexture> first=d.colorAttachments[0].texture;
  if(first) {
   const uint64_t pixels=(uint64_t)first.width*first.height;
   gPasses++;gPassPixels+=pixels;encodedWork.passes++;encodedWork.pixels+=pixels;
   uint64_t seen=gBiggestPass.load();while(pixels>seen && !gBiggestPass.compare_exchange_weak(seen,pixels)){}
   if(pixels>=2000000)gFullScreenPasses++;
  }
 }
 auto attachment=[&](MTLRenderPassAttachmentDescriptor *a,NmbPassAttachment &out)->bool {
  if(!a.texture)return true;
  if(![(id)a.texture isKindOfClass:[NBTexture class]])return false;
  NBTexture *texture=(NBTexture *)a.texture;if(texture.surface)[_surfaces addObject:texture];
  [_resourceOwners addObject:texture];
  out.texture=texture.handle;out.level=a.level;out.slice=a.slice;out.depth_plane=a.depthPlane;out.load=a.loadAction;out.store=a.storeAction;
  if(a.resolveTexture) {
   if(![(id)a.resolveTexture isKindOfClass:[NBTexture class]])return false;
   NBTexture *resolve=(NBTexture *)a.resolveTexture;if(resolve.surface)[_surfaces addObject:resolve];
   [_resourceOwners addObject:resolve];
   out.resolve_texture=resolve.handle;out.resolve_level=a.resolveLevel;out.resolve_slice=a.resolveSlice;out.resolve_depth_plane=a.resolveDepthPlane;
  }
  return true;
 };
 for(unsigned i=0;i<8;i++) {
  MTLRenderPassColorAttachmentDescriptor *c=d.colorAttachments[i];
  if(!attachment(c,pass.colors[i])){[self refuse:@"foreign color attachment"];return nil;}
  pass.colors[i].clear[0]=c.clearColor.red;pass.colors[i].clear[1]=c.clearColor.green;pass.colors[i].clear[2]=c.clearColor.blue;pass.colors[i].clear[3]=c.clearColor.alpha;
 }
 if(!attachment(d.depthAttachment,pass.depth) || !attachment(d.stencilAttachment,pass.stencil)){[self refuse:@"foreign depth/stencil attachment"];return nil;}
 // Toggle (glmetal44), diagnostic only and not a fix: the fresh SKRenderer pass clears to black, so a
 // draw that rasterises black and one that rasterises nothing read back the same. Clear that one pass
 // (SpriteKit's own, 64x64 BGRA8, no depth, black) to green: a green middle means nothing was written,
 // a black middle means the draw wrote black. metal.spritekit's black corner then fails by design.
 {
  MTLRenderPassColorAttachmentDescriptor *c=d.colorAttachments[0];
  if(c.texture && c.texture.pixelFormat==MTLPixelFormatBGRA8Unorm && c.texture.width==64 && c.texture.height==64 &&
     !d.depthAttachment.texture && c.loadAction==MTLLoadActionClear && c.clearColor.red==0 && c.clearColor.green==0 &&
     c.clearColor.blue==0 && c.clearColor.alpha==1 && [nbFirstForeignCaller() hasPrefix:@"SpriteKit+"]) {
   pass.colors[0].clear[1]=1;
   nbCensusLog(@"native-metal: toggle green clear applied to SpriteKit's 64x64 pass");
  }
 }
 pass.depth.clear[0]=d.depthAttachment.clearDepth;pass.stencil.clear[0]=d.stencilAttachment.clearStencil;
 pass.width=d.renderTargetWidth;pass.height=d.renderTargetHeight;pass.array_length=d.renderTargetArrayLength;pass.samples=d.defaultRasterSampleCount;
 /* Metal's descriptor default is 0 for renderTargetWidth/Height, and 0 means the size of the pass's attachments, not a
  * 0x0 target: SpriteKit's fresh pass arrives rt=0x0 with a 64x64 attachment and no viewport set (glmetal40), while its
  * textureFromNode pass sets the viewport explicitly and draws. Derive each zero dimension from the first attachment
  * (colour, else depth, else stencil) at its mip level, so the runtime's default viewport is the attachment's size
  * whichever of the two it derives it from. A dimension the caller set is sent as set. */
 if(!pass.width || !pass.height) {
  MTLRenderPassAttachmentDescriptor *a=nil;
  for(unsigned i=0;i<8 && !a;i++) if(d.colorAttachments[i].texture) a=d.colorAttachments[i];
  if(!a && d.depthAttachment.texture) a=d.depthAttachment;
  if(!a && d.stencilAttachment.texture) a=d.stencilAttachment;
  if(a) {
   const NSUInteger shift=a.level<64?a.level:64;
   const NSUInteger w=shift<64?(a.texture.width>>shift):0;
   const NSUInteger h=shift<64?(a.texture.height>>shift):0;
   if(!pass.width) pass.width=w?w:1;
   if(!pass.height) pass.height=h?h:1;
  }
 }
 {NSMutableString *dropped=[NSMutableString string];
  const struct {const char *key;const char *name;} fields[]={
   {"tileWidth","tileWidth"},{"tileHeight","tileHeight"},
   {"imageblockSampleLength","imageblockSampleLength"},{"threadgroupMemoryLength","threadgroupMemoryLength"}};
  for(auto &f:fields){const uint64_t v=nbDroppedField(d,f.key);if(v)[dropped appendFormat:@"%s=%llu ",f.name,(unsigned long long)v];}
  nbCensusDropped(@"render pass",dropped);}
 if(d.visibilityResultBuffer) {
  if(![(id)d.visibilityResultBuffer isKindOfClass:[NBBuffer class]]){[self refuse:@"foreign visibility result buffer"];return nil;}
  [_resourceOwners addObject:d.visibilityResultBuffer];
  pass.visibility=[(NBBuffer *)d.visibilityResultBuffer handle];
 }
 NBRenderEncoder *renderEncoder=[NBRenderEncoder new];
 {
  NSMutableString *summary=[NSMutableString string];
  for(unsigned i=0;i<8;i++) {
   MTLRenderPassColorAttachmentDescriptor *c=d.colorAttachments[i];
   if(!c.texture)continue;
   [summary appendFormat:@"c%u=%lu/%lux%lu s%lu id%llu usage%lu storage%lu level%lu slice%lu load%lu store%lu clear%.3f,%.3f,%.3f,%.3f resolve=%@ ",
       i,(unsigned long)c.texture.pixelFormat,(unsigned long)c.texture.width,
       (unsigned long)c.texture.height,(unsigned long)c.texture.sampleCount,
       (unsigned long long)[(NBObject *)c.texture gpuResourceID],
       (unsigned long)c.texture.usage,(unsigned long)c.texture.storageMode,
       (unsigned long)c.level,(unsigned long)c.slice,
       (unsigned long)c.loadAction,(unsigned long)c.storeAction,
       c.clearColor.red,c.clearColor.green,c.clearColor.blue,c.clearColor.alpha,
       c.resolveTexture?[NSString stringWithFormat:@"%lu/%lux%lu s%lu id%llu usage%lu storage%lu level%lu slice%lu",
           (unsigned long)c.resolveTexture.pixelFormat,(unsigned long)c.resolveTexture.width,
           (unsigned long)c.resolveTexture.height,(unsigned long)c.resolveTexture.sampleCount,
           (unsigned long long)[(NBObject *)c.resolveTexture gpuResourceID],
           (unsigned long)c.resolveTexture.usage,(unsigned long)c.resolveTexture.storageMode,
           (unsigned long)c.resolveLevel,(unsigned long)c.resolveSlice]:@"-"];
  }
  if(d.depthAttachment.texture)[summary appendFormat:@"depth=%lu id%llu load%lu store%lu clearDepth%.3f ",
      (unsigned long)d.depthAttachment.texture.pixelFormat,
      (unsigned long long)[(NBObject *)d.depthAttachment.texture gpuResourceID],
      (unsigned long)d.depthAttachment.loadAction,(unsigned long)d.depthAttachment.storeAction,d.depthAttachment.clearDepth];
  if(d.stencilAttachment.texture)[summary appendFormat:@"stencil=%lu id%llu load%lu store%lu clearStencil%u ",
      (unsigned long)d.stencilAttachment.texture.pixelFormat,
      (unsigned long long)[(NBObject *)d.stencilAttachment.texture gpuResourceID],
      (unsigned long)d.stencilAttachment.loadAction,(unsigned long)d.stencilAttachment.storeAction,d.stencilAttachment.clearStencil];
  [summary appendFormat:@"rt=%lux%lu->%lux%lu array%lu samples%lu ",(unsigned long)d.renderTargetWidth,
      (unsigned long)d.renderTargetHeight,(unsigned long)pass.width,(unsigned long)pass.height,
      (unsigned long)d.renderTargetArrayLength,(unsigned long)d.defaultRasterSampleCount];
  renderEncoder.passSummary=summary;
  renderEncoder.passColor0Format=d.colorAttachments[0].texture?d.colorAttachments[0].texture.pixelFormat:0;
  renderEncoder.passTargetID=d.colorAttachments[0].texture?
      [(NBObject *)d.colorAttachments[0].texture gpuResourceID]:0;
  renderEncoder.passDepthFormat=d.depthAttachment.texture?d.depthAttachment.texture.pixelFormat:0;
  renderEncoder.passStencilFormat=d.stencilAttachment.texture?d.stencilAttachment.texture.pixelFormat:0;
  renderEncoder.passSampleCount=d.colorAttachments[0].texture?d.colorAttachments[0].texture.sampleCount:0;
  if(nbCensusOnce([NSString stringWithFormat:@"render pass %@",summary]))
   nbCensusLog([NSString stringWithFormat:@"native-metal: render pass %@caller %@",summary,nbFirstForeignCaller()]);
 }
 return [self encoder:renderEncoder handle:self.committed?nullptr:nmb_render_encoder_new(_handle,&pass) what:@"renderCommandEncoder"];
}
- (void)addScheduledHandler:(MTLCommandBufferHandler)block {if(block)@synchronized(self){[_scheduledHandlers addObject:[block copy]];}}
- (void)addCompletedHandler:(MTLCommandBufferHandler)block {if(block)@synchronized(self){[_completedHandlers addObject:[block copy]];}}
// A drawable (RenderBox's CAMetalLayer path) is presented once the GPU has written it: this runtime's scheduling comes before completion.
- (void)presentDrawable:(id<MTLDrawable>)drawable {[self addCompletedHandler:^(id<MTLCommandBuffer>){[drawable present];}];}
- (void)presentDrawable:(id<MTLDrawable>)drawable atTime:(CFTimeInterval)time {[self addCompletedHandler:^(id<MTLCommandBuffer>){[drawable presentAtTime:time];}];}
// SceneKit presents a drawable with a minimum duration between frames; honour it on the drawable Apple's CAMetalLayer made.
- (void)presentDrawable:(id<MTLDrawable>)drawable afterMinimumDuration:(CFTimeInterval)duration {[self addCompletedHandler:^(id<MTLCommandBuffer>){if([drawable respondsToSelector:@selector(presentAfterMinimumDuration:)])[drawable presentAfterMinimumDuration:duration];else [drawable present];}];}
- (void)enqueue {
 if(self.committed)return;
 self.enqueued=YES;
 [self.queue enqueueBuffer:self];
}
- (void)event:(id<MTLEvent>)event value:(uint64_t)value signal:(bool)signal {
 if(![(id)event isKindOfClass:[NBEvent class]]){[self refuse:@"foreign event"];return;}
 if(self.committed){[self refuse:@"event encoded after commit"];return;}
 NmbEvent *handle=[(NBEvent *)event handle];
 if(!(signal?nmb_command_buffer_signal_event(_handle,handle,value):nmb_command_buffer_wait_event(_handle,handle,value)))
  [self refuse:[NSString stringWithFormat:@"%s: %@",signal?"encodeSignalEvent":"encodeWaitForEvent",lastError()]];
}
- (void)encodeSignalEvent:(id<MTLEvent>)event value:(uint64_t)value {[self event:event value:value signal:true];}
- (void)encodeWaitForEvent:(id<MTLEvent>)event value:(uint64_t)value {[self event:event value:value signal:false];}
// The runtime has submitted the work. Deliver scheduling without waiting for GPU completion.
- (void)didSchedule {
 {
  const uint64_t took=nowUs()-self.committedUs;
  std::lock_guard<std::mutex> lock(gCommitLock);
  CommitRecord &r=gCommitRing[self.commitIndex%32];
  if(r.index==self.commitIndex)r.scheduledUs=took;
 }
 NSArray *handlers;
 @synchronized(self){
  _schedulingDelivered=YES;handlers=[_scheduledHandlers copy];[_scheduledHandlers removeAllObjects];
 }
 void (^run)(void)=^{
  for(MTLCommandBufferHandler block in handlers)block((id<MTLCommandBuffer>)self);
  dispatch_group_leave(self->_schedulingHandlers);
 };
 // Run on the runtime's scheduled-handler thread, preserving its ordering and own-wait
 // deadlock checks. The queue's completionQueue routes completed handlers only.
 run();
 NBQueue *queue=self.queue;
 dispatch_async(dispatch_get_global_queue(QOS_CLASS_DEFAULT,0),^{[queue bufferDidScheduleOrFinish:self];});
}
// After completion (or a refusal): invalidate the CPU's view of imported surfaces, then completed handlers, once.
- (void)finish {
 flushSurfaces(_surfaces);
 // Actual GPU completion (or a local refusal that never submitted) is the
 // release point. A retained completed command must not pin every old frame.
 @synchronized(self){[_surfaces removeAllObjects];[_resourceOwners removeAllObjects];}   // waitForResource copies the owners under the same lock
 @synchronized(gInFlight){[gInFlight removeObject:self];}
 NSArray *completedHandlers;
 @synchronized(self){
  // A frontend refusal or a failed submission never scheduled. Unblock its waiter without inventing a scheduled event.
  if(!_schedulingDelivered){_schedulingDelivered=YES;[_scheduledHandlers removeAllObjects];dispatch_group_leave(_schedulingHandlers);}
  completedHandlers=[_completedHandlers copy];[_completedHandlers removeAllObjects];
 }
 void (^run)(void)=^{
  for(MTLCommandBufferHandler block in completedHandlers)block((id<MTLCommandBuffer>)self);
  dispatch_group_leave(self->_handlers);
 };
 dispatch_queue_t queue=_queue.completionQueue;
 if(queue)dispatch_async(queue,run);else run();
 NBQueue *orderQueue=self.queue;
 dispatch_async(dispatch_get_global_queue(QOS_CLASS_DEFAULT,0),^{[orderQueue bufferDidScheduleOrFinish:self];});
}
- (void)commit {
 if(self.committed){NBLOG(@"native-metal: commit twice");return;}
 self.committed=YES;
 self.committedUs=nowUs();
 commitCpu=threadCpuUs();commitTid=threadIdLow();sampleWindowClose();nbPerfHeartbeatStart();nbMemoryPressureStart();nbMPSMatrixLibraryBridgeStart();
 {
  std::lock_guard<std::mutex> lock(gCommitLock);
  // Assign once under the same lock as publication. A concurrent commit cannot reuse this index.
  const uint32_t index=(uint32_t)(gCommits.fetch_add(1)+1);self.commitIndex=index;
  CommitRecord &r=gCommitRing[index%32];
  r={};r.index=index;r.committedUs=self.committedUs;r.ageUs=self.committedUs-createdUs;r.work=encodedWork;
 }
 // Track from commit, not submission (see waitForResource): a buffer held behind an
 // enqueued predecessor is already committed work a resource wait must see. Submission
 // re-adds it, which the set absorbs; finish removes it at real completion.
 @synchronized(gInFlight){[gInFlight addObject:self];}
 // A queue keeps command buffers in enqueue/commit order: submission waits for every buffer ahead.
 [self.queue commitBuffer:self];
}
// Submission to the runtime once the queue has reached this buffer. Completion owns the retained reference; the
// runtime orders the non-owning scheduled callback before it.
- (void)submitNow {
 if(self.submitted)return;
 NSCondition *cond=self.queue.orderCondition;
 [cond lock];self.submitted=YES;[cond broadcast];[cond unlock];
 dispatch_group_enter(_handlers);
 dispatch_group_enter(_schedulingHandlers);
 @synchronized(gInFlight){[gInFlight addObject:self];}
 if(!self.encodeFailure) {
  {NSSet *owners;@synchronized(self){owners=[_resourceOwners copy];}flushBoundBuffers(owners);}
  flushSurfaces(_surfaces);
  void *context=(__bridge_retained void *)self;
  if(nmb_command_buffer_on_completed(_handle,completed,context) &&
     nmb_command_buffer_on_scheduled(_handle,scheduled,context) && nmb_command_buffer_commit(_handle)) {[self fireEarly];return;}
  (void)CFBridgingRelease(context);   // refused registration/commit cannot call the registered handlers
  [self refuse:[@"commit: " stringByAppendingString:lastError()]];
 }
 self.failedLocally=YES;gCommitFailures++;
 dispatch_async(dispatch_get_global_queue(QOS_CLASS_DEFAULT,0),^{[self finish];});
}
- (void)fireEarly {
 if(!earlyEligible || encodedWork.passes==0 || !earlyOn())return;
 NSArray *handlers;
 @synchronized(self){handlers=[_completedHandlers copy];[_completedHandlers removeAllObjects];}
 if(!handlers.count)return;
 dispatch_queue_t queue=_queue.completionQueue?:dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE,0);
 dispatch_async(queue,^{for(MTLCommandBufferHandler block in handlers)block((id<MTLCommandBuffer>)self);});
}
- (void)waitUntilCompleted {
 if(!self.committed)return;
 [self.queue waitForSubmission:self];
 const uint64_t began=nowUs();
 if(!self.failedLocally)nmb_command_buffer_wait(_handle,0);
 const uint32_t cpuStart=threadCpuUs();
 dispatch_group_wait(_handlers,DISPATCH_TIME_FOREVER);
 {
  TraceRec rec={};rec.type=2;rec.t0=began;rec.t1=nowUs();rec.tid=threadIdLow();rec.a=(uint32_t)(uintptr_t)__builtin_return_address(0);
  rec.cpu0=cpuStart;rec.cpu1=threadCpuUs();traceNote(rec.tid);tracePush(rec);
 }
 noteWaitCaller((uint64_t)__builtin_return_address(0)&0xfffffffffull,(uint64_t)__builtin_return_address(0),nowUs()-began);
 gTimeWaitCompleted.add(began);
}
- (void)waitUntilScheduled {
 if(!self.committed)return;
 [self.queue waitForSubmission:self];
 const uint64_t began=nowUs();
 if(!self.failedLocally && !nmb_command_buffer_wait_scheduled(_handle)){
  NBLOG(@"native-metal: waitUntilScheduled refused: %@",lastError());return;
 }
 const uint32_t cpuStart=threadCpuUs();
 dispatch_group_wait(_schedulingHandlers,DISPATCH_TIME_FOREVER);
 {
  TraceRec rec={};rec.type=3;rec.t0=began;rec.t1=nowUs();rec.tid=threadIdLow();rec.a=(uint32_t)(uintptr_t)__builtin_return_address(0);
  rec.cpu0=cpuStart;rec.cpu1=threadCpuUs();traceNote(rec.tid);tracePush(rec);
 }
 gTimeWaitScheduled.add(began);
}
@end
// The scanout client: before it copies an offered frame, the GPU work committed up to then must be done.
extern "C" void NBWaitInFlight(uint64_t beforeUs) {
 if(!earlyOn())return;
 NSArray *pending;@synchronized(gInFlight){pending=gInFlight.allObjects;}
 for(NBCommandBuffer *commandBuffer in pending)
  if(commandBuffer.committed && commandBuffer.submitted && !commandBuffer.failedLocally && commandBuffer.committedUs<=beforeUs)nmb_command_buffer_wait(commandBuffer.handle,0);
}
static void scheduled(void *context) {[(__bridge NBCommandBuffer *)context didSchedule];}
// The runtime's completion: the command buffer's own reference, taken at commit, is given back here.
static void completed(void *context) {
 gCompleted++;
 NBCommandBuffer *commandBuffer=(__bridge_transfer NBCommandBuffer *)context;
 {
  const uint64_t took=nowUs()-commandBuffer.committedUs;
  gTimeEncodeToCommit.count++;gTimeEncodeToCommit.total+=took;
  uint64_t seen=gTimeEncodeToCommit.slowest.load();while(took>seen && !gTimeEncodeToCommit.slowest.compare_exchange_weak(seen,took)){}
  std::lock_guard<std::mutex> lock(gCommitLock);
  CommitRecord &r=gCommitRing[commandBuffer.commitIndex%32];
  if(r.index==commandBuffer.commitIndex) {
   r.callbackUs=took;
   {
    traceStartWriter();traceNote(commandBuffer->createTid);
    if(commandBuffer->commitTid!=commandBuffer->createTid)traceNote(commandBuffer->commitTid);
    TraceRec rec={};rec.type=1;rec.idx=r.index;rec.t0=commandBuffer->createdUs;rec.t1=r.committedUs;rec.t2=r.scheduledUs>=0?r.committedUs+(uint64_t)r.scheduledUs:0;
    rec.t3=r.committedUs+took;rec.a=r.work.passes;rec.b=r.work.draws;rec.c=(uint32_t)(r.work.pixels>>10);rec.d=r.work.blits;
    rec.tid=commandBuffer->createTid;rec.cpu0=commandBuffer->createCpu;rec.cpu1=commandBuffer->commitCpu;rec.tid2=commandBuffer->commitTid;
    tracePush(rec);
   }
   if(r.work.passes>0 && r.work.pixels>0) {
    FrameAttribution &a=gAttribution;
    const uint64_t interval=a.prevCommitUs?r.committedUs-a.prevCommitUs:0;
    if(interval && interval<200000) {
     FrameAttribution::Bin &b=a.bins[interval<11000?0:interval<16700?1:interval<33000?2:3];
     b.n++;b.sumI+=interval;b.sumPg+=a.prevCtcUs;b.sumEnc+=r.ageUs;b.sumKpx+=a.prevKpx;
     b.sumRes+=(int64_t)interval-(int64_t)a.prevCtcUs-(int64_t)r.ageUs;
     if(a.prevKpx>30000)b.heavy++;
    }
    a.prevCommitUs=r.committedUs;a.prevCtcUs=took;a.prevKpx=r.work.pixels>>10;
   }
  }
 }
 [commandBuffer finish];
}

@implementation NBQueue
- (void)insertDebugCaptureBoundary {}
- (instancetype)init {if((self=[super init])){_orderedBuffers=[NSMutableArray array];_orderCondition=[NSCondition new];}return self;}
- (void)dealloc {nmb_queue_release(_handle);}
- (void)enqueueBuffer:(NBCommandBuffer *)buffer {
 NSCondition *cond=_orderCondition;
 [cond lock];
 if(![_orderedBuffers containsObject:buffer])[_orderedBuffers addObject:buffer];
 [cond broadcast];
 [cond unlock];
}
- (void)commitBuffer:(NBCommandBuffer *)buffer {
 NSCondition *cond=_orderCondition;
 NBCommandBuffer *ready=nil;
 [cond lock];
 if(![_orderedBuffers containsObject:buffer])[_orderedBuffers addObject:buffer];
 // Submit now when nothing unsubmitted is ahead: the runtime preserves commit order on the queue. A buffer behind
 // an enqueued buffer that has not been committed waits; it is submitted when that earlier one is scheduled.
 if(_orderedBuffers[0]==buffer) {
  [_orderedBuffers removeObjectAtIndex:0];
  ready=buffer;
 }
 [cond broadcast];
 [cond unlock];
 if(ready)[ready submitNow];
}
- (void)bufferDidScheduleOrFinish:(NBCommandBuffer *)buffer {
 NSCondition *cond=_orderCondition;
 NBCommandBuffer *next=nil;
 [cond lock];
 [_orderedBuffers removeObject:buffer];
 if(_orderedBuffers.count) {
  NBCommandBuffer *head=_orderedBuffers[0];
  if(head.committed && !head.submitted) {
   [_orderedBuffers removeObjectAtIndex:0];
   next=head;
  }
 }
 [cond broadcast];
 [cond unlock];
 if(next)[next submitNow];
}
- (void)waitForSubmission:(NBCommandBuffer *)buffer {
 NSCondition *cond=_orderCondition;
 [cond lock];
 while(!buffer.submitted && !buffer.failedLocally)[cond wait];
 [cond unlock];
}
- (id<MTLCommandBuffer>)commandBuffer {
 NmbCommandBuffer *handle=nmb_command_buffer_new(_handle);
 if(!handle){NBLOG(@"native-metal: commandBuffer refused: %@",lastError());return nil;}
 NBCommandBuffer *commandBuffer=[NBCommandBuffer new];commandBuffer.handle=handle;commandBuffer.queue=self;return (id<MTLCommandBuffer>)commandBuffer;
}
- (id<MTLCommandBuffer>)commandBufferWithUnretainedReferences {return [self commandBuffer];}
- (void)setSubmissionQueue:(dispatch_queue_t)queue {(void)queue;}   // submission happens on the caller's thread here
// setCompletionQueue: is the property's setter.
// GPU priorities are not applied (one hardware queue): reported as not applied.
- (BOOL)setGPUPriority:(NSUInteger)priority {(void)priority;return NO;}
- (BOOL)setBackgroundGPUPriority:(NSUInteger)priority {(void)priority;return NO;}
// What a new Metal queue reports (MTLIOAccelCommandQueue: normal 1, background 3). RenderBox and Core Image read both before any frame.
- (NSUInteger)getGPUPriority {return 1;}
- (NSUInteger)getBackgroundGPUPriority {return 3;}
- (id<MTLCommandBuffer>)commandBufferWithDescriptor:(MTLCommandBufferDescriptor *)d {(void)d;return [self commandBuffer];}
@end

// ---- the device ----
template <typename T> static T failWith(NSError **error,NSString *what,T value) {
 noteProblem([NSString stringWithFormat:@"%@: %@",what,lastError()]);
 if(error)*error=nbError([NSString stringWithFormat:@"%@: %@",what,lastError()]);
 return value;
}
// Which of QuartzCore's paths asked for a pipeline (int-153: every one was made synchronously on its render thread and no generic pipeline
// was ever asked for): its return addresses as offsets from its image header (header 0x189429000 in the 21H461 cache, so offset +
// 0x189429000 is the address in that image's disassembly), the global feature flags it ORs into every context's flags, and its
// CA_DISABLE_GENERIC_SHADERS, CA_FORCE_GENERIC_SHADERS and CA_DISABLE_PRECOMPILED_PIPELINES debug options (ca_debug_options +0x55..0x57,
// read only where dladdr places that address in QuartzCore).
static std::string quartzCoreCallers() {
 void *frames[24];const int n=backtrace(frames,24);
 std::string out="qc";char item[32];unsigned kept=0;uintptr_t header=0;
 for(int i=0;i<n && kept<8;i++) {
  Dl_info info{};
  if(!dladdr(frames[i],&info) || !info.dli_fname || !strstr(info.dli_fname,"/QuartzCore"))continue;
  header=(uintptr_t)info.dli_fbase;
  snprintf(item,sizeof item," %lx",(unsigned long)((uintptr_t)frames[i]-header));out+=item;++kept;
 }
 // The context's own flags (int-154: the draws never took the generic path, which only bit 18 of MetalContext +0x1a0 or the debug byte
 // can cause, and the debug byte was 0). MetalContext::create_pipeline_state (header +0x143000) saves its caller's x19 at fp-8, and its
 // caller MetalContext::draw keeps `this` in x19: the frame record whose return address is +0x143214 links to that frame. Read with
 // vm_read so a different stack layout reports ctx=? instead of faulting.
 if(header) {
  uintptr_t fp=(uintptr_t)__builtin_frame_address(0),ctx=0;
  for(unsigned depth=0;fp && depth<24;++depth) {
   uintptr_t record[2]={};vm_size_t got=0;
   if(vm_read_overwrite(mach_task_self(),fp,sizeof record,(vm_address_t)record,&got)!=KERN_SUCCESS || got!=sizeof record)break;
   if(record[1]-header==0x143214) {
    uintptr_t saved=0;
    if(record[0] && vm_read_overwrite(mach_task_self(),record[0]-8,sizeof saved,(vm_address_t)&saved,&got)==KERN_SUCCESS)ctx=saved;
    break;
   }
   if(record[0]<=fp)break;
   fp=record[0];
  }
  uint32_t flags[2]={};vm_size_t got=0;
  if(ctx && vm_read_overwrite(mach_task_self(),ctx+0x1a0,4,(vm_address_t)&flags[0],&got)==KERN_SUCCESS &&
     vm_read_overwrite(mach_task_self(),ctx+0xb3c,4,(vm_address_t)&flags[1],&got)==KERN_SUCCESS) {
   snprintf(item,sizeof item," ctx=%x/%x",flags[0],flags[1]);out+=item;
  } else out+=" ctx=?";
 }
 static auto global=(uint32_t (*)(void))dlsym(RTLD_DEFAULT,"CARenderGetGlobalFeatureFlags");
 snprintf(item,sizeof item," global=%x",global?global():0xffffffffu);out+=item;
 if(header) {
  const uintptr_t options=header+(0x1f491b3c5ull-0x189429000ull);
  Dl_info info{};
  if(dladdr((void *)options,&info) && info.dli_fname && strstr(info.dli_fname,"/QuartzCore") && (uintptr_t)info.dli_fbase==header) {
   const volatile uint8_t *b=(const volatile uint8_t *)options;
   snprintf(item,sizeof item," dbg=%u%u%u",b[0],b[1],b[2]);out+=item;
  } else out+=" dbg=?";
 }
 return out;
}
// What a creation cost beyond its wall time (int-156: a translation the host does in 6 ms took 665 ms on the tablet, whose single core is
// as fast): this thread's CPU time (user and system, microseconds) and the task's page faults, page-ins and context switches. A creation
// whose CPU time is near its wall time computed; one whose faults are many paid the 4 KiB fault path; one far below it waited.
struct NBCost {
 uint64_t user=0,system=0;int64_t faults=0,pageins=0,switches=0;
 static NBCost now() {
  NBCost c;thread_basic_info_data_t t{};mach_msg_type_number_t n=THREAD_BASIC_INFO_COUNT;mach_port_t self=mach_thread_self();
  if(thread_info(self,THREAD_BASIC_INFO,(thread_info_t)&t,&n)==KERN_SUCCESS) {
   c.user=(uint64_t)t.user_time.seconds*1000000+t.user_time.microseconds;c.system=(uint64_t)t.system_time.seconds*1000000+t.system_time.microseconds;
  }
  mach_port_deallocate(mach_task_self(),self);
  task_events_info_data_t e{};n=TASK_EVENTS_INFO_COUNT;
  if(task_info(mach_task_self(),TASK_EVENTS_INFO,(task_info_t)&e,&n)==KERN_SUCCESS){c.faults=e.faults;c.pageins=e.pageins;c.switches=e.csw;}
  return c;
 }
 std::string since(const NBCost &b) const {
  char text[128];snprintf(text,sizeof text," cpu=%llu sys=%llu flt=%lld pin=%lld csw=%lld",(unsigned long long)(user+system-b.user-b.system),
      (unsigned long long)(system-b.system),(long long)(faults-b.faults),(long long)(pageins-b.pageins),(long long)(switches-b.switches));
  return text;
 }
};
// One census line per distinct pipeline creation ask (label, functions, attachments, outcome), to
// the serial log and the journal, capped per process. Creation success used to be journal-only and
// refusal serial-only, so a framework whose pipeline stayed nil (SceneKit on glmetal9: nil draws,
// callers all SceneKit, no refusal line) could not be separated into never-asked, asked-and-refused
// or asked-and-made-but-discarded from the serial capture alone. Now the ask itself is named, with
// its caller, whichever way it ends.
static NSString *nbFunctionName(id function) {
 if([function isKindOfClass:[NBFunction class]])return [(NBFunction *)function name]?:@"?";
 // A foreign function (SceneKit's _MTLFunctionInternal on glmetal10) still names itself: the
 // census said only its class, which hid which shader the made pipeline carried.
 if(function && [function respondsToSelector:@selector(name)]) {
  NSString *name=[function name];
  if(name.length)return name;
 }
 return function?NSStringFromClass([function class]):@"nil";
}
// What FastSingle declares, from the printable metadata strings of its own carried
// module: argument names and types are plain strings in AIR bitcode. This names what
// the shader expects without inventing reflection the bridge does not expose; the
// indices still have to come from real reflection, which options=3 asks for and this
// frontend answers nil. Bounded and once per function.
static void nbProbeFastSingleFunction(id function,const char *stage,uint64_t options,bool reflectionRequested) {
 nbNoteJetActivity(nbFirstForeignCaller());
 if(![function isKindOfClass:[NBFunction class]])return;
 NBFunction *f=(NBFunction *)function;
 if(![f.name containsString:@"FastSingle"])return;
 if(!nbCensusOnce([NSString stringWithFormat:@"FastSingle module %@",f.name]))return;
 NSUInteger offset=0,length=0;
 const uint8_t *bytes=(const uint8_t *)f.libraryDataBytes.bytes;
 NSUInteger moduleLength=f.libraryDataBytes.length;
 if([f nb_moduleOffset:&offset length:&length] && length && offset+length<=moduleLength) {
  bytes+=offset;moduleLength=length;
 }
 nbCensusLog([NSString stringWithFormat:
     @"native-metal: jet probe pipeline %s %@ options%llu reflection%@ module %lu of %@ %lu bytes vertexAttributes%lu stageInput%lu constants%lu caller %@",
     stage,f.name,(unsigned long long)options,reflectionRequested?@"requested":@"not-requested",
     (unsigned long)moduleLength,f.libraryDataKind?:@"none",(unsigned long)f.libraryDataBytes.length,
     (unsigned long)[f vertexAttributes].count,(unsigned long)[f stageInputAttributes].count,
     (unsigned long)[f functionConstantsDictionary].count,nbFirstForeignCaller()]);
 NSMutableArray<NSString *> *strings=[NSMutableArray array];
 NSMutableSet<NSString *> *seen=[NSMutableSet set];
 for(NSUInteger i=0;i<moduleLength && strings.count<160;) {
  if(bytes[i]<32 || bytes[i]>126){i++;continue;}
  NSUInteger j=i;while(j<moduleLength && bytes[j]>=32 && bytes[j]<=126)j++;
  if(j-i>=3 && j-i<=64) {
   NSString *raw=[[NSString alloc] initWithBytes:bytes+i length:j-i encoding:NSASCIIStringEncoding];
   NSString *lower=raw.lowercaseString;
   BOOL interesting=[lower containsString:@"air."] || [lower containsString:@"buffer"] ||
       [lower containsString:@"texture"] || [lower containsString:@"sampler"] ||
       [lower containsString:@"position"] || [lower containsString:@"color"] ||
       [lower containsString:@"texcoord"] || [lower containsString:@"vertex"] ||
       [lower containsString:@"fragment"] || [lower containsString:@"fastsingle"] ||
       [lower containsString:@"uniform"] || [lower containsString:@"matrix"] ||
       [lower containsString:@"transform"] || [lower containsString:@"sprite"];
   if(interesting && ![seen containsObject:raw]){[seen addObject:raw];[strings addObject:raw];}
  }
  i=j;
 }
 for(NSUInteger base=0;base<strings.count;base+=20) {
  NSUInteger count=MIN((NSUInteger)20,strings.count-base);
  nbCensusLog([NSString stringWithFormat:@"native-metal: jet probe module %@ strings %lu-%lu [%@]",
      f.name,(unsigned long)base,(unsigned long)(base+count),
      [[strings subarrayWithRange:NSMakeRange(base,count)] componentsJoinedByString:@" | "]]);
 }
 if(!strings.count)nbCensusLog([NSString stringWithFormat:
     @"native-metal: jet probe module %@ strings none interesting",f.name]);
}
static void censusRenderPipeline(MTLRenderPipelineDescriptor *d,bool ok,NSString *refused) {
 static std::atomic<unsigned> lines;
 NSString *key=[NSString stringWithFormat:@"pipeline %@ %@ %@ %lu %lu %lu %lu %d",d.label?:@"-",
     nbFunctionName(d.vertexFunction),nbFunctionName(d.fragmentFunction),
     (unsigned long)d.rasterSampleCount,(unsigned long)d.colorAttachments[0].pixelFormat,
     (unsigned long)d.depthAttachmentPixelFormat,(unsigned long)d.stencilAttachmentPixelFormat,(int)ok];
 if(!nbCensusOnce(key))return;
 if(lines.fetch_add(1)>=512){if(nbCensusOnce(@"render pipeline census cap"))
  nbCensusLog(@"native-metal: render pipeline census cap reached, later creations suppressed");return;}
 nbCensusLog([NSString stringWithFormat:
     @"native-metal: render pipeline %@ label=%@ v=%@ f=%@ samples=%lu color0=%lu depth=%lu stencil=%lu caller %@%@",
     ok?@"made":@"refused",d.label?:@"-",nbFunctionName(d.vertexFunction),nbFunctionName(d.fragmentFunction),
     (unsigned long)d.rasterSampleCount,(unsigned long)d.colorAttachments[0].pixelFormat,
     (unsigned long)d.depthAttachmentPixelFormat,(unsigned long)d.stencilAttachmentPixelFormat,
     nbFirstForeignCaller(),refused?[NSString stringWithFormat:@" reason=%@",refused]:@""]);
}
static void censusComputePipeline(NSString *label,id function,bool ok,NSString *refused) {
 static std::atomic<unsigned> lines;
 NSString *key=[NSString stringWithFormat:@"compute pipeline %@ %@ %d",label?:@"-",nbFunctionName(function),(int)ok];
 if(!nbCensusOnce(key))return;
 if(lines.fetch_add(1)>=512){if(nbCensusOnce(@"compute pipeline census cap"))
  nbCensusLog(@"native-metal: compute pipeline census cap reached, later creations suppressed");return;}
 nbCensusLog([NSString stringWithFormat:@"native-metal: compute pipeline %@ label=%@ f=%@ caller %@%@",
     ok?@"made":@"refused",label?:@"-",nbFunctionName(function),nbFirstForeignCaller(),
     refused?[NSString stringWithFormat:@" reason=%@",refused]:@""]);
}

// The asynchronous forms, timed from ask to completion delivery, once per kind/label/outcome. A
// completion that lands after the caller's window (SceneKit's one second, a snapshot) is the async
// hypothesis for a nil pipeline; the elapsed time and the asking caller are what separate it from
// never asking. In the copy that compiles inline the elapsed time is the compile itself.
static void censusAsyncPipeline(const char *kind,NSString *label,bool ok,uint64_t elapsedUs,NSString *caller) {
 NSString *key=[NSString stringWithFormat:@"async %s %@ %d",kind,label?:@"-",(int)ok];
 if(!nbCensusOnce(key))return;
 nbCensusLog([NSString stringWithFormat:
     @"native-metal: async %s pipeline %@ label=%@ elapsed=%llu ms caller %@",
     kind,ok?@"made":@"refused",label?:@"-",(unsigned long long)(elapsedUs/1000),caller]);
}
// One journal line of a render pipeline creation begun at `began` (microseconds), `refused` its refusal or null. The label is the
// caller's name for the pipeline (QuartzCore's: its spec's encoded name).
static void journalRenderPipeline(MTLRenderPipelineDescriptor *d,uint64_t began,const char *refused,const std::string &cost) {
 if(gJournalPath.empty())return;
 const uint64_t ended=nowUs();uint64_t tid=0;pthread_threadid_np(nullptr,&tid);
 char head[256];
 snprintf(head,sizeof head,"R t=%llu tid=%llu main=%d us=%llu ok=%d samples=%lu topo=%lu ds=%lu/%lu",(unsigned long long)((began-gJournalBegan)/1000),
     (unsigned long long)tid,pthread_main_np(),(unsigned long long)(ended-began),refused?0:1,(unsigned long)d.rasterSampleCount,
     (unsigned long)d.inputPrimitiveTopology,(unsigned long)d.depthAttachmentPixelFormat,(unsigned long)d.stencilAttachmentPixelFormat);
 std::string line=head;
 line+=cost;
 line+=" label=";line+=d.label.length?d.label.UTF8String:"-";
 for(unsigned i=0;i<8;i++) {
  MTLRenderPipelineColorAttachmentDescriptor *a=d.colorAttachments[i];if(a.pixelFormat==MTLPixelFormatInvalid)continue;
  snprintf(head,sizeof head," c%u=%lu:%lu:%d:%lu:%lu:%lu:%lu:%lu:%lu",i,(unsigned long)a.pixelFormat,(unsigned long)a.writeMask,(int)a.blendingEnabled,
      (unsigned long)a.sourceRGBBlendFactor,(unsigned long)a.destinationRGBBlendFactor,(unsigned long)a.rgbBlendOperation,(unsigned long)a.sourceAlphaBlendFactor,
      (unsigned long)a.destinationAlphaBlendFactor,(unsigned long)a.alphaBlendOperation);
  line+=head;
 }
 if(MTLVertexDescriptor *v=d.vertexDescriptor)for(unsigned i=0;i<31;i++) {
  MTLVertexAttributeDescriptor *a=v.attributes[i];if(a.format==MTLVertexFormatInvalid)continue;
  MTLVertexBufferLayoutDescriptor *l=v.layouts[a.bufferIndex<31?a.bufferIndex:0];
  snprintf(head,sizeof head," a%u=%lu:%lu:%lu:%lu:%lu:%lu",i,(unsigned long)a.format,(unsigned long)a.offset,(unsigned long)a.bufferIndex,(unsigned long)l.stride,
      (unsigned long)l.stepFunction,(unsigned long)l.stepRate);
  line+=head;
 }
 NBFunction *vf=[(id)d.vertexFunction isKindOfClass:[NBFunction class]]?(NBFunction *)d.vertexFunction:nil;
 NBFunction *ff=[(id)d.fragmentFunction isKindOfClass:[NBFunction class]]?(NBFunction *)d.fragmentFunction:nil;
 line+=" | v ";line+=vf?vf.name.UTF8String:"-";line+=" ";line+=vf?vf.constantsText:"";
 line+=" | f ";line+=ff?ff.name.UTF8String:"-";line+=" ";line+=ff?ff.constantsText:"";
 if(refused){line+=" | refused ";line+=refused;}
 line+=" | ";line+=quartzCoreCallers();
 for(char &c:line)if(c=='\n')c=' ';
 journal(line);
}
// A render pipeline descriptor in the bridge's form; false, with the error, for a function that cannot be made ours.
static bool renderDescriptor(MTLRenderPipelineDescriptor *d,NmbRenderPipelineDescriptor *p,std::vector<id> &keep,NSError **error) {
 // Fields the bridge descriptor has no room for (alpha-to-coverage/one, linked functions,
 // amplification, indirect command buffers, shader validation, tessellation): named once when
 // non-default, because a pipeline made without them can draw wrong pixels -- the sRGB/MSAA
 // defect and the intermittent text atlas are both consistent with state lost here, and only
 // this census ties a session's wrong pass to the field it carried.
 if(d){NSMutableString *dropped=[NSMutableString string];
  const struct {const char *key;const char *name;uint64_t plain;} fields[]={
   {"alphaToCoverageEnabled","alphaToCoverage",0},{"alphaToOneEnabled","alphaToOne",0},
   {"maxVertexAmplificationCount","maxVertexAmplificationCount",1},
   {"supportIndirectCommandBuffers","supportIndirectCommandBuffers",0},
   {"shaderValidation","shaderValidation",0},
   {"tessellationPartitionMode","tessellationPartitionMode",0},
   {"maxTessellationFactor","maxTessellationFactor",0}};
  for(auto &f:fields){const uint64_t v=nbDroppedField(d,f.key);
   if(v!=f.plain)[dropped appendFormat:@"%s=%llu ",f.name,(unsigned long long)v];}
  const uint64_t linked=nbDroppedLinkedCount(d,"vertexLinkedFunctions")+nbDroppedLinkedCount(d,"fragmentLinkedFunctions");
  if(linked)[dropped appendFormat:@"linkedFunctions=%llu ",(unsigned long long)linked];
  nbCensusDropped(@"render pipeline",dropped);}
 NBFunction *vertex=nbFunctionFrom(d?d.vertexFunction:nil,keep,error);
 if(!vertex)return false;
 NBFunction *fragment=nil;
 if(d.fragmentFunction){fragment=nbFunctionFrom(d.fragmentFunction,keep,error);if(!fragment)return false;}
 p->vertex=[vertex handle];p->fragment=fragment?[fragment handle]:nullptr;
 for(unsigned i=0;i<8;i++) {
  MTLRenderPipelineColorAttachmentDescriptor *a=d.colorAttachments[i];
  p->colors[i]={(uint64_t)a.pixelFormat,(uint64_t)a.writeMask,(uint64_t)a.blendingEnabled,(uint64_t)a.sourceRGBBlendFactor,(uint64_t)a.destinationRGBBlendFactor,
      (uint64_t)a.rgbBlendOperation,(uint64_t)a.sourceAlphaBlendFactor,(uint64_t)a.destinationAlphaBlendFactor,(uint64_t)a.alphaBlendOperation};
 }
 p->depth_format=d.depthAttachmentPixelFormat;p->stencil_format=d.stencilAttachmentPixelFormat;p->samples=d.rasterSampleCount;
 p->topology=d.inputPrimitiveTopology;p->rasterization=d.rasterizationEnabled;
 if(MTLVertexDescriptor *v=d.vertexDescriptor) {
  for(unsigned i=0;i<31;i++) {
   MTLVertexAttributeDescriptor *a=v.attributes[i];if(a.format==MTLVertexFormatInvalid)continue;
   p->vertex_inputs=1;p->attributes[i]={(uint64_t)a.format,a.offset,a.bufferIndex};
   if(a.bufferIndex<31){MTLVertexBufferLayoutDescriptor *l=v.layouts[a.bufferIndex];p->layouts[a.bufferIndex]={l.stride,(uint64_t)l.stepFunction,l.stepRate};}
  }
 }
 return true;
}

// ---- heaps ----
// Metal heaps over the runtime's: an automatic heap places each resource, a placement heap takes an offset. Resources made from one keep it
// alive (their `heap`); a heap's resources share its storage mode, CPU cache mode and (here) hazard tracking mode.
@interface NBHeap : NBObject <MTLHeap>
@property(nonatomic) NmbHeap *handle;
@property(nonatomic) MTLResourceOptions options;
@property(nonatomic) MTLHeapType heapType;
@end
@implementation NBHeap
- (void)dealloc {nmb_heap_release(_handle);}
- (NSUInteger)size {return nmb_heap_size(_handle);}
- (NSUInteger)usedSize {return nmb_heap_used_size(_handle);}
- (NSUInteger)currentAllocatedSize {return nmb_heap_allocated_size(_handle);}
- (NSUInteger)maxAvailableSizeWithAlignment:(NSUInteger)alignment {return nmb_heap_max_available_size(_handle,alignment);}
- (MTLResourceOptions)resourceOptions {return _options;}
- (MTLStorageMode)storageMode {return (MTLStorageMode)((_options&MTLResourceStorageModeMask)>>MTLResourceStorageModeShift);}
- (MTLCPUCacheMode)cpuCacheMode {return (MTLCPUCacheMode)((_options&MTLResourceCPUCacheModeMask)>>MTLResourceCPUCacheModeShift);}
- (MTLHazardTrackingMode)hazardTrackingMode {return (MTLHazardTrackingMode)((_options&MTLResourceHazardTrackingModeMask)>>MTLResourceHazardTrackingModeShift);}
- (MTLHeapType)type {return _heapType;}
- (uint64_t)protectionOptions {return 0;}
- (MTLPurgeableState)setPurgeableState:(MTLPurgeableState)state {
 const uint64_t answer=nmb_heap_set_purgeable_state(_handle,state);
 if(!answer)NBLOG(@"native-metal: heap setPurgeableState refused: %@",lastError());
 return (MTLPurgeableState)answer;
}
- (id<MTLBuffer>)bufferWithLength:(NSUInteger)length options:(MTLResourceOptions)options offset:(uint64_t)offset {
 NmbBuffer *handle=nmb_heap_new_buffer(_handle,length,options,offset);
 if(!handle){NBLOG(@"native-metal: heap buffer refused: %@",lastError());return nil;}
 NBBuffer *buffer=[NBBuffer new];buffer.handle=handle;buffer.options=options;buffer.parentHeap=(id<MTLHeap>)self;
 buffer.heapOffset=offset==UINT64_MAX?0:offset;return (id<MTLBuffer>)buffer;
}
- (id<MTLBuffer>)newBufferWithLength:(NSUInteger)length options:(MTLResourceOptions)options {return [self bufferWithLength:length options:options offset:UINT64_MAX];}
- (id<MTLBuffer>)newBufferWithLength:(NSUInteger)length options:(MTLResourceOptions)options offset:(NSUInteger)offset {
 return [self bufferWithLength:length options:options offset:offset];
}
- (id<MTLTexture>)textureWithDescriptor:(MTLTextureDescriptor *)d offset:(uint64_t)offset {
 NmbTextureDescriptor descriptor;if(!textureDescriptor(d,&descriptor))return nil;
 NmbTexture *handle=nmb_heap_new_texture(_handle,&descriptor,offset);
 if(!handle){NBLOG(@"native-metal: heap texture refused: %@",lastError());return nil;}
 NBTexture *texture=[NBTexture new];texture.handle=handle;nmb_texture_describe(handle,&descriptor);texture.descriptor=descriptor;
 texture.parentHeap=(id<MTLHeap>)self;texture.heapOffset=offset==UINT64_MAX?0:offset;return (id<MTLTexture>)texture;
}
- (id<MTLTexture>)newTextureWithDescriptor:(MTLTextureDescriptor *)d {return [self textureWithDescriptor:d offset:UINT64_MAX];}
- (id<MTLTexture>)newTextureWithDescriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)offset {return [self textureWithDescriptor:d offset:offset];}
@end
// Apple's SPI resource groups name resources for cache hints (encodeCacheHintTag:/Finalize:); a group only keeps its resources alive.
@interface NBResourceGroup : NBObject
@property(nonatomic,strong) NSArray *resources;
@end
@implementation NBResourceGroup
@end

// Creation and archive population must use the same complete supported descriptor.
// The handles of a linked-function list, false if its AIR cannot be made a function of ours.
static bool linkedHandles(NSArray<id<MTLFunction>> *functions,std::vector<NmbFunction *> &out,std::vector<id> &keep) {
 for(id<MTLFunction> f in functions){NBFunction *wrapped=nbFunctionFrom(f,keep,nil);if(!wrapped)return false;out.push_back([wrapped handle]);}
 return true;
}

// The handles `p` points at live in `linked` and `privateLinked`, which outlive its use.
static bool computeDescriptor(MTLComputePipelineDescriptor *d,NmbComputePipelineDescriptor *p,std::vector<NmbFunction *> &linkedStore,
                              std::vector<NmbFunction *> &privateStore,std::vector<id> &keep,NSError **error) {
 NBFunction *computeFunction=nbFunctionFrom(d?d.computeFunction:nil,keep,error);
 if(!d || !computeFunction){if(error && !*error)*error=nbError(@"foreign compute function");return false;}
 // Metal may materialize empty stage/linked descriptors on access. Preserve the
 // default meaning while refusing state this frontend cannot yet represent.
 MTLStageInputOutputDescriptor *stage=d.stageInputDescriptor;
 bool empty=!stage || (stage.indexType==MTLIndexTypeUInt16 && stage.indexBufferIndex==0);
 for(NSUInteger index=0;stage && index<31;++index) {
  MTLAttributeDescriptor *a=stage.attributes[index];MTLBufferLayoutDescriptor *b=stage.layouts[index];
  empty=empty && a.format==MTLAttributeFormatInvalid && !a.offset && !a.bufferIndex && !b.stride &&
        b.stepFunction==MTLStepFunctionPerVertex && b.stepRate==1;
 }
 if(!empty){NBLOG(@"native-metal: compute stage inputs refused");if(error)*error=nbError(@"compute stage inputs are not implemented");return false;}
 MTLLinkedFunctions *linked=d.linkedFunctions;
 if(linked.binaryFunctions.count || linked.groups.count || d.preloadedLibraries.count || d.insertLibraries.count) {
  NBLOG(@"native-metal: compute binary/grouped linked functions refused");if(error)*error=nbError(@"compute binary/grouped linked functions and dynamic libraries are not implemented");return false;
 }
 if(!linkedHandles(linked.functions,linkedStore,keep) || !linkedHandles(linked.privateFunctions,privateStore,keep)) {
  NBLOG(@"native-metal: foreign linked function refused");if(error)*error=nbError(@"foreign linked function");return false;
 }
 p->linked=linkedStore.data();p->linked_count=linkedStore.size();
 p->private_linked=privateStore.data();p->private_linked_count=privateStore.size();
 p->function=[computeFunction handle];p->max_threads=d.maxTotalThreadsPerThreadgroup;
 p->multiple_of_execution_width=d.threadGroupSizeIsMultipleOfThreadExecutionWidth;p->indirect=d.supportIndirectCommandBuffers;
 p->max_call_stack_depth=d.maxCallStackDepth;p->adding_binary_functions=d.supportAddingBinaryFunctions;
 for(NSUInteger index=0;index<31;++index)p->mutability[index]=d.buffers[index].mutability;
 return true;
}

// ---- binary archives ----
@interface NBBinaryArchive : NBObject <MTLBinaryArchive>
@property(nonatomic) NmbBinaryArchive *handle;
@end
@implementation NBBinaryArchive
- (void)dealloc {nmb_binary_archive_release(_handle);}
- (NSUInteger)options {return 0;}
- (BOOL)addRenderPipelineFunctionsWithDescriptor:(MTLRenderPipelineDescriptor *)d error:(NSError **)error {
 auto *p=new NmbRenderPipelineDescriptor();std::vector<id> keep;
 const bool ok=renderDescriptor(d,p,keep,error) && nmb_binary_archive_add_render(_handle,p);delete p;
 if(!ok)return failWith<BOOL>(error,@"archive render pipeline",NO);
 if(error)*error=nil;return YES;
}
- (BOOL)addComputePipelineFunctionsWithDescriptor:(MTLComputePipelineDescriptor *)d error:(NSError **)error {
 NmbComputePipelineDescriptor p={};std::vector<NmbFunction *> linked,privateLinked;std::vector<id> keep;
 if(!computeDescriptor(d,&p,linked,privateLinked,keep,error))return NO;
 if(!nmb_binary_archive_add_compute_descriptor(_handle,&p))return failWith<BOOL>(error,@"archive compute pipeline",NO);
 if(error)*error=nil;return YES;
}
- (BOOL)serializeToURL:(NSURL *)url error:(NSError **)error {
 if(!url.isFileURL){if(error)*error=nbError(@"a file URL is required");return NO;}
 if(!nmb_binary_archive_serialize(_handle,url.fileSystemRepresentation))return failWith<BOOL>(error,@"archive serialize",NO);
 if(error)*error=nil;return YES;
}
@end

static bool pipelineArchives(NSArray *list,std::vector<NmbBinaryArchive *> &archives,NSError **error) {
 for(id archive in list) {
  if(![archive isKindOfClass:[NBBinaryArchive class]]){NBLOG(@"native-metal: foreign binary archive: %@",NSStringFromClass([archive class]));if(error)*error=nbError(@"foreign binary archive");return false;}
  archives.push_back([(NBBinaryArchive *)archive handle]);
 }
 return true;
}

// The stitching graph log: one line per function, graph, node and attribute, to NSLog (the serial
// log a session already captures) and to the pipelines.log journal (prefixed STITCH), so the whole
// graph is recoverable even where a single long line would be truncated. Nothing essential is
// summarised away: names, types, arguments, control dependencies, options and archives all appear.
static void stitchLogLine(NSString *line) {
 NSLog(@"%@",line);
 journal(std::string("STITCH t=")+std::to_string(gJournalBegan?(nowUs()-gJournalBegan)/1000:0)+" "+(line.UTF8String?:"?"));
}
static NSString *stitchCapped(NSString *text) {
 if(!text)return @"?";
 return text.length>256?[text substringToIndex:256]:text;
}
static NSString *stitchNodeSummary(id node) {
 if(!node)return @"nil";
 if([node isKindOfClass:[MTLFunctionStitchingFunctionNode class]])
  return [NSString stringWithFormat:@"fn:%@",[(MTLFunctionStitchingFunctionNode *)node name]?:@"?"];
 if([node isKindOfClass:[MTLFunctionStitchingInputNode class]])
  return [NSString stringWithFormat:@"input:%lu",(unsigned long)[(MTLFunctionStitchingInputNode *)node argumentIndex]];
 return [NSString stringWithFormat:@"%@:%@",NSStringFromClass([node class]),stitchCapped([node description])];
}
static NSString *stitchNodeList(NSArray *nodes) {
 NSMutableArray *parts=[NSMutableArray array];
 for(id node in nodes)[parts addObject:stitchNodeSummary(node)];
 return [parts componentsJoinedByString:@","];
}

@interface NBDeviceMethods : NSObject
@end
// Device capability queries asked by Jet/SpriteKit in their window, and
// selectors the device answers only through its _MTLDevice base class or not
// at all: both were silent gates between reflection and binding on glmetal30.
// Answers are unchanged; only the ask is named, once per query and caller.
static void nbProbeDeviceQuery(const char *name,uint64_t value) {
 if(!nbJetWindowOpen())return;
 NSString *caller=nbFirstForeignCaller();
 if(!nbIsJetCaller(caller))return;
 if(nbCensusOnce([NSString stringWithFormat:@"device jet query %s %@",name,caller]))
  nbCensusLog([NSString stringWithFormat:
      @"native-metal: jet probe device query %s = %llu caller %@",
      name,(unsigned long long)value,caller]);
}
@implementation NBDeviceMethods
- (BOOL)respondsToSelector:(SEL)selector {
 Class cls=object_getClass(self);
 BOOL answer=class_getInstanceMethod(cls,selector)!=NULL;
 if(!answer && [cls resolveInstanceMethod:selector])
  answer=class_getInstanceMethod(cls,selector)!=NULL;
 if(selector && nbJetWindowOpen()) {
  Class superCls=class_getSuperclass(cls);
  const bool own=answer && superCls &&
      class_getMethodImplementation(cls,selector)!=class_getMethodImplementation(superCls,selector);
  if(!own) {
   NSString *caller=nbFirstForeignCaller();
   if(nbIsJetCaller(caller) &&
      nbCensusOnce([NSString stringWithFormat:@"device selector %s %d %@",sel_getName(selector),(int)answer,caller]))
    nbCensusLog([NSString stringWithFormat:
        @"native-metal: jet probe device selector %s answered%d own%d caller %@",
        sel_getName(selector),(int)answer,(int)own,caller]);
  }
 }
 return answer;
}
- (NSString *)name {nbProbeDeviceQuery("name",0);return gName;}
- (uint64_t)registryID {nbProbeDeviceQuery("registryID",gRegistryID);return gRegistryID;}
- (NSUInteger)maxBufferLength {const NSUInteger v=nmb_device_max_buffer_length(gDevice);nbProbeDeviceQuery("maxBufferLength",v);return v;}
// Capacity answers MPS and friends may ask and that no class answered before (metal.api, glmetal8):
// an unanswered selector raises, a zero from the base class can divide/index by nothing. These are
// the honest shared-memory answers; alignments are conservative (over-aligning is safe, the runtime
// binds buffers at any offset), and sparse textures are not offered.
- (uint64_t)recommendedMaxWorkingSetSize {
 // Half the physical memory, named: the whole of it (the old answer) told frameworks they
 // could budget the entire device, and metal.mem.room's 2.57 GB footprint jetsammed the
 // system three sessions running. The system and the window server live in the other half.
 return [NSProcessInfo processInfo].physicalMemory/2;
}
- (uint64_t)currentAllocatedSize {
 // What this frontend is holding in large allocations, censused live; zero was a lie that
 // hid the budget from whoever asked. Small allocations are not counted and the census
 // lines say so by their threshold.
 return gLargeLiveBytes.load();
}
- (MTLSizeAndAlign)heapBufferSizeAndAlignWithLength:(NSUInteger)length options:(MTLResourceOptions)options {
 (void)options;const NSUInteger align=256;return MTLSizeAndAlign{(length+align-1)&~(align-1),align};
}
- (MTLSizeAndAlign)heapTextureSizeAndAlignWithDescriptor:(MTLTextureDescriptor *)d {
 const NSUInteger align=256;
 NSUInteger bytes=d.width*d.height*d.depth*16;   // an upper bound per texel; placement only needs room
 if(d.mipmapLevelCount>1)bytes=bytes*4/3;
 return MTLSizeAndAlign{(bytes+align-1)&~(align-1),align};
}
- (NSUInteger)minimumTextureBufferAlignmentForPixelFormat:(MTLPixelFormat)format {(void)format;return 256;}
- (MTLSize)sparseTileSizeWithTextureType:(MTLTextureType)type pixelFormat:(MTLPixelFormat)format sampleCount:(NSUInteger)count {
 (void)type;(void)format;(void)count;return MTLSizeMake(0,0,0);
}
- (BOOL)hasUnifiedMemory {nbProbeDeviceQuery("hasUnifiedMemory",1);return YES;}
// Core Image's CIMetalDeviceGetLimits reads both (Apple's GPU devices answer them; _MTLDevice does not): without them every CIContext
// creation threw and iconservicesagent aborted while rasterizing symbol glyphs. The GPU has no memory of its own; it shares the system's.
- (uint64_t)dedicatedMemorySize {return 0;}
- (uint64_t)sharedMemorySize {return [NSProcessInfo processInfo].physicalMemory;}
- (BOOL)isLowPower {nbProbeDeviceQuery("isLowPower",0);return NO;}
- (BOOL)isRemovable {nbProbeDeviceQuery("isRemovable",0);return NO;}
- (BOOL)isHeadless {nbProbeDeviceQuery("isHeadless",0);return NO;}
// supportsFamily: and the other queries the runtime answers are installed from it (installAnswers); supportsFamily: also answers the target
// hardware's families (the bridge's TARGET_FAMILIES, journaled with their waived rows as F lines). No legacy feature set is claimed: the
// base implementation reads Apple tables this device does not have.
- (BOOL)supportsFeatureSet:(MTLFeatureSet)set {nbProbeDeviceQuery("supportsFeatureSet",set);return NO;}
// The original discovery (_MTLAddDevice) runs these four on every device it registers. The target's own versions fill the base class's limits
// and feature tables from a hardware profile (`featureProfile`, `indirectArgumentBufferCapabilities`, a table of Apple GPUs) that this device
// has not got: running them would claim an Apple GPU's capabilities. They are empty here, so a limit or feature the runtime measured is answered
// by this file's own answers (installAnswers) and any other stays the base class's neutral 0/NO. Nothing is claimed that nothing measured.
- (void)initLimits {}
- (void)initFeatureQueries {}
- (void)initGPUFamilySupport {}
- (void)initWorkarounds {}
- (NSString *)productName {return gName;}
- (NSString *)vendorName {char name[64]={};nmb_device_vendor_name(gDevice,name,sizeof name);return [NSString stringWithUTF8String:name];}
- (MTLSize)maxThreadsPerThreadgroup {
 uint64_t s[3]={};if(!nmb_device_max_threads_per_threadgroup(gDevice,s))NBLOG(@"native-metal: maxThreadsPerThreadgroup: %@",lastError());
 return MTLSizeMake(s[0],s[1],s[2]);
}
- (void)doesNotRecognizeSelector:(SEL)selector {
 if(gMissing)gMissing("NativeBridgeMetalDevice",sel_getName(selector));
 noteProblem([NSString stringWithFormat:@"missing device %s",sel_getName(selector)]);
 [super doesNotRecognizeSelector:selector];
}
- (id<MTLEvent>)newEvent {
 NmbEvent *handle=nmb_event_new(gDevice,false);if(!handle)return nil;
 NBEvent *event=[NBEvent new];event.handle=handle;return (id<MTLEvent>)event;
}
- (id<MTLSharedEvent>)newSharedEvent {
 NmbEvent *handle=nmb_event_new(gDevice,true);if(!handle)return nil;
 NBSharedEvent *event=[NBSharedEvent new];event.handle=handle;return (id<MTLSharedEvent>)event;
}
- (id<MTLFence>)newFence {
 NmbFence *handle=nmb_fence_new(gDevice);if(!handle)return nil;
 NBFence *fence=[NBFence new];fence.handle=handle;return (id<MTLFence>)fence;
}
- (id<MTLCommandQueue>)newCommandQueue {
 NmbQueue *handle=nmb_queue_new(gDevice);if(!handle)return nil;
 NBQueue *queue=[NBQueue new];queue.handle=handle;return (id<MTLCommandQueue>)queue;
}
- (id<MTLHeap>)newHeapWithDescriptor:(MTLHeapDescriptor *)d {
 if(!d)return nil;
 NmbHeap *handle=nmb_heap_new(gDevice,d.type,d.size,(uint64_t)d.resourceOptions);
 if(!handle){NBLOG(@"native-metal: heap refused: %@",lastError());return nil;}
 NBHeap *heap=[NBHeap new];heap.handle=handle;heap.options=d.resourceOptions;heap.heapType=d.type;return (id<MTLHeap>)heap;
}
- (id)newResourceGroupFromResources:(const id __unsafe_unretained [])resources count:(NSUInteger)count {
 NBResourceGroup *group=[NBResourceGroup new];
 NSMutableArray *held=[NSMutableArray arrayWithCapacity:count];
 for(NSUInteger i=0;i<count;i++)if(resources[i])[held addObject:resources[i]];
 group.resources=held;return group;
}
// Not made here: a texture over raw memory in Apple's layout, and Apple's texture layout object. Both are refused, with the reason, rather than
// answered with a guessed shape.
- (id<MTLTexture>)newTextureWithBytesNoCopy:(void *)bytes length:(NSUInteger)length descriptor:(MTLTextureDescriptor *)d deallocator:(void (^)(void *,NSUInteger))deallocator {
 (void)bytes;(void)length;(void)d;(void)deallocator;
 NBLOG(@"native-metal: newTextureWithBytesNoCopy:length:descriptor:deallocator: is not implemented (Apple's texture layout of raw memory is not known)");
 return nil;
}
- (id)newTextureLayoutWithDescriptor:(MTLTextureDescriptor *)d isHeapOrBufferBacked:(BOOL)backed {
 (void)d;(void)backed;
 NBLOG(@"native-metal: newTextureLayoutWithDescriptor:isHeapOrBufferBacked: is not implemented (Apple's layout object is not known)");
 return nil;
}
- (id<MTLCommandQueue>)newCommandQueueWithMaxCommandBufferCount:(NSUInteger)count {(void)count;return [(id<MTLDevice>)self newCommandQueue];}
// Apple's _MTLDevice base implements these by calling private layout SPI this port does not have; answer them honestly as unsupported.
- (id<MTLArgumentEncoder>)newArgumentEncoderWithArguments:(NSArray<MTLArgumentDescriptor *> *)arguments {
 NSString *caller=nbFirstForeignCaller();nbNoteJetActivity(caller);
 if(nbCensusOnce([NSString stringWithFormat:@"newArgumentEncoderWithArguments %@",caller]))
  nbCensusLog([NSString stringWithFormat:
     @"native-metal: binding probe newArgumentEncoderWithArguments:%lu refused: argument buffers are tier 0 on this device caller %@",
     (unsigned long)arguments.count,caller]);
 return nil;}
- (id<MTLIndirectCommandBuffer>)newIndirectCommandBufferWithDescriptor:(MTLIndirectCommandBufferDescriptor *)descriptor maxCommandCount:(NSUInteger)maxCount options:(MTLResourceOptions)options {
 (void)descriptor;(void)options;
 NSString *caller=nbFirstForeignCaller();nbNoteJetActivity(caller);
 if(nbCensusOnce([NSString stringWithFormat:@"newIndirectCommandBuffer %@",caller]))
  nbCensusLog([NSString stringWithFormat:
     @"native-metal: binding probe newIndirectCommandBuffer maxCommandCount%lu refused caller %@",
     (unsigned long)maxCount,caller]);
 return nil;}
- (id<MTLBuffer>)newBufferWithLength:(NSUInteger)length options:(MTLResourceOptions)options {
 NmbBuffer *handle=nmb_buffer_new(gDevice,length,options,nullptr);
 if(!handle){NBLOG(@"native-metal: buffer refused: %@",lastError());return nil;}
 NBBuffer *buffer=[NBBuffer new];buffer.handle=handle;buffer.options=options;
 {NSString *caller=nbFirstForeignCaller();buffer.probeCaller=caller;buffer.probeKind=@"buffer";
  nbProbeAlloc("buffer",length,caller);nbProbeAllocObject("buffer",length,caller,buffer,options);
  nbNoteLargeAlloc("buffer",length,options,caller);}return (id<MTLBuffer>)buffer;
}
- (id<MTLBuffer>)newBufferWithBytes:(const void *)bytes length:(NSUInteger)length options:(MTLResourceOptions)options {
 if(!bytes)return nil;
 NmbBuffer *handle=nmb_buffer_new(gDevice,length,options,bytes);
 if(!handle){NBLOG(@"native-metal: buffer refused: %@",lastError());return nil;}
 NBBuffer *buffer=[NBBuffer new];buffer.handle=handle;buffer.options=options;
 {NSString *caller=nbFirstForeignCaller();buffer.probeCaller=caller;buffer.probeKind=@"buffer-bytes";
  nbProbeAlloc("buffer-bytes",length,caller);nbProbeAllocObject("buffer-bytes",length,caller,buffer,options);
  nbNoteLargeAlloc("buffer",length,options,caller);}return (id<MTLBuffer>)buffer;
}
- (id<MTLBuffer>)newBufferWithBytesNoCopy:(void *)pointer length:(NSUInteger)length options:(MTLResourceOptions)options deallocator:(void (^)(void *,NSUInteger))deallocator {
 NmbBuffer *handle=pinnedNoCopyBuffer(pointer,length,options,deallocator,nullptr);
 if(!handle) {
  NBLOG(@"native-metal: no-copy buffer refused: %@",lastError());return nil;
 }
 gNoCopyAll++;if(deallocator)gNoCopyMade++;
 NBBuffer *buffer=[NBBuffer new];buffer.handle=handle;buffer.options=options;buffer.wrapped=pointer;
 {NSString *caller=nbFirstForeignCaller();buffer.probeCaller=caller;buffer.probeKind=@"buffer-nocopy";
  nbProbeAlloc("buffer-nocopy",length,caller);nbProbeAllocObject("buffer-nocopy",length,caller,buffer,options);
  nbNoteLargeAlloc("buffer-nocopy",length,options,caller);}
 return (id<MTLBuffer>)buffer;
}
- (id<MTLTexture>)newTextureWithDescriptor:(MTLTextureDescriptor *)d {
 NmbTextureDescriptor descriptor;if(!textureDescriptor(d,&descriptor))return nil;
 NmbTexture *handle=nmb_texture_new(gDevice,&descriptor);noteFormat((uint32_t)descriptor.format,handle!=nullptr);
 if(!handle){NBLOG(@"native-metal: texture refused: %@",lastError());return nil;}
 NBTexture *texture=[NBTexture new];texture.handle=handle;nmb_texture_describe(handle,&descriptor);texture.descriptor=descriptor;
 {NSString *caller=nbFirstForeignCaller();texture.probeCaller=caller;
  nbProbeAlloc("texture",descriptor.width*descriptor.height,caller);
  nbProbeAllocObject("texture",descriptor.width*descriptor.height,caller,texture,descriptor.options);}
 if(descriptor.width*descriptor.height*descriptor.samples>=(4ull<<20))
  NSLog(@"native-metal: large texture fmt%llu %llux%llu s%llu usage%llu footprint %llu MB caller %@",
      (unsigned long long)descriptor.format,(unsigned long long)descriptor.width,
      (unsigned long long)descriptor.height,(unsigned long long)descriptor.samples,
      (unsigned long long)descriptor.usage,(unsigned long long)(nbFootprintBytes()>>20),
      nbFirstForeignCaller());
 return (id<MTLTexture>)texture;
}
// The surface's pages are the texels: its mapping in this process is imported without a copy (pinned by the kernel, mapped into the GPU's
// 4 KiB context by Turnip), so every process that imports the surface renders and samples the same memory.
- (id<MTLTexture>)newTextureWithDescriptor:(MTLTextureDescriptor *)d iosurface:(IOSurfaceRef)surface plane:(NSUInteger)plane {
 // A planar surface (Apple's lossless-compressed BGRA spelling has one plane, video formats two) is imported whole; the texture starts at
 // the plane's own address and rows. Only a plain surface has no planes, and then only plane 0 exists.
 const size_t planes=surface?IOSurfaceGetPlaneCount(surface):0;
 if(!surface || !d || (planes?plane>=planes:plane!=0)){refuseSurface(1,surface,d,plane,0,0);return nil;}
 if(planes)gSurfacePlanar++;
 void *base=IOSurfaceGetBaseAddress(surface);const size_t page=(size_t)getpagesize(),allocation=IOSurfaceGetAllocSize(surface);
 if(!page || (page&(page-1)) || !base || ((uintptr_t)base&(page-1)) || !allocation || allocation>SIZE_MAX-(page-1)){refuseSurface(2,surface,d,plane,(uintptr_t)base,0);return nil;}
 const uintptr_t start=planes?(uintptr_t)IOSurfaceGetBaseAddressOfPlane(surface,plane):(uintptr_t)base;
 const size_t row=planes?IOSurfaceGetBytesPerRowOfPlane(surface,plane):IOSurfaceGetBytesPerRow(surface);
 if(start<(uintptr_t)base || start-(uintptr_t)base>=allocation || !row){refuseSurface(3,surface,d,plane,start-(uintptr_t)base,row);return nil;}
 const size_t bytes=(allocation+page-1)&~(page-1);
 NBBuffer *buffer=surfaceBuffer(surface,base,bytes);if(!buffer){refuseSurface(4,surface,d,plane,start-(uintptr_t)base,row);return nil;}
 NBTexture *texture=planes>=2?textureOnSurface(buffer,d,surface,plane,start-(uintptr_t)base,row):textureOnBuffer(buffer,d,start-(uintptr_t)base,row,true);
 if(!texture){refuseSurface(5,surface,d,plane,start-(uintptr_t)base,row);return nil;}
 gSurfaceTextures++;texture.surface=(IOSurfaceRef)CFRetain(surface);return (id<MTLTexture>)texture;
}
- (id<MTLLibrary>)newLibraryWithData:(dispatch_data_t)data error:(NSError **)error {
 const void *bytes=nullptr;size_t size=0;dispatch_data_t mapped=dispatch_data_create_map(data,&bytes,&size);
 const uint64_t libraryBegan=nowUs();
 NmbLibrary *handle=nmb_library_new(gDevice,bytes,size,false);gTimeLibrary.add(libraryBegan);
 if(!handle)return failWith<id<MTLLibrary>>(error,@"library",nil);
 NBLibrary *library=[NBLibrary new];library.handle=handle;
 // Keep the caller's bytes without copying them: the mapped dispatch data stays alive in the deallocator.
 library.libraryDataBytes=size?[[NSData alloc] initWithBytesNoCopy:(void *)bytes length:size
     deallocator:^(void *pointer,NSUInteger length){(void)pointer;(void)length;(void)mapped;}]:nil;
 library.libraryDataKind=@"metallib";if(error)*error=nil;return (id<MTLLibrary>)library;
}
- (id<MTLLibrary>)newLibraryWithFile:(NSString *)path error:(NSError **)error {
 NSData *bytes=path?[NSData dataWithContentsOfFile:path options:NSDataReadingMappedIfSafe error:error]:nil;if(!bytes)return nil;
 const uint64_t libraryBegan=nowUs();
 NmbLibrary *handle=nmb_library_new(gDevice,bytes.bytes,bytes.length,false);gTimeLibrary.add(libraryBegan);
 if(!handle)return failWith<id<MTLLibrary>>(error,@"library",nil);
 NBLibrary *library=[NBLibrary new];library.handle=handle;
 library.libraryDataBytes=bytes;library.libraryDataKind=@"metallib";
 if(error)*error=nil;return (id<MTLLibrary>)library;
}
- (id<MTLLibrary>)newLibraryWithURL:(NSURL *)url error:(NSError **)error {
 if(!url.isFileURL){if(error)*error=nbError(@"a file URL is required");return nil;}
 return [(id<MTLDevice>)self newLibraryWithFile:url.path error:error];
}
- (id<MTLLibrary>)newDefaultLibraryWithBundle:(NSBundle *)bundle error:(NSError **)error {
 // A framework that asks for its own default.metallib and gets nil may abort instead of
 // degrading (MPSMatrix on glmetal11: "Could not find MPSMatrix default.metallib in bundle
 // com.apple.MetalPerformanceShaders.MPSMatrix"), so the ask is censused once per bundle with
 // its caller, and the search covers the places a framework library actually sits: the bundle
 // resource lookup, the bundle root, Resources/, and the same-named sub-framework under
 // Frameworks/. Nothing outside the given bundle is read and no library is invented: a bundle
 // whose file the system image does not carry (sysimage/select-system.py decides that) is
 // refused by name here, with the bundle named, instead of silently.
 NSURL *url=[bundle URLForResource:@"default" withExtension:@"metallib"];
 NSString *where=url?@"resource":nil;
 if(!url && bundle.bundlePath.length) {
  NSString *leaf=bundle.bundleIdentifier.lastPathComponent;
  NSMutableArray *candidates=[NSMutableArray arrayWithObjects:
      [bundle.bundlePath stringByAppendingPathComponent:@"default.metallib"],
      [bundle.bundlePath stringByAppendingPathComponent:@"Resources/default.metallib"],nil];
  if(leaf.length) {
   [candidates addObject:[bundle.bundlePath stringByAppendingPathComponent:
       [NSString stringWithFormat:@"Frameworks/%@.framework/default.metallib",leaf]]];
   [candidates addObject:[bundle.bundlePath stringByAppendingPathComponent:
       [NSString stringWithFormat:@"%@.framework/default.metallib",leaf]]];
  }
  for(NSString *path in candidates) {
   if([[NSFileManager defaultManager] fileExistsAtPath:path]) {
    url=[NSURL fileURLWithPath:path];where=@"bundle-path";break;
   }
  }
 }
 if(nbCensusOnce([NSString stringWithFormat:@"default library %@ %d",bundle.bundleIdentifier?:@"-",url!=nil]))
  nbCensusLog([NSString stringWithFormat:
      @"native-metal: default library %@ for bundle %@ path %@ caller %@",
      url?[NSString stringWithFormat:@"found (%@)",where]:@"refused: no default.metallib in bundle",
      bundle.bundleIdentifier?:@"-",bundle.bundlePath?:@"-",nbFirstForeignCaller()]);
 if(!url){if(error)*error=nbError([NSString stringWithFormat:
     @"the bundle %@ has no default.metallib",bundle.bundleIdentifier?:@"-"]);return nil;}
 return [(id<MTLDevice>)self newLibraryWithURL:url error:error];
}
- (id<MTLLibrary>)newDefaultLibrary {return [(id<MTLDevice>)self newDefaultLibraryWithBundle:[NSBundle mainBundle] error:nil];}
// Function stitching, composed where composition is provable and refused by exact name where it
// is not (bridge/NBStitchGraph.h, host-tested with synthetic graphs): the bridge has no entry for
// a stitched library and metal2vulkan links an already-stitched function but does not compose a
// graph, so a graph composes here when its composed function is the one function it calls, with
// the graph inputs in order -- made again from that function's carried bytes, under the graph's
// name, in a library of the graphs' names. A nested function node needs the stitching ABI
// (air.stitching_info: load_argument, copy_from_buffer, store_return_value, destroy), which
// neither the bridge nor the runtime implements; that and every other uncomposed shape is
// refused with the graph and node named, never generically. Either way the whole graph is logged
// first, instead of letting the inherited _MTLDevice implementation validate our functions and
// fail opaquely (glmetal8: "descriptor.functions[0] does not conform to MTLFunction").
- (id<MTLLibrary>)newLibraryWithStitchedDescriptor:(MTLStitchedLibraryDescriptor *)d error:(NSError **)error {
 // options/binaryArchives are newer than the 16.5 SDK headers this also builds against: read them by KVC
 // when the running descriptor has them, so the log keeps the values without a compile-time dependency.
 unsigned long stitchOptions=[d respondsToSelector:@selector(options)]?[[d valueForKey:@"options"] unsignedLongValue]:0;
 NSArray *stitchArchives=[d respondsToSelector:@selector(binaryArchives)]?[d valueForKey:@"binaryArchives"]:nil;
 NBLOG(@"native-metal: stitched library asked: %lu functions, %lu graphs, options %lu, %lu binary archives",
     (unsigned long)d.functions.count,(unsigned long)d.functionGraphs.count,stitchOptions,(unsigned long)stitchArchives.count);
 stitchLogLine([NSString stringWithFormat:@"native-metal: stitch descriptor class %@ options %lu binaryArchives %lu functions %lu graphs %lu",
     NSStringFromClass([d class]),stitchOptions,(unsigned long)stitchArchives.count,
     (unsigned long)d.functions.count,(unsigned long)d.functionGraphs.count]);
 NSUInteger index=0;
 for(id archive in stitchArchives)
  stitchLogLine([NSString stringWithFormat:@"native-metal: stitch archive %lu class %@ label %@",
      (unsigned long)index++,NSStringFromClass([archive class]),
      [archive respondsToSelector:@selector(label)]?([archive label]?:@"-"):@"-"]);
 index=0;
 for(id<MTLFunction> f in d.functions) {
  NSString *carried=@"foreign";
  if([(id)f isKindOfClass:[NBFunction class]]) {
   NBFunction *ours=(NBFunction *)f;
   carried=ours.libraryDataBytes.length
       ?[NSString stringWithFormat:@"%@ %lu bytes",ours.libraryDataKind?:@"?",(unsigned long)ours.libraryDataBytes.length]
       :@"none";
  }
  stitchLogLine([NSString stringWithFormat:@"native-metal: stitch function %lu class %@ name %@ type %lu options %lu libraryData %@",
      (unsigned long)index++,NSStringFromClass([(id)f class]),f.name?:@"?",(unsigned long)f.functionType,
      (unsigned long)([(id)f respondsToSelector:@selector(options)]?f.options:0),carried]);
 }
 NSUInteger graphIndex=0,totalNodes=0;
 for(MTLFunctionStitchingGraph *g in d.functionGraphs) {
  stitchLogLine([NSString stringWithFormat:@"native-metal: stitch graph %lu name %@ nodes %lu output %@ attributes %lu",
      (unsigned long)graphIndex,g.functionName?:@"?",(unsigned long)g.nodes.count,
      stitchNodeSummary(g.outputNode),(unsigned long)g.attributes.count]);
  NSUInteger attributeIndex=0;
  for(id attribute in g.attributes)
   stitchLogLine([NSString stringWithFormat:@"native-metal: stitch graph %lu attribute %lu class %@ %@",
       (unsigned long)graphIndex,(unsigned long)attributeIndex++,NSStringFromClass([attribute class]),
       stitchCapped([attribute description])]);
  NSUInteger nodeIndex=0;
  for(id<MTLFunctionStitchingNode> node in g.nodes) {
   totalNodes++;
   if([node isKindOfClass:[MTLFunctionStitchingFunctionNode class]]) {
    MTLFunctionStitchingFunctionNode *fn=(MTLFunctionStitchingFunctionNode *)node;
    stitchLogLine([NSString stringWithFormat:@"native-metal: stitch graph %lu node %lu function %@ arguments [%@] controlDependencies [%@]",
        (unsigned long)graphIndex,(unsigned long)nodeIndex++,fn.name?:@"?",
        stitchNodeList(fn.arguments),stitchNodeList(fn.controlDependencies)]);
   } else if([node isKindOfClass:[MTLFunctionStitchingInputNode class]]) {
    stitchLogLine([NSString stringWithFormat:@"native-metal: stitch graph %lu node %lu input argumentIndex %lu",
        (unsigned long)graphIndex,(unsigned long)nodeIndex++,
        (unsigned long)[(MTLFunctionStitchingInputNode *)node argumentIndex]]);
   } else {
    stitchLogLine([NSString stringWithFormat:@"native-metal: stitch graph %lu node %lu class %@ %@",
        (unsigned long)graphIndex,(unsigned long)nodeIndex++,NSStringFromClass([(id)node class]),
        stitchCapped([(id)node description])]);
   }
  }
  graphIndex++;
 }
 stitchLogLine([NSString stringWithFormat:@"native-metal: stitch graph log end: %lu functions, %lu graphs, %lu nodes, options %lu, %lu binary archives",
     (unsigned long)d.functions.count,(unsigned long)d.functionGraphs.count,(unsigned long)totalNodes,
     stitchOptions,(unsigned long)stitchArchives.count]);
 // The decision, over the descriptor as plain data (NBStitchGraph.h): sources are our functions
 // or foreign ones wrapped from their AIR, so hasBytes says whether each can be made again.
 nb_stitch::Descriptor plain;
 plain.options=stitchOptions;plain.binaryArchiveCount=stitchArchives.count;
 NSMutableDictionary *sources=[NSMutableDictionary dictionary];
 std::vector<id> keep;
 for(id<MTLFunction> f in d.functions) {
  NBFunction *source=nbFunctionFrom(f,keep,nil);
  plain.functions.push_back({f.name.UTF8String?:"",source.libraryDataBytes.length>0});
  if(source && f.name)sources[f.name]=source;
 }
 for(MTLFunctionStitchingGraph *g in d.functionGraphs) {
  nb_stitch::Graph graph;graph.name=g.functionName.UTF8String?:"";graph.attributeCount=g.attributes.count;
  NSMutableDictionary *indexOf=[NSMutableDictionary dictionary];
  NSUInteger nodeIndex=0;
  for(id<MTLFunctionStitchingNode> node in g.nodes) {
   NSValue *key=[NSValue valueWithPointer:(const void *)node];
   if(!indexOf[key])indexOf[key]=@(nodeIndex);
   nodeIndex++;
  }
  auto nodeIndexOf=[&](id node)->long{
   NSNumber *found=node?indexOf[[NSValue valueWithPointer:(const void *)node]]:nil;
   return found?found.longValue:-1;
  };
  graph.outputNode=nodeIndexOf(g.outputNode);
  for(id<MTLFunctionStitchingNode> node in g.nodes) {
   nb_stitch::Node plainNode;
   if([node isKindOfClass:[MTLFunctionStitchingFunctionNode class]]) {
    MTLFunctionStitchingFunctionNode *fn=(MTLFunctionStitchingFunctionNode *)node;
    plainNode.kind=nb_stitch::Node::FunctionNode;plainNode.name=fn.name.UTF8String?:"";
    for(id argument in fn.arguments)plainNode.arguments.push_back(nodeIndexOf(argument));
    for(id dependency in fn.controlDependencies)plainNode.controlDependencies.push_back(nodeIndexOf(dependency));
   } else if([node isKindOfClass:[MTLFunctionStitchingInputNode class]]) {
    plainNode.kind=nb_stitch::Node::Input;
    plainNode.argumentIndex=(long)[(MTLFunctionStitchingInputNode *)node argumentIndex];
   } else {
    plainNode.kind=nb_stitch::Node::Unknown;
    plainNode.name=NSStringFromClass([(id)node class]).UTF8String?:"?";
   }
   graph.nodes.push_back(plainNode);
  }
  plain.graphs.push_back(graph);
 }
 const nb_stitch::Plan plan=nb_stitch::plan(plain);
 if(!plan.composed) {
  NSString *why=[NSString stringWithUTF8String:plan.refusal.c_str()];
  stitchLogLine([NSString stringWithFormat:@"native-metal: stitched library refused: %@",why]);
  noteProblem([NSString stringWithFormat:@"stitched library refused: %@",why]);
  if(error)*error=nbError(why);
  return nil;
 }
 NBLibrary *library=[NBLibrary new];
 NSMutableArray *names=[NSMutableArray array];
 NSMutableDictionary *composed=[NSMutableDictionary dictionary];
 NSMutableArray *made=[NSMutableArray array];
 for(const nb_stitch::Composed &entry:plan.functions) {
  NSString *name=[NSString stringWithUTF8String:entry.name.c_str()];
  NSString *sourceName=[NSString stringWithUTF8String:entry.sourceFunction.c_str()];
  [names addObject:name];composed[name]=sources[sourceName];
  [made addObject:[NSString stringWithFormat:@"%@=%@",name,sourceName]];
 }
 library.stitchedNames=names;library.stitchedSources=composed;
 stitchLogLine([NSString stringWithFormat:@"native-metal: stitched library composed: %lu functions [%@]",
     (unsigned long)names.count,[made componentsJoinedByString:@","]]);
 if(error)*error=nil;return (id<MTLLibrary>)library;
}
- (void)newLibraryWithStitchedDescriptor:(MTLStitchedLibraryDescriptor *)d completionHandler:(void (^)(id<MTLLibrary>,NSError *))handler {
 NSError *error=nil;id<MTLLibrary> library=[(id<MTLDevice>)self newLibraryWithStitchedDescriptor:d error:&error];
 if(handler)handler(library,error);
}
- (id<MTLComputePipelineState>)newComputePipelineStateWithFunction:(id<MTLFunction>)function error:(NSError **)error {
 return [(id<MTLDevice>)self newComputePipelineStateWithFunction:function options:MTLPipelineOptionNone reflection:nil error:error];
}
- (id<MTLComputePipelineState>)newComputePipelineStateWithFunction:(id<MTLFunction>)function options:(MTLPipelineOption)options
                                                         reflection:(MTLAutoreleasedComputePipelineReflection *)reflection error:(NSError **)error {
 if(reflection)*reflection=nil;
 std::vector<id> keep;
 NBFunction *pipelineFunction=nbFunctionFrom(function,keep,error);
 if(!pipelineFunction)return nil;
 const NmbPipelineOptions creation={(uint64_t)options,nullptr,0};
 const uint64_t pipelineBegan=nowUs();
 NmbComputePipeline *handle=nmb_compute_pipeline_new_with_options(gDevice,[pipelineFunction handle],&creation);gTimePipeline.add(pipelineBegan);
 censusComputePipeline(nil,function,handle!=nullptr,handle?nil:lastError());
 if(!handle)return failWith<id<MTLComputePipelineState>>(error,@"compute pipeline",nil);
 NBComputePipeline *state=[NBComputePipeline new];state.handle=handle;state.pipelineID=nbNextPipelineID();gPipelines++;
 if(reflection)*reflection=nbComputeReflection(pipelineFunction);
 nbLogPipelineObject([NSString stringWithFormat:@"native-metal: compute pipeline object id=%llu made label=- f=%@ reflection%@ caller %@",
     (unsigned long long)state.pipelineID,nbFunctionName(function),
     reflection?(*reflection?@"requested-answered":@"requested-refused"):@"not-requested",nbFirstForeignCaller()]);
 if(error)*error=nil;return (id<MTLComputePipelineState>)state;
}
- (id<MTLComputePipelineState>)newComputePipelineStateWithDescriptor:(MTLComputePipelineDescriptor *)d options:(MTLPipelineOption)options
                                                       reflection:(MTLAutoreleasedComputePipelineReflection *)reflection error:(NSError **)error {
 if(reflection)*reflection=nil;
 NmbComputePipelineDescriptor p={};std::vector<NmbFunction *> linked,privateLinked;std::vector<id> keep;
 if(!computeDescriptor(d,&p,linked,privateLinked,keep,error))return nil;
 std::vector<NmbBinaryArchive *> archives;
 if(!pipelineArchives(d.binaryArchives,archives,error))return nil;
 const NmbPipelineOptions creation={(uint64_t)options,archives.data(),archives.size()};
 const uint64_t pipelineBegan=nowUs();
 NmbComputePipeline *handle=nmb_compute_pipeline_new_with_descriptor(gDevice,&p,&creation);gTimePipeline.add(pipelineBegan);
 censusComputePipeline(d.label,d.computeFunction,handle!=nullptr,handle?nil:lastError());
 if(!handle)return failWith<id<MTLComputePipelineState>>(error,@"compute pipeline",nil);
 NBComputePipeline *state=[NBComputePipeline new];state.handle=handle;state.label=d.label;state.pipelineID=nbNextPipelineID();gPipelines++;
 if(reflection)*reflection=nbComputeReflection(d.computeFunction);
 nbLogPipelineObject([NSString stringWithFormat:@"native-metal: compute pipeline object id=%llu made label=%@ f=%@ reflection%@ caller %@",
     (unsigned long long)state.pipelineID,d.label?:@"-",nbFunctionName(d.computeFunction),
     reflection?(*reflection?@"requested-answered":@"requested-refused"):@"not-requested",nbFirstForeignCaller()]);
 if(error)*error=nil;return (id<MTLComputePipelineState>)state;
}
- (id<MTLRenderPipelineState>)newRenderPipelineStateWithDescriptor:(MTLRenderPipelineDescriptor *)d error:(NSError **)error {
 return [(id<MTLDevice>)self newRenderPipelineStateWithDescriptor:d options:MTLPipelineOptionNone reflection:nil error:error];
}
- (id<MTLRenderPipelineState>)newRenderPipelineStateWithDescriptor:(MTLRenderPipelineDescriptor *)d options:(MTLPipelineOption)options
                                                        reflection:(MTLAutoreleasedRenderPipelineReflection *)reflection error:(NSError **)error {
 if(reflection)*reflection=nil;
 auto *p=new NmbRenderPipelineDescriptor();std::vector<id> keep;
 if(!renderDescriptor(d,p,keep,error)){delete p;NBLOG(@"native-metal: render descriptor refused: %@ (v=%@ f=%@)",error?[(*error) localizedDescription]:@"-",NSStringFromClass([(id)d.vertexFunction class]),NSStringFromClass([(id)d.fragmentFunction class]));censusRenderPipeline(d,false,error?[*error localizedDescription]:@"descriptor refused");return nil;}
 std::vector<NmbBinaryArchive *> archives;
 if(!pipelineArchives(d.binaryArchives,archives,error)){delete p;censusRenderPipeline(d,false,error?[*error localizedDescription]:@"binary archive refused");return nil;}
 const NmbPipelineOptions creation={(uint64_t)options,archives.data(),archives.size()};
 const uint64_t pipelineBegan=nowUs();const NBCost costBegan=NBCost::now();
 NmbRenderPipeline *handle=nmb_render_pipeline_new_with_options(gDevice,p,&creation);delete p;gTimePipeline.add(pipelineBegan);
 journalRenderPipeline(d,pipelineBegan,handle?nullptr:nmb_last_error(),gJournalPath.empty()?std::string():NBCost::now().since(costBegan));
 censusRenderPipeline(d,handle!=nullptr,handle?nil:lastError());
 if(!handle){
  NBLOG(@"native-metal: render pipeline refused: %@ (v=%@ f=%@ samples=%lu color0=%lu depth=%lu stencil=%lu)",lastError(),NSStringFromClass([(id)d.vertexFunction class]),NSStringFromClass([(id)d.fragmentFunction class]),(unsigned long)d.rasterSampleCount,(unsigned long)d.colorAttachments[0].pixelFormat,(unsigned long)d.depthAttachmentPixelFormat,(unsigned long)d.stencilAttachmentPixelFormat);
  return failWith<id<MTLRenderPipelineState>>(error,@"render pipeline",nil);
 }
 NBRenderPipeline *state=[NBRenderPipeline new];state.handle=handle;state.label=d.label;state.pipelineID=nbNextPipelineID();gPipelines++;
 state.color0Format=d.colorAttachments[0].pixelFormat;state.sampleCount=d.rasterSampleCount;
 state.depthFormat=d.depthAttachmentPixelFormat;state.stencilFormat=d.stencilAttachmentPixelFormat;
 NSMutableString *vdesc=[NSMutableString string];
 if(MTLVertexDescriptor *v=d.vertexDescriptor)for(unsigned i=0;i<31;i++) {
  MTLVertexAttributeDescriptor *at=v.attributes[i];if(at.format==MTLVertexFormatInvalid)continue;
  MTLVertexBufferLayoutDescriptor *l=at.bufferIndex<31?v.layouts[at.bufferIndex]:nil;
  [vdesc appendFormat:@" attr%u fmt%lu off%lu buf%lu stride%lu step%lu/%lu",i,
   (unsigned long)at.format,(unsigned long)at.offset,(unsigned long)at.bufferIndex,
   (unsigned long)(l?l.stride:0),(unsigned long)(l?l.stepFunction:0),(unsigned long)(l?l.stepRate:0)];
 }
 if(reflection)*reflection=nbRenderReflection(d.vertexFunction,d.fragmentFunction);
 // glmetal36: the FastSingle draw read back transparent with blend1 and no factors in the log, so
 // whether the blend (or the uchar4 colour feeding it) zeroes the sprite was not separable from
 // the depth state the encoder never set. Name the raw factors/operations here and in the census.
 state.blendSummary=[NSString stringWithFormat:@"blend%d rgb%lu/%lu op%lu alpha%lu/%lu op%lu",
     (int)d.colorAttachments[0].blendingEnabled,
     (unsigned long)d.colorAttachments[0].sourceRGBBlendFactor,
     (unsigned long)d.colorAttachments[0].destinationRGBBlendFactor,
     (unsigned long)d.colorAttachments[0].rgbBlendOperation,
     (unsigned long)d.colorAttachments[0].sourceAlphaBlendFactor,
     (unsigned long)d.colorAttachments[0].destinationAlphaBlendFactor,
     (unsigned long)d.colorAttachments[0].alphaBlendOperation];
 state.descriptorSummary=[NSString stringWithFormat:
     @"label=%@ v=%@ f=%@ samples=%lu color0=%lu depth=%lu stencil=%lu writeMask%lu blend%d raster%d topo%lu options%lu reflection%@ %@%@",
     d.label?:@"-",nbFunctionName(d.vertexFunction),nbFunctionName(d.fragmentFunction),
     (unsigned long)d.rasterSampleCount,(unsigned long)d.colorAttachments[0].pixelFormat,
     (unsigned long)d.depthAttachmentPixelFormat,(unsigned long)d.stencilAttachmentPixelFormat,
     (unsigned long)d.colorAttachments[0].writeMask,(int)d.colorAttachments[0].blendingEnabled,
     (int)d.rasterizationEnabled,(unsigned long)d.inputPrimitiveTopology,
     (unsigned long)options,reflection?(*reflection?@"requested-answered":@"requested-refused"):@"not-requested",
     state.blendSummary,vdesc];
 nbLogPipelineObject([NSString stringWithFormat:@"native-metal: render pipeline object id=%llu made %@ caller %@",
     (unsigned long long)state.pipelineID,state.descriptorSummary,nbFirstForeignCaller()]);
 nbProbeFastSingleFunction(d.vertexFunction,"vertex",options,reflection!=nullptr);
 nbProbeFastSingleFunction(d.fragmentFunction,"fragment",options,reflection!=nullptr);
 if(error)*error=nil;return (id<MTLRenderPipelineState>)state;
}
// Scion: descriptors are caller-owned and mutable; capture their submission-time
// values before returning. Blocks retain the device, functions and callback until
// the compiler worker has delivered the result, including failures.
- (void)newRenderPipelineStateWithDescriptor:(MTLRenderPipelineDescriptor *)d completionHandler:(MTLNewRenderPipelineStateCompletionHandler)handler {
 MTLRenderPipelineDescriptor *snapshot=[d copy];
 const uint64_t began=nowUs();NSString *caller=nbFirstForeignCaller();NSString *label=d.label;
 compileAsync(^{
  NSError *error=nil;id<MTLRenderPipelineState> state=[(id<MTLDevice>)self newRenderPipelineStateWithDescriptor:snapshot error:&error];
  if(handler)dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
   censusAsyncPipeline("render",label,state!=nil,nowUs()-began,caller);handler(state,error);});
 });
}
- (void)newRenderPipelineStateWithDescriptor:(MTLRenderPipelineDescriptor *)d options:(MTLPipelineOption)options
                           completionHandler:(MTLNewRenderPipelineStateWithReflectionCompletionHandler)handler {
 MTLRenderPipelineDescriptor *snapshot=[d copy];
 const uint64_t began=nowUs();NSString *caller=nbFirstForeignCaller();NSString *label=d.label;
 compileAsync(^{
  NSError *error=nil;MTLRenderPipelineReflection *reflection=nil;
  id<MTLRenderPipelineState> state=[(id<MTLDevice>)self newRenderPipelineStateWithDescriptor:snapshot options:options reflection:&reflection error:&error];
  if(handler)dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
   censusAsyncPipeline("render",label,state!=nil,nowUs()-began,caller);handler(state,reflection,error);});
 });
}
- (void)newComputePipelineStateWithFunction:(id<MTLFunction>)function completionHandler:(MTLNewComputePipelineStateCompletionHandler)handler {
 const uint64_t began=nowUs();NSString *caller=nbFirstForeignCaller();NSString *label=nbFunctionName(function);
 compileAsync(^{
  NSError *error=nil;id<MTLComputePipelineState> state=[(id<MTLDevice>)self newComputePipelineStateWithFunction:function error:&error];
  if(handler)dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
   censusAsyncPipeline("compute",label,state!=nil,nowUs()-began,caller);handler(state,error);});
 });
}
- (void)newComputePipelineStateWithFunction:(id<MTLFunction>)function options:(MTLPipelineOption)options
                          completionHandler:(MTLNewComputePipelineStateWithReflectionCompletionHandler)handler {
 const uint64_t began=nowUs();NSString *caller=nbFirstForeignCaller();NSString *label=nbFunctionName(function);
 compileAsync(^{
  NSError *error=nil;MTLComputePipelineReflection *reflection=nil;
  id<MTLComputePipelineState> state=[(id<MTLDevice>)self newComputePipelineStateWithFunction:function options:options reflection:&reflection error:&error];
  if(handler)dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
   censusAsyncPipeline("compute",label,state!=nil,nowUs()-began,caller);handler(state,reflection,error);});
 });
}
// SPI: a precompiled pipeline library (RenderBox.framework/default.pipelinelib) holds Apple GPU binaries. None is opened; the caller logs the
// error and builds its pipelines from the shader library instead (RB::Device::render_pipeline_state).
- (id)newPipelineLibraryWithFilePath:(NSString *)path error:(NSError **)error {
 if(error)*error=nbError([NSString stringWithFormat:@"no pipeline library on this GPU: %@",path.lastPathComponent]);
 return nil;
}
// Variants the base class answers without this frontend ever seeing the ask (tile and mesh render
// pipelines, dynamic libraries): an inherited nil is indistinguishable from never asking, which is
// exactly the SceneKit question. Refused by name with the caller; the outcome is the nil the base
// class gave, now attributable.
- (id)newRenderPipelineStateWithTileDescriptor:(id)d options:(NSUInteger)options reflection:(id *)reflection error:(NSError **)error {
 (void)d;(void)options;if(reflection)*reflection=nil;
 if(nbCensusOnce(@"tile pipeline"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: tile render pipeline asked, not offered on this GPU caller %@",nbFirstForeignCaller()]);
 if(error)*error=nbError(@"tile render pipelines are not offered on this GPU");return nil;
}
- (void)newRenderPipelineStateWithTileDescriptor:(id)d options:(NSUInteger)options completionHandler:(void (^)(id,NSError *))handler {
 NSError *error=nil;id state=[self newRenderPipelineStateWithTileDescriptor:d options:options reflection:nil error:&error];
 if(handler)handler(state,error);
}
- (id)newRenderPipelineStateWithMeshDescriptor:(id)d options:(NSUInteger)options reflection:(id *)reflection error:(NSError **)error {
 (void)d;(void)options;if(reflection)*reflection=nil;
 if(nbCensusOnce(@"mesh pipeline"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: mesh render pipeline asked, not offered on this GPU caller %@",nbFirstForeignCaller()]);
 if(error)*error=nbError(@"mesh render pipelines are not offered on this GPU");return nil;
}
- (void)newRenderPipelineStateWithMeshDescriptor:(id)d options:(NSUInteger)options completionHandler:(void (^)(id,NSError *))handler {
 NSError *error=nil;id state=[self newRenderPipelineStateWithMeshDescriptor:d options:options reflection:nil error:&error];
 if(handler)handler(state,error);
}
- (id)newDynamicLibrary:(id)library error:(NSError **)error {
 (void)library;
 if(nbCensusOnce(@"dynamic library"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: dynamic library asked, not offered on this GPU caller %@",nbFirstForeignCaller()]);
 if(error)*error=nbError(@"dynamic libraries are not offered on this GPU");return nil;
}
- (id)newDynamicLibraryWithURL:(NSURL *)url error:(NSError **)error {
 (void)url;
 if(nbCensusOnce(@"dynamic library url"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: dynamic library by URL asked, not offered on this GPU caller %@",nbFirstForeignCaller()]);
 if(error)*error=nbError(@"dynamic libraries are not offered on this GPU");return nil;
}
- (id<MTLBinaryArchive>)newBinaryArchiveWithDescriptor:(MTLBinaryArchiveDescriptor *)d error:(NSError **)error {
 if(d.url && !d.url.isFileURL){if(error)*error=nbError(@"a file URL is required");return nil;}
 NmbBinaryArchive *handle=nmb_binary_archive_new(gDevice,d.url?d.url.fileSystemRepresentation:nullptr);
 if(!handle)return failWith<id<MTLBinaryArchive>>(error,@"binary archive",nil);
 NBBinaryArchive *archive=[NBBinaryArchive new];archive.handle=handle;if(error)*error=nil;return (id<MTLBinaryArchive>)archive;
}
- (NSUInteger)requiredLinearTextureBytesPerRowForDescriptor:(MTLTextureDescriptor *)d {
 const uint64_t row=nmb_device_linear_bytes_per_row(gDevice,d.pixelFormat,d.width);
 if(!row)NBLOG(@"native-metal: requiredLinearTextureBytesPerRow: %@",lastError());
 return row;
}
// GPU time here is the host clock, as the bridge already answers GPUStartTime/GPUEndTime
// (gpu_times_from_host: the Mali driver writes no GPU timestamps). sampleTimestamps answers
// the same clock for both sides, named once, instead of the base class's answer into a
// driver that is not there -- metal.gputime executed on glmetal10 and took the application
// down, and this is the surface it can ask. Counter sampling is not offered: no counter
// sets, and supportsCounterSampling answers NO by name.
- (void)sampleTimestamps:(MTLTimestamp *)cpuTimestamp gpuTimestamp:(MTLTimestamp *)gpuTimestamp {
 const uint64_t now=clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
 if(cpuTimestamp)*cpuTimestamp=now;
 if(gpuTimestamp)*gpuTimestamp=now;
 if(nbCensusOnce(@"sampleTimestamps"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: sampleTimestamps answered from the host clock (no GPU timestamps on this driver) caller %@",
     nbCallerName(__builtin_return_address(0))]);
}
- (NSArray *)counterSets {return @[];}
- (BOOL)supportsCounterSampling:(MTLCounterSamplingPoint)samplingPoint {
 (void)samplingPoint;
 if(nbCensusOnce(@"counter sampling"))nbCensusLog([NSString stringWithFormat:
     @"native-metal: supportsCounterSampling answered NO: counter sampling is not offered caller %@",
     nbCallerName(__builtin_return_address(0))]);
 return NO;
}
- (id<MTLSamplerState>)newSamplerStateWithDescriptor:(MTLSamplerDescriptor *)d {
 NmbSamplerDescriptor s={(uint64_t)d.minFilter,(uint64_t)d.magFilter,(uint64_t)d.mipFilter,(uint64_t)d.sAddressMode,(uint64_t)d.tAddressMode,(uint64_t)d.rAddressMode,
     (uint64_t)d.borderColor,(uint64_t)d.normalizedCoordinates,d.maxAnisotropy,(uint64_t)d.compareFunction,(uint64_t)d.lodAverage,d.lodMinClamp,d.lodMaxClamp};
 NmbSampler *handle=nmb_sampler_new(gDevice,&s);
 if(!handle){NBLOG(@"native-metal: sampler refused: %@",lastError());return nil;}
 NBSampler *sampler=[NBSampler new];sampler.handle=handle;return (id<MTLSamplerState>)sampler;
}
- (id<MTLDepthStencilState>)newDepthStencilStateWithDescriptor:(MTLDepthStencilDescriptor *)d {
 auto face=[](MTLStencilDescriptor *s)->NmbStencil {
  return {(uint64_t)s.stencilCompareFunction,(uint64_t)s.stencilFailureOperation,(uint64_t)s.depthFailureOperation,(uint64_t)s.depthStencilPassOperation,s.readMask,s.writeMask};
 };
 NmbDepthStencilDescriptor s={(uint64_t)d.depthCompareFunction,(uint64_t)d.depthWriteEnabled,face(d.frontFaceStencil),face(d.backFaceStencil)};
 NmbDepthStencil *handle=nmb_depth_stencil_new(gDevice,&s);
 if(!handle){NBLOG(@"native-metal: depth/stencil state refused: %@",lastError());return nil;}
 NBDepthStencil *state=[NBDepthStencil new];state.handle=handle;
 state.summary=[NSString stringWithFormat:@"compare%lu-write%d",(unsigned long)d.depthCompareFunction,(int)d.depthWriteEnabled];
 if(nbCensusOnce([NSString stringWithFormat:@"depthStencil %lu %d",(unsigned long)d.depthCompareFunction,(int)d.depthWriteEnabled]))
  nbCensusLog([NSString stringWithFormat:
      @"native-metal: depthStencil state made compare%lu write%d caller %@",
      (unsigned long)d.depthCompareFunction,(int)d.depthWriteEnabled,nbFirstForeignCaller()]);
 return (id<MTLDepthStencilState>)state;
}
@end

// The device queries the runtime answers (nmb_device_answer_selector), as methods of the device class. One without an argument is read once
// and installed only where the device has an answer of its own; one with an argument asks the runtime once per argument and keeps the answer
// (every answer is a fixed property of the device; QuartzCore asks thousands a second while the screen moves), and a refusal answers 0/NO
// with the reason logged once.
struct NBAnswerSlot {uint64_t value;std::atomic<bool> logged;};
static std::unordered_map<SEL,NBAnswerSlot *> gAnswerSlots;
// The first ask of each device query, with its caller, to the serial log and the journal. The MPS
// crash on the earlier images followed a helper receiving zeros, and the glmetal9 window only
// showed the supportsFamily ladder: which query a framework actually asked, and who asked it, is
// the evidence that names the zero instead of hypothesising it.
static void logFirstAnswer(SEL cmd) {
 auto slot=gAnswerSlots.find(cmd);
 if(slot==gAnswerSlots.end())return;
 if(nbJetWindowOpen()) {
  NSString *caller=nbFirstForeignCaller();
  if(nbIsJetCaller(caller) &&
     nbCensusOnce([NSString stringWithFormat:@"device jet answer %s %@",sel_getName(cmd),caller]))
   nbCensusLog([NSString stringWithFormat:@"native-metal: jet probe device query %s = %llu caller %@",
       sel_getName(cmd),(unsigned long long)slot->second->value,caller]);
 }
 if(slot->second->logged.exchange(true))return;
 nbCensusLog([NSString stringWithFormat:@"native-metal: device answer first ask %s = %llu caller %@",
     sel_getName(cmd),(unsigned long long)slot->second->value,nbFirstForeignCaller()]);
}
static NSUInteger countAnswer(id,SEL cmd) {logFirstAnswer(cmd);return (NSUInteger)gAnswerSlots.at(cmd)->value;}
static BOOL flagAnswer(id,SEL cmd) {logFirstAnswer(cmd);return gAnswerSlots.at(cmd)->value!=0;}
static uint64_t askAnswer(SEL cmd,NSUInteger arg) {
 static std::mutex lock;
 static std::unordered_map<SEL,std::unordered_map<NSUInteger,uint64_t>> kept;
 {std::lock_guard<std::mutex> hold(lock);
  auto answers=kept.find(cmd);
  if(answers!=kept.end()){auto answer=answers->second.find(arg);
   if(answer!=answers->second.end()) {
    const uint64_t cached=answer->second;
    if(nbJetWindowOpen()) {
     NSString *caller=nbFirstForeignCaller();
     if(nbIsJetCaller(caller) &&
        nbCensusOnce([NSString stringWithFormat:@"device jet answer %s %lu %@",sel_getName(cmd),(unsigned long)arg,caller]))
      nbCensusLog([NSString stringWithFormat:@"native-metal: jet probe device query %s(%lu) = %llu caller %@",
          sel_getName(cmd),(unsigned long)arg,(unsigned long long)cached,caller]);
    }
    return cached;
   }}}
 uint64_t value=0;
 if(!nmb_device_answer(gDevice,sel_getName(cmd),arg,&value)){NBLOG(@"native-metal: %s(%lu): %@",sel_getName(cmd),(unsigned long)arg,lastError());value=0;}
 {std::lock_guard<std::mutex> hold(lock);kept[cmd][arg]=value;}
 nbCensusLog([NSString stringWithFormat:@"native-metal: device answer %s(%lu) = %llu caller %@",
     sel_getName(cmd),(unsigned long)arg,(unsigned long long)value,nbFirstForeignCaller()]);
 return value;
}
static NSUInteger countArgAnswer(id,SEL cmd,NSUInteger arg) {return (NSUInteger)askAnswer(cmd,arg);}
static BOOL flagArgAnswer(id,SEL cmd,NSUInteger arg) {return askAnswer(cmd,arg)!=0;}
static void installAnswers(Class cls) {
 uint32_t kind=0;
 for(size_t i=0;const char *name=nmb_device_answer_selector(i,&kind);i++) {
  SEL sel=sel_registerName(name);uint64_t value=0;
  switch(kind) {
  case NMB_ANSWER_COUNT: case NMB_ANSWER_FLAG:
   if(!nmb_device_answer(gDevice,name,0,&value)) {
    // No answer of the runtime's own (gpuCoreCount, maxVertexAmplificationCount,
    // maxComputeThreadgroupMemory, isLargeMRTSupported, supportsComputeCompressedTextureWrite,
    // supportsConditionalLoadStore on glmetal9): left uninstalled, the base class answered 0/NO
    // in silence and a guarded caller skipped the question entirely, so a session could not name
    // the query before a crash. Each is answered here by name and its first ask is logged with
    // the caller. The values invent no capacity: threadgroup memory is the runtime's own
    // maxThreadgroupMemoryLength under its private name, amplification one is no amplification,
    // the flags are not offered, and gpuCoreCount stays the zero the base class answered until a
    // session log shows a caller depending on it.
    uint64_t honest=0;const char *why="not offered";
    if(!strcmp(name,"maxComputeThreadgroupMemory")) {
     if(nmb_device_answer(gDevice,"maxThreadgroupMemoryLength",0,&honest))why="the runtime's maxThreadgroupMemoryLength";
    } else if(!strcmp(name,"maxVertexAmplificationCount")) {honest=1;why="no amplification beyond one";}
    else if(!strcmp(name,"gpuCoreCount"))why="not offered, zero as the base class answered";
    NBLOG(@"native-metal: no device answer: %@; answering %llu (%s), first ask logged",lastError(),
        (unsigned long long)honest,why);
    gAnswerSlots[sel]=new NBAnswerSlot{honest,false};
    class_addMethod(cls,sel,kind==NMB_ANSWER_COUNT?(IMP)countAnswer:(IMP)flagAnswer,kind==NMB_ANSWER_COUNT?"Q16@0:8":"B16@0:8");
    continue;
   }
   // Extended-range 10-bit (XR10) framebuffers are withheld: this display chain presents 8-bit BGRX scanout only. The render server picks its
   // wide-gamut 64-bit (and Apple-compressed) framebuffer when a device offers them, and the display driver could not show it (int-089: the
   // swap's surface was '&w4a', 8 bytes per pixel, and every swap was refused).
   if(!strcmp(name,"supportsExtendedXR10Formats"))value=0;
   gAnswerSlots[sel]=new NBAnswerSlot{value,false};
   class_addMethod(cls,sel,kind==NMB_ANSWER_COUNT?(IMP)countAnswer:(IMP)flagAnswer,kind==NMB_ANSWER_COUNT?"Q16@0:8":"B16@0:8");
   break;
  case NMB_ANSWER_COUNT_ARG: class_addMethod(cls,sel,(IMP)countArgAnswer,"Q24@0:8Q16");break;
  case NMB_ANSWER_FLAG_ARG: class_addMethod(cls,sel,(IMP)flagArgAnswer,"B24@0:8Q16");break;
  }
 }
}

extern "C" id native_bridge_metal_open(const char *loader,const char *cache,uint64_t registryID,void (*missing)(const char *,const char *)) {
 if(gDeviceObject)return gDeviceObject;
 gMissing=missing;gInFlight=[NSMutableSet set];
 gDevice=nmb_device_open(loader,cache);
 if(!gDevice){NBLOG(@"native-metal: device refused: %s",nmb_last_error());return nil;}
 if(cache){gJournalPath=std::string(cache)+"/pipelines.log";gJournalBegan=nowUs();}
 char name[128]={};nmb_device_name(gDevice,name,sizeof name);gName=[NSString stringWithUTF8String:name];gRegistryID=registryID;
 // The target families supportsFamily: answers true, with the rows of Apple's tables the device does not meet in them (nmb_device_family_waivers).
 {char waived[4096]={};nmb_device_family_waivers(gDevice,waived,sizeof waived);
  for(char *line=waived,*next;*line;line=next){next=strchr(line,'\n');if(next)*next++=0;else next=line+strlen(line);journal(std::string("F ")+line);}}
 Class base=objc_getClass("_MTLDevice");
#if !TARGET_OS_IPHONE
 // Host instrument: on NSObject every selector a client sends that this file lacks reaches the missing hook, instead of the host's
 // own _MTLDevice implementation.
 if(getenv("NMB_DEVICE_BASE_NSOBJECT"))base=[NSObject class];
#endif
#if TARGET_OS_IPHONE
 // The target's base class ABI (iPadOS 17.7.11): the dynamic subclass adds no instance variables.
 // Scion: iOS 16.5's _MTLDevice is not iPadOS 17.7.11's 536 bytes, and the subclass adds no instance variables, so its size is only
 // said, not required.
 if(!base){NBLOG(@"native-metal: this system has no _MTLDevice");return nil;}
 NSLog(@"native-metal: _MTLDevice is %zu bytes here",class_getInstanceSize(base));
 NSLog(@"native-metal: frontend build scion-async-live-1");
#endif
 if(!base)base=[NSObject class];
 Class cls=objc_allocateClassPair(base,"NativeBridgeMetalDevice",0);if(!cls)return nil;
 unsigned count=0;Method *methods=class_copyMethodList([NBDeviceMethods class],&count);
 for(unsigned i=0;i<count;i++)class_addMethod(cls,method_getName(methods[i]),method_getImplementation(methods[i]),method_getTypeEncoding(methods[i]));
 free(methods);installAnswers(cls);class_addProtocol(cls,@protocol(MTLDevice));
 // The original registration (_MTLAddDevice) asserts that a plugin's device conforms to Metal's private device protocol as well; the target's own
 // drivers get it from their IOGPU base class. Conformance only answers conformsToProtocol:, the methods are still looked up one by one.
 if(Protocol *spi=objc_getProtocol("MTLDeviceSPI"))class_addProtocol(cls,spi);
 objc_registerClassPair(cls);
 gDeviceObject=[cls new];
 return gDeviceObject;
}

// Bare AIR bitcode (no metallib wrapper), which Metal itself refuses: for the bridge's own fixtures only.
extern "C" id native_bridge_metal_library_with_air(const void *bytes,size_t length) {
 NmbLibrary *handle=gDevice?nmb_library_new(gDevice,bytes,length,true):nullptr;if(!handle)return nil;
 NBLibrary *library=[NBLibrary new];library.handle=handle;
 library.libraryDataBytes=length?[NSData dataWithBytes:bytes length:length]:nil;library.libraryDataKind=@"air";
 return library;
}
extern "C" bool native_bridge_metal_shader_cache_stats(NmbShaderCacheStats *out) {
 return gDevice && nmb_device_shader_cache_stats(gDevice,out);
}
extern "C" bool native_bridge_metal_work_stats(uint64_t out[10]) {
 return gDevice && nmb_device_work_stats(gDevice,out);
}

extern "C" size_t native_bridge_metal_status(char *out,size_t size) {
 std::lock_guard<std::mutex> lock(gProblemLock);
 return (size_t)snprintf(out,size,"c%llu/%llu d%llu p%llu x%llu R%llu D%llu F%llu M%llu C%llu B%llu %s | %s",(unsigned long long)gCommits.load(),(unsigned long long)gCommitFailures.load(),(unsigned long long)gCompleted.load(),
  (unsigned long long)gPipelines.load(),(unsigned long long)gProblems.load(),(unsigned long long)gPasses.load(),(unsigned long long)gDraws.load(),(unsigned long long)gFullScreenPasses.load(),(unsigned long long)(gBiggestPass.load()>>10),(unsigned long long)gDispatches.load(),(unsigned long long)gBlits.load(),gLastProblems[0],gLastProblems[1]);
}

static size_t native_bridge_metal_formats_locked(char *out,size_t size) {
 int n=snprintf(out,size,"tex x%llu s%llu/%llu p%llu f",(unsigned long long)gTextureRefusals.load(),(unsigned long long)gSurfaceTextures.load(),
              (unsigned long long)gSurfaceRefusals.load(),(unsigned long long)gSurfacePlanar.load());
 for(unsigned i=0;i<gFormatCount && n>0 && (size_t)n<size;i++)n+=snprintf(out+n,size-(size_t)n,"%u ",gFormats[i]);
 return n>0?(size_t)n:0;
}
// The benchmark's rows (native_bridge_metal_benchmark), kept for the telemetry table.
static std::mutex gBenchLock;
static char gBench[4][96];
static std::atomic<unsigned> gBenchRuns;
extern "C" size_t native_bridge_metal_benchmark(id device,const char *metallib,unsigned pairs,char *out,size_t size) {
 auto now=[]{return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);};
 // the first run fills rows 0-1 (Y, Y1), a later one rows 2-3 (Z, Z1), so a busy and an idle run are both kept
 const unsigned base=gBenchRuns++?2u:0u;
 auto put=[&](unsigned row,const char *format,auto... args){std::lock_guard<std::mutex> lock(gBenchLock);snprintf(gBench[base+row],sizeof gBench[base+row],format,args...);
  if(base)gBench[base+row][0]='Z';};
 // compute: a dependent integer chain (no memory), 100M steps
 uint64_t t=now(),x=0x9e3779b97f4a7c15ull;
 for(uint32_t i=0;i<100000000u;i++){x^=x<<13;x^=x>>7;x^=x<<17;}
 const uint64_t computeUs=(now()-t)/1000;
 // first touch: 32 MiB of fresh anonymous memory (the tablet's free memory is small), one store per 4 KiB page (the kernel's fault and zero-fill), then four memsets of it
 const size_t bytes=32u<<20;
 uint64_t faultUs=0,fillUs=0,shaUs=0;
 void *m=mmap(nullptr,bytes,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANON,-1,0);
 if(m!=MAP_FAILED) {
  volatile uint8_t *b=(volatile uint8_t *)m;
  t=now();for(size_t at=0;at<bytes;at+=4096)b[at]=1;faultUs=(now()-t)/1000;
  t=now();for(int k=0;k<4;k++)memset(m,k,bytes);fillUs=(now()-t)/1000;
  unsigned char digest[CC_SHA256_DIGEST_LENGTH];
  t=now();CC_SHA256(m,(CC_LONG)(16u<<20),digest);shaUs=(now()-t)/1000;
  x^=digest[0];
  munmap(m,bytes);
 }
 put(0,"Y cpu=%llums(100M) fault=%lluus/32MiB=%lluns/pg fill=%lluMB/s sha=%lluMB/s %llx",(unsigned long long)(computeUs/1000),
  (unsigned long long)faultUs,(unsigned long long)(faultUs*1000/8192),(unsigned long long)(fillUs?4ull*32*1000000/fillUs:0),
  (unsigned long long)(shaUs?16ull*1000000/shaUs:0),(unsigned long long)(x&0xf));
 // pipelines: the host tool's pairs, in its order
 uint64_t made=0,refused=0,createUs=0,createMax=0,drawUs=0,drawMax=0,libraryUs=0;
 @autoreleasepool {
  id<MTLDevice> dev=(id<MTLDevice>)device;NSError *error=nil;
  t=now();
  id<MTLLibrary> qc=metallib?[dev newLibraryWithURL:[NSURL fileURLWithPath:@(metallib)] error:&error]:nil;
  libraryUs=(now()-t)/1000;
  if(qc) {
   NSArray<NSString *> *names=qc.functionNames;
   id<MTLCommandQueue> queue=[dev newCommandQueue];
   MTLTextureDescriptor *td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:64 height:64 mipmapped:NO];
   td.usage=MTLTextureUsageRenderTarget;
   id<MTLTexture> target=[dev newTextureWithDescriptor:td];
   id<MTLBuffer> zeros=[dev newBufferWithLength:65536 options:MTLResourceStorageModeShared];
   unsigned n=0;
   for(NSString *name in names) {
    if(n>=pairs)break;
    id<MTLFunction> f=[qc newFunctionWithName:name];
    if(f.functionType!=MTLFunctionTypeVertex)continue;
    NSString *fragmentName=[name stringByReplacingOccurrencesOfString:@"_vert_" withString:@"_frag_"];
    if([fragmentName isEqualToString:name] || ![names containsObject:fragmentName])continue;
    ++n;
    MTLRenderPipelineDescriptor *d=[MTLRenderPipelineDescriptor new];
    d.vertexFunction=f;d.fragmentFunction=[qc newFunctionWithName:fragmentName];
    d.colorAttachments[0].pixelFormat=MTLPixelFormatBGRA8Unorm;
    t=now();
    id<MTLRenderPipelineState> state=[dev newRenderPipelineStateWithDescriptor:d error:&error];
    const uint64_t took=(now()-t)/1000;
    if(!state){++refused;continue;}
    ++made;createUs+=took;createMax=std::max(createMax,took);
    t=now();
    MTLRenderPassDescriptor *pass=[MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture=target;pass.colorAttachments[0].loadAction=MTLLoadActionClear;pass.colorAttachments[0].storeAction=MTLStoreActionStore;
    id<MTLCommandBuffer> commands=[queue commandBuffer];
    id<MTLRenderCommandEncoder> encoder=[commands renderCommandEncoderWithDescriptor:pass];
    [encoder setRenderPipelineState:state];
    for(NSUInteger i=0;i<8;++i){[encoder setVertexBuffer:zeros offset:0 atIndex:i];[encoder setFragmentBuffer:zeros offset:0 atIndex:i];}
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];[commands commit];[commands waitUntilCompleted];
    const uint64_t drew=(now()-t)/1000;
    drawUs+=drew;drawMax=std::max(drawMax,drew);
   }
  }
 }
 put(1,"Y1 qc lib=%llums made=%llu refused=%llu create=%llums max=%llums draw=%llums max=%llums",(unsigned long long)(libraryUs/1000),
  (unsigned long long)made,(unsigned long long)refused,(unsigned long long)(createUs/1000),(unsigned long long)(createMax/1000),
  (unsigned long long)(drawUs/1000),(unsigned long long)(drawMax/1000));
 size_t at=0;
 if(out && size) {
  std::lock_guard<std::mutex> lock(gBenchLock);
  out[0]=0;for(unsigned r=base;r<base+2;r++)at+=(size_t)snprintf(out+at,size>at?size-at:0,"%s\n",gBench[r]);
 }
 return at;
}
// The telemetry table the plugin streams to the kernel's log: newline-separated rows of at most 90 characters.
extern "C" size_t native_bridge_metal_telemetry(char *out,size_t size) {
 size_t at=0;out[0]=0;
 auto row=[&](const char *format,auto... args){
  char text[200];int n=snprintf(text,sizeof text,format,args...);if(n<=0)return;if(n>90)n=90;
  if(at+(size_t)n+2>=size)return;memcpy(out+at,text,(size_t)n);at+=(size_t)n;out[at++]='\n';out[at]=0;};
 auto ms=[](uint64_t us){return (unsigned long long)(us/1000);};
 {std::lock_guard<std::mutex> lock(gBenchLock);for(unsigned r=0;r<4;r++)if(gBench[r][0])row("%.90s",gBench[r]);}
 row("S c%llu/%llu d%llu p%llu x%llu R%llu D%llu F%llu M%lluk C%llu B%llu",(unsigned long long)gCommits.load(),(unsigned long long)gCommitFailures.load(),
  (unsigned long long)gCompleted.load(),(unsigned long long)gPipelines.load(),(unsigned long long)gProblems.load(),(unsigned long long)gPasses.load(),
  (unsigned long long)gDraws.load(),(unsigned long long)gFullScreenPasses.load(),(unsigned long long)(gBiggestPass.load()>>10),
  (unsigned long long)gDispatches.load(),(unsigned long long)gBlits.load());
 row("T pipeline n=%llu total=%llums max=%llums",(unsigned long long)gTimePipeline.count.load(),ms(gTimePipeline.total.load()),ms(gTimePipeline.slowest.load()));
 row("T library n=%llu total=%llums max=%llums",(unsigned long long)gTimeLibrary.count.load(),ms(gTimeLibrary.total.load()),ms(gTimeLibrary.slowest.load()));
 row("T function n=%llu total=%llums max=%llums",
  (unsigned long long)gTimeFunction.count.load(),ms(gTimeFunction.total.load()),ms(gTimeFunction.slowest.load()));
 row("G commit-to-complete n=%llu total=%llums max=%llums mean=%lluus",(unsigned long long)gTimeEncodeToCommit.count.load(),ms(gTimeEncodeToCommit.total.load()),
  ms(gTimeEncodeToCommit.slowest.load()),(unsigned long long)(gTimeEncodeToCommit.count.load()?gTimeEncodeToCommit.total.load()/gTimeEncodeToCommit.count.load():0));
 row("J scheduled wait n=%llu total=%llums max=%llums",(unsigned long long)gTimeWaitScheduled.count.load(),ms(gTimeWaitScheduled.total.load()),ms(gTimeWaitScheduled.slowest.load()));
 row("J completed wait n=%llu total=%llums max=%llums",(unsigned long long)gTimeWaitCompleted.count.load(),ms(gTimeWaitCompleted.total.load()),ms(gTimeWaitCompleted.slowest.load()));
 row("J resource wait n=%llu total=%llums max=%llums",(unsigned long long)gTimeResourceWait.count.load(),ms(gTimeResourceWait.total.load()),ms(gTimeResourceWait.slowest.load()));
 row("J resource checks=%llu skipped=%llu",(unsigned long long)gResourceChecks.load(),(unsigned long long)gResourceSkipped.load());
 row("J surface cache n=%llu bytes=%llu dup=%llu us=%llu max=%llu",(unsigned long long)gTimeSurfaceFlush.count.load(),
  (unsigned long long)gSurfaceFlushBytes.load(),(unsigned long long)gSurfaceFlushDuplicates.load(),
  (unsigned long long)gTimeSurfaceFlush.total.load(),(unsigned long long)gTimeSurfaceFlush.slowest.load());
 row("N no-copy %llu dealloc %llu/%llu surface %llu/%llu",(unsigned long long)gNoCopyAll.load(),(unsigned long long)gNoCopyReleased.load(),
  (unsigned long long)gNoCopyMade.load(),
  (unsigned long long)gSurfaceImportsReleased.load(),(unsigned long long)gSurfaceImportsMade.load());
 // The runtime's VkPipeline makings (the creation log, METAL2VULKAN_LOG_PIPELINES; they happen at draws, not at the state's creation) and
 // its shader cache: where the driver's compile time goes.
 uint64_t work[10]={};
 if(gDevice && nmb_device_work_stats(gDevice,work)) {
  row("V vkpipe n=%llu total=%llums max=%llums waited=%llums failed=%llu",
   (unsigned long long)work[0],ms(work[1]),ms(work[2]),ms(work[3]),(unsigned long long)work[4]);
  row("V cache hit%llu miss%llu wr%llu | msg i%llu w%llu",(unsigned long long)work[7],(unsigned long long)work[8],(unsigned long long)work[9],(unsigned long long)work[5],
   (unsigned long long)work[6]);
  // Where textures over buffers and surfaces cost copies: linear images at Metal's pitch made, refused, refused again; shadowed textures,
  // their copies in, texels copied back; passes over linear images in place and through copies.
  uint64_t tc[8]={};
  if(nmb_device_texture_counts(gDevice,tc))
   row("L lin %llu/%llu/%llu sh %llu cp %llu bk %llu pass %llu/%llu",(unsigned long long)tc[0],(unsigned long long)tc[1],(unsigned long long)tc[2],
    (unsigned long long)tc[3],(unsigned long long)tc[4],(unsigned long long)tc[5],(unsigned long long)tc[6],(unsigned long long)tc[7]);
  char warning[200];size_t n=nmb_last_warning(warning,sizeof warning);
  if(n){row("W %.86s",warning);if(n>86)row("Wb %.86s",warning+86);}
 }
 {
  std::lock_guard<std::mutex> lock(gProblemLock);
  char formats[160];native_bridge_metal_formats_locked(formats,sizeof formats);row("F %.86s",formats);
  row("PR compiling=%u libs=%u/%u made=%u rate=%u",native_prime_compiling,native_prime_libraries_done,native_prime_libraries_total,native_prime_made,native_prime_rate);
  const SurfaceRefusal &r=gSurfaceLastRefusal;
  if(r.step)row("SR %u %08x %c%c%c%c pl%u/%u o%llx rb%llu a%llx %llux%llu pf%u",r.step,r.format,(char)(r.format>>24),(char)(r.format>>16),(char)(r.format>>8),
   (char)r.format,r.plane,r.planes,(unsigned long long)r.offset,(unsigned long long)r.row,(unsigned long long)r.allocation,(unsigned long long)r.width,
   (unsigned long long)r.height,r.pixelFormat);
  row("P0 %.86s",gLastProblems[0]);row("P0b %.86s",strlen(gLastProblems[0])>86?gLastProblems[0]+86:"");
  row("P1 %.86s",gLastProblems[1]);row("P1b %.86s",strlen(gLastProblems[1])>86?gLastProblems[1]+86:"");
 }
 {
  std::lock_guard<std::mutex> lock(gCommitLock);
  const uint32_t newest=(uint32_t)gCommits.load();
  row("%s","Q timing v2: per-buffer API counts; ctc=commit-to-callback; age includes caller idle");
  for(unsigned i=0;i<8;i++) {
   const WaitCaller &w=gWaitCallers[i];
   if(!w.n.load())continue;
   row("WC%u lr=%llx n%u us%llu t=%.23s s=%.27s",i,(unsigned long long)w.lr.load(),w.n.load(),(unsigned long long)w.us.load(),w.thread,w.symbol);
  }
  for(unsigned i=0;i<4;i++) {
   const FrameAttribution::Bin &b=gAttribution.bins[i];
   if(!b.n)continue;
   row("FA%u n%u I%llu pg%llu enc%llu res%lld kpx%llu hv%u",i,b.n,(unsigned long long)(b.sumI/b.n),(unsigned long long)(b.sumPg/b.n),
    (unsigned long long)(b.sumEnc/b.n),(long long)(b.sumRes/(int64_t)b.n),(unsigned long long)(b.sumKpx/b.n),b.heavy);
  }
  for(uint32_t k=0;k<20 && k<newest;k++) {
   const CommitRecord &r=gCommitRing[(newest-k)%32];
   if(r.index!=newest-k)continue;
   row("K%u t=%llu.%03llus rp%u dr%u kpx%llu cs%u bl%u ctc=%lluus",r.index,(unsigned long long)(r.committedUs/1000000),(unsigned long long)((r.committedUs/1000)%1000),
    r.work.passes,r.work.draws,(unsigned long long)(r.work.pixels>>10),r.work.dispatches,r.work.blits,(unsigned long long)r.callbackUs);
   if(k<4)row("E%u age=%lluus scheduled=%lldus",r.index,(unsigned long long)r.ageUs,(long long)r.scheduledUs);
  }
 }
 return at;
}

extern "C" uint64_t native_bridge_metal_first_problem(char *out,size_t size) {
 std::lock_guard<std::mutex> lock(gProblemLock);
 if(size)strlcpy(out,gFirstProblem,size);
 return gProblems.load();
}
extern "C" size_t native_bridge_metal_formats(char *out,size_t size) {
 std::lock_guard<std::mutex> lock(gProblemLock);
 return native_bridge_metal_formats_locked(out,size);
}
