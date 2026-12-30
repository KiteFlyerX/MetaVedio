#include "core.h"

int _fltused=0;
UINT_PTR __security_cookie;
#pragma function(memset,memcpy)
void *memset(void *d,int c,size_t n){
    volatile U8 *out=d;
    for(size_t i=0;i<n;i++)out[i]=(U8)c;
    return d;
}
void *memcpy(void *d,const void *s,size_t n){
    volatile U8 *out=d;
    const U8 *in=s;
    for(size_t i=0;i<n;i++)out[i]=in[i];
    return d;
}
void *allocate(SIZE_T size){
    void *p=VirtualAlloc(NULL,size,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    if(!p)ExitProcess(ERROR_OUTOFMEMORY);
    return p;
}
void release(void *p){if(p)VirtualFree(p,0,MEM_RELEASE);}
U64 ticks(void){
    LARGE_INTEGER t,f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return (U64)t.QuadPart*1000/(U64)f.QuadPart;
}
void logLine(const WCHAR *s){
    char msg[1024];
    int len=WideCharToMultiByte(CP_UTF8,0,s,-1,msg,sizeof msg,NULL,NULL);
    DWORD sent;
    if(len>0)WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),msg,(DWORD)len-1,&sent,NULL);
}
BOOL argument(const WCHAR *arg){
    const WCHAR *p=GetCommandLineW();
    int quoted=0;
    for(;*p;p++){
        if(*p==L'"')quoted=!quoted;
        if(!quoted && *p==L' ')break;
    }
    while(*p==L' ')p++;
    return lstrcmpW(p,arg)==0;
}
U32 digest(const void *ptr,U32 n){
    const U8 *data=ptr;
    U32 v=2166136261u;
    for(U32 i=0;i<n;i++)v=(v^data[i])*16777619u;
    return v;
}
// This entry has no local arrays and returns only through ExitProcess.
__declspec(safebuffers) void entry(void){
    LARGE_INTEGER now;
    FILETIME ft;
    QueryPerformanceCounter(&now);
    GetSystemTimeAsFileTime(&ft);
    __security_cookie=((U64)&now^(U64)now.QuadPart^((U64)ft.dwLowDateTime<<16)^ft.dwHighDateTime
        ^GetCurrentThreadId()^((U64)GetCurrentProcessId()<<32)) & 0xffffffffffffULL;
    if(!__security_cookie || __security_cookie==0x2b992ddfa232ULL)ExitProcess(ERROR_INVALID_DATA);
    ExitProcess((UINT)(argument(L"--test")||argument(L"--study")||argument(L"--casting")||argument(L"--fit")||argument(L"--demo")||argument(L"--benchmark")||argument(L"--gallery")||argument(L"--locks")||
        argument(L"--contact")||argument(L"--contact-preview")||
        argument(L"--balance")||argument(L"--balance-preview")||argument(L"--torque")||argument(L"--torque-preview")||
        argument(L"--muscle")||argument(L"--muscle-preview")||
        argument(L"--rise")||argument(L"--rise-preview")||argument(L"--stride-check")||argument(L"--stride")||
        argument(L"--crossing")||argument(L"--continuous")||argument(L"--autonomy")||
        argument(L"--stumble")||argument(L"--stumble-preview")||argument(L"--relight")||argument(L"--portrait-study")||
        argument(L"--portrait-study-refs")||argument(L"--portrait-motion")||
        argument(L"--walk")||argument(L"--walk-check")||argument(L"--forward-check")||argument(L"--forward-grid")||argument(L"--forward")||
        argument(L"--tumble")||argument(L"--tumble-preview")||argument(L"--drop-check")||argument(L"--fall")||argument(L"--fall-preview")||argument(L"--recovery")||argument(L"--recovery-preview")||
        argument(L"--protect")||argument(L"--protect-preview")||argument(L"--tandem")||argument(L"--tandem-preview")||argument(L"--skid")||argument(L"--skid-preview")||argument(L"--brace")||argument(L"--brace-preview")||argument(L"--team")||argument(L"--team-preview")||argument(L"--slip")||argument(L"--haul")||argument(L"--loads")||argument(L"--reach")||argument(L"--movement")||argument(L"--cafe")?tests():studio()));
}
