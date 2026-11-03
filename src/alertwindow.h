#pragma once
#include <windows.h>
#include <string>
#include "common.h"
namespace fc {
// The Disk Write Alerts window. Rules run in the collector service; this window only edits and displays them.
void showAlerts(const std::wstring& key=L"");
void relabelAlerts();
bool alertsDialogMessage(MSG* msg);
bool alertNotifications();
std::wstring alertTitle(const Json& alert);
std::wstring alertSummary(const Json& alert);
// Preview build only: shows the window off-screen with sample data and no service calls.
HWND previewAlerts(const Json& sample,const std::wstring& key);
}
