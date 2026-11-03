#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <cwchar>
#include <cwctype>
#include <string>
#include <vector>
namespace fc {
inline uint64_t add(uint64_t a, uint64_t b) { return b > UINT64_MAX-a ? UINT64_MAX : a+b; }
struct Bytes {
 uint64_t down=0, up=0, read=0, write=0;
 void merge(const Bytes& b) { down=add(down,b.down);up=add(up,b.up);read=add(read,b.read);write=add(write,b.write); }
 uint64_t total(bool disk) const { return disk ? add(read,write) : add(down,up); }
};
inline uint64_t delta(uint64_t now,uint64_t before) { return now>=before ? now-before : 0; }
// Three significant digits keep rows readable; round first so 9.996 becomes "10.0", not "10.00".
inline std::wstring significant(double v) {
 double two=std::round(v*100)/100, one=std::round(v*10)/10; wchar_t b[64];
 if(two<10) swprintf(b,64,L"%.2f",two); else if(one<100) swprintf(b,64,L"%.1f",one); else swprintf(b,64,L"%.0f",std::round(v));
 return b;
}
inline std::wstring volume(uint64_t n) {
 static const wchar_t* units[]={L"B",L"KB",L"MB",L"GB",L"TB",L"PB"};
 double v=static_cast<double>(n); int i=0; while(v>=1000 && i<5) {v/=1000;++i;}
 return i ? significant(v)+L" "+units[i] : std::to_wstring(n)+L" B";
}
inline bool relay(std::wstring name) {
 std::transform(name.begin(),name.end(),name.begin(),::towlower);
 const std::vector<std::wstring> names={L"mihomo.exe",L"verge-mihomo.exe",L"clash.exe",L"clash-meta.exe",L"sing-box.exe",L"tailscaled.exe",L"tailscale-ipn.exe",L"xray.exe",L"v2ray.exe"};
 return std::find(names.begin(),names.end(),name)!=names.end();
}
struct Row { std::wstring key,name; Bytes bytes; bool proxy=false; std::wstring day; };
}
