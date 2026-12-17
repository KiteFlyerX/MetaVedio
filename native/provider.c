#include "drama.h"
#include <winhttp.h>

static BOOL parseUrl(const WCHAR *url,URL_COMPONENTS *c){
    for(const WCHAR *p=url;*p;p++)
        if(*p<=32||*p>=127||*p=='#'||*p=='?'||*p=='\\'||*p=='@')return FALSE;
    memset(c,0,sizeof *c);
    c->dwStructSize=sizeof *c;
    c->dwSchemeLength=c->dwHostNameLength=c->dwUrlPathLength=(DWORD)-1;
    return WinHttpCrackUrl(url,0,0,c)&&c->nScheme==INTERNET_SCHEME_HTTPS&&
        c->dwHostNameLength>0&&c->dwHostNameLength<256&&c->dwUrlPathLength>1;
}
BOOL validProvider(const Provider *config){
    URL_COMPONENTS c;
    if(!*config->model||!*config->token||!parseUrl(config->endpoint,&c))return FALSE;
    for(const WCHAR *p=config->token;*p;p++)if(*p<=32||*p>=127)return FALSE;
    return TRUE;
}
// Only called by a user-initiated model task. Credentials never come from a project.
// Keep normal platform TLS validation and never forward credentials to redirects.
BOOL requestCompletion(Rehearsal *job,const WCHAR *request,WCHAR *response){
    const Provider *config=&job->provider;
    URL_COMPONENTS url;
    if(!validProvider(config)||!parseUrl(config->endpoint,&url))return FALSE;
    WCHAR host[256],headers[616];
    lstrcpynW(host,url.lpszHostName,(int)url.dwHostNameLength+1);
    wsprintfW(headers,L"Content-Type: application/json; charset=utf-8\r\nAuthorization: Bearer %s\r\n",config->token);
    HINTERNET client=NULL,conn=NULL,call=NULL;
    int cap=job->task==T_PHOTO?IMAGE_BYTES:RESPONSE_BYTES;
    char *data=allocate(maxI(REQUEST_CHARS*4,cap));
    int bytes=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,request,-1,data,REQUEST_CHARS*4,NULL,NULL);
    DWORD status=0,size=sizeof status,used=0;
    BOOL ok=FALSE;
    DWORD disable=WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_AUTHENTICATION;
    if(bytes<=1)goto cleanup;
    client=WinHttpOpen(L"ElectronicHollywood/2",WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,NULL,NULL,0);
    if(!client||!WinHttpSetTimeouts(client,6000,8000,10000,job->task==T_PHOTO?180000:45000))goto cleanup;
    conn=WinHttpConnect(client,host,url.nPort,0);
    if(!conn)goto cleanup;
    call=WinHttpOpenRequest(conn,L"POST",url.lpszUrlPath,NULL,NULL,NULL,WINHTTP_FLAG_SECURE);
    if(!call||!WinHttpSetOption(call,WINHTTP_OPTION_DISABLE_FEATURE,&disable,sizeof disable))goto cleanup;
    if(job->stop||!WinHttpSendRequest(call,headers,(DWORD)-1,data,(DWORD)bytes-1,(DWORD)bytes-1,0)||
       !WinHttpReceiveResponse(call,NULL)||!WinHttpQueryHeaders(call,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
       NULL,&status,&size,NULL))goto cleanup;
    if(status!=200){
        wsprintfW(job->error,L"模型接口返回 HTTP %u。请检查地址、密钥、模型权限及额度。",status);
        goto cleanup;
    }
    for(;;){
        DWORD n=0;
        if(job->stop||!WinHttpReadData(call,data+used,(DWORD)cap-used,&n))goto cleanup;
        if(!n)break;
        used+=n;
        if(used>=(DWORD)cap){lstrcpyW(job->error,L"模型响应过大，请选用简短的非流式输出。");goto cleanup;}
    }
    for(DWORD i=0;i<used;i++)if(!data[i])goto cleanup;
    int length=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,data,(int)used,response,cap-1);
    if(length>0){response[length]=0;ok=TRUE;}
cleanup:
    if(call)WinHttpCloseHandle(call);
    if(conn)WinHttpCloseHandle(conn);
    if(client)WinHttpCloseHandle(client);
    SecureZeroMemory(headers,sizeof headers);
    release(data);
    if(!ok&&!*job->error)lstrcpyW(job->error,L"无法读取模型响应，请检查 HTTPS 地址、证书、网络和超时。");
    return ok;
}
