#include "engine.h"
#include <winrt/base.h>
#include <set>
#include <ctime>
#include <fstream>
#include <filesystem>
namespace fc {
static std::tm parseDay(const std::wstring& d){std::tm tm{};tm.tm_year=_wtoi(d.substr(0,4).c_str())-1900;tm.tm_mon=_wtoi(d.substr(5,2).c_str())-1;tm.tm_mday=_wtoi(d.substr(8,2).c_str());tm.tm_hour=12;tm.tm_isdst=-1;return tm;}
std::wstring addDays(const std::wstring& day,int days){auto tm=parseDay(day);tm.tm_mday+=days;std::mktime(&tm);wchar_t b[16];wcsftime(b,16,L"%Y-%m-%d",&tm);return b;}
int64_t localHour(const std::wstring& day,int hour){auto tm=parseDay(day);tm.tm_hour=hour;tm.tm_isdst=-1;return static_cast<int64_t>(std::mktime(&tm));}
int64_t currentHour(){std::time_t t=std::time(nullptr);std::tm tm{};localtime_s(&tm,&t);tm.tm_min=0;tm.tm_sec=0;return static_cast<int64_t>(std::mktime(&tm));}
double Engine::now(){FILETIME f;GetSystemTimePreciseAsFileTime(&f);ULARGE_INTEGER u;u.LowPart=f.dwLowDateTime;u.HighPart=f.dwHighDateTime;return (static_cast<double>(u.QuadPart)-116444736000000000.0)/1e7;}
Engine::Engine(const std::wstring& directory):store_(directory),alertsPath_(directory+L"\\alerts.json"){loadAlerts();}
void Engine::sample(){auto b=collector.take();double end=now();std::lock_guard g(mutex_);double start=lastSample_;lastSample_=end;network_=b.network;rates_={b.physical.down/2,b.physical.up/2,0,0};
 auto hour=currentHour();settle(b.lanLate);open_=Interval{b.physical,b.lan,dayKey(),network_,hour};
 auto& today=pending_[{dayKey(),network_}];today.physical.merge(b.physical);today.hours[hour].bytes.merge(b.physical);
 for(auto& r:b.rows){auto& pending=pending_[{r.day.empty()?dayKey():r.day,network_}];auto& row=pending.rows[r.key];row.key=r.key;row.name=r.name;row.proxy=r.proxy;row.bytes.merge(r.bytes);pending.hours[hour].bytes.merge({0,0,r.bytes.read,r.bytes.write});rates_.read=add(rates_.read,r.bytes.read/2);rates_.write=add(rates_.write,r.bytes.write/2);}
 if(start>=0)ingestAlerts(b,start,end);}
// Subtract LAN bytes timestamped inside the interval and clamp each direction at zero; intervals never borrow from each other.
void Engine::settle(const Bytes& late){
 if(!open_)return;auto lan=open_->lan;lan.merge(late);Bytes estimate{open_->physical.down>lan.down?open_->physical.down-lan.down:0,open_->physical.up>lan.up?open_->physical.up-lan.up:0,0,0};
 auto& p=pending_[{open_->day,open_->network}];p.estimate.merge(estimate);auto& bucket=p.hours[open_->hour];bucket.estDown=add(bucket.estDown,estimate.down);bucket.estUp=add(bucket.estUp,estimate.up);open_.reset();
}
void Engine::flush(){std::lock_guard g(mutex_);if(!store_.ok()){saved_=false;collector.setPaused(true);return;}for(auto it=pending_.begin();it!=pending_.end();){std::vector<Row> rows;for(auto& [k,r]:it->second.rows)rows.push_back(r);if(!store_.put(it->first.first,it->first.second,rows,it->second.physical,&it->second.estimate,&it->second.hours)){saved_=false;collector.setPaused(true);return;}it=pending_.erase(it);}saved_=true;}
bool Engine::estimate(const std::wstring& since,const std::wstring& until,const std::wstring& network,Bytes& out){bool found=store_.estimate(since,until,network,out);for(auto& [k,p]:pending_)if(k.first>=since&&k.first<=until&&(network.empty()||k.second==network)){out.merge(p.estimate);found=true;}return found;}
void Engine::loadAlerts(){
 std::ifstream f(std::filesystem::path(alertsPath_),std::ios::binary);if(!f)return;std::string text((std::istreambuf_iterator<char>(f)),std::istreambuf_iterator<char>());
 auto j=Json::parse(text,nullptr,false);if(!j.is_object()){alertsWritable_=false;alertsError_=L"unreadable";return;}
 alertPrefs_=preferencesFromJson(j.value("preferences",Json::object()));alertMemory_=memoryFromJson(j.value("memory",Json::object()));
}
void Engine::saveAlerts(){
 if(!alertsWritable_)return;auto body=Json{{"version",1},{"preferences",preferencesJson(alertPrefs_)},{"memory",memoryJson(alertMemory_)}}.dump();auto temp=alertsPath_+L".tmp";
 {std::ofstream f(std::filesystem::path(temp),std::ios::binary|std::ios::trunc);f.write(body.data(),static_cast<std::streamsize>(body.size()));if(!f){alertsError_=L"save";return;}}
 alertsError_=MoveFileExW(temp.c_str(),alertsPath_.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)?L"":L"save";
}
void Engine::ingestAlerts(const Batch& b,double start,double end){
 if(!alertPrefs_.enabled)return;if(collector.paused){alerts_.resetContinuity();return;}
 auto today=dayKey();bool reloaded=false;
 if(dailyDay_!=today){dailyWrites_.clear();for(auto& r:store_.rows(today,today,true))dailyWrites_[r.key]=r.bytes.write;for(auto& [k,p]:pending_)if(k.first==today)for(auto& [key,r]:p.rows)dailyWrites_[key]=add(dailyWrites_[key],r.bytes.write);dailyDay_=today;reloaded=true;}
 // ETW sees every write, so a tracked app without events in this interval wrote nothing (unlike macOS counters, which can be unreadable).
 std::map<std::wstring,AlertSample> processes;for(auto& key:alerts_.keys())processes[key]={};
 for(auto& r:b.rows){auto& s=processes[r.key];s.name=r.name;s.written=add(s.written,r.bytes.write);if(!reloaded&&(r.day.empty()||r.day==today))dailyWrites_[r.key]=add(dailyWrites_[r.key],r.bytes.write);}
 if(!alerts_.ingest(start,end,processes,dailyWrites_,today,alertPrefs_,alertMemory_).empty())saveAlerts();
}
Json Engine::alertsResponse(const Json& q){
 std::lock_guard g(mutex_);auto today=dayKey();auto list=rows(today,today,L"");std::map<std::wstring,std::pair<std::wstring,uint64_t>> apps;
 for(auto& r:list)if(r.bytes.write>0)apps[r.key]={r.name,r.bytes.write};
 auto fileName=[](const std::wstring& key){auto at=key.find_last_of(L"\\/");return at==std::wstring::npos?key:key.substr(at+1);};
 for(auto& a:alertMemory_.recent)apps.try_emplace(a.key,a.name,0);for(auto& [k,p]:alertPrefs_.overrides)apps.try_emplace(k,fileName(k),0);for(auto& k:alertPrefs_.ignored)apps.try_emplace(k,fileName(k),0);for(auto& [k,t]:alertPrefs_.snoozedUntil)apps.try_emplace(k,fileName(k),0);
 std::vector<std::pair<std::wstring,std::pair<std::wstring,uint64_t>>> sorted(apps.begin(),apps.end());std::sort(sorted.begin(),sorted.end(),[](auto& a,auto& b){return a.second.second!=b.second.second?a.second.second>b.second.second:_wcsicmp(a.second.first.c_str(),b.second.first.c_str())<0;});
 Json appList=Json::array();for(auto& [k,v]:sorted){if(appList.size()>=400)break;appList.push_back({{"key",alertUtf8(k)},{"name",alertUtf8(v.first)},{"today",v.second}});}
 Json recent=Json::array();for(auto& a:alertMemory_.recent)recent.push_back(alertJson(a));
 Json response={{"ok",true},{"preferences",preferencesJson(alertPrefs_)},{"recent",recent},{"apps",appList},{"error",alertUtf8(alertsError_)},{"now",now()}};
 if(q.contains("key")&&q["key"].is_string()){Json minutes=Json::array();for(auto& m:alerts_.minutes(alertWide(q["key"].get<std::string>()),now()))minutes.push_back({{"minute",m.minute},{"bytes",m.bytes},{"seconds",m.seconds}});response["minutes"]=minutes;}
 return response;
}
Json Engine::setAlerts(const Json& q){
 std::lock_guard g(mutex_);auto next=alertPrefs_;
 if(q.contains("enabled"))next.enabled=q.at("enabled").get<bool>();
 if(q.contains("policy")){auto p=policyFromJson(q["policy"]);if(!validPolicy(p))return {{"ok",false},{"error","policy"}};next.policy=p;}
 if(q.contains("key")){auto key=alertWide(q.at("key").get<std::string>());if(key.empty()||key.size()>2048)return {{"ok",false},{"error","key"}};
  if(q.contains("state")){auto state=q.at("state").get<std::string>();if(state!="active"&&state!="snoozed"&&state!="ignored")return {{"ok",false},{"error","state"}};next.ignored.erase(key);next.snoozedUntil.erase(key);
   if(state=="ignored"){if(next.ignored.size()>=AlertEngine::capacity)return {{"ok",false},{"error","limit"}};next.ignored.insert(key);}
   if(state=="snoozed"){if(next.snoozedUntil.size()>=AlertEngine::capacity)return {{"ok",false},{"error","limit"}};next.snoozedUntil[key]=now()+3600;}}
  if(q.contains("override")){if(q["override"].is_null())next.overrides.erase(key);else{auto p=policyFromJson(q["override"]);if(!validPolicy(p))return {{"ok",false},{"error","policy"}};if(!next.overrides.count(key)&&next.overrides.size()>=AlertEngine::capacity)return {{"ok",false},{"error","limit"}};next.overrides[key]=p;}}
 }
 if(next.enabled!=alertPrefs_.enabled){alerts_.clear();dailyDay_.clear();}
 alertPrefs_=std::move(next);saveAlerts();return {{"ok",true},{"saved",alertsError_.empty()}};
}
Json Engine::trend(const Json& q,const std::wstring& since,const std::wstring& until,const std::wstring& network){
 Json points=Json::array();auto mode=q.value("mode",std::string{});
 auto point=[](const std::wstring& label,const Bytes& b,uint64_t estDown,uint64_t estUp,bool net,bool est,bool disk){return Json{{"label",utf8(label)},{"down",b.down},{"up",b.up},{"read",b.read},{"write",b.write},{"estDown",estDown},{"estUp",estUp},{"net",net},{"est",est},{"disk",disk}};};
 if(mode=="hours"){
  auto day=wide(q.value("day",std::string{}));if(day.size()!=10||day[4]!=L'-'||day[7]!=L'-')return points;auto from=localHour(day,0),to=localHour(day,24);auto hours=store_.hours(from,to,network);
  for(auto& [k,p]:pending_)if(network.empty()||k.second==network)for(auto& [h,v]:p.hours)if(h>=from&&h<to)hours[h].merge(v);
  for(int i=0;i<24;++i){auto it=hours.find(localHour(day,i));wchar_t label[8];swprintf(label,8,L"%02d:00",i);if(it==hours.end())points.push_back(point(label,{},0,0,false,false,false));else{auto& h=it->second;points.push_back(point(label,h.bytes,h.estDown,h.estUp,true,true,h.bytes.read||h.bytes.write));}}
 }else if(mode=="days"){
  auto first=since;if(first<L"1970-01-01"){auto f=store_.firstDay();for(auto& [k,p]:pending_)if(f.empty()||k.first<f)f=k.first;first=f.empty()?until:f;}
  // Charts show at most the last 60 days; totals above still cover the whole period.
  auto floor=addDays(until,-59);if(first<floor)first=floor;
  auto totals=store_.days(first,until,network);
  for(auto& [k,p]:pending_){if(k.first<first||k.first>until)continue;auto& t=totals[k.first];if(network.empty()||k.second==network){t.bytes.down=add(t.bytes.down,p.physical.down);t.bytes.up=add(t.bytes.up,p.physical.up);t.estDown=add(t.estDown,p.estimate.down);t.estUp=add(t.estUp,p.estimate.up);t.physical=t.estimated=true;}for(auto& [key,r]:p.rows){t.bytes.read=add(t.bytes.read,r.bytes.read);t.bytes.write=add(t.bytes.write,r.bytes.write);t.disk=t.disk||r.bytes.read||r.bytes.write;}}
  for(auto d=first;d<=until&&points.size()<62;d=addDays(d,1)){auto it=totals.find(d);auto label=d.substr(5,2)+L"/"+d.substr(8,2);if(it==totals.end())points.push_back(point(label,{},0,0,false,false,false));else{auto& t=it->second;points.push_back(point(label,t.bytes,t.estDown,t.estUp,t.physical,t.estimated,t.disk));}}
 }
 return points;
}
std::vector<Row> Engine::rows(const std::wstring& since,const std::wstring& until,const std::wstring& network){auto rows=store_.rows(since,until,false,-1,network);auto disk=store_.rows(since,until,true,-1,network);std::map<std::wstring,Row> combined;for(auto& r:rows)combined[r.key]=r;for(auto& r:disk)combined[r.key]=r;for(auto& [k,p]:pending_)if(k.first>=since&&k.first<=until&&(network.empty()||k.second==network))for(auto& [name,r]:p.rows){auto& a=combined[name];a.key=r.key;a.name=r.name;a.proxy=r.proxy;a.bytes.merge(r.bytes);}rows.clear();for(auto& [k,r]:combined)rows.push_back(r);return rows;}
Bytes Engine::physical(const std::wstring& since,const std::wstring& until,const std::wstring& network){auto b=store_.physical(since,until,network);for(auto& [k,p]:pending_)if(k.first>=since&&k.first<=until&&(network.empty()||k.second==network))b.merge(p.physical);return b;}
void Engine::start(){collector.start();DWORD paused=0,size=sizeof(paused);RegGetValueW(HKEY_LOCAL_MACHINE,L"SOFTWARE\\FlowCatWindows",L"Paused",RRF_RT_REG_DWORD,nullptr,&paused,&size);collector.setPaused(paused!=0);DWORD wifi=1;size=sizeof(wifi);RegGetValueW(HKEY_LOCAL_MACHINE,L"SOFTWARE\\FlowCatWindows",L"WifiNames",RRF_RT_REG_DWORD,nullptr,&wifi,&size);collector.identifyNetworks=wifi!=0;worker_=std::thread([this]{winrt::init_apartment();auto health=diskHealth();{std::lock_guard g(mutex_);health_=std::move(health);}unsigned tick=0;while(!quit_){for(int i=0;i<20&&!quit_;++i)Sleep(100);if(quit_)break;sample();++tick;if(tick%30==0)flush();if(tick%300==0){auto refreshed=diskHealth();std::lock_guard g(mutex_);health_=std::move(refreshed);}}winrt::uninit_apartment();});}
void Engine::stop(){quit_=true;if(worker_.joinable())worker_.join();collector.stop();sample();{std::lock_guard g(mutex_);settle({});}flush();}
static bool date(const std::string& s){if(s.size()!=10)return false;for(size_t i=0;i<10;++i)if(i==4||i==7){if(s[i]!='-')return false;}else if(s[i]<'0'||s[i]>'9')return false;return true;}
Json Engine::request(const Json& q){
 if(q.value("protocol",0)!=1)return {{"ok",false},{"error","protocol"}};
 auto op=q.value("op",std::string("snapshot"));
 if(op=="autostart"){
  bool enabled=q.at("enabled").get<bool>();SC_HANDLE manager=OpenSCManagerW(nullptr,nullptr,SC_MANAGER_CONNECT);if(!manager)return {{"ok",false},{"error","service-manager"}};
  SC_HANDLE service=OpenServiceW(manager,ServiceName,SERVICE_CHANGE_CONFIG|SERVICE_QUERY_CONFIG);if(!service){CloseServiceHandle(manager);return {{"ok",false},{"error","service-config"}};}
  DWORD bytes=0;QueryServiceConfigW(service,nullptr,0,&bytes);std::vector<BYTE> buffer(bytes);auto config=reinterpret_cast<QUERY_SERVICE_CONFIGW*>(buffer.data());bool queried=bytes&&QueryServiceConfigW(service,config,bytes,&bytes);DWORD previous=queried?config->dwStartType:SERVICE_AUTO_START;
  bool changed=queried&&ChangeServiceConfigW(service,SERVICE_NO_CHANGE,enabled?SERVICE_AUTO_START:SERVICE_DEMAND_START,SERVICE_NO_CHANGE,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr);
  HKEY key=nullptr;bool saved=false;if(changed&&RegCreateKeyExW(HKEY_LOCAL_MACHINE,L"SOFTWARE\\FlowCatWindows",0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr)==ERROR_SUCCESS){DWORD value=enabled;saved=RegSetValueExW(key,L"StartAutomatically",0,REG_DWORD,reinterpret_cast<BYTE*>(&value),sizeof(value))==ERROR_SUCCESS;RegCloseKey(key);}
  if(changed&&!saved)ChangeServiceConfigW(service,SERVICE_NO_CHANGE,previous,SERVICE_NO_CHANGE,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr);CloseServiceHandle(service);CloseServiceHandle(manager);return {{"ok",changed&&saved}};
 }
 if(op=="pause"){bool paused=q.at("paused").get<bool>();collector.setPaused(paused);HKEY key;if(RegCreateKeyExW(HKEY_LOCAL_MACHINE,L"SOFTWARE\\FlowCatWindows",0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr)==ERROR_SUCCESS){DWORD v=paused;RegSetValueExW(key,L"Paused",0,REG_DWORD,reinterpret_cast<BYTE*>(&v),sizeof(v));RegCloseKey(key);}return {{"ok",true}};}
 if(op=="wifi"){bool enabled=q.at("enabled").get<bool>();collector.identifyNetworks=enabled;HKEY key;if(RegCreateKeyExW(HKEY_LOCAL_MACHINE,L"SOFTWARE\\FlowCatWindows",0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr)==ERROR_SUCCESS){DWORD v=enabled;RegSetValueExW(key,L"WifiNames",0,REG_DWORD,reinterpret_cast<BYTE*>(&v),sizeof(v));RegCloseKey(key);}return {{"ok",true}};}
 if(op=="alerts")return alertsResponse(q);
 if(op=="alerts-set")return setAlerts(q);
 if(op=="health"){auto health=diskHealth();std::lock_guard g(mutex_);health_=std::move(health);return {{"ok",true}};}
 if(op!="snapshot"&&op!="csv")return {{"ok",false},{"error","operation"}};
 auto start=q.value("since",std::string("0000-00-00")),end=q.value("until",utf8(dayKey())),net=q.value("network",std::string{});
 if(!date(start)||!date(end)||start>end||net.size()>128)return {{"ok",false},{"error","query"}};
 if(op=="csv"){flush();std::lock_guard g(mutex_);auto csv=store_.csvData(wide(start),wide(end),wide(net));if(csv.size()>7*1024*1024)return {{"ok",false},{"error","export-too-large"}};return {{"ok",saved_},{"csv",csv}};}
 std::lock_guard g(mutex_);Json response={{"ok",true},{"paused",collector.paused.load()},{"identifyNetworks",collector.identifyNetworks.load()},{"error",collector.error.load()},{"lost",collector.lost.load()},{"saved",saved_&&store_.ok()},{"saveError",utf8(store_.error())},{"network",utf8(network_)},{"rates",bytesJson(rates_)},{"events",collector.eventCount.load()},{"parseErrors",collector.parseErrors.load()},{"unattributedDisk",collector.unattributedDisk.load()},{"alertsEnabled",alertPrefs_.enabled}};
 // The tray turns new entries into Windows notifications; it only needs the latest few.
 response["alerts"]=Json::array();for(auto& a:alertMemory_.recent){if(response["alerts"].size()>=5)break;response["alerts"].push_back(alertJson(a));}
 if(q.value("summaryOnly",false))return response;
 response["physical"]=bytesJson(physical(wide(start),wide(end),wide(net)));Bytes estimated;response["hasEstimate"]=estimate(wide(start),wide(end),wide(net),estimated);response["estimate"]=bytesJson(estimated);
 if(q.contains("trend")&&q["trend"].is_object())response["trend"]=trend(q["trend"],wide(start),wide(end),wide(net));
 response["rows"]=Json::array();
 for(auto& r:rows(wide(start),wide(end),wide(net))){if(response["rows"].size()>=10000){response["truncated"]=true;break;}response["rows"].push_back({{"key",utf8(r.key)},{"name",utf8(r.name)},{"proxy",r.proxy},{"bytes",bytesJson(r.bytes)}});}
 std::set<std::wstring> networks;for(auto& s:store_.networks())if(s!=L"全部网络")networks.insert(s);for(auto& [k,p]:pending_)if(k.second!=L"全部网络")networks.insert(k.second);response["networks"]=Json::array();for(auto& n:networks)response["networks"].push_back(utf8(n));
 response["health"]=Json::array();for(auto& d:health_)response["health"].push_back({{"name",utf8(d.name)},{"bus",utf8(d.bus)},{"status",utf8(d.status)},{"temperature",utf8(d.temperature)},{"wear",utf8(d.wear)},{"read",utf8(d.read)},{"write",utf8(d.write)},{"hours",utf8(d.hours)},{"errors",utf8(d.errors)}});return response;
}
}
