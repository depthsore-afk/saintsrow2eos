#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <wchar.h>
#include <string.h>
#include "ids.h"

static HINSTANCE instance;
static HWND main_window;
static HANDLE child, input, output;
static HFONT heading;
static HBRUSH paper;
static BOOL closing, disconnecting, had_error, received_id, linked, nested_runtime;
static void progress(void)
{
    BOOL motion=TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&motion,0);
    BOOL busy=child && !linked && !disconnecting;
    HWND bar=GetDlgItem(main_window,211);
    ShowWindow(bar,busy?SW_SHOW:SW_HIDE);
    SendMessageW(bar,PBM_SETMARQUEE,busy && motion,40);
}

static int active;
static char line[1024];
static size_t used;
static const wchar_t *keys[] = {L"ProductId",L"SandboxId",L"DeploymentId",L"ClientId",L"ClientSecret"};
static void status(const wchar_t *s) { SetDlgItemTextW(main_window, STATUS, s); }
static void close_handle(HANDLE *h) { if (*h) CloseHandle(*h); *h=NULL; }

static void controls(void)
{
    const int idle[] = {FETCH, FRIEND, HOST, JOIN, CONFIG};
    for (unsigned i=0; i<sizeof idle/sizeof idle[0]; ++i)
        EnableWindow(GetDlgItem(main_window,idle[i]), !child);
    ShowWindow(GetDlgItem(main_window,HOST),child?SW_HIDE:SW_SHOW);
    ShowWindow(GetDlgItem(main_window,JOIN),child?SW_HIDE:SW_SHOW);
    ShowWindow(GetDlgItem(main_window,STOP),child?SW_SHOW:SW_HIDE);
    ShowWindow(GetDlgItem(main_window,212),child?SW_SHOW:SW_HIDE);
    SetDlgItemTextW(main_window,212,active==FETCH?L"Получение кода":active==HOST?L"Ваша роль · Хозяин":L"Ваша роль · Гость");
    progress();
    if (child) SetTimer(main_window,1,100,NULL); else KillTimer(main_window,1);
    EnableWindow(GetDlgItem(main_window,STOP), child && !disconnecting);
    EnableWindow(GetDlgItem(main_window,COPY_ID), GetWindowTextLengthW(GetDlgItem(main_window,SELF))>0);
}

