#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <map>
#include "core.h"
struct sqlite3;struct sqlite3_stmt;
namespace fc {
// One local hour: bytes.down/up are adapter totals, bytes.read/write process disk I/O, est* the LAN-excluded estimate.
struct Hour { Bytes bytes; uint64_t estDown=0,estUp=0; void merge(const Hour& h){bytes.merge(h.bytes);estDown=add(estDown,h.estDown);estUp=add(estUp,h.estUp);} };
struct DayTotal { Bytes bytes; uint64_t estDown=0,estUp=0; bool physical=false,estimated=false,disk=false; };
class Store {
 public:
 explicit Store(const std::wstring& directory); ~Store();
 Store(const Store&)=delete;Store& operator=(const Store&)=delete;
 bool ok() const {return db_!=nullptr && error_.empty();} std::wstring error() const{return error_;}
 bool put(const std::wstring& day,const std::wstring& network,const std::vector<Row>& rows,const Bytes& physical,const Bytes* estimate=nullptr,const std::map<int64_t,Hour>* hours=nullptr);
 // Estimates and hourly buckets start with 0.3.0; older days simply have no rows.
 bool estimate(const std::wstring& since,const std::wstring& until,const std::wstring& network,Bytes& out);
 std::map<int64_t,Hour> hours(int64_t from,int64_t to,const std::wstring& network=L"");
 std::map<std::wstring,DayTotal> days(const std::wstring& since,const std::wstring& until,const std::wstring& network=L"");
 std::wstring firstDay();
 std::vector<Row> rows(const std::wstring& since,const std::wstring& until,bool disk,int proxy=-1,const std::wstring& network=L"");
 Bytes physical(const std::wstring& since,const std::wstring& until,const std::wstring& network=L"");
 std::vector<std::wstring> networks();
 std::string csvData(const std::wstring& since,const std::wstring& until,const std::wstring& network=L"");
 bool csv(const std::wstring& path,const std::wstring& since,const std::wstring& until);
 private:
 HMODULE dll_=nullptr;sqlite3* db_=nullptr;std::wstring error_;
 int (*open16_)(const void*,sqlite3**)=nullptr;
 int (*close_)(sqlite3*)=nullptr;
 int (*exec_)(sqlite3*,const char*,int(*)(void*,int,char**,char**),void*,char**)=nullptr;
 int (*prepare_)(sqlite3*,const char*,int,sqlite3_stmt**,const char**)=nullptr;
 int (*bindText_)(sqlite3_stmt*,int,const void*,int,void(*)(void*))=nullptr;
 int (*bindInt_)(sqlite3_stmt*,int,int64_t)=nullptr;
 int (*step_)(sqlite3_stmt*)=nullptr;
 int (*finalize_)(sqlite3_stmt*)=nullptr;
 const void* (*text_)(sqlite3_stmt*,int)=nullptr;
 int64_t (*integer_)(sqlite3_stmt*,int)=nullptr;
 bool exec(const char* sql);sqlite3_stmt* prepare(const char* sql);
 void text(sqlite3_stmt*,int,const std::wstring&);bool done(sqlite3_stmt*);
};
std::wstring dataDirectory();
}
