#include "alerts.h"
#include <algorithm>
#include <cmath>
namespace fc {
using Json=nlohmann::json;
static uint64_t plus(uint64_t a,uint64_t b){return b>UINT64_MAX-a?UINT64_MAX:a+b;}
static const wchar_t* kindName(AlertKind k){return k==AlertKind::Sustained?L"sustained":k==AlertKind::Hourly?L"hourly":L"daily";}
void AlertEngine::resetContinuity(){
 lastEnd_=-1;
 for(auto& [key,item]:series_){for(auto& slot:item.slots)slot.highSeconds=0;item.recoveredSince.clear();item.continuousSince=-1;}
}
std::vector<WriteAlert> AlertEngine::ingest(double start,double end,const std::map<std::wstring,AlertSample>& processes,const std::map<std::wstring,uint64_t>& daily,const std::wstring& today,const AlertPreferences& preferences,AlertMemory& memory){
 double duration=end-start;
 if(!preferences.enabled||duration<=0||duration>=45){resetContinuity();return {};}
 if(lastEnd_>=0&&std::abs(start-lastEnd_)>1)resetContinuity();
 lastEnd_=end;
 for(auto it=series_.begin();it!=series_.end();)it=end-it->second.lastSeen<3600?std::next(it):series_.erase(it);
 for(auto it=memory.lastNotified.begin();it!=memory.lastNotified.end();)it=end-it->second<172800?std::next(it):memory.lastNotified.erase(it);
 std::vector<std::pair<std::wstring,AlertSample>> writers;for(auto& p:processes)if(p.second.written>0)writers.push_back(p);
 std::sort(writers.begin(),writers.end(),[](auto& a,auto& b){return a.second.written>b.second.written;});
 for(auto& [key,process]:writers){
  if(preferences.ignored.count(key)){series_.erase(key);continue;}
  if(!series_.count(key)){if(series_.size()>=capacity)continue;Series s;s.name=process.name;s.lastSeen=end;series_[key]=s;}
 }
 auto minute=static_cast<int64_t>(std::floor(end/60));std::vector<WriteAlert> alerts;
 for(auto it=series_.begin();it!=series_.end();){
  auto& key=it->first;auto& item=it->second;
  if(preferences.ignored.count(key)){it=series_.erase(it);continue;}
  auto override=preferences.overrides.find(key);const AlertPolicy& policy=override!=preferences.overrides.end()?override->second:preferences.policy;
  auto process=processes.find(key);uint64_t written=process!=processes.end()?process->second.written:0;
  if(written>0){item.lastSeen=end;item.name=process->second.name;}
  if(process==processes.end()){for(auto& slot:item.slots)slot.highSeconds=0;item.recoveredSince.clear();item.continuousSince=-1;++it;continue;}
  if(item.continuousSince<0)item.continuousSince=start;
  double cursor=start;uint64_t remaining=written;
  while(cursor<end){
   auto m=static_cast<int64_t>(std::floor(cursor/60));double next=std::min(end,static_cast<double>(m+1)*60);double seconds=next-cursor;size_t slot=static_cast<size_t>(((m%61)+61)%61);
   if(item.slots[slot].minute!=m)item.slots[slot]=AlertMinute{m};
   uint64_t part=next==end?remaining:std::min(remaining,static_cast<uint64_t>(static_cast<double>(written)*seconds/duration));remaining-=part;
   item.slots[slot].bytes=plus(item.slots[slot].bytes,part);item.slots[slot].seconds+=seconds;
   if(policy.sustainedMBps>0&&static_cast<double>(written)/duration>=policy.sustainedMBps*1e6)item.slots[slot].highSeconds+=seconds;
   cursor=next;
  }
  uint64_t tenBytes=0,hourBytes=0;double tenSeconds=0,high=0,hourSeconds=0;
  for(auto& s:item.slots){if(s.minute>=minute-10&&s.minute<minute){tenBytes=plus(tenBytes,s.bytes);tenSeconds+=s.seconds;high+=s.highSeconds;}if(s.minute>minute-60&&s.minute<=minute){hourBytes=plus(hourBytes,s.bytes);hourSeconds+=s.seconds;}}
  auto found=daily.find(key);uint64_t dayBytes=found!=daily.end()?found->second:0;
  struct Candidate{AlertKind kind;bool reached;uint64_t bytes;double seconds;};
  Candidate candidates[]={
   {AlertKind::Sustained,policy.sustainedMBps>0&&end-item.continuousSince>=600&&tenSeconds>=570&&high>=480,tenBytes,tenSeconds},
   {AlertKind::Hourly,policy.hourlyGB>0&&static_cast<double>(hourBytes)>=policy.hourlyGB*1e9,hourBytes,hourSeconds},
   {AlertKind::Daily,written>0&&policy.dailyGB>0&&static_cast<double>(dayBytes)>=policy.dailyGB*1e9,dayBytes,0}};
  std::vector<WriteAlert> pending;
  for(auto& c:candidates){
   auto notifyKey=key+L":"+kindName(c.kind)+(c.kind==AlertKind::Daily?L":"+today:L"");
   if(c.reached){
    item.recoveredSince.erase(c.kind);double cooldown=c.kind==AlertKind::Daily?172800:3600;
    auto last=memory.lastNotified.find(notifyKey);bool deduped=last!=memory.lastNotified.end()&&end-last->second<cooldown;
    auto snooze=preferences.snoozedUntil.find(key);bool snoozed=snooze!=preferences.snoozedUntil.end()&&snooze->second>end;
    if((c.kind==AlertKind::Daily||!item.active.count(c.kind))&&!deduped&&!snoozed){WriteAlert a;a.date=end;a.key=key;a.name=item.name;a.kind=c.kind;a.bytes=c.bytes;a.seconds=c.seconds;pending.push_back(a);memory.lastNotified[notifyKey]=end;item.active.insert(c.kind);}
   }else if(c.kind!=AlertKind::Daily){
    auto r=item.recoveredSince.try_emplace(c.kind,end).first;if(end-r->second>=300)item.active.erase(c.kind);
   }
  }
  // One notification per application per sample even if several rules cross together.
  if(!pending.empty()){auto a=pending.front();a.id=++memory.serial;alerts.push_back(a);}
  ++it;
 }
 memory.recent.insert(memory.recent.begin(),alerts.begin(),alerts.end());if(memory.recent.size()>40)memory.recent.resize(40);
 return alerts;
}
std::vector<AlertMinute> AlertEngine::minutes(const std::wstring& key,double now) const{
 std::vector<AlertMinute> result;auto it=series_.find(key);if(it==series_.end())return result;auto m=static_cast<int64_t>(std::floor(now/60));
 for(auto& s:it->second.slots)if(s.minute>m-60&&s.minute<=m)result.push_back(s);
 std::sort(result.begin(),result.end(),[](auto& a,auto& b){return a.minute<b.minute;});return result;
}
std::string alertUtf8(const std::wstring& s){
 std::string out;for(size_t i=0;i<s.size();++i){uint32_t c=static_cast<uint32_t>(s[i]);
  if(sizeof(wchar_t)==2&&c>=0xD800&&c<0xDC00&&i+1<s.size()){uint32_t d=static_cast<uint32_t>(s[i+1]);if(d>=0xDC00&&d<0xE000){c=0x10000+((c-0xD800)<<10)+(d-0xDC00);++i;}}
  if(c<0x80)out+=static_cast<char>(c);else if(c<0x800){out+=static_cast<char>(0xC0|(c>>6));out+=static_cast<char>(0x80|(c&0x3F));}
  else if(c<0x10000){out+=static_cast<char>(0xE0|(c>>12));out+=static_cast<char>(0x80|((c>>6)&0x3F));out+=static_cast<char>(0x80|(c&0x3F));}
  else{out+=static_cast<char>(0xF0|(c>>18));out+=static_cast<char>(0x80|((c>>12)&0x3F));out+=static_cast<char>(0x80|((c>>6)&0x3F));out+=static_cast<char>(0x80|(c&0x3F));}
 }return out;
}
std::wstring alertWide(const std::string& s){
 std::wstring out;for(size_t i=0;i<s.size();){unsigned char b=static_cast<unsigned char>(s[i]);uint32_t c=0;int n=0;
  if(b<0x80){c=b;n=1;}else if((b>>5)==6){c=b&0x1F;n=2;}else if((b>>4)==14){c=b&0x0F;n=3;}else if((b>>3)==30){c=b&0x07;n=4;}else{++i;continue;}
  if(i+n>s.size())break;for(int k=1;k<n;++k)c=(c<<6)|(static_cast<unsigned char>(s[i+k])&0x3F);i+=n;
  if(sizeof(wchar_t)==2&&c>=0x10000){c-=0x10000;out+=static_cast<wchar_t>(0xD800+(c>>10));out+=static_cast<wchar_t>(0xDC00+(c&0x3FF));}else out+=static_cast<wchar_t>(c);
 }return out;
}
bool validPolicy(const AlertPolicy& p){
 auto in=[](double v,std::initializer_list<double> list){return std::find(list.begin(),list.end(),v)!=list.end();};
 return in(p.sustainedMBps,{0,0.25,0.5,1,2,5,10})&&in(p.hourlyGB,{0,0.5,1,2,5,10,20,50})&&in(p.dailyGB,{0,2,5,10,20,50,100,500});
}
static Json policyJson(const AlertPolicy& p){return {{"sustainedMBps",p.sustainedMBps},{"hourlyGB",p.hourlyGB},{"dailyGB",p.dailyGB}};}
AlertPolicy policyFromJson(const Json& j){AlertPolicy p;if(!j.is_object())return p;p.sustainedMBps=j.value("sustainedMBps",p.sustainedMBps);p.hourlyGB=j.value("hourlyGB",p.hourlyGB);p.dailyGB=j.value("dailyGB",p.dailyGB);return p;}
Json preferencesJson(const AlertPreferences& v){
 Json overrides=Json::object(),ignored=Json::array(),snoozed=Json::object();
 for(auto& [k,p]:v.overrides)overrides[alertUtf8(k)]=policyJson(p);for(auto& k:v.ignored)ignored.push_back(alertUtf8(k));for(auto& [k,t]:v.snoozedUntil)snoozed[alertUtf8(k)]=t;
 return {{"enabled",v.enabled},{"policy",policyJson(v.policy)},{"overrides",overrides},{"ignored",ignored},{"snoozedUntil",snoozed}};
}
AlertPreferences preferencesFromJson(const Json& j){
 AlertPreferences v;if(!j.is_object())return v;v.enabled=j.value("enabled",false);auto p=policyFromJson(j.value("policy",Json::object()));if(validPolicy(p))v.policy=p;
 if(j.contains("overrides")&&j["overrides"].is_object())for(auto& [k,o]:j["overrides"].items()){auto policy=policyFromJson(o);if(validPolicy(policy)&&v.overrides.size()<AlertEngine::capacity)v.overrides[alertWide(k)]=policy;}
 if(j.contains("ignored")&&j["ignored"].is_array())for(auto& k:j["ignored"])if(k.is_string()&&v.ignored.size()<AlertEngine::capacity)v.ignored.insert(alertWide(k.get<std::string>()));
 if(j.contains("snoozedUntil")&&j["snoozedUntil"].is_object())for(auto& [k,t]:j["snoozedUntil"].items())if(t.is_number()&&v.snoozedUntil.size()<AlertEngine::capacity)v.snoozedUntil[alertWide(k)]=t.get<double>();
 return v;
}
Json alertJson(const WriteAlert& a){return {{"id",a.id},{"date",a.date},{"key",alertUtf8(a.key)},{"name",alertUtf8(a.name)},{"kind",static_cast<int>(a.kind)},{"bytes",a.bytes},{"seconds",a.seconds}};}
Json memoryJson(const AlertMemory& m){
 Json recent=Json::array(),last=Json::object();for(auto& a:m.recent)recent.push_back(alertJson(a));for(auto& [k,t]:m.lastNotified)last[alertUtf8(k)]=t;
 return {{"recent",recent},{"serial",m.serial},{"lastNotified",last}};
}
AlertMemory memoryFromJson(const Json& j){
 AlertMemory m;if(!j.is_object())return m;m.serial=j.value("serial",uint64_t{});
 if(j.contains("recent")&&j["recent"].is_array())for(auto& a:j["recent"]){if(!a.is_object()||m.recent.size()>=40)continue;WriteAlert w;w.id=a.value("id",uint64_t{});w.date=a.value("date",0.0);w.key=alertWide(a.value("key",std::string{}));w.name=alertWide(a.value("name",std::string{}));w.kind=static_cast<AlertKind>(std::clamp(a.value("kind",0),0,2));w.bytes=a.value("bytes",uint64_t{});w.seconds=a.value("seconds",0.0);m.recent.push_back(w);}
 if(j.contains("lastNotified")&&j["lastNotified"].is_object())for(auto& [k,t]:j["lastNotified"].items())if(t.is_number())m.lastNotified[alertWide(k)]=t.get<double>();
 return m;
}
}
