#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <stdio.h>
#include <wchar.h>
#include <string.h>
#include "ids.h"

static HINSTANCE instance;
static HWND main_window, desktop_owner;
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

enum Page { SETUP_PAGE, CODES_PAGE, ROLE_PAGE, PLAY_PAGE };
static enum Page page;
static int hex_id(const wchar_t *id);
static void show(int id, BOOL visible)
{
    ShowWindow(GetDlgItem(main_window,id),visible?SW_SHOW:SW_HIDE);
}
static void controls(void)
{
    BOOL codes=page==CODES_PAGE, roles=page==ROLE_PAGE, play=page==PLAY_PAGE;
    BOOL has_code=GetWindowTextLengthW(GetDlgItem(main_window,SELF))>0;
    const wchar_t *titles[]={L"Первый запуск",L"Обмен кодами",L"Кто создаёт игру?",linked?L"Связь установлена":L"Подключение"};
    const wchar_t *help[]={L"Выберите файл eos.ini из прежней папки компаньона или попросите его у друга, который уже играет.",
        L"Отправьте свой код другу в чате. В ответ он пришлёт свой — вставьте его ниже.",
        L"Хозяин создаёт кампанию. Второй игрок выбирает подключение к другу.",
        linked?L"Оставьте это окно открытым и запустите Saints Row 2.":L"Друг должен запустить компаньон и выбрать вторую роль."};
    SetDlgItemTextW(main_window,TITLE,titles[page]);
    SetDlgItemTextW(main_window,GUIDE,help[page]);
    InvalidateRect(GetDlgItem(main_window,RAIL),NULL,FALSE);
    show(IMPORT,page==SETUP_PAGE); show(201,codes); show(SELF,codes); show(COPY_ID,codes);
    show(225,codes); show(226,play);
    show(202,codes); show(FRIEND,codes); show(NEXT,codes); show(FETCH,codes && !has_code);
    show(HOST,roles); show(JOIN,roles); show(BACK,roles); show(STOP,play);
    show(212,play); SetDlgItemTextW(main_window,212,active==HOST?L"Вы создаёте кампанию":L"Друг создаёт кампанию");
    EnableWindow(GetDlgItem(main_window,CONFIG),!child);
    EnableWindow(GetDlgItem(main_window,COPY_ID),has_code);
    EnableWindow(GetDlgItem(main_window,FETCH),!child);
    EnableWindow(GetDlgItem(main_window,NEXT),!child && has_code);
    EnableWindow(GetDlgItem(main_window,STOP),!disconnecting);
    progress();
    if (child) SetTimer(main_window,1,100,NULL); else KillTimer(main_window,1);
}

