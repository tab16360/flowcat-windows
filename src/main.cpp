#include <winsock2.h>
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <d2d1.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <psapi.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <cmath>
#include <ctime>
#include <set>
#include <condition_variable>
#include "collector.h"
#include "store.h"
#include "health.h"
#include "client.h"
#include "ipc.h"
#include "settings.h"
#include "update.h"
#include <wlanapi.h>
#include "dpi.h"
#include "i18n.h"
#include "alertwindow.h"
using namespace fc;
namespace {
constexpr UINT TRAY=WM_APP+1, TICK=WM_APP+2;
std::unique_ptr<ClientModel> model;
HWND tipWindow,infoTip,infoShown;TOOLINFOW pauseTip{},settingsTip{},bellTip{},moreTip{};
HWND appButton,proxyButton,sortBox;int filterMode=0;
HWND window,list,search,netButton,diskButton,healthButton,pauseButton,exportButton,networkBox,languageBox,settingsButton,startCheck,updateCheck,permissionButton,repairButton,updateButton,healthRefreshButton,wifiCheck,lanCheck,alertsCheck,alertsButton,bellButton,moreButton,prevDay,nextDay,datePicker,diskBox,rankInfo,countInfo,healthInfo;
HFONT font,strongFont;HICON icon;NOTIFYICONDATAW tray{};bool displayPaused=false,displayAlerts=false;bool panel=false,dialogOpen=false,exitRequested=false;UINT taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");ULONGLONG lastActivation=0;HWND periodButtons[4]{};std::wstring actionStatus=L"";std::thread serviceThread;std::atomic<bool> serviceBusy{false};int page=0,period=0,networkPeriod=0,diskPeriod=0,sortColumn=1;std::wstring selectedNetwork,shownCurrent,selectedDay;std::vector<std::wstring> networkNames;
// Panel state mirrored from macOS 1.7: LAN toggle, hover row actions, expanded disk rows, disk picker and alert toasts.
bool includeLAN=true;std::vector<Row> listRows;int hoverRow=-1;std::set<std::wstring> expanded;int selectedDisk=0;std::vector<std::wstring> diskNames;uint64_t lastAlert=0;bool alertsSeeded=false;std::wstring balloonKey;
std::thread updateThread;std::atomic<bool> updateBusy{false};std::mutex updateMutex;Update offeredUpdate;int updateState=0;std::wstring installerPath;bool manualCheck=false;
DpiScale uiScale;
struct ControlLayout { HWND handle; int x,y,width,height; };
std::vector<ControlLayout> controlLayouts;
int px(int value){return uiScale.pixels(value);}
void layoutControls(){
 for(const auto& c:controlLayouts)MoveWindow(c.handle,px(c.x),px(c.y),px(c.width),px(c.height),TRUE);
 RECT r{};GetClientRect(window,&r);
 if(list)MoveWindow(list,px(20),px(446),std::max(1L,r.right-px(40)),std::max(px(40),static_cast<int>(r.bottom)-px(494)),TRUE);
 if(exportButton)MoveWindow(exportButton,r.right-px(130),r.bottom-px(38),px(110),px(26),TRUE);
 if(countInfo)MoveWindow(countInfo,px(20),r.bottom-px(37),px(24),px(24),TRUE);
}
void refreshFonts(){
 auto oldFont=font,oldStrong=strongFont;
 font=CreateFontW(-px(14),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
 strongFont=CreateFontW(-px(14),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
 for(const auto& c:controlLayouts)SendMessageW(c.handle,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
 if(oldFont)DeleteObject(oldFont);if(oldStrong)DeleteObject(oldStrong);
 if(list){auto rows=ImageList_Create(1,px(58),ILC_COLOR32,1,1);if(rows){auto old=ListView_SetImageList(list,rows,LVSIL_SMALL);if(old)ImageList_Destroy(old);}}
 if(infoTip)SendMessageW(infoTip,TTM_SETMAXTIPWIDTH,0,px(340));
}
ID2D1Factory* d2d=nullptr;IDWriteFactory* dwrite=nullptr;ID2D1HwndRenderTarget* target=nullptr;
// Drawing goes through canvas so the preview build can render the same panel into an offscreen bitmap.
ID2D1RenderTarget* canvas=nullptr;
std::wstring shiftDay(const std::wstring& day,int days){std::tm tm{};tm.tm_year=_wtoi(day.substr(0,4).c_str())-1900;tm.tm_mon=_wtoi(day.substr(5,2).c_str())-1;tm.tm_mday=_wtoi(day.substr(8,2).c_str())+days;tm.tm_hour=12;tm.tm_isdst=-1;std::mktime(&tm);wchar_t b[16];wcsftime(b,16,L"%Y-%m-%d",&tm);return b;}
// Periods: 0 today, 1 yesterday, 2 seven days, 3 thirty days, 4 all time, 5 this month, 6 one chosen disk day.
std::wstring since(){if(period==0)return dayKey();if(period==1)return dayKey(-1);if(period==2)return dayKey(-6);if(period==3)return dayKey(-29);if(period==5)return dayKey().substr(0,8)+L"01";if(period==6)return selectedDay;return L"0000-00-00";}
std::wstring until(){return period==1?dayKey(-1):period==6?selectedDay:dayKey();}
bool hourly(){return period==0||period==1||period==6;}
// Network: Today, Yesterday, 7 Days, Month. Disk: Today, 7 Days, 30 Days, All Time.
int periodFor(int index){static const int network[]={0,1,2,5},disk[]={0,2,3,4};return page==0?network[index]:disk[index];}
std::wstring updateText(){switch(updateState){case 1:return tr(L"Checking for updates…",L"正在检查更新…");case 2:return tr(L"Downloading and verifying the update…",L"正在下载并验证更新…");case 3:return tr(L"FlowCat is up to date",L"已经是最新版本");case 4:return tr(L"Update available: ",L"可更新至 ")+wide(offeredUpdate.version);case 5:return tr(L"Update failed. Check your connection and try again.",L"更新失败，请检查网络后重试");case 6:return tr(L"The installer did not start. Try again later.",L"安装未启动，可稍后重试");default:return tr(L"Not checked yet",L"尚未检查更新");}}
void releaseTarget(){if(target){target->Release();target=nullptr;}}
void text(const std::wstring& value,float x,float y,float width,float height,float size,D2D1_COLOR_F color=D2D1::ColorF(0x233044),bool bold=false,DWRITE_TEXT_ALIGNMENT align=DWRITE_TEXT_ALIGNMENT_LEADING){
 IDWriteTextFormat* f=nullptr;ID2D1SolidColorBrush* b=nullptr;
 dwrite->CreateTextFormat(L"Segoe UI",nullptr,bold?DWRITE_FONT_WEIGHT_SEMI_BOLD:DWRITE_FONT_WEIGHT_NORMAL,DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,size,chinese()?L"zh-cn":L"en-us",&f);
 if(!f)return;f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);f->SetTextAlignment(align);canvas->CreateSolidColorBrush(color,&b);if(b){canvas->DrawTextW(value.c_str(),static_cast<UINT32>(value.size()),f,D2D1::RectF(x,y,x+width,y+height),b,D2D1_DRAW_TEXT_OPTIONS_CLIP);b->Release();}f->Release();
}
void fill(float l,float t,float r,float b,UINT32 color,float radius=0){ID2D1SolidColorBrush* brush=nullptr;canvas->CreateSolidColorBrush(D2D1::ColorF(color),&brush);if(!brush)return;if(radius>0)canvas->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(l,t,r,b),radius,radius),brush);else canvas->FillRectangle(D2D1::RectF(l,t,r,b),brush);brush->Release();}
const wchar_t* periodName(){if(page==1){if(period==6)return nullptr;return period==2?tr(L"Last 7 days",L"近 7 天读写"):period==3?tr(L"Last 30 days",L"近 30 天读写"):period==4?tr(L"All time",L"累计读写"):tr(L"Today",L"今日读写");}
 return period==1?tr(L"Yesterday",L"昨日累计"):period==2?tr(L"Last 7 days",L"近 7 天累计"):period==5?tr(L"This month",L"本月累计"):tr(L"Today",L"今日累计");}
// Bars follow the macOS trend: hourly for one day, daily otherwise; gray marks hours or days without records.
void chart(float top,float bottom){
 auto points=model->trend();if(points.empty())return;bool lanOff=page==0&&!includeLAN;
 auto value=[&](const Json& p)->std::pair<bool,uint64_t>{if(page==1)return {p.value("disk",false),p.value("write",uint64_t{})};if(lanOff)return {p.value("est",false),add(p.value("estDown",uint64_t{}),p.value("estUp",uint64_t{}))};return {p.value("net",false),add(p.value("down",uint64_t{}),p.value("up",uint64_t{}))};};
 uint64_t peak=1;for(auto& p:points){auto v=value(p);if(v.first)peak=std::max(peak,v.second);}
 float left=36,right=484,step=(right-left)/static_cast<float>(points.size()),gap=std::min(2.0f,step*0.25f);
 for(size_t i=0;i<points.size();++i){auto v=value(points[i]);float x=left+step*static_cast<float>(i);float h=v.first?std::max(2.0f,(bottom-top)*static_cast<float>(static_cast<double>(v.second)/static_cast<double>(peak))):2.0f;fill(x,bottom-h,x+step-gap,bottom,v.first?0x2663eb:0xdee6f3,v.first&&step>6?1.5f:0);}
 auto label=[&](size_t i){return wide(points[i].value("label",std::string{}));};
 text(label(0),left,bottom+3,90,14,10,D2D1::ColorF(0x617086));text(label(points.size()/2),(left+right)/2-45,bottom+3,90,14,10,D2D1::ColorF(0x617086),false,DWRITE_TEXT_ALIGNMENT_CENTER);
 text(hourly()?std::wstring(L"24:00"):label(points.size()-1),right-90,bottom+3,90,14,10,D2D1::ColorF(0x617086),false,DWRITE_TEXT_ALIGNMENT_TRAILING);
 text(std::wstring(tr(L"Peak ",L"峰值 "))+volume(peak),right-140,top-16,140,14,10,D2D1::ColorF(0x617086),false,DWRITE_TEXT_ALIGNMENT_TRAILING);
}
void drawPanel(float height){std::lock_guard g(model->mutex);
  const auto muted=D2D1::ColorF(0x617086);
  text(tr(L"FlowCat",L"流量喵"),56,20,200,30,20,D2D1::ColorF(0x233044),true);
  bool paused=model->connected&&model->paused();
  if(paused){fill(140,18,320,48,0xfff4d6,8);text(tr(L"Recording paused · ▶ to resume",L"已暂停记录 · 点 ▶ 继续"),148,25,166,20,11,D2D1::ColorF(0x8a5a00),true);}
  else{std::wstring status=!model->connected?tr(L"Service not connected",L"服务未连接"):model->snapshot.value("error",0UL)?std::wstring(tr(L"Collection failed · ",L"采集失败 · "))+std::to_wstring(model->snapshot.value("error",0UL)):tr(L"Recording",L"后台记录中");
  text(status,150,26,170,22,12,muted);}
  if(page<2){
   auto rows=model->rows(page==1);Bytes total;bool lanOff=page==0&&!includeLAN,estimated=model->hasEstimate();
   if(page==0)total=lanOff?model->estimate():model->physical();else for(auto& r:rows)total.merge(r.bytes);
   fill(20,152,500,360,0xffffff,12);
   std::wstring heading=periodName()?periodName():tr(L"Reads and writes · ",L"读写 · ")+selectedDay;if(page==0&&!selectedNetwork.empty())heading+=L" · "+selectedNetwork;
   text(heading,36,164,lanOff?250.0f:440.0f,18,12,muted);
   if(lanOff){fill(296,162,484,182,0xfff4d6,9);text(tr(L"LAN excluded · estimate",L"已扣除局域网 · 估算"),296,165,188,16,10,D2D1::ColorF(0x8a5a00),false,DWRITE_TEXT_ALIGNMENT_CENTER);}
   bool missing=lanOff&&!estimated;
   text(model->loading?std::wstring(tr(L"Loading…",L"正在读取…")):missing?std::wstring(L"—"):volume(total.total(page==1)),36,182,440,42,30,D2D1::ColorF(0x172231),true);
   if(missing)text(tr(L"No LAN-excluded estimate for this period yet.",L"此时段还没有扣除局域网的估算记录。"),36,228,440,18,11,muted);
   else{text((page==0?tr(L"↓ Down  ",L"↓ 下载  "):tr(L"Read  ",L"读取  "))+volume(page==0?total.down:total.read),36,228,230,20,13);
   text((page==0?tr(L"↑ Up  ",L"↑ 上传  "):tr(L"Write  ",L"写入  "))+volume(page==0?total.up:total.write),266,228,220,20,13);}
   chart(266,310);
   fill(36,332,484,333,0xe3e8ef);
   auto r=model->rates();
   text(page==0?(includeLAN?tr(L"Network speed",L"实时网速"):tr(L"Network speed · incl. LAN",L"实时网速 · 含局域网")):tr(L"Live disk activity",L"实时读写"),36,338,220,18,11,muted);
   text(paused?std::wstring(tr(L"Paused",L"已暂停")):page==0?L"↓ "+volume(r.down)+L"/s    ↑ "+volume(r.up)+L"/s":tr(L"R ",L"读 ")+volume(r.read)+L"/s    "+tr(L"W ",L"写 ")+volume(r.write)+L"/s",236,338,248,18,11,D2D1::ColorF(0x233044),true,DWRITE_TEXT_ALIGNMENT_TRAILING);
   text(page==0?(filterMode?tr(L"Proxies",L"代理排行"):tr(L"Apps",L"应用排行")):tr(L"Processes",L"进程排行"),24,374,80,24,13,D2D1::ColorF(0x233044),true);
   text(std::to_wstring(listRows.size()),126,376,26,20,11,muted);
  }else if(page==2){
   auto health=model->health();
   text(tr(L"Metrics reported by the disk",L"磁盘自身报告的指标"),24,116,300,25,16,D2D1::ColorF(0x233044),true);float y=health.size()>1?192.0f:160.0f;
   if(health.empty())text(tr(L"Loading, or Windows exposes no accessible disk.",L"正在读取，或系统未提供可访问的磁盘。"),24,y,470,30,13);
   else{auto& d=health[std::min<size_t>(static_cast<size_t>(selectedDisk),health.size()-1)];
    text(localizedHealth(d.name),24,y,470,28,15,D2D1::ColorF(0x233044),true);y+=34;
    for(auto& field:std::vector<std::pair<std::wstring,std::wstring>>{{tr(L"Bus / status",L"连接 / 状态"),localizedHealth(d.bus+L" / "+d.status)},{tr(L"Temperature",L"温度"),localizedHealth(d.temperature)},{tr(L"Endurance used",L"耐久度已用"),localizedHealth(d.wear)},{tr(L"Host reads",L"累计主机读取"),localizedHealth(d.read)},{tr(L"Host writes",L"累计主机写入"),localizedHealth(d.write)},{tr(L"Power-on time",L"通电时间"),localizedHealth(d.hours)},{tr(L"Media errors",L"介质错误"),localizedHealth(d.errors)}}){fill(20,y-4,500,y+26,0xffffff,6);text(field.first,32,y,180,24,13,muted);text(field.second,215,y,275,24,13);y+=34;}
    text(tr(L"The drive's own endurance estimate, not remaining life.",L"磁盘提供的耐久度估算，不代表剩余寿命。"),24,y+4,470,20,11,muted);}
  }else{
   text(tr(L"Settings",L"设置"),24,118,450,30,21,D2D1::ColorF(0x233044),true);
   text(tr(L"Collector service",L"采集服务"),24,160,270,22,13,muted);
   text(tr(L"Starts tray and collector at boot; turning off keeps this session.",L"同时启动托盘与后台采集；关闭不停止本次记录。"),24,222,470,20,12,muted);
   text(actionStatus,24,282,470,22,12,muted);
   text(tr(L"Network",L"网络"),24,312,270,24,16,D2D1::ColorF(0x233044),true);
   text(tr(L"When off, only All networks is recorded; history is kept.",L"关闭后只记入全部网络；已有历史仍保留。"),24,372,470,20,12,muted);
   text(tr(L"When off, recognized LAN traffic is subtracted as an estimate.",L"关闭后扣除已识别的局域网流量（估算）。"),24,426,470,20,12,muted);
   text(tr(L"Disk write alerts",L"磁盘写入提醒"),24,458,270,24,16,D2D1::ColorF(0x233044),true);
   text(tr(L"Rules run in the collector, even when the panel is closed.",L"规则在采集服务中运行，关闭面板也会检查。"),24,516,470,20,12,muted);
   text(tr(L"Updates",L"应用更新"),24,540,460,24,16,D2D1::ColorF(0x233044),true);
   {std::lock_guard u(updateMutex);text(updateText(),24,562,460,22,13);}
   text(tr(L"Language",L"语言"),24,644,270,24,16,D2D1::ColorF(0x233044),true);
   text(std::wstring(tr(L"FlowCat for Windows ",L"流量喵 Windows "))+VersionW+tr(L" · Local statistics · Apache 2.0",L" · 本地统计 · Apache 2.0 开源"),24,700,470,22,12,muted);
  }
  std::wstring foot;
  if(!model->connected)foot=model->error.empty()?std::wstring(tr(L"Connecting to the collector service…",L"正在连接采集服务")):model->error;
  else if(!model->snapshot.value("saved",true))foot=tr(L"History save failed; collection paused",L"历史保存失败，已暂停采集");
  else if(model->snapshot.value("lost",0UL))foot=tr(L"ETW lost events: ",L"ETW 丢失事件：")+std::to_wstring(model->snapshot.value("lost",0UL));
  else if(page==3)foot=tr(L"Quit Completely saves stats and stops collection.",L"完全退出会保存统计并停止后台采集。");
  float left=page<2?52.0f:24.0f;text(foot,left,height-33,page<2?328.0f:470.0f,23,11,page==3?muted:D2D1::ColorF(0xa66300));
}
void paint(){PAINTSTRUCT ps;BeginPaint(window,&ps);RECT rc;GetClientRect(window,&rc);
 if(!target)d2d->CreateHwndRenderTarget(D2D1::RenderTargetProperties(),D2D1::HwndRenderTargetProperties(window,D2D1::SizeU(rc.right,rc.bottom)),&target);
 if(target){target->SetDpi(static_cast<float>(uiScale.dpi),static_cast<float>(uiScale.dpi));target->BeginDraw();target->Clear(D2D1::ColorF(0xf5f7fa));canvas=target;drawPanel(uiScale.dips(rc.bottom));
  if(target->EndDraw()==D2DERR_RECREATE_TARGET)releaseTarget();
 }DrawIconEx(ps.hdc,px(24),px(23),icon,px(22),px(22),0,nullptr,DI_NORMAL);EndPaint(window,&ps);
}
HWND control(const wchar_t* cls,const wchar_t* title,DWORD style,int x,int y,int w,int h,int id){HWND c=CreateWindowExW(0,cls,title,WS_CHILD|WS_VISIBLE|WS_TABSTOP|style,px(x),px(y),px(w),px(h),window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);controlLayouts.push_back({c,x,y,w,h});return c;}
void addTooltip(HWND button,TOOLINFOW& saved,const wchar_t* label){TOOLINFOW tool{sizeof(tool)};tool.uFlags=TTF_IDISHWND|TTF_SUBCLASS;tool.hwnd=window;tool.uId=reinterpret_cast<UINT_PTR>(button);tool.lpszText=const_cast<wchar_t*>(label);SendMessageW(tipWindow,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tool));saved=tool;}
void retip(TOOLINFOW& tool,const wchar_t* label){tool.lpszText=const_cast<wchar_t*>(label);SendMessageW(tipWindow,TTM_UPDATETIPTEXTW,0,reinterpret_cast<LPARAM>(&tool));}
void drawActionIcon(HDC dc,const RECT& r,bool gear,bool paused){int x=(r.left+r.right)/2,y=(r.top+r.bottom)/2;HPEN pen=CreatePen(PS_SOLID,px(2),RGB(75,91,113));auto oldPen=SelectObject(dc,pen);auto oldBrush=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));if(gear){POINT points[25];for(int i=0;i<24;++i){double a=i*3.141592653589793/12;double radius=px((i%4==1||i%4==2)?9:7);points[i]={x+static_cast<LONG>(std::round(std::cos(a)*radius)),y+static_cast<LONG>(std::round(std::sin(a)*radius))};}points[24]=points[0];Polyline(dc,points,25);Ellipse(dc,x-px(3),y-px(3),x+px(4),y+px(4));}else if(paused){POINT triangle[]={{x-px(4),y-px(7)},{x+px(6),y},{x-px(4),y+px(7)},{x-px(4),y-px(7)}};Polyline(dc,triangle,4);}else{MoveToEx(dc,x-px(4),y-px(7),nullptr);LineTo(dc,x-px(4),y+px(7));MoveToEx(dc,x+px(4),y-px(7),nullptr);LineTo(dc,x+px(4),y+px(7));}SelectObject(dc,oldBrush);SelectObject(dc,oldPen);DeleteObject(pen);}
void drawBell(HDC dc,const RECT& r,bool on){int x=(r.left+r.right)/2,y=(r.top+r.bottom)/2;HPEN pen=CreatePen(PS_SOLID,px(2),RGB(75,91,113));auto oldPen=SelectObject(dc,pen);auto oldBrush=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));
 POINT bell[]={{x-px(7),y+px(4)},{x-px(5),y+px(2)},{x-px(5),y-px(2)},{x-px(3),y-px(5)},{x,y-px(6)},{x+px(3),y-px(5)},{x+px(5),y-px(2)},{x+px(5),y+px(2)},{x+px(7),y+px(4)},{x-px(7),y+px(4)}};Polyline(dc,bell,10);MoveToEx(dc,x-px(2),y+px(7),nullptr);LineTo(dc,x+px(3),y+px(7));
 if(!on){MoveToEx(dc,x-px(8),y-px(8),nullptr);LineTo(dc,x+px(8),y+px(8));}SelectObject(dc,oldBrush);SelectObject(dc,oldPen);DeleteObject(pen);}
