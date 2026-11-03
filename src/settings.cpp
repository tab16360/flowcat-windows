#include "settings.h"
namespace fc {
bool preference(const wchar_t* name,bool fallback){DWORD value=0,size=sizeof(value);if(RegGetValueW(HKEY_CURRENT_USER,L"SOFTWARE\\FlowCatWindows",name,RRF_RT_REG_DWORD,nullptr,&value,&size)!=ERROR_SUCCESS)return fallback;return value!=0;}
void setPreference(const wchar_t* name,bool value){HKEY key;if(RegCreateKeyExW(HKEY_CURRENT_USER,L"SOFTWARE\\FlowCatWindows",0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr)==ERROR_SUCCESS){DWORD v=value;RegSetValueExW(key,name,0,REG_DWORD,reinterpret_cast<BYTE*>(&v),sizeof(v));RegCloseKey(key);}}
bool autoStart(){wchar_t value[32768];DWORD size=sizeof(value);return RegGetValueW(HKEY_CURRENT_USER,L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run",L"FlowCatWindows",RRF_RT_REG_SZ,nullptr,value,&size)==ERROR_SUCCESS;}
bool setAutoStart(bool value){HKEY key;if(RegCreateKeyExW(HKEY_CURRENT_USER,L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run",0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr)!=ERROR_SUCCESS)return false;DWORD result=ERROR_SUCCESS;if(value){auto command=L"\""+executablePath()+L"\" --background";result=RegSetValueExW(key,L"FlowCatWindows",0,REG_SZ,reinterpret_cast<const BYTE*>(command.c_str()),static_cast<DWORD>((command.size()+1)*2));}else{result=RegDeleteValueW(key,L"FlowCatWindows");if(result==ERROR_FILE_NOT_FOUND)result=ERROR_SUCCESS;}RegCloseKey(key);if(result==ERROR_SUCCESS)setPreference(L"LaunchOnLogin",value);return result==ERROR_SUCCESS;}
void initializePreferences(){if(!preference(L"Initialized",false)){setAutoStart(true);setPreference(L"AutoUpdate",true);setPreference(L"Initialized",true);}else if(preference(L"LaunchOnLogin",true))setAutoStart(true);}
}
#include "i18n.h"
namespace fc {
static Language currentLanguage(){DWORD value=0,size=sizeof(value);if(RegGetValueW(HKEY_CURRENT_USER,L"SOFTWARE\\FlowCatWindows",L"Language",RRF_RT_REG_DWORD,nullptr,&value,&size)!=ERROR_SUCCESS||value>2)return Language::System;return static_cast<Language>(value);}
static Language selectedLanguage=currentLanguage();
Language languagePreference(){return selectedLanguage;}
void forceLanguage(Language value){selectedLanguage=value;}
void setLanguagePreference(Language value){HKEY key;if(RegCreateKeyExW(HKEY_CURRENT_USER,L"SOFTWARE\\FlowCatWindows",0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr)==ERROR_SUCCESS){DWORD v=static_cast<DWORD>(value);RegSetValueExW(key,L"Language",0,REG_DWORD,reinterpret_cast<BYTE*>(&v),sizeof(v));RegCloseKey(key);}selectedLanguage=value;}
bool chinese(){if(selectedLanguage!=Language::System)return selectedLanguage==Language::Chinese;return PRIMARYLANGID(GetUserDefaultUILanguage())==LANG_CHINESE;}
std::wstring localizedHealth(std::wstring value){
 if(chinese())return value;
 const std::pair<const wchar_t*,const wchar_t*> phrases[]={{L"未提供",L"Not reported"},{L"超出显示范围",L"Out of range"},{L"无关键警告",L"No critical warning"},{L"存在警告（",L"Warning ("},{L"）",L")"},{L"磁盘 ",L"Disk "},{L" 小时",L" h"},{L"其他",L"Other"}};
 for(auto& [from,to]:phrases)for(size_t at=value.find(from);at!=std::wstring::npos;at=value.find(from,at+wcslen(to)))value.replace(at,wcslen(from),to);
 return value;
}
}