static INT_PTR CALLBACK settings(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    (void)lp;
    if (m==WM_INITDIALOG) {
        for (int i=0;i<5;++i) {
            wchar_t value[256];
            GetPrivateProfileStringW(L"EOS",keys[i],L"",value,256,L".\\eos.ini");
            SetDlgItemTextW(w,PRODUCT+i,value);
            SendDlgItemMessageW(w,PRODUCT+i,EM_SETLIMITTEXT,254,0);
        }
        return TRUE;
    }
    if (m==WM_CLOSE || (m==WM_COMMAND && LOWORD(wp)==IDCANCEL)) { EndDialog(w,0); return TRUE; }
    if (m!=WM_COMMAND || LOWORD(wp)!=IDOK) return FALSE;
    wchar_t values[5][256];
    for (int i=0;i<5;++i) {
        int n=GetDlgItemTextW(w,PRODUCT+i,values[i],256);
        BOOL valid=n>0;
        for (int j=0; j<n; ++j)
            if (values[i][j]<33 || values[i][j]>126) valid=FALSE;
        if (!valid) {
            MessageBoxW(w,L"Проверьте значение поля. Вставьте его из портала Epic без пробелов.",keys[i],MB_OK|MB_ICONWARNING);
            SetFocus(GetDlgItem(w,PRODUCT+i)); return TRUE;
        }
    }
    wchar_t tmp[MAX_PATH];
    if (GetTempFileNameW(L".",L"sr2",0,tmp)) {
        BOOL ok=CopyFileW(L".\\eos.ini",tmp,FALSE);
        if (!ok && GetLastError()==ERROR_FILE_NOT_FOUND) ok=TRUE;
        for (int i=0;ok && i<5;++i) ok=WritePrivateProfileStringW(L"EOS",keys[i],values[i],tmp);
        if (ok) {
            WritePrivateProfileStringW(NULL,NULL,NULL,tmp);
            ok=MoveFileExW(tmp,L".\\eos.ini",MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
        }
        if (ok) { EndDialog(w,1); return TRUE; }
        DeleteFileW(tmp);
    }
    MessageBoxW(w,L"Не удалось сохранить eos.ini. Проверьте доступ к папке.",L"Настройки EOS",MB_ICONERROR);
    return TRUE;
}

static int hex_id(const wchar_t *id)
{
    return wcslen(id)==32 && wcsspn(id,L"0123456789abcdefABCDEF")==32;
}

static void start(int mode)
{
    if (child) return;
    wchar_t friend_id[128]=L"", me[64], command[160];
    if (mode!=FETCH) {
        GetDlgItemTextW(main_window,FRIEND,friend_id,128);
        GetDlgItemTextW(main_window,SELF,me,64);
        if (!hex_id(friend_id) || !_wcsicmp(me,friend_id)) {
            status(L"Введите код другого игрока: 32 шестнадцатеричных символа."); return;
        }
    }
    if (GetFileAttributesW(nested_runtime?L"runtime\\EOSSDK-Win64-Shipping.dll":L".\\EOSSDK-Win64-Shipping.dll")==INVALID_FILE_ATTRIBUTES) {
        status(L"Скопируйте EOSSDK-Win64-Shipping.dll из SDK Epic в папку программы."); return;
    }
    swprintf(command,160,L"sr2-eos.exe --gui %ls %ls",mode==FETCH?L"id":mode==HOST?L"host":L"join",friend_id);
    SECURITY_ATTRIBUTES sa={sizeof sa,NULL,TRUE};
    HANDLE in_read=NULL,out_write=NULL;
    STARTUPINFOW si={0}; PROCESS_INFORMATION pi={0};
    BOOL ok=CreatePipe(&in_read,&input,&sa,0) && SetHandleInformation(input,HANDLE_FLAG_INHERIT,0)
        && CreatePipe(&output,&out_write,&sa,0) && SetHandleInformation(output,HANDLE_FLAG_INHERIT,0);
    if (ok) {
        si.cb=sizeof si; si.dwFlags=STARTF_USESTDHANDLES;
        si.hStdInput=in_read; si.hStdOutput=out_write; si.hStdError=out_write;
        ok=CreateProcessW(nested_runtime?L"runtime\\sr2-eos.exe":L".\\sr2-eos.exe",command,NULL,NULL,TRUE,CREATE_NO_WINDOW,NULL,NULL,&si,&pi);
    }
    close_handle(&in_read); close_handle(&out_write);
    if (!ok) {
        close_handle(&output); close_handle(&input);
        status(L"Не удалось запустить sr2-eos.exe. Распакуйте архив целиком."); return;
    }
    child=pi.hProcess; CloseHandle(pi.hThread); active=mode; used=0;
    linked=received_id=had_error=disconnecting=FALSE;
    status(L"Вход в Epic Online Services…"); controls();
}

static void notice(const char *s)
{
    if (disconnecting) return;
    static const char prefix[]="Your player ID: ";
    if (!strncmp(s,prefix,sizeof prefix-1)) {
        wchar_t id[64];
        if (MultiByteToWideChar(CP_UTF8,0,s+(sizeof prefix-1),-1,id,64) && hex_id(id)) {
            received_id=TRUE;
            SetDlgItemTextW(main_window,SELF,id);
            controls();
            status(active==FETCH?L"Код получен. Скопируйте его и отправьте другу.":L"Подготовка сетевого адаптера…");
        }
    } else if (strstr(s,"Peer connected.")) {
        linked=TRUE; progress();
        status(active==HOST?L"Друг подключён. Откройте совместную кампанию и создайте игру по локальной сети.":
            L"Соединение установлено. Откройте совместную кампанию и найдите игру друга по локальной сети.");
    } else if (strstr(s,"SR2 EOS adapter:")) status(L"Запрос отправляется. Ожидаем ответ второго ПК…");
    else if (!strcmp(s,"Accepted friend request")) status(L"Запрос друга принят. Ожидаем первый пакет…");
    else if (!strcmp(s,"EOS listener unavailable")) {
        had_error=TRUE;
        status(L"EOS: не удалось включить приём входящих запросов.");
    } else if (!strncmp(s,"EOS peer closed: ",17)) {
        wchar_t message[160];
        int reason=0;
        sscanf(s+17,"%d",&reason);
        swprintf(message,160,L"EOS закрыл попытку соединения (код %d). Ожидаем повторного подключения.",reason);
        status(message);
    }
    else if (strstr(s,"Lost peer heartbeat")) { linked=FALSE; progress(); status(L"Связь прервалась. Ожидаем повторного подключения…"); }
    else if (*s && !strstr(s,"LAN packets sent")) {
        had_error=TRUE;
        if (!strcmp(s,"Peer version mismatch")) status(L"Обновите компаньон на обоих ПК до одной версии.");
        else if (strstr(s,"in eos.ini") || strstr(s,"platform creation")) status(L"Проверьте все пять полей в настройках EOS.");
        else if (strstr(s,"Virtual adapter") || strstr(s,"Adapter read failed")) status(L"Ошибка сетевого адаптера. Проверьте wintun.dll и права администратора.");
        else if (strstr(s,"Choose host")) status(L"Выбрана одна роль на обоих ПК. Один игрок создаёт соединение, другой присоединяется.");
        else if (strstr(s,"friend's EOS")) status(L"Проверьте код друга. Каждый игрок вводит код второго участника.");
        else if (strstr(s,"timed out")) status(L"Истекло время ожидания EOS. Проверьте подключение к интернету и настройки.");
        else {
            wchar_t result[120]=L"", msg[240];
            const char *code=strstr(s,"EOS_");
            if (code) MultiByteToWideChar(CP_UTF8,0,code,-1,result,120);
            swprintf(msg,240,L"Ошибка EOS. Проверьте настройки и подключение. %ls",result); status(msg);
        }
    }
}

static void poll_child(void)
{
    if (!child) return;
    BOOL ended=WaitForSingleObject(child,0)==WAIT_OBJECT_0;
    DWORD avail,n; char buf[1024];
    while (PeekNamedPipe(output,NULL,0,NULL,&avail,NULL) && avail) {
        if (!ReadFile(output,buf,avail>sizeof buf?sizeof buf:avail,&n,NULL) || !n) break;
        for (DWORD i=0;i<n;++i) {
            if (buf[i]=='\n') { line[used]=0; notice(line); used=0; }
            else if (buf[i]!='\r' && used<sizeof line-1) line[used++]=buf[i];
        }
    }
    if (!ended) return;
    if (used) { line[used]=0; notice(line); used=0; }
    DWORD code=1; GetExitCodeProcess(child,&code);
    close_handle(&child); close_handle(&input); close_handle(&output);
    if (disconnecting) status(L"Соединение закрыто.");
    else if (code && !had_error) status(L"Программа завершилась с ошибкой. Проверьте комплект файлов и версию DLL Epic.");
    else if (active==FETCH && !received_id && !had_error) status(L"Не удалось прочитать код игрока. Повторите запрос.");
    controls();
    if (closing) EndDialog(main_window,0);
}

static void stop(void)
{
    disconnecting=TRUE; close_handle(&input);
    status(L"Закрываем соединение…"); controls();
}

static void copy_id(void)
{
    wchar_t id[64]; int n=GetDlgItemTextW(main_window,SELF,id,64);
    if (!n || !OpenClipboard(main_window)) return;
    SIZE_T size=(n+1)*sizeof *id;
    HGLOBAL mem=GlobalAlloc(GMEM_MOVEABLE,size);
    if (mem) {
        void *p=GlobalLock(mem);
        if (p) {
            memcpy(p,id,size); GlobalUnlock(mem);
            if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,mem)) mem=NULL;
        }
        if (mem) GlobalFree(mem);
    }
    CloseClipboard();
}

