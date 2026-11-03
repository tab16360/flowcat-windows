#include "alertwindow.h"
#include <commctrl.h>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <map>
#include <vector>
#include "core.h"
#include "dpi.h"
#include "i18n.h"
#include "ipc.h"
#include "settings.h"
namespace fc {
namespace {
HWND alertWindow,enableCheck,notifyCheck,ruleBoxes[3],appBox,filterEdit,stateBox,customCheck,overrideBoxes[3],recentList,rulesInfo,storageInfo,infoTip;
HFONT font,strongFont,titleFont;DpiScale scale;Json state=Json::object();std::wstring selected;std::vector<std::wstring> appKeys;bool filling=false,offline=false;
struct Layout{HWND handle;int x,y,w,h;};std::vector<Layout> layouts;
const std::vector<double> choices[3]={{0,0.25,0.5,1,2,5,10},{0,0.5,1,2,5,10,20,50},{0,2,5,10,20,50,100,500}};
const char* fields[3]={"sustainedMBps","hourlyGB","dailyGB"};
int px(int v){return scale.pixels(v);}
std::wstring number(double v){wchar_t b[32];swprintf(b,32,v==std::floor(v)?L"%.0f":v*10==std::floor(v*10)?L"%.1f":L"%.2f",v);return b;}
std::wstring choiceLabel(int rule,double v){return v==0?std::wstring(tr(L"Off",L"关闭")):number(v)+(rule==0?L" MB/s":L" GB");}
Json preferences(){return state.value("preferences",Json::object());}
bool enabled(){return preferences().value("enabled",false);}
Json policy(){return preferences().value("policy",Json{{"sustainedMBps",1},{"hourlyGB",2},{"dailyGB",10}});}
Json override(){auto o=preferences().value("overrides",Json::object());auto k=utf8(selected);return o.contains(k)?o[k]:Json();}
// 0 on, 1 paused for an hour, 2 muted.
int appState(){auto p=preferences();auto k=utf8(selected);for(auto& i:p.value("ignored",Json::array()))if(i.is_string()&&i.get<std::string>()==k)return 2;auto s=p.value("snoozedUntil",Json::object());if(s.contains(k)&&s[k].is_number()&&s[k].get<double>()>state.value("now",0.0))return 1;return 0;}
std::wstring clock(double t,bool date){std::time_t v=static_cast<std::time_t>(t);std::tm tm{};localtime_s(&tm,&v);wchar_t b[32];wcsftime(b,32,date?L"%m/%d %H:%M":L"%H:%M",&tm);return b;}
void fetch(){if(offline)return;auto q=Json{{"protocol",1},{"op","alerts"}};if(!selected.empty())q["key"]=utf8(selected);auto r=rpc(q);if(r.value("ok",false))state=r;else state["serviceError"]=true;}
void set(Json change){if(offline)return;change["protocol"]=1;change["op"]="alerts-set";auto r=rpc(change);if(!r.value("ok",false))state["serviceError"]=true;fetch();}
HWND control(const wchar_t* cls,DWORD style,int x,int y,int w,int h,int id){HWND c=CreateWindowExW(0,cls,L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|style,px(x),px(y),px(w),px(h),alertWindow,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);layouts.push_back({c,x,y,w,h});return c;}
void fonts(){for(auto f:{font,strongFont,titleFont})if(f)DeleteObject(f);auto make=[](int size,int weight){return CreateFontW(-px(size),0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");};font=make(13,FW_NORMAL);strongFont=make(13,FW_SEMIBOLD);titleFont=make(17,FW_SEMIBOLD);for(auto& l:layouts)SendMessageW(l.handle,WM_SETFONT,reinterpret_cast<WPARAM>(l.handle==enableCheck?titleFont:font),TRUE);if(recentList)SendMessageW(recentList,LB_SETITEMHEIGHT,0,px(46));}
void fillRules(HWND* boxes,const Json& p){for(int i=0;i<3;++i){SendMessageW(boxes[i],CB_RESETCONTENT,0,0);int at=0;for(size_t c=0;c<choices[i].size();++c){SendMessageW(boxes[i],CB_ADDSTRING,0,reinterpret_cast<LPARAM>(choiceLabel(i,choices[i][c]).c_str()));if(p.value(fields[i],-1.0)==choices[i][c])at=static_cast<int>(c);}SendMessageW(boxes[i],CB_SETCURSEL,at,0);}}
Json readRules(HWND* boxes){Json p;for(int i=0;i<3;++i){auto at=SendMessageW(boxes[i],CB_GETCURSEL,0,0);p[fields[i]]=choices[i][std::clamp<LRESULT>(at,0,static_cast<LRESULT>(choices[i].size()-1))];}return p;}
void fillApps(){
 wchar_t filter[256]{};GetWindowTextW(filterEdit,filter,256);std::wstring f=filter;std::transform(f.begin(),f.end(),f.begin(),::towlower);
 SendMessageW(appBox,CB_RESETCONTENT,0,0);appKeys={L""};SendMessageW(appBox,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(tr(L"Choose an app…",L"选择应用…")));int at=0;
 for(auto& a:state.value("apps",Json::array())){auto key=wide(a.value("key",std::string{})),name=wide(a.value("name",std::string{}));auto lower=name;std::transform(lower.begin(),lower.end(),lower.begin(),::towlower);
  if(!f.empty()&&lower.find(f)==std::wstring::npos&&key.find(f)==std::wstring::npos&&key!=selected)continue;
  auto today=a.value("today",uint64_t{});auto label=name+(today?L"  ·  "+volume(today):L"");SendMessageW(appBox,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));appKeys.push_back(key);if(key==selected)at=static_cast<int>(appKeys.size()-1);}
 SendMessageW(appBox,CB_SETCURSEL,at,0);
}
void sync(){
 filling=true;SendMessageW(enableCheck,BM_SETCHECK,enabled()?BST_CHECKED:BST_UNCHECKED,0);SendMessageW(notifyCheck,BM_SETCHECK,alertNotifications()?BST_CHECKED:BST_UNCHECKED,0);
 fillRules(ruleBoxes,policy());fillApps();
 SendMessageW(stateBox,CB_RESETCONTENT,0,0);auto until=preferences().value("snoozedUntil",Json::object()).value(utf8(selected),0.0);
 for(auto label:{std::wstring(tr(L"On",L"正常")),appState()==1?std::wstring(tr(L"Paused until ",L"暂停至 "))+clock(until,false):std::wstring(tr(L"Pause 1 hour",L"暂停 1 小时")),std::wstring(tr(L"Mute",L"不再提醒"))})SendMessageW(stateBox,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
 SendMessageW(stateBox,CB_SETCURSEL,appState(),0);auto custom=override();SendMessageW(customCheck,BM_SETCHECK,custom.is_object()?BST_CHECKED:BST_UNCHECKED,0);fillRules(overrideBoxes,custom.is_object()?custom:policy());
 bool on=enabled(),app=!selected.empty();for(auto c:{ruleBoxes[0],ruleBoxes[1],ruleBoxes[2],appBox,filterEdit,stateBox,customCheck})EnableWindow(c,on);
 for(auto c:{stateBox,customCheck})ShowWindow(c,app?SW_SHOW:SW_HIDE);for(auto c:overrideBoxes){ShowWindow(c,app&&custom.is_object()?SW_SHOW:SW_HIDE);EnableWindow(c,on);}
 SendMessageW(recentList,LB_RESETCONTENT,0,0);for(auto& a:state.value("recent",Json::array()))SendMessageW(recentList,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(alertTitle(a).c_str()));
 filling=false;InvalidateRect(alertWindow,nullptr,TRUE);
}
void relabel(){SetWindowTextW(alertWindow,tr(L"Disk Write Alerts",L"磁盘写入提醒"));SetWindowTextW(enableCheck,tr(L"Disk Write Alerts",L"磁盘写入提醒"));SetWindowTextW(notifyCheck,tr(L"Show Windows notifications",L"显示 Windows 通知"));SetWindowTextW(customCheck,tr(L"Use custom thresholds",L"使用独立阈值"));SetWindowTextW(rulesInfo,L"i");SetWindowTextW(storageInfo,tr(L"Storage and alert frequency",L"保存与提醒频率"));SendMessageW(filterEdit,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(tr(L"Filter",L"筛选")));sync();}
void text(HDC dc,const std::wstring& value,int x,int y,int w,int h,HFONT f,COLORREF color,UINT format=DT_LEFT|DT_SINGLELINE|DT_END_ELLIPSIS){RECT r{px(x),px(y),px(x+w),px(y+h)};SelectObject(dc,f);SetTextColor(dc,color);DrawTextW(dc,value.c_str(),-1,&r,format);}
void paint(){
 PAINTSTRUCT ps;HDC dc=BeginPaint(alertWindow,&ps);RECT rc;GetClientRect(alertWindow,&rc);HBRUSH bg=CreateSolidBrush(RGB(245,247,250));FillRect(dc,&rc,bg);DeleteObject(bg);SetBkMode(dc,TRANSPARENT);
 const COLORREF ink=RGB(35,48,68),muted=RGB(97,112,134),warn=RGB(166,99,0);
 text(dc,tr(L"Spot sustained writes and budget overruns for every app FlowCat can sample. It never judges whether a task is normal and never ends a process.",L"发现持续写入和预算超额。适用于所有可采样应用，不判断任务是否正常，也不会自动结束进程。"),20,48,410,60,font,muted,DT_LEFT|DT_WORDBREAK);
 text(dc,tr(L"Default rules",L"默认规则"),20,124,200,22,strongFont,ink);
 const wchar_t* names[3]={tr(L"Sustained write rate",L"持续写入阈值"),tr(L"Hourly budget per app",L"单应用小时预算"),tr(L"Daily budget per app",L"单应用每日预算")};
 for(int i=0;i<3;++i)text(dc,names[i],20,156+i*32,240,22,font,ink);
 text(dc,tr(L"Per-app settings",L"单应用设置与详情"),20,256,240,22,strongFont,ink);
 if(selected.empty())text(dc,tr(L"Choose an app to see recent writes or override the defaults. Apps with the most writes today are listed first.",L"选择应用查看近期写入，或覆盖默认阈值。今日写入较多的应用排在前面。"),20,316,410,40,font,muted,DT_LEFT|DT_WORDBREAK);
 else{
  text(dc,selected,20,314,410,18,font,muted,DT_LEFT|DT_SINGLELINE|DT_PATH_ELLIPSIS);text(dc,tr(L"Alerts",L"提醒"),20,342,200,22,font,ink);
  if(SendMessageW(customCheck,BM_GETCHECK,0,0)==BST_CHECKED)for(int i=0;i<3;++i)text(dc,names[i],36,402+i*32,220,22,font,ink);
  auto minutes=state.value("minutes",Json::array());uint64_t total=0,top=1;std::map<int64_t,std::pair<uint64_t,double>> byMinute;for(auto& m:minutes){auto b=m.value("bytes",uint64_t{});total=add(total,b);top=std::max(top,b);byMinute[m.value("minute",int64_t{})]={b,m.value("seconds",0.0)};}
  text(dc,tr(L"Last hour · writes per minute",L"最近一小时 · 每分钟写入"),20,496,300,20,strongFont,ink);text(dc,volume(total),300,496,130,20,strongFont,ink,DT_RIGHT|DT_SINGLELINE);
  auto current=static_cast<int64_t>(std::floor(state.value("now",0.0)/60));HBRUSH accent=CreateSolidBrush(RGB(38,99,235)),track=CreateSolidBrush(RGB(222,230,243));
  for(int i=0;i<60;++i){auto it=byMinute.find(current-59+i);int x0=px(20)+(px(410)*i)/60,x1=px(20)+(px(410)*(i+1))/60-px(1);int bottom=px(574),height=it==byMinute.end()?px(2):std::max(px(2),static_cast<int>(px(56)*static_cast<double>(it->second.first)/static_cast<double>(top)));RECT bar{x0,bottom-height,x1,bottom};FillRect(dc,&bar,it==byMinute.end()?track:accent);}
  DeleteObject(accent);DeleteObject(track);
  text(dc,tr(L"1 hour ago",L"一小时前"),20,578,200,16,font,muted);text(dc,tr(L"Now",L"现在"),230,578,200,16,font,muted,DT_RIGHT|DT_SINGLELINE);
  if(minutes.empty())text(dc,tr(L"The curve builds up once alerts are on; missing samples do not mean zero writes.",L"开启提醒后开始积累曲线；未采到记录不表示写入为零。"),20,598,410,18,font,muted);
 }
 text(dc,tr(L"Recent alerts",L"最近提醒"),450,16,300,22,strongFont,ink);
 if(state.value("recent",Json::array()).empty()){text(dc,tr(L"No alerts yet",L"还没有提醒"),466,60,380,20,strongFont,ink);text(dc,enabled()?tr(L"Alerts appear here when a rule is met, even with notifications off.",L"达到规则后显示在这里；关闭系统通知也会保留。"):tr(L"Turn alerts on to start checking; the daily budget includes today's history.",L"开启后开始采样判断；每日预算会计入今日已有历史。"),466,84,380,40,font,muted,DT_LEFT|DT_WORDBREAK);}
 std::wstring problem=state.value("serviceError",false)?tr(L"The collector service is not reachable; start it in Settings.",L"无法连接采集服务，请在设置中启动。"):!state.value("error",std::string{}).empty()?tr(L"Alert history could not be saved or read; the original file was kept.",L"提醒记录无法保存或读取，已保留原文件。"):L"";
 if(!problem.empty())text(dc,problem,450,502,410,20,font,warn);
 EndPaint(alertWindow,&ps);
}
void showInfo(HWND button,const wchar_t* title,const wchar_t* body){
 TOOLINFOW tool{sizeof(tool)};tool.uFlags=TTF_TRACK|TTF_ABSOLUTE;tool.hwnd=alertWindow;tool.uId=1;tool.lpszText=const_cast<wchar_t*>(body);
 static HWND shownFor=nullptr;if(shownFor==button){SendMessageW(infoTip,TTM_TRACKACTIVATE,FALSE,reinterpret_cast<LPARAM>(&tool));shownFor=nullptr;return;}
 SendMessageW(infoTip,TTM_SETTITLEW,TTI_INFO,reinterpret_cast<LPARAM>(title));SendMessageW(infoTip,TTM_UPDATETIPTEXTW,0,reinterpret_cast<LPARAM>(&tool));RECT r;GetWindowRect(button,&r);SendMessageW(infoTip,TTM_TRACKPOSITION,0,MAKELPARAM((r.left+r.right)/2,r.bottom));SendMessageW(infoTip,TTM_TRACKACTIVATE,TRUE,reinterpret_cast<LPARAM>(&tool));shownFor=button;
}
LRESULT CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l){switch(m){
 case WM_CREATE:{alertWindow=h;scale.dpi=GetDpiForWindow(h);fonts();
  enableCheck=control(L"BUTTON",BS_AUTOCHECKBOX,20,14,410,30,501);notifyCheck=control(L"BUTTON",BS_AUTOCHECKBOX,450,530,410,24,502);
  rulesInfo=control(L"BUTTON",BS_OWNERDRAW,124,122,22,22,510);
  for(int i=0;i<3;++i)ruleBoxes[i]=control(L"COMBOBOX",CBS_DROPDOWNLIST|WS_VSCROLL,270,152+i*32,160,240,503+i);
  appBox=control(L"COMBOBOX",CBS_DROPDOWNLIST|WS_VSCROLL,20,282,250,320,506);filterEdit=control(L"EDIT",WS_BORDER|ES_AUTOHSCROLL,278,282,152,26,507);
  stateBox=control(L"COMBOBOX",CBS_DROPDOWNLIST,270,338,160,160,508);customCheck=control(L"BUTTON",BS_AUTOCHECKBOX,20,370,410,24,509);
  for(int i=0;i<3;++i)overrideBoxes[i]=control(L"COMBOBOX",CBS_DROPDOWNLIST|WS_VSCROLL,270,398+i*32,160,240,511+i);
  recentList=control(L"LISTBOX",LBS_OWNERDRAWFIXED|LBS_NOTIFY|WS_VSCROLL|LBS_NOINTEGRALHEIGHT,450,44,410,452,520);storageInfo=control(L"BUTTON",BS_PUSHBUTTON,450,560,240,26,521);
  infoTip=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,nullptr,WS_POPUP|TTS_NOPREFIX|TTS_BALLOON,0,0,0,0,h,nullptr,GetModuleHandleW(nullptr),nullptr);TOOLINFOW tool{sizeof(tool)};tool.uFlags=TTF_TRACK|TTF_ABSOLUTE;tool.hwnd=h;tool.uId=1;tool.lpszText=const_cast<wchar_t*>(L"");SendMessageW(infoTip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tool));SendMessageW(infoTip,TTM_SETMAXTIPWIDTH,0,px(340));
  fonts();SetTimer(h,1,5000,nullptr);return 0;}
 case WM_PAINT:paint();return 0;
 case WM_ERASEBKGND:return 1;
 case WM_CTLCOLORSTATIC:case WM_CTLCOLORBTN:SetBkColor(reinterpret_cast<HDC>(w),RGB(245,247,250));SetDCBrushColor(reinterpret_cast<HDC>(w),RGB(245,247,250));return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
 case WM_MEASUREITEM:reinterpret_cast<MEASUREITEMSTRUCT*>(l)->itemHeight=px(46);return TRUE;
 case WM_DRAWITEM:{auto* d=reinterpret_cast<DRAWITEMSTRUCT*>(l);if(d->CtlID==510){HBRUSH bg=CreateSolidBrush(RGB(245,247,250));FillRect(d->hDC,&d->rcItem,bg);DeleteObject(bg);int x=(d->rcItem.left+d->rcItem.right)/2,y=(d->rcItem.top+d->rcItem.bottom)/2,r=px(8);HPEN pen=CreatePen(PS_SOLID,std::max(1,px(1)),RGB(120,134,155));auto oldPen=SelectObject(d->hDC,pen);auto oldBrush=SelectObject(d->hDC,GetStockObject(HOLLOW_BRUSH));Ellipse(d->hDC,x-r,y-r,x+r+1,y+r+1);MoveToEx(d->hDC,x,y-px(1),nullptr);LineTo(d->hDC,x,y+px(5));MoveToEx(d->hDC,x,y-px(4),nullptr);LineTo(d->hDC,x,y-px(3));SelectObject(d->hDC,oldBrush);SelectObject(d->hDC,oldPen);DeleteObject(pen);return TRUE;}if(d->CtlID!=520||d->itemID==static_cast<UINT>(-1))return FALSE;auto recent=state.value("recent",Json::array());if(d->itemID>=recent.size())return TRUE;auto& a=recent[d->itemID];
  HBRUSH bg=CreateSolidBrush(d->itemState&ODS_SELECTED?RGB(230,237,249):RGB(255,255,255));FillRect(d->hDC,&d->rcItem,bg);DeleteObject(bg);SetBkMode(d->hDC,TRANSPARENT);
  RECT top{d->rcItem.left+px(10),d->rcItem.top+px(5),d->rcItem.right-px(100),d->rcItem.top+px(23)};SelectObject(d->hDC,strongFont);SetTextColor(d->hDC,RGB(35,48,68));DrawTextW(d->hDC,alertTitle(a).c_str(),-1,&top,DT_LEFT|DT_SINGLELINE|DT_END_ELLIPSIS);
  RECT when{d->rcItem.right-px(100),top.top,d->rcItem.right-px(10),top.bottom};SelectObject(d->hDC,font);SetTextColor(d->hDC,RGB(97,112,134));DrawTextW(d->hDC,clock(a.value("date",0.0),true).c_str(),-1,&when,DT_RIGHT|DT_SINGLELINE);
  RECT body{top.left,d->rcItem.top+px(24),d->rcItem.right-px(10),d->rcItem.bottom-px(3)};DrawTextW(d->hDC,alertSummary(a).c_str(),-1,&body,DT_LEFT|DT_SINGLELINE|DT_END_ELLIPSIS);return TRUE;}
 case WM_COMMAND:{if(filling)return 0;int id=LOWORD(w),code=HIWORD(w);
  if(id==501)set({{"enabled",SendMessageW(enableCheck,BM_GETCHECK,0,0)==BST_CHECKED}});
  if(id==502)setPreference(L"AlertNotifications",SendMessageW(notifyCheck,BM_GETCHECK,0,0)==BST_CHECKED);
  if(id>=503&&id<=505&&code==CBN_SELCHANGE)set({{"policy",readRules(ruleBoxes)}});
  if(id==506&&code==CBN_SELCHANGE){auto at=SendMessageW(appBox,CB_GETCURSEL,0,0);selected=at>0&&static_cast<size_t>(at)<appKeys.size()?appKeys[at]:L"";fetch();}
  if(id==507&&code==EN_CHANGE){filling=true;fillApps();filling=false;return 0;}
  if(id==508&&code==CBN_SELCHANGE&&!selected.empty()){const char* states[]={"active","snoozed","ignored"};set({{"key",utf8(selected)},{"state",states[std::clamp<LRESULT>(SendMessageW(stateBox,CB_GETCURSEL,0,0),0,2)]}});}
  if(id==509&&!selected.empty())set({{"key",utf8(selected)},{"override",SendMessageW(customCheck,BM_GETCHECK,0,0)==BST_CHECKED?policy():Json()}});
  if(id>=511&&id<=513&&code==CBN_SELCHANGE&&!selected.empty())set({{"key",utf8(selected)},{"override",readRules(overrideBoxes)}});
  if(id==520&&code==LBN_SELCHANGE){auto at=SendMessageW(recentList,LB_GETCURSEL,0,0);auto recent=state.value("recent",Json::array());if(at>=0&&static_cast<size_t>(at)<recent.size()){selected=wide(recent[at].value("key",std::string{}));SetWindowTextW(filterEdit,L"");fetch();}}
  if(id==510)showInfo(rulesInfo,tr(L"About the rules",L"规则说明"),tr(L"Choose “Off” to disable a single rule.\n\nSustained high writes: at least 9.5 of the last 10 full minutes were sampled, and at least 8 of them were above the rate threshold.\n\nThe hourly budget only counts writes sampled in the last hour; the daily budget uses today's history.",L"选择“关闭”可停用单项规则。\n\n持续高写入：最近 10 个完整分钟至少采到 9.5 分钟，其中至少 8 分钟达到速率阈值。\n\n小时预算只统计最近一小时采到的写入；每日预算沿用今日历史。"));
  if(id==521)showInfo(storageInfo,tr(L"Storage and alert frequency",L"保存与提醒频率"),tr(L"Settings and the latest 40 alerts are stored on this PC only. Minute curves stay in the collector's memory and are cleared when it stops. Sampling gaps are not filled in.\n\nEach app gets at most one alert per type per hour; sustained and hourly rules re-arm after 5 minutes below the threshold, and the daily budget alerts once a day.\n\nPausing, muting and notification settings never change disk statistics.",L"仅在本机保存设置与最近 40 条提醒；分钟曲线只在采集服务内存中，服务停止后清空。采样中断不补算。\n\n每应用每类提醒至少间隔 1 小时，持续／小时规则恢复 5 分钟后才可再次提醒；每日预算每天一次。\n\n暂停、不再提醒和通知设置都不影响原有磁盘统计。"));
  if(id!=507&&id!=510&&id!=521)sync();return 0;}
 case WM_TIMER:if(IsWindowVisible(h)&&!filling){fetch();HWND focus=GetFocus();bool dropped=SendMessageW(appBox,CB_GETDROPPEDSTATE,0,0)||SendMessageW(stateBox,CB_GETDROPPEDSTATE,0,0);if(!dropped&&focus!=filterEdit)sync();else InvalidateRect(h,nullptr,TRUE);}return 0;
 case WM_DPICHANGED:{scale.dpi=HIWORD(w);fonts();auto* r=reinterpret_cast<RECT*>(l);SetWindowPos(h,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);for(auto& c:layouts)MoveWindow(c.handle,px(c.x),px(c.y),px(c.w),px(c.h),TRUE);SendMessageW(infoTip,TTM_SETMAXTIPWIDTH,0,px(340));InvalidateRect(h,nullptr,TRUE);return 0;}
 case WM_CLOSE:SendMessageW(infoTip,TTM_TRACKACTIVATE,FALSE,0);ShowWindow(h,SW_HIDE);return 0;
 }return DefWindowProcW(h,m,w,l);}
}
bool alertNotifications(){return preference(L"AlertNotifications",true);}
std::wstring alertTitle(const Json& a){int kind=a.value("kind",0);return wide(a.value("name",std::string{}))+L" · "+(kind==0?tr(L"Sustained high writes",L"持续高写入"):kind==1?tr(L"Hourly write budget",L"小时写入预算"):tr(L"Daily write budget",L"每日写入预算"));}
std::wstring alertSummary(const Json& a){auto v=volume(a.value("bytes",uint64_t{}));int kind=a.value("kind",0);
 if(kind==0)return std::wstring(tr(L"Wrote ",L"最近 10 个完整分钟写入 "))+v+tr(L" in the last 10 full minutes, above the rate threshold for at least 8 of them.",L"，其中至少 8 分钟达到速率阈值。");
 if(kind==1)return std::wstring(tr(L"Wrote ",L"最近一小时已观测写入 "))+v+tr(L" in the last hour, reaching the budget.",L"，达到设置预算。");
 return std::wstring(tr(L"Wrote ",L"今日已观测写入 "))+v+tr(L" today, reaching the budget.",L"，达到设置预算。");}
void showAlerts(const std::wstring& key){
 if(!alertWindow){WNDCLASSW wc{};wc.lpfnWndProc=proc;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"FlowCatAlerts";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=reinterpret_cast<HICON>(SendMessageW(FindWindowW(L"FlowCatWindowsPanel",nullptr),WM_GETICON,ICON_BIG,0));RegisterClassW(&wc);
  CreateWindowExW(0,wc.lpszClassName,tr(L"Disk Write Alerts",L"磁盘写入提醒"),WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,CW_USEDEFAULT,CW_USEDEFAULT,100,100,nullptr,nullptr,wc.hInstance,nullptr);if(!alertWindow)return;}
 if(!key.empty())selected=key;fetch();relabel();
 RECT frame{0,0,px(880),px(620)};AdjustWindowRectExForDpi(&frame,WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,FALSE,0,scale.dpi);
 if(!IsWindowVisible(alertWindow)){HMONITOR monitor=MonitorFromWindow(alertWindow,MONITOR_DEFAULTTONEAREST);MONITORINFO info{sizeof(info)};GetMonitorInfoW(monitor,&info);int width=frame.right-frame.left,height=std::min<int>(frame.bottom-frame.top,info.rcWork.bottom-info.rcWork.top);SetWindowPos(alertWindow,nullptr,(info.rcWork.left+info.rcWork.right-width)/2,(info.rcWork.top+info.rcWork.bottom-height)/2,width,height,SWP_NOZORDER);}
 ShowWindow(alertWindow,SW_SHOWNORMAL);SetForegroundWindow(alertWindow);
}
void relabelAlerts(){if(alertWindow)relabel();}
HWND previewAlerts(const Json& sample,const std::wstring& key){offline=true;state=sample;showAlerts(key);RECT r;GetWindowRect(alertWindow,&r);SetWindowPos(alertWindow,nullptr,-20000,-20000,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);return alertWindow;}
bool alertsDialogMessage(MSG* msg){return alertWindow&&IsWindowVisible(alertWindow)&&(msg->hwnd==alertWindow||IsChild(alertWindow,msg->hwnd))&&IsDialogMessageW(alertWindow,msg);}
}
