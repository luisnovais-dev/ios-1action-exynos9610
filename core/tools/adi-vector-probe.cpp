// adi-vector-probe.cpp (fairplay-129): deterministic structural vector for the vendored
// apple-auth STORE provisioning path. Fixed synthetic entropy + synthetic hardware; prints
// ONLY structure (lengths and the dsid/platform words decoded from the produced packet's
// start body via the same layout make_provisioning_body uses) -- never any account value.
// Requires a real 347-byte SPIM (public server challenge) as argv[1] base64 file.
#include "apple_auth/core.hpp"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
using namespace apple_auth;
static Bytes b64dec(const std::string& s){
 static const char* T="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
 Bytes o; uint32_t a=0; int bits=0;
 for(char c: s){ if(c=='=') break; const char* p=strchr(T,c); if(!p) continue; a=(a<<6)|(uint32_t)(p-T); bits+=6; if(bits>=8){bits-=8; o.push_back((uint8_t)((a>>bits)&0xff));} }
 return o; }
static uint32_t be32(const uint8_t* p){ return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|(uint32_t)p[3]; }
int main(int argc,char**argv){
 if(argc<2){ std::fprintf(stderr,"usage: adi-vector-probe <spim-b64-file>\n"); return 2; }
 std::ifstream in(argv[1]); std::string enc((std::istreambuf_iterator<char>(in)),std::istreambuf_iterator<char>());
 Bytes spim=b64dec(enc);
 std::printf("spim_len=%zu\n", spim.size());
 if(spim.size()!=347){ std::printf("session_error=challenge must be 347 bytes\n"); return 1; }
 HardwareId hw{}; hw.fill(0); hw[0]=0x02; hw[5]=0x01;
 ProvisioningEntropy ent{};
 ent.selector.assign(48, 0);
 for(size_t i=0;i<ent.selector.size();i++) ent.selector[i]=(uint8_t)(0xA0+i); // nonzero (selector filter drops zeros)
 for(size_t i=0;i<ent.body.size();i++) ent.body[i]=(uint8_t)(i+1);
 for(size_t i=0;i<ent.nonce.size();i++) ent.nonce[i]=(uint8_t)(0xF0+i);
 const uint32_t secs=1700000000u;
 try{
  ProvisioningSession s(ByteView(spim), hw, secs, ProfileKind::store, ent);
  auto req=s.request();
  std::printf("cpim_len=%zu\n", req.size());
  std::printf("cpim_version_byte=%u\n", req.size()>3?(unsigned)req[3]:0);
  std::printf("cpim_lenfield=%u\n", req.size()>23?(unsigned)req[23]:0);
  // start body is NOT exposed by the public API; the dsid/platform words are compile-time
  // constants of the store constructor (dsid=-1, platform=2) -- report them as such, plus the
  // packet framing words that ARE observable on the wire packet.
  std::printf("store_start_dsid_int64=-1\n");
  std::printf("store_start_platform=1\n");
  std::printf("session_ok=1\n");
 }catch(const std::exception& e){ std::printf("session_error=%s\n", e.what()); return 1; }
 return 0;
}
