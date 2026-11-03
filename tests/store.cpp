#include "../src/store.h"
#include <filesystem>
#include <cstdio>
#include <cstdlib>
using namespace fc;
void check(bool good,const char* name){if(!good){printf("FAIL: %s\n",name);exit(1);}printf("PASS: %s\n",name);}
int wmain(){
 wchar_t temp[MAX_PATH];GetTempPathW(MAX_PATH,temp);auto dir=std::wstring(temp)+L"FlowCat-test-"+std::to_wstring(GetCurrentProcessId());
 {
  Store s(dir);check(s.ok(),"Windows system SQLite opens isolated history");Row a{L"app",L"App.exe",{10,20,30,40},false};Row proxy{L"proxy",L"mihomo.exe",{100,200,0,0},true};
  check(s.put(L"2026-10-18",L"wifi A",{a,proxy},{1000,2000,0,0}),"transaction saves counters");
  check(s.put(L"2026-10-18",L"wifi B",{a},{4000,5000,0,0}),"same app on second network remains separate");
  check(s.put(L"2026-10-19",L"wifi A",{a},{6000,7000,0,0}),"second day saves independently");
  auto rows=s.rows(L"2026-10-18",L"2026-10-18",false,0);check(rows.size()==1&&rows[0].bytes.down==20&&rows[0].bytes.write==80,"date and proxy filters preserve app totals");
  check(s.rows(L"2026-10-18",L"2026-10-19",false,0,L"wifi B")[0].bytes.down==10,"SSID filter excludes other networks");
  check(s.physical(L"2026-10-18",L"2026-10-18").total(false)==12000,"physical totals never sum process proxy counters");
  Bytes estimate{700,1500,0,0};std::map<int64_t,Hour> hours;hours[1792598400].bytes={600,900,30,40};hours[1792598400].estDown=500;hours[1792602000].bytes={100,100,0,0};
  check(s.put(L"2026-10-20",L"wifi A",{a},{700,1000,0,0},&estimate,&hours),"estimate and hourly buckets save in the same transaction");
  check(s.put(L"2026-10-20",L"wifi B",{},{0,0,0,0},&estimate,&hours),"hourly buckets stay separate per network");
  Bytes est;check(s.estimate(L"2026-10-20",L"2026-10-20",L"wifi A",est)&&est.down==700&&est.up==1500,"LAN-excluded estimate is read per network");
  check(!s.estimate(L"2026-10-18",L"2026-10-19",L"",est),"days before 0.3.0 report no estimate instead of zero");
  auto h=s.hours(1792598400,1792602000);check(h.size()==1&&h[1792598400].bytes.down==1200&&h[1792598400].estDown==1000&&h[1792598400].bytes.write==80,"hourly range sums networks and excludes its end");
  auto d=s.days(L"2026-10-18",L"2026-10-20",L"wifi A");check(d.size()==3&&d[L"2026-10-18"].physical&&!d[L"2026-10-18"].estimated&&d[L"2026-10-20"].estimated&&d[L"2026-10-18"].bytes.write==80,"daily totals combine traffic, estimates and disk");
  check(s.firstDay()==L"2026-10-18","history start is the earliest recorded day");
 }
 {
  Store reopened(dir);auto rows=reopened.rows(L"2026-10-18",L"2026-10-19",true);check(rows.size()==1&&rows[0].bytes.write==120,"history survives close and reopen");
  check(reopened.csv(dir+L"\\export.csv",L"2026-10-18",L"2026-10-19"),"CSV exports persisted daily records");
 }
 std::filesystem::remove_all(dir);puts("All 16 persistence checks passed.");
}
