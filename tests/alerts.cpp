#include "../src/alerts.h"
#include <cstdio>
#include <cstdlib>
using namespace fc;
static int count=0;
void check(bool good,const char* name){if(!good){printf("FAIL: %s\n",name);exit(1);}++count;printf("PASS: %s\n",name);}
int main(){
 const double start=1792598400; // minute-aligned
 const std::wstring path=L"c:\\apps\\test.exe";
 auto usage=[&](uint64_t bytes){return std::map<std::wstring,AlertSample>{{path,{L"Test.exe",bytes}}};};
 auto day=[&](uint64_t bytes){return std::map<std::wstring,uint64_t>{{path,bytes}};};
 const std::wstring today=L"2026-10-20",tomorrow=L"2026-10-21";
 AlertPreferences prefs;prefs.enabled=true;prefs.policy={1,0,0};
 AlertEngine engine;AlertMemory memory;std::vector<WriteAlert> found;
 auto run=[&](AlertEngine& e,int from,int to,uint64_t bytes,std::vector<WriteAlert>& out){for(int i=from;i<to;++i){auto a=e.ingest(start+i*10,start+(i+1)*10,usage(bytes),{},today,prefs,memory);out.insert(out.end(),a.begin(),a.end());}};
 run(engine,0,60,20000000,found);
 check(found.size()==1&&found[0].kind==AlertKind::Sustained,"sustained alert requires ten complete observed minutes");
 run(engine,60,90,20000000,found);
 check(found.size()==1,"one continuous episode does not spam");
 AlertEngine restarted;memory=memoryFromJson(nlohmann::json::parse(memoryJson(memory).dump()));std::vector<WriteAlert> afterRestart;
 run(restarted,90,150,20000000,afterRestart);
 check(afterRestart.empty(),"persisted cooldown prevents alerts after service restart");
 engine.clear();memory={};found.clear();
 for(int i=0;i<60;++i){if(i==30){engine.resetContinuity();continue;}auto a=engine.ingest(start+i*10,start+(i+1)*10,usage(20000000),{},today,prefs,memory);found.insert(found.end(),a.begin(),a.end());}
 check(found.empty(),"sleep or invalid sampling breaks sustained evidence");
 engine.clear();memory={};found.clear();
 for(int i=0;i<60;++i){auto a=engine.ingest(start+i*10,start+(i+1)*10,i==30?std::map<std::wstring,AlertSample>{}:usage(20000000),{},today,prefs,memory);found.insert(found.end(),a.begin(),a.end());}
 check(found.empty(),"unavailable process counters never count as a healthy recovery");
 prefs.policy={0,0.5,1};engine.clear();memory={};
 auto first=engine.ingest(start,start+10,usage(600000000),day(1100000000),today,prefs,memory);
 check(first.size()==1&&first[0].kind==AlertKind::Hourly,"simultaneous rules emit one notification per application");
 check(engine.ingest(start+10,start+20,usage(1),day(1100000001),today,prefs,memory).empty(),"daily and hourly budgets deduplicate");
 auto next=engine.ingest(start+86400,start+86410,usage(1),day(1100000000),tomorrow,prefs,memory);
 check(next.size()==1&&next[0].kind==AlertKind::Daily,"daily budget rearms on a different local day");
 engine.clear();memory={};prefs.ignored.insert(path);
 check(engine.ingest(start,start+10,usage(600000000),day(2000000000),today,prefs,memory).empty()&&engine.size()==0,"ignored applications do not allocate alert history");
 prefs.ignored.clear();prefs.snoozedUntil[path]=start+60;
 check(engine.ingest(start,start+10,usage(600000000),day(2000000000),today,prefs,memory).empty(),"temporary snooze suppresses alerts");
 check(!engine.ingest(start+60,start+70,usage(1),day(2000000000),today,prefs,memory).empty(),"snooze expiry resumes budget checking");
 engine.clear();memory={};prefs.snoozedUntil.clear();prefs.enabled=false;
 check(engine.ingest(start,start+10,usage(600000000),day(2000000000),today,prefs,memory).empty()&&engine.size()==0,"disabled alerts do not allocate minute buffers");
 prefs.enabled=true;prefs.policy={0,0,0};std::map<std::wstring,AlertSample> many;
 for(int i=0;i<800;++i)many[L"c:\\app\\"+std::to_wstring(i)+L"\\same.exe"]={L"same.exe",static_cast<uint64_t>(i+1)};
 engine.ingest(start,start+10,many,{},today,prefs,memory);
 check(engine.size()==512,"minute buffer has a fixed application cap and separates same-name paths");
 engine.ingest(start+3700,start+3710,{},{},today,prefs,memory);
 check(engine.size()==0,"inactive minute buffers expire after one hour");
 prefs.policy={0,0.5,0};engine.clear();memory={};
 engine.ingest(start,start+10,usage(600000000),{},today,prefs,memory);
 for(int i=1;i<=430;++i)engine.ingest(start+i*10,start+(i+1)*10,usage(0),{},today,prefs,memory);
 check(!engine.active(path,AlertKind::Hourly),"budget episode rearms after five minutes below threshold");
 check(engine.ingest(start+4310,start+4320,usage(600000000),{},today,prefs,memory).size()==1,"recovered episode may alert again after cooldown");
 check(engine.minutes(path,start+4320).size()<=60&&!engine.minutes(path,start+4320).empty(),"minute curve keeps at most the last hour");
 AlertPreferences saved;saved.enabled=true;saved.policy={5,10,100};saved.overrides[L"c:\\中文\\a.exe"]={0,1,2};saved.ignored.insert(L"c:\\b.exe");saved.snoozedUntil[L"c:\\c.exe"]=start;
 auto restored=preferencesFromJson(nlohmann::json::parse(preferencesJson(saved).dump()));
 check(restored.enabled&&restored.policy==saved.policy&&restored.overrides==saved.overrides&&restored.ignored==saved.ignored&&restored.snoozedUntil==saved.snoozedUntil,"preferences round-trip including non-ASCII paths");
 auto crafted=preferencesFromJson(nlohmann::json::parse(R"({"enabled":true,"policy":{"sustainedMBps":3,"hourlyGB":2,"dailyGB":10},"overrides":{"x":{"sustainedMBps":-1}}})"));
 check(crafted.policy==AlertPolicy{}&&crafted.overrides.empty(),"thresholds outside the offered choices are rejected");
 printf("All %d disk alert checks passed.\n",count);
}