void drawDots(HDC dc,const RECT& r){int x=(r.left+r.right)/2,y=(r.top+r.bottom)/2;HBRUSH b=CreateSolidBrush(RGB(75,91,113));auto old=SelectObject(dc,b);auto oldPen=SelectObject(dc,GetStockObject(NULL_PEN));for(int i=-1;i<=1;++i)Ellipse(dc,x+i*px(6)-px(2),y-px(2),x+i*px(6)+px(3),y+px(3));SelectObject(dc,oldPen);SelectObject(dc,old);DeleteObject(b);}
void drawInfo(HDC dc,const RECT& r,bool active){int x=(r.left+r.right)/2,y=(r.top+r.bottom)/2,s=px(8);HPEN pen=CreatePen(PS_SOLID,std::max(1,px(1)),active?RGB(38,99,235):RGB(120,134,155));auto oldPen=SelectObject(dc,pen);auto oldBrush=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));Ellipse(dc,x-s,y-s,x+s+1,y+s+1);MoveToEx(dc,x,y-px(1),nullptr);LineTo(dc,x,y+px(5));MoveToEx(dc,x,y-px(4),nullptr);LineTo(dc,x,y-px(3));SelectObject(dc,oldBrush);SelectObject(dc,oldPen);DeleteObject(pen);}
void hideInfo(){if(!infoShown)return;TOOLINFOW tool{sizeof(tool)};tool.hwnd=window;tool.uId=1;SendMessageW(infoTip,TTM_TRACKACTIVATE,FALSE,reinterpret_cast<LPARAM>(&tool));HWND was=infoShown;infoShown=nullptr;InvalidateRect(was,nullptr,TRUE);}
// Explanations live behind ⓘ buttons, as on macOS; a second click closes them.
void showInfo(HWND button){
 if(infoShown==button){hideInfo();return;}hideInfo();
 const wchar_t *title=tr(L"How it's counted",L"统计说明"),*body=L"";
 if(button==rankInfo){title=tr(L"About this ranking",L"排行口径");body=page==1?tr(L"Ranked by the value you sort by. Reads and writes come from ETW physical disk I/O and cover all disks. Different executable paths are counted separately; helper processes are not merged yet.\n\nClick a row to show its path. Hover a row and click ⋯ to open its location or its write alert settings.",L"按所选排序值排列。读写来自 ETW 物理磁盘 I/O，覆盖所有磁盘。不同可执行路径分别统计，暂未合并辅助进程。\n\n点击一行查看路径；悬停后点击“⋯”可打开位置或写入提醒设置。"):filterMode?tr(L"Proxy and VPN counters include traffic relayed for other apps, so don't add them to the app ranking. Proxy history cannot be traced back to the original app.",L"代理和 VPN 的计数包含其他应用经它转发的流量，因此不要与应用排行相加。代理历史无法反推原始应用。"):tr(L"App rankings come from ETW per-process TCP/UDP events, ignoring loopback. Proxy and VPN relays are listed separately. Rows don't add up to the adapter total and are not a carrier bill.\n\n“Include LAN” only affects the total above; rankings always show full counters.",L"应用排行来自 ETW 进程级 TCP/UDP 事件，忽略回环。代理与 VPN 转发单独列出。各行相加不等于网卡总量，也不代表运营商账单。\n\n“包含局域网”只影响上方总量，排行始终显示完整计数。");}
 else if(button==healthInfo){title=tr(L"About this data",L"数据说明");body=tr(L"Read from the NVMe SMART health log when the panel opens and about every 10 minutes. Not reported ≠ 0. Endurance used is the drive's own estimate and can exceed 100%; it is not remaining life. “No critical warning” only means the SMART warning bits are clear. SATA/USB SMART is not supported yet.",L"打开面板时及约每 10 分钟读取 NVMe SMART 健康日志。未提供 ≠ 0。耐久度已用是磁盘自身估算，可超过 100%，不代表剩余寿命；“无关键警告”只表示 SMART 警告位为空。暂不支持 SATA/USB SMART。");}
 else body=page==1?tr(L"Process reads and writes come from ETW physical disk I/O completion events. Cached reads may cause no physical I/O and lazy writes may be attributed to System; events that can't be attributed are listed separately. Process I/O is not NAND writes.\n\nOnly data observed while the collector runs is counted; earlier history can't be recovered, and missing data doesn't mean zero activity. Hourly trends start with 0.3.0.",L"进程读写来自 ETW 物理磁盘 I/O 完成事件。缓存读取可能没有物理 I/O，延迟写入可能归属于系统；无法归属的事件单列。进程 I/O 不等于 NAND 实际写入。\n\n只统计采集服务运行期间的数据，历史无法补算，缺失记录不表示读写为零。小时趋势从 0.3.0 起累计。"):tr(L"Totals come from the physical Ethernet/Wi-Fi adapters and include LAN traffic, so they are not a carrier bill. Apps and proxy relays are per-process counters; don't add them together.\n\n“Include LAN in totals” is in the ⋯ menu and Settings and only affects totals. When off, LAN bytes seen on physical adapter addresses in the same 2-second interval are subtracted, clamping download and upload at zero. Short connections and protocol overhead may remain, so it is an estimate. Estimates and hourly trends start with 0.3.0; older history is unchanged.\n\nWhen the Wi-Fi name can't be read, only All networks is recorded.",L"整机总量来自物理以太网／Wi-Fi 网卡，包含局域网流量，不等于运营商账单。应用与代理转发均为进程计数，请勿相加。\n\n“总量包含局域网”可在“⋯”菜单或设置中切换，只控制总量。关闭后，从同一 2 秒采样区间的网卡计数中扣除物理网卡地址上的局域网字节，下载、上传分别归零截断。短连接和协议开销可能无法剔除，结果是估算。估算与小时趋势从 0.3.0 起累计，旧历史保持原值。\n\n读取不到 Wi-Fi 名称时只记入全部网络。");
 TOOLINFOW tool{sizeof(tool)};tool.uFlags=TTF_TRACK|TTF_ABSOLUTE;tool.hwnd=window;tool.uId=1;tool.lpszText=const_cast<wchar_t*>(body);
 SendMessageW(infoTip,TTM_SETTITLEW,TTI_INFO,reinterpret_cast<LPARAM>(title));SendMessageW(infoTip,TTM_UPDATETIPTEXTW,0,reinterpret_cast<LPARAM>(&tool));RECT r;GetWindowRect(button,&r);SendMessageW(infoTip,TTM_TRACKPOSITION,0,MAKELPARAM((r.left+r.right)/2,(r.top+r.bottom)/2));SendMessageW(infoTip,TTM_TRACKACTIVATE,TRUE,reinterpret_cast<LPARAM>(&tool));infoShown=button;InvalidateRect(button,nullptr,TRUE);
}
// The collector names unattributed disk I/O in Chinese; show it in the panel language.
std::wstring displayName(const Row& r){return r.key==L"disk:unattributed"?tr(L"System / unattributed",L"系统 / 未归属"):r.name;}
uint64_t metric(const Row& r){if(page==0)return sortColumn==2?r.bytes.down:sortColumn==3?r.bytes.up:r.bytes.total(false);return sortColumn==2?r.bytes.read:sortColumn==3?r.bytes.total(true):r.bytes.write;}
void updateList(){
 if(!IsWindowVisible(window)||page>=2)return;std::lock_guard g(model->mutex);
 auto rows=model->rows(page==1,page==0?filterMode:-1);
 std::sort(rows.begin(),rows.end(),[&](auto& a,auto& b){return metric(a)!=metric(b)?metric(a)>metric(b):a.key<b.key;});
 wchar_t query[256];GetWindowTextW(search,query,256);std::wstring q=query;std::transform(q.begin(),q.end(),q.begin(),::towlower);
 listRows.clear();for(auto& r:rows){std::wstring name=r.name;std::transform(name.begin(),name.end(),name.begin(),::towlower);if(!q.empty()&&name.find(q)==std::wstring::npos&&r.key.find(q)==std::wstring::npos)continue;listRows.push_back(r);}
 SendMessageW(list,WM_SETREDRAW,FALSE,0);int count=ListView_GetItemCount(list);
 for(int i=0;i<static_cast<int>(listRows.size());++i){if(i<count){ListView_SetItemText(list,i,0,listRows[i].name.data());}else{LVITEMW item{};item.mask=LVIF_TEXT;item.iItem=i;item.pszText=listRows[i].name.data();ListView_InsertItem(list,&item);}}
 for(int i=count-1;i>=static_cast<int>(listRows.size());--i)ListView_DeleteItem(list,i);
 SendMessageW(list,WM_SETREDRAW,TRUE,0);InvalidateRect(list,nullptr,FALSE);
}
void updateTray(){std::lock_guard g(model->mutex);std::wstring t=std::wstring(tr(L"FlowCat · ",L"流量喵 · "))+(!model->connected?tr(L"Service not connected",L"服务未连接"):model->paused()?tr(L"Paused",L"已暂停"):tr(L"Recording",L"记录中"))+L"\n↓ "+volume(model->rates().down)+L"/s  ↑ "+volume(model->rates().up)+L"/s";wcsncpy_s(tray.szTip,t.c_str(),_TRUNCATE);tray.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP|NIF_SHOWTIP;Shell_NotifyIconW(NIM_MODIFY,&tray);}
Json trendQuery(){if(page>=2)return Json();return hourly()?Json{{"mode","hours"},{"day",utf8(since())}}:Json{{"mode","days"}};}
void refreshQuery(){model->query(since(),until(),page==0?selectedNetwork:L"",trendQuery());}
void syncDate(){SYSTEMTIME t{};GetLocalTime(&t);if(period==6){t.wYear=static_cast<WORD>(_wtoi(selectedDay.substr(0,4).c_str()));t.wMonth=static_cast<WORD>(_wtoi(selectedDay.substr(5,2).c_str()));t.wDay=static_cast<WORD>(_wtoi(selectedDay.substr(8,2).c_str()));}DateTime_SetSystemtime(datePicker,GDT_VALID,&t);EnableWindow(nextDay,period==6);}
void choosePeriod(int value){period=value;if(period!=6)selectedDay.clear();expanded.clear();refreshQuery();updateList();syncDate();for(auto c:periodButtons)InvalidateRect(c,nullptr,TRUE);InvalidateRect(window,nullptr,FALSE);}
void chooseDay(const std::wstring& day){if(day>=dayKey()){choosePeriod(0);return;}selectedDay=day;choosePeriod(6);}
void switchPage(int p){hideInfo();if(page==0)networkPeriod=period;else if(page==1)diskPeriod=period;page=p;period=page==0?networkPeriod:diskPeriod;if(period==6&&page!=1)period=0;bool stats=page<2;
 for(HWND c:{list,search,exportButton,sortBox,rankInfo,countInfo})ShowWindow(c,stats?SW_SHOW:SW_HIDE);for(HWND c:{appButton,proxyButton,networkBox})ShowWindow(c,page==0?SW_SHOW:SW_HIDE);for(HWND c:{prevDay,nextDay,datePicker})ShowWindow(c,page==1?SW_SHOW:SW_HIDE);
 for(HWND c:{healthRefreshButton,healthInfo})ShowWindow(c,page==2?SW_SHOW:SW_HIDE);ShowWindow(diskBox,page==2&&diskNames.size()>1?SW_SHOW:SW_HIDE);
 for(int i=0;i<4;++i){const wchar_t* labels[]={tr(L"Today",L"今日"),page==0?tr(L"Yesterday",L"昨日"):tr(L"7 Days",L"7 天"),page==0?tr(L"7 Days",L"7 天"):tr(L"30 Days",L"30 天"),page==0?tr(L"Month",L"本月"):tr(L"All Time",L"累计")};SetWindowTextW(periodButtons[i],labels[i]);ShowWindow(periodButtons[i],stats?SW_SHOW:SW_HIDE);InvalidateRect(periodButtons[i],nullptr,TRUE);}
 for(HWND c:{startCheck,updateCheck,permissionButton,repairButton,updateButton,wifiCheck,languageBox,lanCheck,alertsCheck,alertsButton})ShowWindow(c,page==3?SW_SHOW:SW_HIDE);
 SendMessageW(sortBox,CB_RESETCONTENT,0,0);for(auto label:page==0?std::vector<const wchar_t*>{tr(L"Total ↓",L"总流量 ↓"),tr(L"Download ↓",L"下载 ↓"),tr(L"Upload ↓",L"上传 ↓")}:std::vector<const wchar_t*>{tr(L"Writes ↓",L"写入 ↓"),tr(L"Reads ↓",L"读取 ↓"),tr(L"Total ↓",L"总读写 ↓")})SendMessageW(sortBox,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));sortColumn=1;SendMessageW(sortBox,CB_SETCURSEL,0,0);
 expanded.clear();hoverRow=-1;syncDate();refreshQuery();updateList();for(HWND c:{netButton,diskButton,healthButton,settingsButton})InvalidateRect(c,nullptr,TRUE);InvalidateRect(window,nullptr,FALSE);}
