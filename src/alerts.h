#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "../vendor/json.hpp"
namespace fc {
// Disk write alerts, ported rule-for-rule from the macOS DiskAlertEngine. Times are Unix seconds.
struct AlertPolicy { double sustainedMBps=1, hourlyGB=2, dailyGB=10; bool operator==(const AlertPolicy&) const=default; };
struct AlertPreferences {
 bool enabled=false; AlertPolicy policy;
 std::map<std::wstring,AlertPolicy> overrides; std::set<std::wstring> ignored; std::map<std::wstring,double> snoozedUntil;
};
enum class AlertKind { Sustained=0, Hourly=1, Daily=2 };
struct WriteAlert { uint64_t id=0; double date=0; std::wstring key,name; AlertKind kind=AlertKind::Sustained; uint64_t bytes=0; double seconds=0; };
struct AlertMemory {
 std::vector<WriteAlert> recent; uint64_t serial=0;
 // Persists deduplication across restarts. No raw samples are written.
 std::map<std::wstring,double> lastNotified;
};
struct AlertMinute { int64_t minute=-1; uint64_t bytes=0; double seconds=0,highSeconds=0; };
struct AlertSample { std::wstring name; uint64_t written=0; };
class AlertEngine {
 public:
 // Roughly 1 MB of bucket payload at the cap; inactive entries expire after an hour.
 static constexpr size_t capacity=512;
 void resetContinuity(); void clear(){series_.clear();lastEnd_=-1;}
 std::vector<WriteAlert> ingest(double start,double end,const std::map<std::wstring,AlertSample>& processes,const std::map<std::wstring,uint64_t>& daily,const std::wstring& today,const AlertPreferences& preferences,AlertMemory& memory);
 std::vector<AlertMinute> minutes(const std::wstring& key,double now) const;
 size_t size() const{return series_.size();}
 std::vector<std::wstring> keys() const{std::vector<std::wstring> out;for(auto& [k,v]:series_)out.push_back(k);return out;}
 bool active(const std::wstring& key,AlertKind kind) const{auto it=series_.find(key);return it!=series_.end()&&it->second.active.count(kind)>0;}
 private:
 struct Series { std::wstring name; double lastSeen=0,continuousSince=-1; std::array<AlertMinute,61> slots{}; std::set<AlertKind> active; std::map<AlertKind,double> recoveredSince; };
 std::map<std::wstring,Series> series_; double lastEnd_=-1;
};
nlohmann::json preferencesJson(const AlertPreferences& value);
AlertPreferences preferencesFromJson(const nlohmann::json& value);
nlohmann::json alertJson(const WriteAlert& value);
nlohmann::json memoryJson(const AlertMemory& value);
AlertMemory memoryFromJson(const nlohmann::json& value);
// Thresholds are limited to the choices the UI offers so a crafted request cannot store nonsense.
bool validPolicy(const AlertPolicy& value);
AlertPolicy policyFromJson(const nlohmann::json& value);
std::string alertUtf8(const std::wstring& value);
std::wstring alertWide(const std::string& value);
}