static INT_PTR CALLBACK dialog(HWND w,UINT m,WPARAM wp,LPARAM lp)
{
    switch (m) {
    case WM_INITDIALOG: {
        main_window=w;
        HICON icon=LoadIconW(instance,MAKEINTRESOURCEW(1));
        SendMessageW(w,WM_SETICON,ICON_BIG,(LPARAM)icon);
        SendMessageW(w,WM_SETICON,ICON_SMALL,(LPARAM)icon);
        LOGFONTW lf={0}; GetObjectW((HFONT)SendMessageW(w,WM_GETFONT,0,0),sizeof lf,&lf);
        lf.lfHeight=lf.lfHeight*2; lf.lfWeight=FW_BOLD; heading=CreateFontIndirectW(&lf);
        SendDlgItemMessageW(w,TITLE,WM_SETFONT,(WPARAM)heading,TRUE);
        SendDlgItemMessageW(w,FRIEND,EM_SETLIMITTEXT,64,0);
        SendDlgItemMessageW(w,FRIEND,EM_SETCUEBANNER,TRUE,(LPARAM)L"Вставьте код второго игрока");
        controls(); return TRUE;
    }
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT *d=(DRAWITEMSTRUCT *)lp;
        if (d->CtlID!=HOST && d->CtlID!=JOIN) return FALSE;
        BOOL primary=d->CtlID==HOST;
        COLORREF fill=(d->itemState&ODS_SELECTED)?RGB(78,48,122):primary?RGB(96,60,159):RGB(231,223,248);
        HBRUSH brush=CreateSolidBrush(fill);
        HGDIOBJ old=SelectObject(d->hDC,brush),pen=SelectObject(d->hDC,GetStockObject(NULL_PEN));
        RECT rect=d->rcItem;
        RoundRect(d->hDC,rect.left,rect.top,rect.right,rect.bottom,12,12);
        SelectObject(d->hDC,pen); SelectObject(d->hDC,old); DeleteObject(brush);
        wchar_t text[64]; GetWindowTextW(d->hwndItem,text,64);
        SetBkMode(d->hDC,TRANSPARENT);
        SetTextColor(d->hDC,primary || (d->itemState&ODS_SELECTED)?RGB(255,255,255):RGB(53,34,81));
        DrawTextW(d->hDC,text,-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        if (d->itemState&ODS_FOCUS) { InflateRect(&rect,-4,-4); DrawFocusRect(d->hDC,&rect); }
        return TRUE;
    }
    case WM_CTLCOLORDLG: return (INT_PTR)paper;
    case WM_CTLCOLORSTATIC:
        SetBkColor((HDC)wp,RGB(248,246,251));
        SetTextColor((HDC)wp,GetDlgCtrlID((HWND)lp)==TITLE?RGB(93,42,138):RGB(44,36,53));
        return (INT_PTR)paper;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case FETCH: case HOST: case JOIN: start(LOWORD(wp)); return TRUE;
        case COPY_ID: copy_id(); return TRUE;
        case CONFIG:
            if (DialogBoxW(instance,MAKEINTRESOURCEW(SETTINGS),w,settings)==1) {
                SetDlgItemTextW(w,SELF,L""); controls(); status(L"Настройки сохранены. Получите свой код игрока.");
            }
            return TRUE;
        case STOP: stop(); return TRUE;
        case IDCANCEL: SendMessageW(w,WM_CLOSE,0,0); return TRUE;
        } break;
    case WM_TIMER: poll_child(); return TRUE;
    case WM_CLOSE:
        if (child) { closing=TRUE; stop(); } else EndDialog(w,0);
        return TRUE;
    }
    return FALSE;
}