void updateNetworks(){std::vector<std::wstring> names{L""};std::wstring current;bool alerts;std::vector<std::wstring> disks;{std::lock_guard g(model->mutex);current=model->network();if(current==L"全部网络")current.clear();if(!current.empty())names.push_back(current);if(model->snapshot.contains("networks"))for(auto& n:model->snapshot["networks"]){auto name=wide(n.get<std::string>());if(name!=current&&name!=L"全部网络")names.push_back(name);}displayPaused=model->paused();retip(pauseTip,model->paused()?tr(L"Resume Recording",L"继续记录"):tr(L"Pause Recording",L"暂停记录"));SetWindowTextW(pauseButton,pauseTip.lpszText);InvalidateRect(pauseButton,nullptr,FALSE);if(!serviceBusy){SetWindowTextW(repairButton,model->connected?tr(L"Service running",L"服务运行中"):tr(L"Start Collector",L"启动采集服务"));EnableWindow(repairButton,!model->connected);} SendMessageW(wifiCheck,BM_SETCHECK,model->snapshot.value("identifyNetworks",true)?BST_CHECKED:BST_UNCHECKED,0);alerts=model->snapshot.value("alertsEnabled",false);for(auto& d:model->health())disks.push_back(localizedHealth(d.name));}
 SendMessageW(alertsCheck,BM_SETCHECK,alerts?BST_CHECKED:BST_UNCHECKED,0);if(alerts!=displayAlerts){displayAlerts=alerts;InvalidateRect(bellButton,nullptr,FALSE);}
 if(disks!=diskNames){diskNames=disks;SendMessageW(diskBox,CB_RESETCONTENT,0,0);for(auto& d:diskNames)SendMessageW(diskBox,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(d.c_str()));if(selectedDisk>=static_cast<int>(diskNames.size()))selectedDisk=0;SendMessageW(diskBox,CB_SETCURSEL,selectedDisk,0);ShowWindow(diskBox,page==2&&diskNames.size()>1?SW_SHOW:SW_HIDE);}
 if(names==networkNames&&current==shownCurrent)return;networkNames=names;shownCurrent=current;SendMessageW(networkBox,CB_RESETCONTENT,0,0);int selected=0;for(size_t i=0;i<names.size();++i){std::wstring label=i==0?std::wstring(tr(L"All networks",L"全部网络")):names[i]==current?names[i]+tr(L" (current)",L"（当前连接）"):names[i];SendMessageW(networkBox,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));if(names[i]==selectedNetwork)selected=static_cast<int>(i);}SendMessageW(networkBox,CB_SETCURSEL,selected,0);}
