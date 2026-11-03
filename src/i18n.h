#pragma once
#include <string>
namespace fc {
// English is the base language; Simplified Chinese stays available. System follows the Windows UI language.
enum class Language { System=0, English=1, Chinese=2 };
Language languagePreference();
void setLanguagePreference(Language value);
bool chinese();
// Pins the language for this process only (used by the preview build); nothing is written to the registry.
void forceLanguage(Language value);
inline const wchar_t* tr(const wchar_t* english,const wchar_t* chineseText){return chinese()?chineseText:english;}
// The service formats disk health in Chinese; translate its fixed phrases for the panel.
std::wstring localizedHealth(std::wstring value);
}