static BOOL save_settings(HWND w,wchar_t values[5][256])
{
    wchar_t tmp[MAX_PATH];
    if (GetTempFileNameW(L".",L"sr2",0,tmp)) {
        BOOL ok=CopyFileW(L".\\eos.ini",tmp,FALSE);
        if (!ok && GetLastError()==ERROR_FILE_NOT_FOUND) ok=TRUE;
        for (int i=0;ok && i<5;++i) ok=WritePrivateProfileStringW(L"EOS",keys[i],values[i],tmp);
        if (ok) {
            WritePrivateProfileStringW(NULL,NULL,NULL,tmp);
            ok=MoveFileExW(tmp,L".\\eos.ini",MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
        }
        if (ok) return TRUE;
        DeleteFileW(tmp);
    }
    MessageBoxW(w,L"Не удалось сохранить eos.ini. Проверьте доступ к папке.",L"Настройки EOS",MB_ICONERROR);
    return FALSE;
}

static BOOL read_settings(const wchar_t *path,wchar_t values[5][256])
{
    for (int i=0;i<5;++i) {
        DWORD n=GetPrivateProfileStringW(L"EOS",keys[i],L"",values[i],256,path);
        if (!n || n>=255) return FALSE;
        for (DWORD j=0;j<n;++j) if (values[i][j]<33 || values[i][j]>126) return FALSE;
    }
    return TRUE;
}

static BOOL import_settings(HWND w)
{
    wchar_t file[MAX_PATH]=L"";
    OPENFILENAMEW picker={0}; picker.lStructSize=sizeof picker; picker.hwndOwner=w;
    picker.lpstrFilter=L"Настройки компаньона (*.ini)\0*.ini\0";
    picker.lpstrFile=file; picker.nMaxFile=MAX_PATH; picker.lpstrTitle=L"Выберите eos.ini";
    picker.Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&picker)) return FALSE;
    wchar_t values[5][256];
    if (!read_settings(file,values)) {
        status(L"Нужен заполненный eos.ini из рабочей копии компаньона."); return FALSE;
    }
    return save_settings(w,values);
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
    if (save_settings(w,values)) EndDialog(w,1);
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
    STARTUPINFOEXW extended={0};
    STARTUPINFOW *si=&extended.StartupInfo; PROCESS_INFORMATION pi={0};
    BOOL ok=CreatePipe(&in_read,&input,&sa,0) && SetHandleInformation(input,HANDLE_FLAG_INHERIT,0)
        && CreatePipe(&output,&out_write,&sa,0) && SetHandleInformation(output,HANDLE_FLAG_INHERIT,0);
    if (ok) {
        HANDLE allowed[]={in_read,out_write};
        SIZE_T bytes=0;
        InitializeProcThreadAttributeList(NULL,1,0,&bytes);
        extended.lpAttributeList=HeapAlloc(GetProcessHeap(),0,bytes);
        ok=extended.lpAttributeList && InitializeProcThreadAttributeList(extended.lpAttributeList,1,0,&bytes);
        if (ok) {
            si->cb=sizeof extended; si->dwFlags=STARTF_USESTDHANDLES;
            si->hStdInput=in_read; si->hStdOutput=out_write; si->hStdError=out_write;
            ok=UpdateProcThreadAttribute(extended.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                    allowed,sizeof allowed,NULL,NULL)
                && CreateProcessW(nested_runtime?L"runtime\\sr2-eos.exe":L".\\sr2-eos.exe",command,NULL,NULL,TRUE,
                    CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT,NULL,NULL,si,&pi);
            DeleteProcThreadAttributeList(extended.lpAttributeList);
        }
        if (extended.lpAttributeList) HeapFree(GetProcessHeap(),0,extended.lpAttributeList);
    }
    close_handle(&in_read); close_handle(&out_write);
    if (!ok) {
        close_handle(&output); close_handle(&input);
        status(L"Не удалось запустить sr2-eos.exe. Распакуйте архив целиком."); return;
    }
    SetDlgItemTextW(main_window,226,L"");
    if (mode!=FETCH) page=PLAY_PAGE;
    child=pi.hProcess; CloseHandle(pi.hThread); active=mode; used=0;
    linked=received_id=had_error=disconnecting=FALSE;
    status(L"Вход в Epic Online Services…"); controls();
}