// Re-applies every visible string after the language changes; history and settings are untouched.
void relabel(){SetWindowTextW(window,tr(L"FlowCat for Windows",L"流量喵 Windows"));SetWindowTextW(netButton,tr(L"Network",L"网络"));SetWindowTextW(diskButton,tr(L"Disk Activity",L"磁盘读写"));SetWindowTextW(healthButton,tr(L"Disk Health",L"磁盘健康"));SetWindowTextW(appButton,tr(L"Apps",L"应用"));SetWindowTextW(proxyButton,tr(L"Proxies",L"代理"));SendMessageW(search,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(tr(L"Search processes (Ctrl+F)",L"搜索进程（Ctrl+F）")));SetWindowTextW(exportButton,tr(L"Export CSV",L"导出 CSV"));SetWindowTextW(startCheck,tr(L"Launch at startup",L"开机自启动"));SetWindowTextW(updateCheck,tr(L"Check for updates daily",L"每天自动检查更新"));SetWindowTextW(wifiCheck,tr(L"Record each Wi-Fi separately",L"识别 Wi-Fi 名称并分别记录"));SetWindowTextW(lanCheck,tr(L"Include LAN in totals",L"总量包含局域网"));SetWindowTextW(alertsCheck,tr(L"Check disk writes",L"检查磁盘写入"));SetWindowTextW(alertsButton,tr(L"Alert Settings…",L"提醒设置…"));SetWindowTextW(permissionButton,tr(L"Location Settings",L"系统位置设置"));SetWindowTextW(healthRefreshButton,tr(L"Refresh",L"刷新"));SetWindowTextW(prevDay,L"‹");SetWindowTextW(nextDay,L"›");
 {std::lock_guard g(updateMutex);SetWindowTextW(updateButton,offeredUpdate.available?(tr(L"Install ",L"安装 ")+wide(offeredUpdate.version)+tr(L" and Relaunch",L" 并重启")).c_str():tr(L"Check for Updates",L"检查更新"));}
 retip(settingsTip,tr(L"Settings (Ctrl+,)",L"设置（Ctrl+,）"));retip(bellTip,tr(L"Disk Write Alerts",L"磁盘写入提醒"));retip(moreTip,tr(L"More",L"更多操作"));
 SendMessageW(languageBox,CB_RESETCONTENT,0,0);for(auto label:{tr(L"System default",L"跟随系统"),L"English",L"简体中文"})SendMessageW(languageBox,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));SendMessageW(languageBox,CB_SETCURSEL,static_cast<WPARAM>(languagePreference()),0);
 actionStatus.clear();networkNames.clear();diskNames.clear();hideInfo();RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);}
void showPanel(){POINT cursor;GetCursorPos(&cursor);HMONITOR monitor=MonitorFromPoint(cursor,MONITOR_DEFAULTTONEAREST);MONITORINFO info{sizeof(info)};GetMonitorInfoW(monitor,&info);
 // Move first so Windows supplies the destination monitor DPI, including when hidden.
 SetWindowPos(window,nullptr,info.rcWork.left,info.rcWork.top,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW);
 UINT dpiX=GetDpiForWindow(window);
 int width=MulDiv(520,static_cast<int>(dpiX),96),height=std::min(MulDiv(800,static_cast<int>(dpiX),96),static_cast<int>(info.rcWork.bottom-info.rcWork.top)-16);
 int x=std::clamp(static_cast<int>(cursor.x)-width+20,static_cast<int>(info.rcWork.left)+8,std::max(static_cast<int>(info.rcWork.left)+8,static_cast<int>(info.rcWork.right)-width-8));int y=info.rcWork.bottom-height-8;
 SetWindowPos(window,HWND_TOPMOST,x,y,width,height,SWP_SHOWWINDOW);SetForegroundWindow(window);panel=true;model->visible=true;refreshQuery();updateList();InvalidateRect(window,nullptr,FALSE);}
void hidePanel(){hideInfo();ShowWindow(window,SW_HIDE);panel=false;model->visible=false;}
void exportCSV(){wchar_t path[MAX_PATH]=L"FlowCat.csv";OPENFILENAMEW of{sizeof(of)};of.hwndOwner=window;of.lpstrFilter=tr(L"CSV files\0*.csv\0\0",L"CSV 文件\0*.csv\0\0");of.lpstrFile=path;of.nMaxFile=MAX_PATH;of.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST;of.lpstrDefExt=L"csv";dialogOpen=true;bool chosen=GetSaveFileNameW(&of)!=FALSE;dialogOpen=false;if(chosen){auto result=rpc({{"protocol",1},{"op","csv"},{"since",utf8(since())},{"until",utf8(until())},{"network",utf8(page==0?selectedNetwork:L"")}});bool good=result.value("ok",false);if(good){auto csv=result.value("csv",std::string{});
 // CSV headers follow the app language; the service always writes the English header.
 const std::string header="date,network,process,proxy,download_bytes,upload_bytes,read_bytes,write_bytes";auto at=csv.find(header);if(chinese()&&at!=std::string::npos&&at<=3)csv.replace(at,header.size(),utf8(L"日期,网络,进程,代理,下载字节,上传字节,读取字节,写入字节"));
 std::ofstream f(std::filesystem::path(path),std::ios::binary);f.write(csv.data(),static_cast<std::streamsize>(csv.size()));good=f.good();}if(!good)MessageBoxW(window,tr(L"Export failed. Check the service status and the destination folder.",L"导出失败，请检查服务状态和目标目录。"),tr(L"FlowCat",L"流量喵"),MB_ICONERROR);}}
