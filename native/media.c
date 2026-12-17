#include "core.h"

#define FCC(a,b,c,d) ((U32)(a)|((U32)(b)<<8)|((U32)(c)<<16)|((U32)(d)<<24))
enum { HEAD=224, CAP=16*1024*1024 };
typedef struct {U32 magic,check,w,h,fps,frames;} Stamp;
typedef struct {U32 length,hash;} Record;
static void movieHeader(const Movie *m,U32 *a){
    U32 w=(U32)m->w,h=(U32)m->h,n=(U32)m->frames,f=(U32)m->fps;
    memset(a,0,HEAD);
    a[0]=FCC('R','I','F','F');a[1]=m->offset+n*16;a[2]=FCC('A','V','I',' ');
    a[3]=FCC('L','I','S','T');a[4]=192;a[5]=FCC('h','d','r','l');
    a[6]=FCC('a','v','i','h');a[7]=56;
    a[8]=1000000/f;a[9]=w*h*3*f;a[11]=16;a[12]=n;a[14]=1;
    a[15]=w*h*3;a[16]=w;a[17]=h;
    a[22]=a[3];a[23]=116;a[24]=FCC('s','t','r','l');
    a[25]=FCC('s','t','r','h');a[26]=56;
    a[27]=FCC('v','i','d','s');a[28]=FCC('M','J','P','G');
    a[32]=1;a[33]=f;a[35]=n;a[36]=w*h*3;a[37]=0xffffffff;
    a[40]=w|(h<<16);
    a[41]=FCC('s','t','r','f');a[42]=40;a[43]=40;
    a[44]=w;a[45]=h;a[46]=(24<<16)|1;a[47]=a[28];a[48]=w*h*3;
    a[53]=a[3];a[54]=m->offset-220;a[55]=FCC('m','o','v','i');
}
static BOOL seek(HANDLE h,U32 offset){
    LARGE_INTEGER pos;pos.QuadPart=offset;
    return SetFilePointerEx(h,pos,NULL,FILE_BEGIN);
}
static U32 chunkSize(U32 n){return 8+n+(n&1);}
static BOOL readFrame(HANDLE h,U8 *data,U32 *n){
    U32 tag[2];U8 pad;
    if(!readAll(h,tag,8)||tag[0]!=FCC('0','0','d','c')||!tag[1]||tag[1]>CAP)return FALSE;
    *n=tag[1];
    return readAll(h,data,*n)&&(!(*n&1)||readAll(h,&pad,1));
}
void pauseMovie(Movie *m){
    if(m->file&&m->file!=INVALID_HANDLE_VALUE)CloseHandle(m->file);
    if(m->log&&m->log!=INVALID_HANDLE_VALUE)CloseHandle(m->log);
    release(m->data);m->file=m->log=NULL;m->data=NULL;
}
static BOOL restore(Movie *m,Stamp stamp){
    Stamp old;
    if(!readAll(m->log,&old,sizeof old)||old.magic!=stamp.magic||old.check!=stamp.check||
        old.w!=stamp.w||old.h!=stamp.h||old.frames!=stamp.frames||old.fps!=stamp.fps||
        !seek(m->file,HEAD))return FALSE;
    // Trust only the contiguous, checksummed prefix. Uncommitted bytes are discarded.
    while(m->next<m->frames){
        Record r;U32 n;
        if(!readAll(m->log,&r,sizeof r)||!readFrame(m->file,m->data,&n)||
            r.length!=n||digest(m->data,n)!=r.hash||m->offset+chunkSize(n)>0x7f000000u)break;
        m->offset+=chunkSize(n);m->sizes[m->next++]=n;
    }
    return seek(m->file,m->offset)&&SetEndOfFile(m->file)&&
        seek(m->log,(U32)(sizeof old+sizeof(Record)*(U32)m->next))&&SetEndOfFile(m->log);
}
BOOL openMovie(Movie *m,const WCHAR *dest,const Project *p,int w,int h){
    return openSegment(m,dest,p,w,h,0,p->frames);
}
BOOL openSegment(Movie *m,const WCHAR *dest,const Project *p,int w,int h,int first,int count){
    if(first<0||first>=p->frames||count<=0||count>p->frames-first)return FALSE;
    if(lstrlenW(dest)>MAX_PATH-15||!validProject(p))return FALSE;
    memset(m,0,sizeof *m);
    m->w=w;m->h=h;m->frames=count;m->fps=p->fps;m->offset=HEAD;
    m->check=digest(p,sizeof *p)^(U32)first^RENDER_VERSION;
    lstrcpyW(m->path,dest);wsprintfW(m->part,L"%s.part",dest);wsprintfW(m->journal,L"%s.resume",dest);
    Stamp stamp={FCC('E','H','R','1'),m->check,(U32)w,(U32)h,(U32)p->fps,(U32)count};
    BOOL existing=GetFileAttributesW(m->journal)!=INVALID_FILE_ATTRIBUTES;
    DWORD mode=existing?OPEN_EXISTING:CREATE_NEW;
    m->log=CreateFileW(m->journal,GENERIC_READ|GENERIC_WRITE,0,NULL,mode,FILE_ATTRIBUTE_NORMAL,NULL);
    if(m->log==INVALID_HANDLE_VALUE)return FALSE;
    m->file=CreateFileW(m->part,GENERIC_READ|GENERIC_WRITE,0,NULL,mode,FILE_ATTRIBUTE_NORMAL,NULL);
    if(m->file!=INVALID_HANDLE_VALUE){
        m->data=allocate(CAP);
        if(existing){
            if(restore(m,stamp))return TRUE;
        }else{
            U32 header[HEAD/4];movieHeader(m,header);
            if(writeAll(m->file,header,HEAD)&&writeAll(m->log,&stamp,sizeof stamp)&&
                FlushFileBuffers(m->log))return TRUE;
        }
    }
    BOOL created=m->file!=INVALID_HANDLE_VALUE;
    pauseMovie(m);
    if(!existing){DeleteFileW(m->journal);if(created)DeleteFileW(m->part);}
    return FALSE;
}
BOOL appendMovie(Movie *m,const U32 *pixels){
    if(m->next>=m->frames)return FALSE;
    U32 n=(U32)jpegEncode(pixels,m->w,m->h,m->data,CAP);
    if(!n||m->offset+chunkSize(n)>0x7f000000u)return FALSE;
    U32 tag[2]={FCC('0','0','d','c'),n};
    Record rec={n,digest(m->data,n)};
    U8 zero=0;
    if(!writeAll(m->file,tag,8)||!writeAll(m->file,m->data,n)||
        ((n&1)&&!writeAll(m->file,&zero,1))||!writeAll(m->log,&rec,sizeof rec))return FALSE;
    m->sizes[m->next++]=n;m->offset+=chunkSize(n);
    return TRUE;
}
BOOL finishMovie(Movie *m){
    if(m->next!=m->frames)return FALSE;
    U32 idx[2]={FCC('i','d','x','1'),(U32)m->frames*16},off=4;
    if(!writeAll(m->file,idx,sizeof idx))return FALSE;
    for(int i=0;i<m->frames;i++){
        U32 item[4]={FCC('0','0','d','c'),16,off,m->sizes[i]};
        if(!writeAll(m->file,item,sizeof item))return FALSE;
        off+=chunkSize(m->sizes[i]);
    }
    U32 head[HEAD/4];movieHeader(m,head);
    BOOL ok=seek(m->file,0)&&writeAll(m->file,head,HEAD)&&FlushFileBuffers(m->file);
    pauseMovie(m);
    if(!ok||!MoveFileExW(m->part,m->path,MOVEFILE_WRITE_THROUGH|MOVEFILE_REPLACE_EXISTING))return FALSE;
    DeleteFileW(m->journal);return TRUE;
}
BOOL checkMovie(const WCHAR *path,int w,int h,int fps,int frames){
    HANDLE f=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    if(f==INVALID_HANDLE_VALUE)return FALSE;
    Movie *m=allocate(sizeof *m);
    m->w=w;m->h=h;m->fps=fps;m->frames=frames;m->offset=HEAD;
    U8 *data=allocate(CAP);
    U32 head[HEAD/4],expected[HEAD/4],idx[2],off=4;
    BOOL ok=frames>0&&frames<=MAX_FRAMES&&fps>0&&readAll(f,head,HEAD);
    for(int i=0;ok&&i<frames;i++){
        U32 n;
        ok=readFrame(f,data,&n)&&jpegCheck(data,(int)n,w,h);
        if(ok){m->sizes[i]=n;m->offset+=chunkSize(n);}
    }
    if(ok){
        movieHeader(m,expected);
        LARGE_INTEGER size;
        ok=GetFileSizeEx(f,&size)&&size.QuadPart==expected[1]+8&&
            digest(head,HEAD)==digest(expected,HEAD)&&readAll(f,idx,8)&&
            idx[0]==FCC('i','d','x','1')&&idx[1]==(U32)frames*16;
    }
    for(int i=0;ok&&i<frames;i++){
        U32 item[4];
        ok=readAll(f,item,16)&&item[0]==FCC('0','0','d','c')&&item[1]==16&&item[2]==off&&item[3]==m->sizes[i];
        off+=chunkSize(m->sizes[i]);
    }
    CloseHandle(f);release(data);release(m);return ok;
}