static void notice(const char *s)
{
    if (disconnecting) return;
    static const char prefix[]="Your player ID: ";
    if (!strcmp(s,"Route: direct") || !strcmp(s,"Route: relay")) {
        SetDlgItemTextW(main_window,226,!strcmp(s,"Route: direct")?L"Маршрут EOS  ·  Напрямую":L"Маршрут EOS  ·  Через сервер Epic");
        return;
    }
    if (!strncmp(s,prefix,sizeof prefix-1)) {
        wchar_t id[64];
        if (MultiByteToWideChar(CP_UTF8,0,s+(sizeof prefix-1),-1,id,64) && hex_id(id)) {
            received_id=TRUE;
            SetDlgItemTextW(main_window,SELF,id);
            controls();
            status(active==FETCH?L"Код получен. Скопируйте его и отправьте другу.":L"Подготовка сетевого адаптера…");
        }
    } else if (strstr(s,"Peer connected.")) {
        linked=TRUE; controls();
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
        linked=FALSE; controls(); SetDlgItemTextW(main_window,226,L""); status(message);
    }
    else if (strstr(s,"Lost peer heartbeat")) { linked=FALSE; controls(); SetDlgItemTextW(main_window,226,L""); status(L"Связь прервалась. Ожидаем повторного подключения…"); }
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
    BOOL changed=ended;
    while (PeekNamedPipe(output,NULL,0,NULL,&avail,NULL) && avail) {
        if (!ReadFile(output,buf,avail>sizeof buf?sizeof buf:avail,&n,NULL) || !n) break;
        changed=TRUE;
        for (DWORD i=0;i<n;++i) {
            if (buf[i]=='\n') { line[used]=0; notice(line); used=0; }
            else if (buf[i]!='\r' && used<sizeof line-1) line[used++]=buf[i];
        }
    }
    /* Post after this dispatch so WPF sees the completed native transition. */
    if (changed && desktop_owner) PostMessageW(desktop_owner,WM_APP+47,0,0);
    if (!ended) return;
    if (used) { line[used]=0; notice(line); used=0; }
    DWORD code=1; GetExitCodeProcess(child,&code);
    close_handle(&child); close_handle(&input); close_handle(&output);
    if (disconnecting) status(L"Соединение закрыто.");
    else if (code && !had_error) status(L"Программа завершилась с ошибкой. Проверьте комплект файлов и версию DLL Epic.");
    else if (active==FETCH && !received_id && !had_error) status(L"Не удалось прочитать код игрока. Повторите запрос.");
    if (page==PLAY_PAGE) page=ROLE_PAGE;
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
            if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,mem)) { mem=NULL; status(L"Код скопирован. Отправьте его другу."); }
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
        wchar_t existing[5][256];
        page=read_settings(L".\\eos.ini",existing)?CODES_PAGE:SETUP_PAGE;
        controls();
        if (!desktop_owner && page==CODES_PAGE) PostMessageW(w,WM_COMMAND,FETCH,0);
        return TRUE;
    }
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT *d=(DRAWITEMSTRUCT *)lp;
        if (d->CtlID==RAIL) {
            HBRUSH bg=CreateSolidBrush(RGB(24,24,27));
            FillRect(d->hDC,&d->rcItem,bg); DeleteObject(bg);
            const wchar_t *labels[]={L"Saints Row 2",L"Подготовка",L"Коды игроков",L"Выбор роли",L"Соединение"};
            SetBkMode(d->hDC,TRANSPARENT);
            for (int i=0;i<5;++i) {
                RECT box={12,i?43+22*i:14,119,i?62+22*i:33}; MapDialogRect(w,&box);
                if (i==(int)page+1) {
                    HBRUSH tile=CreateSolidBrush(RGB(55,55,61)); FillRect(d->hDC,&box,tile); DeleteObject(tile);
                    RECT mark=box; mark.right=mark.left+3; InflateRect(&mark,0,-4);
                    tile=CreateSolidBrush(RGB(129,230,190)); FillRect(d->hDC,&mark,tile); DeleteObject(tile);
                }
                box.left+=8; SetTextColor(d->hDC,i && i!=(int)page+1?RGB(179,179,187):RGB(250,250,250));
                DrawTextW(d->hDC,labels[i],-1,&box,DT_SINGLELINE|DT_VCENTER);
            }
            return TRUE;
        }
        if (d->CtlID!=HOST && d->CtlID!=JOIN && d->CtlID!=NEXT && d->CtlID!=IMPORT && d->CtlID!=FETCH) return FALSE;
        BOOL primary=d->CtlID!=JOIN;
        COLORREF fill=(d->itemState&ODS_SELECTED)?RGB(63,63,70):primary?RGB(24,24,27):RGB(231,231,235);
        if (d->itemState&ODS_DISABLED) fill=RGB(113,113,122);
        HBRUSH brush=CreateSolidBrush(fill);
        HGDIOBJ old=SelectObject(d->hDC,brush),pen=SelectObject(d->hDC,GetStockObject(NULL_PEN));
        RECT rect=d->rcItem;
        RoundRect(d->hDC,rect.left,rect.top,rect.right,rect.bottom,12,12);
        SelectObject(d->hDC,pen); SelectObject(d->hDC,old); DeleteObject(brush);
        wchar_t text[64]; GetWindowTextW(d->hwndItem,text,64);
        SetBkMode(d->hDC,TRANSPARENT);
        SetTextColor(d->hDC,primary || (d->itemState&ODS_SELECTED)?RGB(255,255,255):RGB(39,39,42));
        DrawTextW(d->hDC,text,-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        if (d->itemState&ODS_FOCUS) { InflateRect(&rect,-4,-4); DrawFocusRect(d->hDC,&rect); }
        return TRUE;
    }
    case WM_CTLCOLORDLG: return (INT_PTR)paper;
    case WM_CTLCOLORSTATIC:
        SetBkColor((HDC)wp,RGB(250,250,250));
        SetTextColor((HDC)wp,GetDlgCtrlID((HWND)lp)==TITLE?RGB(24,24,27):RGB(63,63,70));
        return (INT_PTR)paper;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case FETCH: case HOST: case JOIN: start(LOWORD(wp)); return TRUE;
        case 225: SetFocus(GetDlgItem(w,FRIEND)); SendDlgItemMessageW(w,FRIEND,EM_SETSEL,0,-1); SendDlgItemMessageW(w,FRIEND,WM_PASTE,0,0); return TRUE;
        case COPY_ID: copy_id(); return TRUE;
        case NEXT: {
            wchar_t id[128],me[64]; GetDlgItemTextW(w,FRIEND,id,128); GetDlgItemTextW(w,SELF,me,64);
            if (!hex_id(id) || !_wcsicmp(id,me)) {
                status(L"Вставьте код друга из его окна компаньона (32 символа)."); SetFocus(GetDlgItem(w,FRIEND)); return TRUE;
            }
            page=ROLE_PAGE; status(L""); controls(); SetFocus(GetDlgItem(w,HOST)); return TRUE;
        }
        case BACK: page=CODES_PAGE; status(L""); controls(); SetFocus(GetDlgItem(w,FRIEND)); return TRUE;
        case CONFIG: {
            RECT rect; GetWindowRect(GetDlgItem(w,CONFIG),&rect);
            HMENU menu=CreatePopupMenu();
            AppendMenuW(menu,MF_STRING,IMPORT,L"Загрузить настройки из файла…");
            AppendMenuW(menu,MF_STRING,SETTINGS,L"Дополнительно: параметры EOS…");
            UINT cmd=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,rect.left,rect.bottom,0,w,NULL);
            DestroyMenu(menu);
            if (cmd) PostMessageW(w,WM_COMMAND,cmd,0);
            return TRUE;
        }
        case IMPORT: case SETTINGS:
            if ((LOWORD(wp)==IMPORT && import_settings(desktop_owner?desktop_owner:w)) ||
                (LOWORD(wp)==SETTINGS && DialogBoxW(instance,MAKEINTRESOURCEW(SETTINGS),desktop_owner?desktop_owner:w,settings)==1)) {
                SetDlgItemTextW(w,SELF,L"");page=CODES_PAGE;controls();start(FETCH);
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

static BOOL initialize(HINSTANCE h)
{
    wchar_t path[32768]; DWORD n=GetModuleFileNameW(h,path,32768);
    if (!n || n>=32768) return FALSE;
    wchar_t *last=wcsrchr(path,L'\\'); if (!last) return FALSE;
    *last=0;
#ifdef COMPANION_DESKTOP
    /* controller.dll lives directly under the package runtime directory. */
    last=wcsrchr(path,L'\\'); if (!last) return FALSE;
    *last=0;
#endif
    if (!SetCurrentDirectoryW(path)) return FALSE;
    nested_runtime=GetFileAttributesW(L"runtime\\sr2-eos.exe")!=INVALID_FILE_ATTRIBUTES;
    if (nested_runtime && GetFileAttributesW(L"eos.ini")==INVALID_FILE_ATTRIBUTES) {
        if (!SetCurrentDirectoryW(L"runtime")) return FALSE;
        nested_runtime=FALSE;
    }
    INITCOMMONCONTROLSEX cc={sizeof cc,ICC_STANDARD_CLASSES|ICC_PROGRESS_CLASS}; InitCommonControlsEx(&cc);
    instance=h; paper=CreateSolidBrush(RGB(250,250,250));
    return TRUE;
}

#ifdef COMPANION_DESKTOP
/* WPF and the existing state machine share the same Windows dispatcher thread. */
__declspec(dllexport) BOOL DesktopOpen(HWND owner)
{
    HMODULE h=NULL;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCWSTR)DesktopOpen,&h) || !initialize(h)) return FALSE;
    desktop_owner=owner;
    if (!CreateDialogParamW(h,MAKEINTRESOURCEW(MAIN),owner,dialog,0)) return FALSE;
    if (page==CODES_PAGE) start(FETCH);
    return TRUE;
}
__declspec(dllexport) int DesktopState(void)
{
    return (int)page | (child?16:0) | (linked?32:0) | (disconnecting?64:0);
}
__declspec(dllexport) void DesktopText(int id,wchar_t *buffer,int length)
{
    GetDlgItemTextW(main_window,id,buffer,length);
}
__declspec(dllexport) void DesktopAction(int id,const wchar_t *friend_code)
{
    if (friend_code) SetDlgItemTextW(main_window,FRIEND,friend_code);
    if (child && id!=COPY_ID && id!=STOP) return;
    SendMessageW(main_window,WM_COMMAND,id,0);
}
__declspec(dllexport) void DesktopDispose(void)
{
    if (child) return;
    DestroyWindow(main_window); DeleteObject(heading); DeleteObject(paper);
}
#else
int WINAPI WinMain(HINSTANCE h,HINSTANCE prev,LPSTR args,int show)
{
    (void)prev; (void)args; (void)show;
    if (!initialize(h)) return 1;
    INT_PTR r=DialogBoxW(h,MAKEINTRESOURCEW(MAIN),NULL,dialog);
    DeleteObject(heading); DeleteObject(paper); return r<0;
}

#endif