void requestWifi(){auto result=rpc({{"protocol",1},{"op","wifi"},{"enabled",true}});actionStatus=result.value("ok",false)?tr(L"Network names on; All networks is shown if Windows denies access.",L"已开启网络识别；系统不允许时显示全部网络。"):tr(L"Service not connected. Start the collector first.",L"服务未连接，请先启动采集服务。");refreshQuery();InvalidateRect(window,nullptr,FALSE);}
void serviceAction(bool stop){if(serviceBusy.exchange(true)){if(stop)exitRequested=true;return;}if(serviceThread.joinable())serviceThread.join();actionStatus=stop?tr(L"Saving stats and stopping the service…",L"正在保存统计并停止服务…"):tr(L"Starting the collector…",L"正在启动采集服务…");EnableWindow(repairButton,FALSE);dialogOpen=true;serviceThread=std::thread([stop]{DWORD error=0;SC_HANDLE manager=OpenSCManagerW(nullptr,nullptr,SC_MANAGER_CONNECT);SC_HANDLE svc=manager?OpenServiceW(manager,ServiceName,SERVICE_QUERY_STATUS|(stop?SERVICE_STOP:SERVICE_START)):nullptr;if(!svc)error=GetLastError();else{SERVICE_STATUS_PROCESS status{};DWORD size=0;if(!QueryServiceStatusEx(svc,SC_STATUS_PROCESS_INFO,reinterpret_cast<BYTE*>(&status),sizeof(status),&size))error=GetLastError();else if(stop&&status.dwCurrentState!=SERVICE_STOPPED){SERVICE_STATUS ignored{};if(!ControlService(svc,SERVICE_CONTROL_STOP,&ignored))error=GetLastError();}else if(!stop&&status.dwCurrentState==SERVICE_STOPPED&&!StartServiceW(svc,0,nullptr))error=GetLastError();if(!error){bool ready=false;for(int i=0;i<150;++i){if(QueryServiceStatusEx(svc,SC_STATUS_PROCESS_INFO,reinterpret_cast<BYTE*>(&status),sizeof(status),&size)&&status.dwCurrentState==(stop?SERVICE_STOPPED:SERVICE_RUNNING)){ready=true;break;}Sleep(200);}if(!ready)error=ERROR_SERVICE_REQUEST_TIMEOUT;}CloseServiceHandle(svc);}if(manager)CloseServiceHandle(manager);PostMessageW(window,WM_APP+5,error,stop);});InvalidateRect(window,nullptr,FALSE);}
void beginUpdate(bool install,bool manual){if(updateBusy.exchange(true))return;if(updateThread.joinable())updateThread.join();manualCheck=manual;{std::lock_guard g(updateMutex);updateState=install?2:1;}updateThread=std::thread([install]{try{if(install){Update update;{std::lock_guard g(updateMutex);update=offeredUpdate;}auto path=downloadUpdate(update);{std::lock_guard g(updateMutex);installerPath=path;}PostMessageW(window,WM_APP+4,0,0);}else{auto update=checkUpdate();{std::lock_guard g(updateMutex);offeredUpdate=update;updateState=update.available?4:3;}PostMessageW(window,WM_APP+3,0,0);}}catch(...){std::lock_guard g(updateMutex);updateState=5;PostMessageW(window,WM_APP+3,0,0);}updateBusy=false;});InvalidateRect(window,nullptr,FALSE);}
void togglePause(){bool paused;{std::lock_guard g(model->mutex);paused=model->paused();}model->pause(!paused);InvalidateRect(window,nullptr,FALSE);updateTray();}
void setIncludeLAN(bool value){includeLAN=value;setPreference(L"IncludeLAN",value);SendMessageW(lanCheck,BM_SETCHECK,value?BST_CHECKED:BST_UNCHECKED,0);hideInfo();InvalidateRect(window,nullptr,FALSE);}
void setAlertsEnabled(bool value){auto r=rpc({{"protocol",1},{"op","alerts-set"},{"enabled",value}});if(!r.value("ok",false)){SendMessageW(alertsCheck,BM_SETCHECK,value?BST_UNCHECKED:BST_CHECKED,0);actionStatus=tr(L"Service not connected. Start the collector first.",L"服务未连接，请先启动采集服务。");}else{std::lock_guard g(model->mutex);model->snapshot["alertsEnabled"]=value;}displayAlerts=value;InvalidateRect(bellButton,nullptr,FALSE);InvalidateRect(window,nullptr,FALSE);}
int popup(HMENU menu,int x,int y){dialogOpen=true;SetForegroundWindow(window);auto command=TrackPopupMenu(menu,TPM_RIGHTBUTTON|TPM_RETURNCMD|TPM_NONOTIFY,x,y,0,window,nullptr);DestroyMenu(menu);dialogOpen=false;PostMessageW(window,WM_NULL,0,0);return command;}
void moreMenu(){bool paused;{std::lock_guard g(model->mutex);paused=model->paused();}HMENU menu=CreatePopupMenu();AppendMenuW(menu,MF_STRING|(includeLAN?MF_CHECKED:0),401,tr(L"Include LAN in Totals",L"总量包含局域网"));AppendMenuW(menu,MF_SEPARATOR,0,nullptr);AppendMenuW(menu,MF_STRING,402,tr(L"Write Alerts…",L"磁盘写入提醒…"));AppendMenuW(menu,MF_STRING|(page<2?0:MF_GRAYED),108,tr(L"Export CSV…",L"导出 CSV…"));AppendMenuW(menu,MF_STRING,205,tr(L"Check for Updates",L"检查更新"));AppendMenuW(menu,MF_STRING,204,tr(L"Settings…",L"设置…"));AppendMenuW(menu,MF_SEPARATOR,0,nullptr);AppendMenuW(menu,MF_STRING,202,paused?tr(L"Resume Recording",L"继续记录"):tr(L"Pause Recording",L"暂停记录"));
 RECT r;GetWindowRect(moreButton,&r);auto command=popup(menu,r.left,r.bottom);if(command)PostMessageW(window,WM_COMMAND,command,0);}
void reveal(const std::wstring& path){PIDLIST_ABSOLUTE item=ILCreateFromPathW(path.c_str());if(item){SHOpenFolderAndSelectItems(item,0,nullptr,0);ILFree(item);}}
void copyText(const std::wstring& value){if(!OpenClipboard(window))return;EmptyClipboard();HGLOBAL memory=GlobalAlloc(GMEM_MOVEABLE,(value.size()+1)*sizeof(wchar_t));if(memory){memcpy(GlobalLock(memory),value.c_str(),(value.size()+1)*sizeof(wchar_t));GlobalUnlock(memory);if(!SetClipboardData(CF_UNICODETEXT,memory))GlobalFree(memory);}CloseClipboard();}
void rowMenu(int index){if(index<0||static_cast<size_t>(index)>=listRows.size())return;auto row=listRows[index];bool path=row.key.find(L'\\')!=std::wstring::npos;bool exists=path&&GetFileAttributesW(row.key.c_str())!=INVALID_FILE_ATTRIBUTES;
 HMENU menu=CreatePopupMenu();AppendMenuW(menu,MF_STRING|(exists?0:MF_GRAYED),601,tr(L"Show in File Explorer",L"打开位置"));AppendMenuW(menu,MF_STRING|(path?0:MF_GRAYED),602,tr(L"Copy Path",L"复制路径"));if(page==1)AppendMenuW(menu,MF_STRING,603,tr(L"Write Alert Settings…",L"写入提醒设置…"));
 POINT p;GetCursorPos(&p);auto command=popup(menu,p.x,p.y);if(command==601)reveal(row.key);if(command==602)copyText(row.key);if(command==603){hidePanel();showAlerts(row.key);}}
void notifyAlerts(){Json fresh;{std::lock_guard g(model->mutex);if(!model->connected||!model->snapshot.contains("alerts"))return;uint64_t newest=lastAlert;for(auto& a:model->snapshot["alerts"]){auto id=a.value("id",uint64_t{});if(alertsSeeded&&id>lastAlert&&fresh.is_null())fresh=a;newest=std::max(newest,id);}lastAlert=newest;alertsSeeded=true;}
 // Alerts raised while the tray was closed stay in the alert window; only new ones become notifications.
 if(fresh.is_null()||!alertNotifications())return;NOTIFYICONDATAW n=tray;n.uFlags=NIF_INFO;wcsncpy_s(n.szInfoTitle,alertTitle(fresh).c_str(),_TRUNCATE);wcsncpy_s(n.szInfo,alertSummary(fresh).c_str(),_TRUNCATE);n.dwInfoFlags=NIIF_WARNING|NIIF_RESPECT_QUIET_TIME;Shell_NotifyIconW(NIM_MODIFY,&n);balloonKey=wide(fresh.value("key",std::string{}));}
LRESULT CALLBACK listProc(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR){
 if(m==WM_MOUSEMOVE){LVHITTESTINFO hit{};hit.pt={GET_X_LPARAM(l),GET_Y_LPARAM(l)};int at=ListView_HitTest(h,&hit);if(at!=hoverRow){int old=hoverRow;hoverRow=at;if(old>=0)ListView_RedrawItems(h,old,old);if(at>=0)ListView_RedrawItems(h,at,at);}TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,h,0};TrackMouseEvent(&t);}
 if(m==WM_MOUSELEAVE){int old=hoverRow;hoverRow=-1;if(old>=0)ListView_RedrawItems(h,old,old);}
 return DefSubclassProc(h,m,w,l);}
