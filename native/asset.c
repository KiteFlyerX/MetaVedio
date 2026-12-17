#include "ui.h"

// Win32 text fields provide native Chinese IME input. Object previews use the renderer.
enum { TAGS=201, NOTE, RIGHTS, REPLACE_ASSET };
static Asset *draft;
static int result;
static Surface preview;
static BOOL importingAsset;
static HWND child(HWND window,const WCHAR *type,const WCHAR *text,int x,int y,int w,int h,
                  DWORD style,int id){
    HWND control=CreateWindowExW(0,type,text,WS_VISIBLE|WS_CHILD|style,x,y,w,h,window,
        (HMENU)(UINT_PTR)id,GetModuleHandleW(NULL),NULL);
    SendMessageW(control,WM_SETFONT,(WPARAM)app.regular,TRUE);
    return control;
}
static void createControls(HWND window){
    WCHAR line[300];
    wsprintfW(line,L"%s   ·   %s   ·   v%d",typeName[draft->object.type],
        importingAsset?draft->author:L"当前账户",draft->version);
    child(window,L"STATIC",line,248,15,304,28,0,0);
    wsprintfW(line,L"原作者    %s",draft->object.originalAuthor[0]?draft->object.originalAuthor:L"当前账户");
    child(window,L"STATIC",line,248,45,302,24,0,0);
    wsprintfW(line,L"来源    %08X%08X  /  v%d",(U32)(draft->parent>>32),(U32)draft->parent,draft->parentVersion);
    child(window,L"STATIC",draft->parent?line:L"来源    原创",248,74,302,23,0,0);
    child(window,L"STATIC",L"标签",16,146,72,24,0,0);
    child(window,L"STATIC",L"变更说明",16,184,72,24,0,0);
    DWORD style=WS_BORDER|WS_TABSTOP|ES_AUTOHSCROLL|(importingAsset?ES_READONLY:0);
    HWND tags=child(window,L"EDIT",draft->tags,95,143,436,27,style,TAGS);
    HWND note=child(window,L"EDIT",draft->note,95,181,436,27,style,NOTE);
    SendMessageW(tags,EM_SETLIMITTEXT,47,0);SendMessageW(note,EM_SETLIMITTEXT,95,0);
    HWND rights=child(window,L"BUTTON",L"仅限个人使用，禁止再分发",16,222,420,26,BS_AUTOCHECKBOX|WS_TABSTOP,RIGHTS);
    if(draft->object.privateOnly)SendMessageW(rights,BM_SETCHECK,BST_CHECKED,0);
    if(importingAsset||draft->object.privateOnly)EnableWindow(rights,FALSE);
    child(window,L"STATIC",L"未勾选时允许署名分享和派生。请确认你有权使用并发布内容。",16,252,519,35,0,0);
    if(importingAsset&&selected()&&selected()->source==draft->id)
        child(window,L"BUTTON",L"替换选中版本",16,299,134,32,BS_PUSHBUTTON|WS_TABSTOP,REPLACE_ASSET);
    child(window,L"BUTTON",L"取消",300,299,90,32,BS_PUSHBUTTON|WS_TABSTOP,IDCANCEL);
    child(window,L"BUTTON",importingAsset?L"新建实例":L"确认发布",397,299,134,32,BS_DEFPUSHBUTTON|WS_TABSTOP,IDOK);
}
static LRESULT CALLBACK assetProc(HWND window,UINT msg,WPARAM w,LPARAM l){
    switch(msg){
        case WM_CREATE:createControls(window);return 0;
        case WM_COMMAND:
            if(LOWORD(w)==IDOK||LOWORD(w)==REPLACE_ASSET){
                if(!importingAsset){
                    GetDlgItemTextW(window,TAGS,draft->tags,COUNT(draft->tags));
                    GetDlgItemTextW(window,NOTE,draft->note,COUNT(draft->note));
                    draft->object.privateOnly=IsDlgButtonChecked(window,RIGHTS)==BST_CHECKED;
                }
                result=LOWORD(w)==IDOK?1:2;
            }else if(LOWORD(w)==IDCANCEL)result=-1;
            return 0;
        case WM_CLOSE:result=-1;return 0;
        case WM_PAINT:{
            PAINTSTRUCT ps;HDC dc=BeginPaint(window,&ps);
            BITMAPINFO info={0};
            info.bmiHeader=(BITMAPINFOHEADER){40,208,-117,1,32,BI_RGB,0,0,0,0,0};
            SetDIBitsToDevice(dc,16,12,208,117,0,0,0,117,preview.pixels,&info,DIB_RGB_COLORS);
            EndPaint(window,&ps);return 0;
        }
    }
    return DefWindowProcW(window,msg,w,l);
}
BOOL assetDialog(HWND owner,const WCHAR *path,Asset *a,BOOL importing){
    WNDCLASSW wc={0};wc.hInstance=GetModuleHandleW(NULL);wc.lpszClassName=L"EH.Asset";
    wc.lpfnWndProc=assetProc;wc.hCursor=LoadCursorW(NULL,IDC_ARROW);
    wc.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);
    if(!RegisterClassW(&wc)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return 0;
    draft=a;importingAsset=importing;result=0;
    if(!preview.pixels)initSurface(&preview);
    Project *p=allocate(sizeof *p);setup(p,0);
    p->obj[0]=a->object;p->count=1;
    p->obj[0].count=0;p->obj[0].base.position=vec(0,0,0);
    if(a->object.type!=STREET){
        p->cam[0].mode=LOOK;p->cam[0].target=a->object.id;
        float k=clamp(root(dot(a->object.size,a->object.size)),1,80);
        p->cam[0].eye=mul(vec(.7f,1.5f,1.05f),k);
    }
    render(&preview,p,0,0,208,117);release(p);
    RECT bounds;GetWindowRect(owner,&bounds);
    const WCHAR *name=path;
    for(const WCHAR *s=path;*s;s++)if(*s==L'\\')name=s+1;
    HWND pop=CreateWindowExW(WS_EX_DLGMODALFRAME,wc.lpszClassName,name,WS_CAPTION|WS_SYSMENU,
        (bounds.left+bounds.right)/2-280,(bounds.top+bounds.bottom)/2-200,565,390,owner,NULL,wc.hInstance,NULL);
    if(!pop)return 0;
    EnableWindow(owner,FALSE);ShowWindow(pop,SW_SHOW);SetActiveWindow(pop);
    MSG msg;
    while(!result&&GetMessageW(&msg,NULL,0,0)>0){
        if(!IsDialogMessageW(pop,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}
    }
    EnableWindow(owner,TRUE);DestroyWindow(pop);SetActiveWindow(owner);
    draft=NULL;return result>0?result:0;
}
