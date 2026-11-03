#pragma once
#include "collector.h"
#include "store.h"
#include "health.h"
#include "common.h"
#include "alerts.h"
#include <optional>
namespace fc {
struct Pending {std::map<std::wstring,Row> rows;Bytes physical,estimate;std::map<int64_t,Hour> hours;};
class Engine {
 public:
 explicit Engine(const std::wstring& directory);
 static double now();
 void start();void stop();Json request(const Json& query);
 Collector collector;
 private:
 Store store_;std::mutex mutex_;std::thread worker_;std::atomic<bool> quit_{false};
 std::map<std::pair<std::wstring,std::wstring>,Pending> pending_;
 Bytes rates_;
 // The previous interval waits one sample for late ETW events before its LAN estimate is settled.
 struct Interval{Bytes physical,lan;std::wstring day,network;int64_t hour=0;};std::optional<Interval> open_;void settle(const Bytes& late);std::wstring network_=L"全部网络";std::vector<DiskHealth> health_;bool saved_=true;
 AlertEngine alerts_;AlertPreferences alertPrefs_;AlertMemory alertMemory_;std::wstring alertsPath_,alertsError_,dailyDay_;bool alertsWritable_=true;double lastSample_=-1;std::map<std::wstring,uint64_t> dailyWrites_;
 void sample();void flush();void loadAlerts();void saveAlerts();void ingestAlerts(const Batch& b,double start,double end);Json alertsResponse(const Json& q);Json setAlerts(const Json& q);Json trend(const Json& q,const std::wstring& since,const std::wstring& until,const std::wstring& network);
 std::vector<Row> rows(const std::wstring& since,const std::wstring& until,const std::wstring& network);
 Bytes physical(const std::wstring& since,const std::wstring& until,const std::wstring& network);
 bool estimate(const std::wstring& since,const std::wstring& until,const std::wstring& network,Bytes& out);
};
Json bytesJson(const Bytes& b);Bytes bytesFromJson(const Json& j);
// Local calendar helpers for hourly buckets; hours follow local time, including half-hour zones.
int64_t localHour(const std::wstring& day,int hour);int64_t currentHour();std::wstring addDays(const std::wstring& day,int days);
}