LRESULT CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l){switch(m){
 case WM_CREATE:{window=h;uiScale.dpi=GetDpiForWindow(h);refreshFonts();
  netButton=control(L"BUTTON",L"",BS_OWNERDRAW,20,66,100,34,101);diskButton=control(L"BUTTON",L"",BS_OWNERDRAW,124,66,124,34,102);healthButton=control(L"BUTTON",L"",BS_OWNERDRAW,252,66,116,34,103);
  bellButton=control(L"BUTTON",L"",BS_OWNERDRAW,328,18,34,30,116);moreButton=control(L"BUTTON",L"",BS_OWNERDRAW,374,18,34,30,115);pauseButton=control(L"BUTTON",L"",BS_OWNERDRAW,420,18,34,30,104);settingsButton=control(L"BUTTON",L"",BS_OWNERDRAW,466,18,34,30,110);
  for(int i=0;i<4;++i)periodButtons[i]=control(L"BUTTON",L"",BS_OWNERDRAW,20+i*62,112,62,30,120+i);
  prevDay=control(L"BUTTON",L"",BS_OWNERDRAW,280,112,28,30,117);datePicker=control(DATETIMEPICK_CLASSW,L"",DTS_SHORTDATEFORMAT,312,113,156,28,119);nextDay=control(L"BUTTON",L"",BS_OWNERDRAW,472,112,28,30,118);
  rankInfo=control(L"BUTTON",L"",BS_OWNERDRAW,100,375,22,22,140);healthInfo=control(L"BUTTON",L"",BS_OWNERDRAW,328,118,22,22,142);
  appButton=control(L"BUTTON",L"",BS_OWNERDRAW,150,372,64,28,130);proxyButton=control(L"BUTTON",L"",BS_OWNERDRAW,216,372,70,28,131);
  sortBox=control(L"COMBOBOX",L"",CBS_DROPDOWNLIST,358,372,142,120,114);
  search=control(L"EDIT",L"",WS_BORDER|ES_AUTOHSCROLL,20,408,480,30,107);
  exportButton=control(L"BUTTON",L"",BS_OWNERDRAW,390,762,110,26,108);countInfo=control(L"BUTTON",L"",BS_OWNERDRAW,20,763,24,24,143);
  tipWindow=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,nullptr,WS_POPUP|TTS_ALWAYSTIP,0,0,0,0,h,nullptr,GetModuleHandleW(nullptr),nullptr);addTooltip(pauseButton,pauseTip,tr(L"Pause Recording",L"暂停记录"));addTooltip(settingsButton,settingsTip,tr(L"Settings",L"设置"));addTooltip(bellButton,bellTip,tr(L"Disk Write Alerts",L"磁盘写入提醒"));addTooltip(moreButton,moreTip,tr(L"More",L"更多操作"));
  infoTip=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,nullptr,WS_POPUP|TTS_NOPREFIX|TTS_BALLOON,0,0,0,0,h,nullptr,GetModuleHandleW(nullptr),nullptr);{TOOLINFOW tool{sizeof(tool)};tool.uFlags=TTF_TRACK|TTF_ABSOLUTE;tool.hwnd=h;tool.uId=1;tool.lpszText=const_cast<wchar_t*>(L"");SendMessageW(infoTip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tool));}
  networkBox=control(L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_VSCROLL,280,113,220,220,111);healthRefreshButton=control(L"BUTTON",L"",BS_OWNERDRAW,400,114,100,28,308);diskBox=control(L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_VSCROLL,24,150,300,200,125);
  repairButton=control(L"BUTTON",tr(L"Start Collector",L"启动采集服务"),BS_OWNERDRAW,306,156,194,28,306);
  startCheck=control(L"BUTTON",L"",BS_AUTOCHECKBOX,24,192,460,28,301);SendMessageW(startCheck,BM_SETCHECK,autoStart()?BST_CHECKED:BST_UNCHECKED,0);
  updateCheck=control(L"BUTTON",L"",BS_AUTOCHECKBOX,24,250,460,28,302);SendMessageW(updateCheck,BM_SETCHECK,preference(L"AutoUpdate",true)?BST_CHECKED:BST_UNCHECKED,0);
  wifiCheck=control(L"BUTTON",L"",BS_AUTOCHECKBOX,24,342,270,28,309);SendMessageW(wifiCheck,BM_SETCHECK,BST_CHECKED,0);permissionButton=control(L"BUTTON",L"",BS_OWNERDRAW,306,342,194,28,305);
  lanCheck=control(L"BUTTON",L"",BS_AUTOCHECKBOX,24,396,460,28,311);SendMessageW(lanCheck,BM_SETCHECK,includeLAN?BST_CHECKED:BST_UNCHECKED,0);
  alertsCheck=control(L"BUTTON",L"",BS_AUTOCHECKBOX,24,486,270,28,312);alertsButton=control(L"BUTTON",L"",BS_OWNERDRAW,306,486,194,28,313);
  updateButton=control(L"BUTTON",L"",BS_OWNERDRAW,24,586,260,34,307);languageBox=control(L"COMBOBOX",L"",CBS_DROPDOWNLIST,306,642,194,120,310);
  list=control(WC_LISTVIEWW,L"",LVS_REPORT|LVS_SINGLESEL|LVS_SHOWSELALWAYS|LVS_NOCOLUMNHEADER,20,446,480,250,109);ListView_SetBkColor(list,RGB(245,247,250));ListView_SetExtendedListViewStyle(list,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER);SetWindowTheme(list,L"Explorer",nullptr);SetWindowSubclass(list,listProc,1,0);
  {LVCOLUMNW c{};c.mask=LVCF_WIDTH;c.cx=px(460);ListView_InsertColumn(list,0,&c);}
  refreshFonts();relabel();layoutControls();return 0;}
 case WM_DRAWITEM:{auto* item=reinterpret_cast<DRAWITEMSTRUCT*>(l);if(item->CtlType!=ODT_BUTTON)return DefWindowProcW(h,m,w,l);UINT id=item->CtlID;bool nav=id>=101&&id<=103;bool chosen=(nav&&page==static_cast<int>(id)-101)||(id==130&&filterMode==0)||(id==131&&filterMode==1)||(id>=120&&id<=123&&period==periodFor(static_cast<int>(id)-120));bool pressed=(item->itemState&ODS_SELECTED)!=0,disabled=(item->itemState&ODS_DISABLED)!=0;RECT r=item->rcItem;HBRUSH base=CreateSolidBrush(RGB(245,247,250));FillRect(item->hDC,&r,base);DeleteObject(base);
  if(id>=140&&id<=143){drawInfo(item->hDC,r,infoShown==item->hwndItem);return TRUE;}
  HBRUSH bg=CreateSolidBrush(pressed?RGB(224,232,243):chosen&&!nav?RGB(255,255,255):RGB(245,247,250));auto oldBrush=SelectObject(item->hDC,bg);auto oldPen=SelectObject(item->hDC,GetStockObject(NULL_PEN));RoundRect(item->hDC,r.left,r.top,r.right,r.bottom,px(10),px(10));SelectObject(item->hDC,oldBrush);SelectObject(item->hDC,oldPen);DeleteObject(bg);SetBkMode(item->hDC,TRANSPARENT);SetTextColor(item->hDC,disabled?RGB(176,186,200):chosen?RGB(38,99,235):RGB(55,67,85));SelectObject(item->hDC,font);wchar_t label[64];GetWindowTextW(item->hwndItem,label,64);DrawTextW(item->hDC,label,-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
  if(id==104||id==110||id==115||id==116){HBRUSH clear=CreateSolidBrush(pressed?RGB(224,232,243):RGB(245,247,250));FillRect(item->hDC,&r,clear);DeleteObject(clear);if(id==115)drawDots(item->hDC,r);else if(id==116)drawBell(item->hDC,r,displayAlerts);else drawActionIcon(item->hDC,r,id==110,displayPaused);}
  if(chosen&&nav){RECT line=r;line.top=line.bottom-px(2);HBRUSH accent=CreateSolidBrush(RGB(38,99,235));FillRect(item->hDC,&line,accent);DeleteObject(accent);}if(item->itemState&ODS_FOCUS){InflateRect(&r,-px(3),-px(3));DrawFocusRect(item->hDC,&r);}return TRUE;}
 case WM_PAINT:paint();return 0;
 case WM_SIZE:releaseTarget();layoutControls();return 0;
 case WM_DPICHANGED:{uiScale.dpi=HIWORD(w);refreshFonts();releaseTarget();auto* r=reinterpret_cast<RECT*>(l);SetWindowPos(h,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);layoutControls();ListView_SetColumnWidth(list,0,px(460));RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);return 0;}
 case WM_ERASEBKGND:return 1;
 case WM_ACTIVATE:if(LOWORD(w)==WA_INACTIVE&&panel&&!dialogOpen)hidePanel();return 0;
 case WM_QUERYENDSESSION:return TRUE;
 case WM_ENDSESSION:if(w)PostQuitMessage(0);return 0;
 case WM_CLOSE:hidePanel();return 0;
 case WM_COMMAND:{int id=LOWORD(w);if(id<140||id>143)hideInfo();if(id>=101&&id<=103)switchPage(id-101);if(id>=120&&id<=123)choosePeriod(periodFor(id-120));if(id==110||id==204){switchPage(3);showPanel();}if(id==104)togglePause();if(id==114&&HIWORD(w)==CBN_SELCHANGE){sortColumn=1+static_cast<int>(SendMessageW(sortBox,CB_GETCURSEL,0,0));updateList();InvalidateRect(h,nullptr,FALSE);}if(id==130||id==131){filterMode=id-130;updateList();InvalidateRect(appButton,nullptr,TRUE);InvalidateRect(proxyButton,nullptr,TRUE);InvalidateRect(h,nullptr,FALSE);}if(id==107&&HIWORD(w)==EN_CHANGE){updateList();InvalidateRect(h,nullptr,FALSE);}if(id==108)exportCSV();
 if(id>=140&&id<=143)showInfo(reinterpret_cast<HWND>(l));if(id==115)moreMenu();if(id==116||id==402||id==313){hidePanel();showAlerts();}if(id==401)setIncludeLAN(!includeLAN);if(id==311)setIncludeLAN(SendMessageW(lanCheck,BM_GETCHECK,0,0)==BST_CHECKED);if(id==312)setAlertsEnabled(SendMessageW(alertsCheck,BM_GETCHECK,0,0)==BST_CHECKED);
 if(id==117)chooseDay(shiftDay(period==6?selectedDay:dayKey(),-1));if(id==118&&period==6)chooseDay(shiftDay(selectedDay,1));
 if(id==125&&HIWORD(w)==CBN_SELCHANGE){selectedDisk=std::max(0,static_cast<int>(SendMessageW(diskBox,CB_GETCURSEL,0,0)));InvalidateRect(h,nullptr,FALSE);}
 if(id==111&&HIWORD(w)==CBN_SELCHANGE){auto index=SendMessageW(networkBox,CB_GETCURSEL,0,0);if(index>=0&&static_cast<size_t>(index)<networkNames.size()){selectedNetwork=networkNames[index];refreshQuery();InvalidateRect(h,nullptr,FALSE);}}
 if(id==301){bool enabled=SendMessageW(startCheck,BM_GETCHECK,0,0)==BST_CHECKED,previous=autoStart();bool saved=setAutoStart(enabled);auto result=saved?rpc({{"protocol",1},{"op","autostart"},{"enabled",enabled}}):Json{{"ok",false}};if(!result.value("ok",false)){setAutoStart(previous);SendMessageW(startCheck,BM_SETCHECK,previous?BST_CHECKED:BST_UNCHECKED,0);actionStatus=tr(L"Couldn't change startup. Make sure the collector is running.",L"修改自启失败，请确认采集服务已启动。");}else actionStatus=enabled?tr(L"Launch at startup is on",L"已开启开机自启动"):tr(L"Launch at startup is off; this session keeps recording.",L"已关闭开机自启动；本次采集继续运行。");InvalidateRect(h,nullptr,FALSE);}
 if(id==302)setPreference(L"AutoUpdate",SendMessageW(updateCheck,BM_GETCHECK,0,0)==BST_CHECKED);
 if(id==305){auto code=reinterpret_cast<INT_PTR>(ShellExecuteW(h,L"open",L"ms-settings:privacy-location",nullptr,nullptr,SW_SHOWNORMAL));actionStatus=code>32?tr(L"Opened Windows location settings; All networks still works without access.",L"已打开 Windows 位置设置；未授权仍可统计全部网络。"):tr(L"Couldn't open location settings. Open them from Windows Settings.",L"无法打开位置设置，请在 Windows 设置中手动打开。");InvalidateRect(h,nullptr,FALSE);}
 if(id==306)serviceAction(false);
 if(id==310&&HIWORD(w)==CBN_SELCHANGE){auto index=SendMessageW(languageBox,CB_GETCURSEL,0,0);if(index>=0&&index<=2){setLanguagePreference(static_cast<Language>(index));relabel();relabelAlerts();updateNetworks();switchPage(page);updateTray();}}
 if(id==307||id==205){bool install;{std::lock_guard g(updateMutex);install=offeredUpdate.available;}beginUpdate(install,true);}
 if(id==308)model->refreshHealth();if(id==309){bool enabled=SendMessageW(wifiCheck,BM_GETCHECK,0,0)==BST_CHECKED;if(enabled)requestWifi();else{rpc({{"protocol",1},{"op","wifi"},{"enabled",false}});selectedNetwork=L"";SendMessageW(networkBox,CB_SETCURSEL,0,0);refreshQuery();}}if(id==201)showPanel();if(id==202)togglePause();if(id==203)PostQuitMessage(0);if(id==206){switchPage(3);showPanel();serviceAction(true);}return 0;}
 case WM_CTLCOLORBTN:case WM_CTLCOLORSTATIC:SetBkColor(reinterpret_cast<HDC>(w),RGB(245,247,250));SetTextColor(reinterpret_cast<HDC>(w),RGB(55,67,85));SetDCBrushColor(reinterpret_cast<HDC>(w),RGB(245,247,250));return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
 case WM_NOTIFY:{auto* n=reinterpret_cast<NMHDR*>(l);
 if(n->hwndFrom==datePicker&&n->code==DTN_DATETIMECHANGE){auto* change=reinterpret_cast<NMDATETIMECHANGE*>(l);if(change->dwFlags==GDT_VALID){wchar_t day[16];swprintf(day,16,L"%04u-%02u-%02u",change->st.wYear,change->st.wMonth,change->st.wDay);if(day!=(period==6?selectedDay:dayKey()))chooseDay(day);}return 0;}
 if(n->hwndFrom==list&&n->code==NM_CUSTOMDRAW){auto* draw=reinterpret_cast<NMLVCUSTOMDRAW*>(l);if(draw->nmcd.dwDrawStage==CDDS_PREPAINT)return CDRF_NOTIFYITEMDRAW;if(draw->nmcd.dwDrawStage==CDDS_ITEMPREPAINT){int index=static_cast<int>(draw->nmcd.dwItemSpec);RECT r=draw->nmcd.rc;HDC dc=draw->nmcd.hdc;HBRUSH bg=CreateSolidBrush(index==hoverRow?RGB(236,241,248):ListView_GetItemState(list,index,LVIS_SELECTED)&LVIS_SELECTED?RGB(230,237,249):RGB(245,247,250));FillRect(dc,&r,bg);DeleteObject(bg);if(index<0||static_cast<size_t>(index)>=listRows.size())return CDRF_SKIPDEFAULT;auto& row=listRows[index];
   bool hovered=index==hoverRow;int valueRight=hovered?px(36):px(8);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(35,48,68));SelectObject(dc,strongFont);
   RECT label{r.left+px(28),r.top+px(7),r.right-px(130),r.top+px(27)};DrawTextW(dc,displayName(row).c_str(),-1,&label,DT_LEFT|DT_SINGLELINE|DT_END_ELLIPSIS);auto value=volume(metric(row));RECT total{r.right-px(130),r.top+px(7),r.right-valueRight,r.top+px(27)};DrawTextW(dc,value.c_str(),-1,&total,DT_RIGHT|DT_SINGLELINE);
   SelectObject(dc,font);SetTextColor(dc,RGB(97,112,134));auto rank=std::to_wstring(index+1);RECT number{r.left+px(1),r.top+px(8),r.left+px(24),r.top+px(28)};DrawTextW(dc,rank.c_str(),-1,&number,DT_LEFT|DT_SINGLELINE);
   bool open=page==1&&expanded.count(row.key);std::wstring detail=open?row.key:page==0?L"↓ "+volume(row.bytes.down)+L"     ↑ "+volume(row.bytes.up):tr(L"R ",L"读 ")+volume(row.bytes.read)+L"     "+tr(L"W ",L"写 ")+volume(row.bytes.write);
   RECT details{r.left+px(28),r.top+px(33),r.right-valueRight,r.bottom-px(2)};DrawTextW(dc,detail.c_str(),-1,&details,DT_LEFT|DT_SINGLELINE|(open?DT_PATH_ELLIPSIS:DT_END_ELLIPSIS));
   RECT bar{r.left+px(28),r.top+px(29),r.right-valueRight,r.top+px(31)};HBRUSH track=CreateSolidBrush(RGB(222,230,243));FillRect(dc,&bar,track);DeleteObject(track);uint64_t top=listRows.empty()?1:std::max<uint64_t>(1,metric(listRows.front()));bar.right=bar.left+static_cast<LONG>((bar.right-bar.left)*static_cast<double>(metric(row))/static_cast<double>(top));HBRUSH fillBar=CreateSolidBrush(RGB(38,99,235));FillRect(dc,&bar,fillBar);DeleteObject(fillBar);
   if(hovered){RECT dots{r.right-px(32),r.top+px(14),r.right-px(4),r.top+px(42)};drawDots(dc,dots);}return CDRF_SKIPDEFAULT;}}
 if(n->hwndFrom==list&&(n->code==NM_CLICK||n->code==NM_RCLICK)){auto* a=reinterpret_cast<NMITEMACTIVATE*>(l);if(a->iItem<0||static_cast<size_t>(a->iItem)>=listRows.size())return 0;RECT r{};ListView_GetItemRect(list,a->iItem,&r,LVIR_BOUNDS);RECT client;GetClientRect(list,&client);
  if(n->code==NM_RCLICK||a->ptAction.x>=client.right-px(36))rowMenu(a->iItem);else if(page==1){auto key=listRows[a->iItem].key;if(!expanded.erase(key))expanded.insert(key);ListView_RedrawItems(list,a->iItem,a->iItem);}return 0;}
 return 0;}
 case TRAY:if(LOWORD(l)==NIN_BALLOONUSERCLICK){showAlerts(balloonKey);return 0;}if(LOWORD(l)==NIN_SELECT||LOWORD(l)==NIN_KEYSELECT){auto now=GetTickCount64();if(now-lastActivation<250)return 0;lastActivation=now;if(IsWindowVisible(h))hidePanel();else showPanel();}else if(LOWORD(l)==WM_CONTEXTMENU){bool paused;{std::lock_guard g(model->mutex);paused=model->paused();}HMENU menu=CreatePopupMenu();AppendMenuW(menu,MF_STRING,201,tr(L"Open FlowCat",L"打开流量喵"));AppendMenuW(menu,MF_STRING,202,paused?tr(L"Resume Recording",L"继续记录"):tr(L"Pause Recording",L"暂停记录"));AppendMenuW(menu,MF_STRING|(includeLAN?MF_CHECKED:0),401,tr(L"Include LAN in Totals",L"总量包含局域网"));AppendMenuW(menu,MF_STRING,402,tr(L"Write Alerts…",L"磁盘写入提醒…"));AppendMenuW(menu,MF_STRING,204,tr(L"&Settings",L"设置(&S)"));AppendMenuW(menu,MF_STRING,205,tr(L"Check for Updates",L"检查更新"));AppendMenuW(menu,MF_SEPARATOR,0,nullptr);AppendMenuW(menu,MF_STRING,203,tr(L"Quit Tray (Keep Recording)",L"退出托盘（继续记录）"));AppendMenuW(menu,MF_STRING,206,tr(L"Quit Completely (Stop Collecting)",L"完全退出（停止采集）"));POINT p;GetCursorPos(&p);auto command=popup(menu,p.x,p.y);if(command)PostMessageW(h,WM_COMMAND,command,0);}return 0;
 case WM_APP+5:serviceBusy=false;dialogOpen=false;if(serviceThread.joinable())serviceThread.join();if(!w&&l){PostQuitMessage(0);return 0;}if(exitRequested&&!l){exitRequested=false;serviceAction(true);return 0;}actionStatus=w?std::wstring(tr(L"Action failed (error ",L"操作失败（错误 "))+std::to_wstring(w)+tr(L"). Reinstall the latest version to repair service permissions.",L"）；请重新安装最新版修复服务权限。"):tr(L"Collector started",L"采集服务已启动");EnableWindow(repairButton,TRUE);refreshQuery();InvalidateRect(h,nullptr,FALSE);return 0;
 case TICK:updateNetworks();updateTray();notifyAlerts();if(IsWindowVisible(h)){updateList();InvalidateRect(h,nullptr,FALSE);}return 0;
 case WM_DESTROY:PostQuitMessage(0);return 0;
 case WM_APP+3:{Update u;{std::lock_guard g(updateMutex);u=offeredUpdate;}SetWindowTextW(updateButton,u.available?(tr(L"Install ",L"安装 ")+wide(u.version)+tr(L" and Relaunch",L" 并重启")).c_str():tr(L"Check for Updates",L"检查更新"));if(manualCheck){switchPage(3);showPanel();}InvalidateRect(h,nullptr,FALSE);return 0;}
 case WM_APP+4:{std::wstring path;{std::lock_guard g(updateMutex);path=installerPath;}Update u;{std::lock_guard g(updateMutex);u=offeredUpdate;}if(launchUpdate(path,u))PostQuitMessage(0);else{std::lock_guard g(updateMutex);updateState=6;}InvalidateRect(h,nullptr,FALSE);return 0;}
 case WM_TIMER:if(w==1&&preference(L"AutoUpdate",true))beginUpdate(false,false);return 0;
 default:if(m==taskbarCreated){Shell_NotifyIconW(NIM_ADD,&tray);tray.uVersion=NOTIFYICON_VERSION_4;Shell_NotifyIconW(NIM_SETVERSION,&tray);return 0;}return DefWindowProcW(h,m,w,l);
 }}
