#include "shell/EngineErrorBox.h"

#ifdef Q_OS_WIN
#  include <windows.h>
#endif

namespace OFS {

#ifdef Q_OS_WIN

namespace {

struct Search
{
    DWORD processId = 0;
    QString text;
};

BOOL CALLBACK checkWindow(HWND window, LPARAM data)
{
    auto* search = reinterpret_cast<Search*>(data);
    DWORD owner = 0;
    GetWindowThreadProcessId(window, &owner);
    if (owner != search->processId || !IsWindowVisible(window))
        return TRUE;
    wchar_t className[16] = {};
    if (GetClassNameW(window, className, 16) == 0 || wcscmp(className, L"#32770") != 0)
        return TRUE; // not a dialog box
    // A message box keeps its text in control 0xFFFF. The wait is short, since the engine may be busy.
    const HWND label = GetDlgItem(window, 0xFFFF);
    wchar_t text[2048] = {};
    DWORD_PTR length = 0;
    if (!label ||
        !SendMessageTimeoutW(label, WM_GETTEXT, 2048, reinterpret_cast<LPARAM>(text), SMTO_ABORTIFHUNG | SMTO_BLOCK,
                             200, &length) ||
        length == 0)
        return TRUE;
    search->text = QString::fromWCharArray(text).trimmed();
    return FALSE;
}

} // namespace

QString engineMessageBoxText(qint64 processId)
{
    Search search;
    search.processId = DWORD(processId);
    if (processId > 0)
        EnumWindows(checkWindow, reinterpret_cast<LPARAM>(&search));
    return search.text;
}

#else

QString engineMessageBoxText(qint64)
{
    return {};
}

#endif

} // namespace OFS
