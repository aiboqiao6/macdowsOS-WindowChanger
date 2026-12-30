// Shared MFC 14 extension used only by the native MDI adapter.
#include <afxwin.h>
#include <afxcontrolbars.h>
#ifdef _M_IX86
#pragma comment(linker, "/EXPORT:MacdowsMfcMdiDocumentV1=_MacdowsMfcMdiDocumentV1@8")
#endif
#include "mfc-mdi-document.h"

extern "C" __declspec(dllexport) void WINAPI MacdowsMfcMdiDocumentV1(HWND h, BOOL add) {
    try {
        styler::mfc::DocumentTitle::Change(h, add != FALSE);
    } catch (CException *ex) {
        ex->Delete();
    } catch (...) {
    }
}