int WINAPI WinMain(HINSTANCE h,HINSTANCE previous,LPSTR args,int show)
{
    (void)previous; (void)args; (void)show;
    wchar_t path[32768]; DWORD n=GetModuleFileNameW(NULL,path,32768);
    if (!n || n>=32768) return 1;
    wchar_t *last=wcsrchr(path,L'\\'); if (!last) return 1;
    *last=0; if (!SetCurrentDirectoryW(path)) return 1;
    nested_runtime=GetFileAttributesW(L"runtime\\sr2-eos.exe")!=INVALID_FILE_ATTRIBUTES;
    if (nested_runtime && GetFileAttributesW(L"eos.ini")==INVALID_FILE_ATTRIBUTES) {
        if (!SetCurrentDirectoryW(L"runtime")) return 1;
        nested_runtime=FALSE;
    }
    INITCOMMONCONTROLSEX cc={sizeof cc,ICC_STANDARD_CLASSES|ICC_PROGRESS_CLASS}; InitCommonControlsEx(&cc);
    instance=h; paper=CreateSolidBrush(RGB(248,246,251));
    INT_PTR r=DialogBoxW(h,MAKEINTRESOURCEW(MAIN),NULL,dialog);
    DeleteObject(heading); DeleteObject(paper); return r<0;
}
