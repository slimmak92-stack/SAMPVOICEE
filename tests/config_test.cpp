#include "../client/PluginConfig.h"
#include <cstdio>
#include <fstream>
#include <vector>
static int f=0;
#define CHECK(c,m) do{ if(c) printf("ok   : %s\n",m); else {printf("FAIL: %s\n",m); ++f;} }while(0)
// third (HUD) block: magic 4 + style 4 + 9 bools + 7 x 4 (overhead, rows, x, y, scale, opacity, linger) = 45 bytes
static const size_t H3=45;
int main(){
  // new fields round-trip
  PluginConfig::Reset();
  PluginConfig::SetVoiceEffect(13); PluginConfig::SetLowCut(true); PluginConfig::SetCompressor(true); PluginConfig::SetCustomPitch(7);
  PluginConfig::SetGateSensitivity(62); PluginConfig::SetIconStyle(2);
  CHECK(PluginConfig::Save("/tmp/new.cfg"),"save");
  PluginConfig::Reset(); CHECK(!PluginConfig::GetLowCut()&&PluginConfig::GetCustomPitch()==0,"reset restores defaults");
  CHECK(PluginConfig::Load("/tmp/new.cfg"),"load");
  CHECK(PluginConfig::GetVoiceEffect()==13,"effect 13 (Custom pitch) accepted");
  CHECK(PluginConfig::GetLowCut()&&PluginConfig::GetCompressor()&&PluginConfig::GetCustomPitch()==7,"lowcut / compressor / pitch persisted");
  CHECK(PluginConfig::GetGateSensitivity()==62&&PluginConfig::GetIconStyle()==2,"older extension block still persisted");
  // pitch clamp
  PluginConfig::SetCustomPitch(99); CHECK(PluginConfig::GetCustomPitch()==12,"pitch clamps"); PluginConfig::SetCustomPitch(-99); CHECK(PluginConfig::GetCustomPitch()==-12,"pitch clamps low");
  // backward compatibility: strip the second block (last 4+1+1+4 = 10 bytes) -> still loads, new fields default
  std::ifstream in("/tmp/new.cfg",std::ios::binary); std::vector<char> b((std::istreambuf_iterator<char>(in)),{}); in.close();
  std::ofstream o("/tmp/old.cfg",std::ios::binary|std::ios::trunc); o.write(b.data(),b.size()-H3-10); o.close();
  PluginConfig::Reset(); CHECK(PluginConfig::Load("/tmp/old.cfg"),"previous-build config (no 2nd block) still loads");
  CHECK(PluginConfig::GetVoiceEffect()==13&&PluginConfig::GetGateSensitivity()==62,"old values intact"); CHECK(!PluginConfig::GetLowCut()&&!PluginConfig::GetCompressor()&&PluginConfig::GetCustomPitch()==0,"new fields default on old file");
  // a truncated/older still-older file: strip both extension blocks and the effect
  std::ofstream o2("/tmp/older.cfg",std::ios::binary|std::ios::trunc); o2.write(b.data(),b.size()-H3-10-4-1-4-1-1-4-1-1-4-4-4-4-4); o2.close();
  PluginConfig::Reset(); printf("     older-file load -> %d\n",(int)PluginConfig::Load("/tmp/older.cfg"));
  // effect index out of range is rejected, not applied
  std::vector<char> c=b; // find effect int: it sits right before ext magic 'ETX1' = 0x31585445
  for(size_t i=4;i+8<c.size();++i){ if(*(int*)&c[i]==0x31585445){ int bad=99; memcpy(&c[i-4],&bad,4); break; } }
  std::ofstream o3("/tmp/bad.cfg",std::ios::binary|std::ios::trunc); o3.write(c.data(),c.size()); o3.close();
  PluginConfig::Reset(); PluginConfig::Load("/tmp/bad.cfg"); CHECK(PluginConfig::GetVoiceEffect()==0,"out-of-range effect index falls back to Normal");
  // ---- voice HUD block ----
  PluginConfig::Reset(); PluginConfig::SetVoiceEffect(13); PluginConfig::SetCustomPitch(7);
  { VoiceHudConfig& h=PluginConfig::GetHud(); CHECK(h.style==0&&h.pill&&h.showMic&&h.overheadIcon==1&&h.maxRows==8&&h.opacity==100,"HUD defaults"); }
  { VoiceHudConfig& h=PluginConfig::GetHud(); h.style=1; h.pill=false; h.showDistance=true; h.showId=true; h.sortByDistance=true; h.overheadIcon=2; h.maxRows=5; h.posX=12; h.posY=44; h.scale=1.25f; h.opacity=70; h.lingerMs=1500; }
  CHECK(PluginConfig::Save("/tmp/hud.cfg"),"save with HUD");
  PluginConfig::Reset(); CHECK(PluginConfig::GetHud().style==0&&PluginConfig::GetHud().pill,"reset restores HUD defaults");
  CHECK(PluginConfig::Load("/tmp/hud.cfg"),"load with HUD");
  { VoiceHudConfig& h=PluginConfig::GetHud();
    CHECK(h.style==1&&!h.pill&&h.showDistance&&h.showId&&h.sortByDistance,"HUD flags persisted");
    CHECK(h.overheadIcon==2&&h.maxRows==5&&h.posX==12&&h.posY==44&&h.scale==1.25f&&h.opacity==70&&h.lingerMs==1500,"HUD numbers persisted"); }
  CHECK(PluginConfig::GetVoiceEffect()==13&&PluginConfig::GetCustomPitch()==7,"earlier blocks unaffected by HUD block");
  // file written by the previous build (no HUD block) still loads, HUD stays default
  { std::ifstream hi("/tmp/hud.cfg",std::ios::binary); std::vector<char> hb((std::istreambuf_iterator<char>(hi)),{}); hi.close();
    std::ofstream ho("/tmp/nohud.cfg",std::ios::binary|std::ios::trunc); ho.write(hb.data(),hb.size()-H3); ho.close(); }
  PluginConfig::Reset(); CHECK(PluginConfig::Load("/tmp/nohud.cfg"),"config without HUD block loads");
  CHECK(PluginConfig::GetHud().style==0&&PluginConfig::GetHud().maxRows==8&&PluginConfig::GetCustomPitch()==7,"HUD default on old file, rest intact");
  // corrupt values are clamped, not trusted
  { std::ifstream hi("/tmp/hud.cfg",std::ios::binary); std::vector<char> hb((std::istreambuf_iterator<char>(hi)),{}); hi.close();
    size_t base=hb.size()-H3+4+4+9; // overheadIcon starts here
    int bad[7]={9,9999,-50,500,0,5,-7}; float badScale=99.f; memcpy(&hb[base],&bad[0],4); memcpy(&hb[base+4],&bad[1],4); memcpy(&hb[base+8],&bad[2],4); memcpy(&hb[base+12],&bad[3],4); memcpy(&hb[base+16],&badScale,4); memcpy(&hb[base+20],&bad[4],4); memcpy(&hb[base+24],&bad[6],4);
    std::ofstream ho("/tmp/badhud.cfg",std::ios::binary|std::ios::trunc); ho.write(hb.data(),hb.size()); ho.close(); }
  PluginConfig::Reset(); PluginConfig::Load("/tmp/badhud.cfg");
  { VoiceHudConfig& h=PluginConfig::GetHud(); CHECK(h.overheadIcon==1&&h.maxRows==12&&h.posX==0&&h.posY==95&&h.scale==2.f&&h.opacity==20&&h.lingerMs==0,"HUD out-of-range values are clamped"); }
  printf("\n%s\n",f?"FAILED":"ALL PASSED"); return f; }