HICON catIcon(){
 constexpr int n=32;BITMAPV5HEADER bi{};bi.bV5Size=sizeof(bi);bi.bV5Width=n;bi.bV5Height=-n;bi.bV5Planes=1;bi.bV5BitCount=32;bi.bV5Compression=BI_BITFIELDS;bi.bV5RedMask=0xff0000;bi.bV5GreenMask=0xff00;bi.bV5BlueMask=0xff;bi.bV5AlphaMask=0xff000000;
 void* pixels=nullptr;HDC dc=CreateCompatibleDC(nullptr);HBITMAP color=CreateDIBSection(dc,reinterpret_cast<BITMAPINFO*>(&bi),DIB_RGB_COLORS,&pixels,nullptr,0);auto old=SelectObject(dc,color);memset(pixels,0,n*n*4);HPEN pen=CreatePen(PS_SOLID,2,RGB(38,99,235));auto oldPen=SelectObject(dc,pen);auto oldBrush=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));POINT points[]={{7,14},{6,5},{13,10},{19,10},{26,5},{25,14},{28,19},{25,25},{20,28},{12,28},{7,25},{4,19},{7,14}};Polyline(dc,points,13);for(int x=11;x<=21;x+=5){MoveToEx(dc,x,22,nullptr);LineTo(dc,x,22-(x-6)/2);}
 auto* p=static_cast<DWORD*>(pixels);for(int i=0;i<n*n;++i)if(p[i]&0xffffff)p[i]|=0xff000000;
 SelectObject(dc,oldBrush);SelectObject(dc,oldPen);SelectObject(dc,old);DeleteObject(pen);DeleteDC(dc);HBITMAP mask=CreateBitmap(n,n,1,1,nullptr);ICONINFO ii{};ii.fIcon=TRUE;ii.hbmColor=color;ii.hbmMask=mask;HICON result=CreateIconIndirect(&ii);DeleteObject(color);DeleteObject(mask);return result;
}
}
#ifndef FLOWCAT_PREVIEW
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int){
 SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
 int argc=0;auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);bool show=true;int initialPage=0;
 for(int i=1;i<argc;++i){std::wstring arg=argv[i];if(arg==L"--show")show=true;else if(arg==L"--background")show=false;else if(arg==L"--page"&&i+1<argc)initialPage=std::clamp(_wtoi(argv[++i]),0,3);}LocalFree(argv);
 HANDLE singleton=CreateMutexW(nullptr,TRUE,L"Local\\FlowCat.Windows");if(GetLastError()==ERROR_ALREADY_EXISTS){if(show){HWND existing=FindWindowW(L"FlowCatWindowsPanel",nullptr);if(existing){DWORD pid=0;GetWindowThreadProcessId(existing,&pid);AllowSetForegroundWindow(pid);PostMessageW(existing,WM_COMMAND,201,0);}}if(singleton)CloseHandle(singleton);return 0;}
 CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);INITCOMMONCONTROLSEX common{sizeof(common),ICC_LISTVIEW_CLASSES|ICC_DATE_CLASSES|ICC_BAR_CLASSES};InitCommonControlsEx(&common);
 D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,&d2d);DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),reinterpret_cast<IUnknown**>(&dwrite));if(!d2d||!dwrite)return 3;
 initializePreferences();includeLAN=preference(L"IncludeLAN",true);model=std::make_unique<ClientModel>();icon=catIcon();WNDCLASSW wc{};wc.lpfnWndProc=proc;wc.hInstance=instance;wc.lpszClassName=L"FlowCatWindowsPanel";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=icon;RegisterClassW(&wc);
 window=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST,wc.lpszClassName,tr(L"FlowCat for Windows",L"流量喵 Windows"),WS_POPUP|WS_BORDER,0,0,520,800,nullptr,nullptr,instance,nullptr);
 tray.cbSize=sizeof(tray);tray.hWnd=window;tray.uID=1;tray.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP|NIF_SHOWTIP;tray.uCallbackMessage=TRAY;tray.hIcon=icon;wcscpy_s(tray.szTip,tr(L"FlowCat · Starting",L"流量喵 · 正在启动"));Shell_NotifyIconW(NIM_ADD,&tray);tray.uVersion=NOTIFYICON_VERSION_4;Shell_NotifyIconW(NIM_SETVERSION,&tray);
 model->start(window);SetTimer(window,1,24*60*60*1000,nullptr);if(preference(L"AutoUpdate",true))beginUpdate(false,false);switchPage(initialPage);serviceAction(false);if(show)showPanel();MSG msg;
 while(GetMessageW(&msg,nullptr,0,0)>0){
  // Ctrl+1/2/3 switch tabs, Ctrl+, opens Settings and Ctrl+F focuses search while the panel has focus.
  if(msg.message==WM_KEYDOWN&&(GetKeyState(VK_CONTROL)&0x8000)&&(msg.hwnd==window||IsChild(window,msg.hwnd))){if(msg.wParam>='1'&&msg.wParam<='3'){switchPage(static_cast<int>(msg.wParam-'1'));continue;}if(msg.wParam==VK_OEM_COMMA){switchPage(3);continue;}if(msg.wParam=='F'&&page<2){SetFocus(search);SendMessageW(search,EM_SETSEL,0,-1);continue;}}
  if(alertsDialogMessage(&msg))continue;if(!IsDialogMessageW(window,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}}
 if(serviceThread.joinable())serviceThread.join();model->stop();if(updateThread.joinable())updateThread.join();Shell_NotifyIconW(NIM_DELETE,&tray);model.reset();releaseTarget();dwrite->Release();d2d->Release();DestroyIcon(icon);DeleteObject(strongFont);DeleteObject(font);CoUninitialize();if(singleton)CloseHandle(singleton);return 0;
}
#else
#include <wincodec.h>
// Test-only build: renders every page and the alert window from sample data, without the collector service,
// so layouts can be checked in both languages on a locked desktop and documented without personal data.
namespace {
void pump(){MSG m;for(int i=0;i<5;++i){while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}Sleep(30);}}
bool savePng(HBITMAP bitmap,const std::wstring& path){
 IWICImagingFactory* factory=nullptr;IWICBitmap* source=nullptr;IWICStream* stream=nullptr;IWICBitmapEncoder* encoder=nullptr;IWICBitmapFrameEncode* frame=nullptr;bool good=false;
 if(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)))&&SUCCEEDED(factory->CreateBitmapFromHBITMAP(bitmap,nullptr,WICBitmapIgnoreAlpha,&source))&&SUCCEEDED(factory->CreateStream(&stream))&&SUCCEEDED(stream->InitializeFromFilename(path.c_str(),GENERIC_WRITE))&&SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder))&&SUCCEEDED(encoder->Initialize(stream,WICBitmapEncoderNoCache))&&SUCCEEDED(encoder->CreateNewFrame(&frame,nullptr))){UINT w,h;source->GetSize(&w,&h);frame->Initialize(nullptr);frame->SetSize(w,h);WICPixelFormatGUID format=GUID_WICPixelFormat24bppBGR;frame->SetPixelFormat(&format);good=SUCCEEDED(frame->WriteSource(source,nullptr))&&SUCCEEDED(frame->Commit())&&SUCCEEDED(encoder->Commit());}
 for(IUnknown* u:std::initializer_list<IUnknown*>{frame,encoder,stream,source,factory})if(u)u->Release();return good;
}
// Children are composited bottom-up over the Direct2D layer, as the desktop compositor would.
void children(HWND parent,HDC dc){std::vector<HWND> list;for(HWND c=GetWindow(parent,GW_CHILD);c;c=GetWindow(c,GW_HWNDNEXT))if(IsWindowVisible(c))list.push_back(c);std::reverse(list.begin(),list.end());
 for(HWND c:list){RECT r;GetWindowRect(c,&r);MapWindowPoints(nullptr,parent,reinterpret_cast<POINT*>(&r),2);int w=r.right-r.left,h=r.bottom-r.top;HDC cdc=CreateCompatibleDC(dc);HBITMAP bmp=CreateCompatibleBitmap(dc,w,h);auto old=SelectObject(cdc,bmp);RECT all{0,0,w,h};HBRUSH bg=CreateSolidBrush(RGB(245,247,250));FillRect(cdc,&all,bg);DeleteObject(bg);SendMessageW(c,WM_PRINT,reinterpret_cast<WPARAM>(cdc),PRF_CLIENT|PRF_NONCLIENT|PRF_CHILDREN|PRF_ERASEBKGND);BitBlt(dc,r.left,r.top,w,h,cdc,0,0,SRCCOPY);SelectObject(cdc,old);DeleteObject(bmp);DeleteDC(cdc);}}
