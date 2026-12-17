#include "ui.h"

// Rebuild a bounded directory listing from readable asset files. No persistent
// thumbnail/index files are shared between users. Selection reopens the file.
enum { SEARCH=301, RESULTS, ASSET_LIMIT=512 };
typedef struct {
    WCHAR name[MAX_PATH];
    WCHAR line[512];
} Entry;
static Entry entries[ASSET_LIMIT];
static int total,match[ASSET_LIMIT],choice;
static BOOL contains(const WCHAR *line,const WCHAR *term){
    int n=lstrlenW(term);
    if(!n)return TRUE;
    int remaining=lstrlenW(line);
    for(int i=0;i<=remaining-n;i++){
        int k=0;
        for(;k<n;k++){
            WCHAR a=line[i+k],b=term[k];
            if(a>='A'&&a<='Z')a+=32;
            if(b>='A'&&b<='Z')b+=32;
            if(a!=b)break;
        }
        if(k==n)return TRUE;
    }
    return FALSE;
}
static int filter(HWND list,const WCHAR *term){
    int rows=0;
    if(list)SendMessageW(list,LB_RESETCONTENT,0,0);
    for(int i=0;i<total;i++)if(contains(entries[i].line,term)){
        if(list&&SendMessageW(list,LB_ADDSTRING,0,(LPARAM)entries[i].line)<0)break;
        match[rows++]=i;
    }
    if(list&&rows)SendMessageW(list,LB_SETCURSEL,0,0);
    return rows;
}
static void scan(const WCHAR *folder){
    WCHAR path[MAX_PATH];WIN32_FIND_DATAW info;
    total=0;
    int length=lstrlenW(folder);
    if(length>MAX_PATH-8)return;
    wsprintfW(path,L"%s*.eha",folder);
    HANDLE search=FindFirstFileW(path,&info);
    if(search==INVALID_HANDLE_VALUE)return;
    Asset *asset=allocate(sizeof *asset);
    do{
        if((info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))||
            length+lstrlenW(info.cFileName)>=MAX_PATH-1)continue;
        wsprintfW(path,L"%s%s",folder,info.cFileName);
        if(!readAsset(path,asset))continue;
        Entry *e=&entries[total++];
        lstrcpyW(e->name,info.cFileName);
        wsprintfW(e->line,L"%-8s  v%d     %s     %s     %s",typeName[asset->object.type],
            asset->version,e->name,asset->author,asset->tags);
    }while(total<ASSET_LIMIT&&FindNextFileW(search,&info));
    release(asset);FindClose(search);
}
BOOL catalogTest(void){
    scan(L".\\");
    return total>=3&&filter(NULL,L"FIRST.eha")==1&&filter(NULL,L"harbor")>=2&&filter(NULL,L"演员")>=3;
}
static LRESULT CALLBACK catalogProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l){
    if(msg==WM_CLOSE){choice=-1;return 0;}
    if(msg==WM_COMMAND){
        HWND list=GetDlgItem(hwnd,RESULTS);
        if(LOWORD(w)==SEARCH&&HIWORD(w)==EN_CHANGE){
            WCHAR term[128];GetDlgItemTextW(hwnd,SEARCH,term,COUNT(term));filter(list,term);
        }else if(LOWORD(w)==IDCANCEL)choice=-1;
        else if(LOWORD(w)==IDOK||(LOWORD(w)==RESULTS&&HIWORD(w)==LBN_DBLCLK)){
            int index=(int)SendMessageW(list,LB_GETCURSEL,0,0);
            if(index>=0&&index<total)choice=match[index]+1;
        }
        return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
static HWND control(HWND parent,const WCHAR *className,int id,const WCHAR *label,
                    int x,int y,int width,int height,DWORD style){
    HWND ctrl=CreateWindowExW(0,className,label,WS_VISIBLE|WS_CHILD|style,x,y,width,height,
        parent,(HMENU)(UINT_PTR)id,GetModuleHandleW(NULL),NULL);
    SendMessageW(ctrl,WM_SETFONT,(WPARAM)app.regular,TRUE);return ctrl;
}
BOOL catalog(HWND owner,WCHAR *path){
    // User explicitly chooses the directory via one of its .eha files.
    if(!pick(owner,path,ASSET_FILE,FALSE))return FALSE;
    int end=lstrlenW(path);
    while(end&&path[end-1]!=L'\\')--end;
    WCHAR folder[MAX_PATH];lstrcpynW(folder,path,end+1);
    scan(folder);choice=0;
    if(!total){
        MessageBoxW(owner,L"此目录中没有可读取的有效对象资产。",L"资产目录",MB_ICONWARNING);
        return FALSE;
    }
    WNDCLASSW wc={0};wc.hInstance=GetModuleHandleW(NULL);wc.lpszClassName=L"EH.Catalog";
    wc.lpfnWndProc=catalogProc;wc.hCursor=LoadCursorW(NULL,IDC_ARROW);
    wc.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);
    if(!RegisterClassW(&wc)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return FALSE;
    RECT bounds;GetWindowRect(owner,&bounds);
    HWND win=CreateWindowExW(WS_EX_DLGMODALFRAME,wc.lpszClassName,L"资产目录 · 当前文件夹",
        WS_CAPTION|WS_SYSMENU,(bounds.left+bounds.right)/2-335,(bounds.top+bounds.bottom)/2-225,
        670,450,owner,NULL,wc.hInstance,NULL);
    if(!win)return FALSE;
    control(win,L"STATIC",0,L"搜索名称、类型、作者或标签",16,18,226,24,0);
    HWND search=control(win,L"EDIT",SEARCH,L"",240,15,395,28,ES_AUTOHSCROLL|WS_BORDER|WS_TABSTOP);
    SendMessageW(search,EM_SETLIMITTEXT,127,0);
    HWND list=control(win,L"LISTBOX",RESULTS,L"",16,57,619,281,WS_BORDER|LBS_NOTIFY|WS_VSCROLL|WS_TABSTOP);
    filter(list,L"");
    for(int i=0;i<total;i++)if(!lstrcmpiW(entries[i].name,path+end))SendMessageW(list,LB_SETCURSEL,i,0);
    control(win,L"STATIC",0,L"最多显示 512 项。双击查看缩略图和版本信息。",16,350,384,26,0);
    control(win,L"BUTTON",IDCANCEL,L"取消",410,344,90,34,WS_TABSTOP);
    control(win,L"BUTTON",IDOK,L"预览与导入",509,344,126,34,BS_DEFPUSHBUTTON|WS_TABSTOP);
    EnableWindow(owner,FALSE);ShowWindow(win,SW_SHOW);SetFocus(search);
    MSG msg;
    while(!choice&&GetMessageW(&msg,NULL,0,0)>0)
        if(!IsDialogMessageW(win,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}
    EnableWindow(owner,TRUE);DestroyWindow(win);SetActiveWindow(owner);
    if(choice<=0)return FALSE;
    wsprintfW(path,L"%s%s",folder,entries[choice-1].name);return TRUE;
}