bool capturePanel(const std::wstring& path){
 RECT rc;GetClientRect(window,&rc);UINT w=rc.right,h=rc.bottom;IWICImagingFactory* factory=nullptr;IWICBitmap* bitmap=nullptr;ID2D1RenderTarget* rt=nullptr;
 if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))))return false;
 factory->CreateBitmap(w,h,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bitmap);if(bitmap)d2d->CreateWicBitmapRenderTarget(bitmap,D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED)),&rt);
 if(!rt){if(bitmap)bitmap->Release();factory->Release();return false;}
 rt->SetDpi(static_cast<float>(uiScale.dpi),static_cast<float>(uiScale.dpi));rt->BeginDraw();rt->Clear(D2D1::ColorF(0xf5f7fa));canvas=rt;drawPanel(uiScale.dips(rc.bottom));rt->EndDraw();rt->Release();canvas=nullptr;
 BITMAPINFO bi{};bi.bmiHeader={sizeof(BITMAPINFOHEADER),static_cast<LONG>(w),-static_cast<LONG>(h),1,32,BI_RGB};void* bits=nullptr;HDC screen=GetDC(nullptr);HBITMAP dib=CreateDIBSection(screen,&bi,DIB_RGB_COLORS,&bits,nullptr,0);bitmap->CopyPixels(nullptr,w*4,w*h*4,static_cast<BYTE*>(bits));bitmap->Release();factory->Release();
 HDC dc=CreateCompatibleDC(screen);auto old=SelectObject(dc,dib);DrawIconEx(dc,px(24),px(23),icon,px(22),px(22),0,nullptr,DI_NORMAL);children(window,dc);SelectObject(dc,old);DeleteDC(dc);ReleaseDC(nullptr,screen);
 bool good=savePng(dib,path);DeleteObject(dib);return good;
}
bool captureWindow(HWND h,const std::wstring& path){RECT rc;GetClientRect(h,&rc);HDC screen=GetDC(nullptr);HDC dc=CreateCompatibleDC(screen);HBITMAP bmp=CreateCompatibleBitmap(screen,rc.right,rc.bottom);auto old=SelectObject(dc,bmp);PrintWindow(h,dc,PW_CLIENTONLY);children(h,dc);SelectObject(dc,old);DeleteDC(dc);ReleaseDC(nullptr,screen);bool good=savePng(bmp,path);DeleteObject(bmp);return good;}
Json merged(Json base,const Json& extra){if(extra.is_object())for(auto& [k,v]:extra.items())base[k]=v;return base;}
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int){
 SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
 int argc=0;auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);if(argc<4)return 1;std::wstring sample=argv[1],out=argv[2],lang=argv[3];LocalFree(argv);
 CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);INITCOMMONCONTROLSEX common{sizeof(common),ICC_LISTVIEW_CLASSES|ICC_DATE_CLASSES|ICC_BAR_CLASSES};InitCommonControlsEx(&common);
 D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,&d2d);DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),reinterpret_cast<IUnknown**>(&dwrite));if(!d2d||!dwrite)return 3;
 forceLanguage(lang==L"zh"?Language::Chinese:Language::English);
 std::ifstream f(std::filesystem::path(sample),std::ios::binary);auto data=Json::parse(std::string((std::istreambuf_iterator<char>(f)),std::istreambuf_iterator<char>()),nullptr,false);if(!data.is_object())return 4;
 model=std::make_unique<ClientModel>();model->connected=true;model->loading=false;model->snapshot=data["snapshot"];icon=catIcon();
 WNDCLASSW wc{};wc.lpfnWndProc=proc;wc.hInstance=instance;wc.lpszClassName=L"FlowCatWindowsPanel";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=icon;RegisterClassW(&wc);
 window=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,wc.lpszClassName,L"FlowCat preview",WS_POPUP,-20000,-20000,520,800,nullptr,nullptr,instance,nullptr);
 uiScale.dpi=GetDpiForWindow(window);refreshFonts();layoutControls();SetWindowPos(window,nullptr,-20000,-20000,px(520),px(800),SWP_NOZORDER|SWP_NOACTIVATE|SWP_SHOWWINDOW);
 int failures=0;auto shot=[&](int p,const Json& extra,const std::wstring& name){{std::lock_guard g(model->mutex);model->snapshot=merged(data["snapshot"],extra);}switchPage(p);{std::lock_guard g(model->mutex);model->loading=false;}networkNames.clear();diskNames.clear();updateNetworks();updateList();pump();if(!capturePanel(out+L"\\"+name+L"-"+lang+L".png"))++failures;};
 auto pages=data.value("pages",Json::object());
 shot(0,pages.value("network",Json::object()),L"panel-network");
 {std::ofstream log(std::filesystem::path(out+L"\\preview.log"));int visible=0;for(HWND c=GetWindow(window,GW_CHILD);c;c=GetWindow(c,GW_HWNDNEXT))visible+=IsWindowVisible(c)?1:0;RECT r;GetWindowRect(window,&r);log<<"visible="<<IsWindowVisible(window)<<" style="<<std::hex<<GetWindowLongW(window,GWL_STYLE)<<std::dec<<" rows="<<listRows.size()<<" model="<<model->rows(false).size()<<" children="<<visible<<" rect="<<r.left<<","<<r.top<<","<<r.right<<","<<r.bottom<<" dpi="<<uiScale.dpi<<"\n";}
 includeLAN=false;shot(0,pages.value("network",Json::object()),L"panel-network-lan-off");includeLAN=true;
 shot(0,merged(pages.value("network",Json::object()),Json{{"paused",true}}),L"panel-paused");
 shot(1,pages.value("disk",Json::object()),L"panel-disk");
 expanded.insert(data.value("expand",std::string{}).empty()?L"":wide(data.value("expand",std::string{})));hoverRow=1;InvalidateRect(list,nullptr,TRUE);pump();if(!capturePanel(out+L"\\panel-disk-expanded-"+lang+L".png"))++failures;expanded.clear();hoverRow=-1;
 shot(2,pages.value("health",Json::object()),L"panel-health");
 shot(3,Json::object(),L"panel-settings");
 HWND alerts=previewAlerts(data["alerts"],wide(data.value("alertKey",std::string{})));pump();if(!alerts||!captureWindow(alerts,out+L"\\alerts-"+lang+L".png"))++failures;
 DestroyWindow(window);CoUninitialize();return failures;
}
#endif
