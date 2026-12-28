#include "fit.h"
#include <commdlg.h>

BOOL writeAll(HANDLE h,const void *data,U32 bytes){
    DWORD n;
    return WriteFile(h,data,bytes,&n,NULL)&&n==bytes;
}
BOOL readAll(HANDLE h,void *data,U32 bytes){
    DWORD n;
    return ReadFile(h,data,bytes,&n,NULL)&&n==bytes;
}
static HANDLE tempFile(WCHAR *temp,const WCHAR *path){
    if(lstrlenW(path)>MAX_PATH-25)return INVALID_HANDLE_VALUE;
    wsprintfW(temp,L"%s.%08X.tmp",path,GetCurrentProcessId());
    return CreateFileW(temp,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
}
BOOL finishFile(HANDLE h,const WCHAR *temp,const WCHAR *dest,BOOL replace){
    BOOL ok=FlushFileBuffers(h);
    CloseHandle(h);
    if(ok&&MoveFileExW(temp,dest,MOVEFILE_WRITE_THROUGH|(replace?MOVEFILE_REPLACE_EXISTING:0)))return TRUE;
    DeleteFileW(temp);
    return FALSE;
}
typedef struct { U32 magic,version,length,hash; } Header;
enum { BOOK_MAGIC=0x37424845,PROJECT_MAGIC=0x37504845,ASSET_MAGIC=0x31414845 };
// Proofs are immutable. Project copies and undo checkpoints carry only IDs.
// Archive each used portrait once, even when a book contains repeated shots.
enum { MAX_PROOFS=512, PHOTO_BYTES=PHOTO_PIXELS*sizeof(U32), PHOTO_BUDGET=128*1024*1024 };
typedef struct {U64 id;U32 *pixels;U8 *png;int bytes;} Proof;
static Proof proofs[MAX_PROOFS];
static int proofCount,proofBytes;
static void rewindCache(int keep){
    while(proofCount>keep){
        Proof *drop=&proofs[--proofCount];proofBytes-=drop->bytes;
        release(drop->pixels);release(drop->png);
    }
}
void clearPhotoCache(void){rewindCache(0);clearTextureCache();}
static const Proof *findPhoto(U64 id){
    for(int i=0;i<proofCount;i++)if(proofs[i].id==id)return &proofs[i];
    return NULL;
}
const U32 *getPhoto(U64 id){
    const Proof *photo=findPhoto(id);
    return photo?photo->pixels:NULL;
}
const U8 *getOriginal(U64 id,int *bytes){
    const Proof *photo=findPhoto(id);
    *bytes=photo?photo->bytes:0;
    return photo?photo->png:NULL;
}
static U64 proofId(const U8 *png,int size){
    // Hash the complete encoded data, including any original metadata.
    U64 hash=14695981039346656037ULL;
    for(int i=0;i<size;i++)hash=(hash^png[i])*1099511628211ULL;
    return hash;
}
U64 keepPhoto(const U32 *pixels,const U8 *png,int size){
    if(!pixels||!png||size<57||size>IMAGE_BYTES)return 0;
    U64 id=proofId(png,size);
    if(!id||findPhoto(id))return id;
    if(proofCount==MAX_PROOFS||size>PHOTO_BUDGET-proofBytes)return 0;
    Proof *proof=&proofs[proofCount++];
    proof->id=id;proof->bytes=size;proofBytes+=size;
    proof->pixels=allocate(PHOTO_BYTES);
    proof->png=allocate(size);
    memcpy(proof->pixels,pixels,PHOTO_BYTES);
    memcpy(proof->png,png,size);
    return id;
}
static BOOL loadProof(HANDLE h,U64 id,U32 *pixels,LONGLONG *extra){
    int size;
    if(*extra<4||!readAll(h,&size,4)||size<57||size>IMAGE_BYTES||*extra<4+size)return FALSE;
    *extra-=4+size;
    U8 *png=allocate(size);
    BOOL ok=readAll(h,png,size)&&proofId(png,size)==id&&
        (findPhoto(id)||(decodePortrait(png,size,pixels)&&keepPhoto(pixels,png,size)==id));
    release(png);
    return ok;
}
static BOOL validBook(const Book *book);
static BOOL transferProofs(HANDLE h,U32 magic,const void *data,BOOL writing,LONGLONG extra){
    if(magic!=BOOK_MAGIC&&magic!=PROJECT_MAGIC)return writing||!extra;
    const Book *book=data;
    int n=magic==BOOK_MAGIC?book->count:1;
    if(n<1||n>SHOTS)return FALSE;
    U64 *seen=allocate(MAX_PROOFS*sizeof(U64));
    U32 *buffer=writing?NULL:allocate(PHOTO_BYTES);
    int count=0,old=proofCount;
    BOOL ok=TRUE;
    for(int i=0;ok&&i<n;i++){
        const Project *p=magic==BOOK_MAGIC?&book->shots[i]:(const Project *)data;
        if((U32)p->count>OBJECTS){ok=FALSE;break;}
        for(int k=0;ok&&k<p->count;k++)for(int view=0;ok&&view<VIEW_TOTAL;view++){
            U64 id=referenceId(p,k,view);
            if(!id)continue;
            int j=0;
            while(j<count&&seen[j]!=id)j++;
            if(j<count)continue;
            if(count>=MAX_PROOFS||p->obj[k].type!=ACTOR){ok=FALSE;break;}
            seen[count++]=id;
            if(writing){
                const Proof *photo=findPhoto(id);
                ok=photo&&writeAll(h,&photo->bytes,4)&&writeAll(h,photo->png,photo->bytes);
            }else ok=loadProof(h,id,buffer,&extra);
        }
    }
    if(!writing&&extra)ok=FALSE;
    if(ok)ok=magic==PROJECT_MAGIC?validProject(data):validBook(book);
    if(!ok)rewindCache(old);
    release(buffer);release(seen);
    return ok;
}
// EHP3 through EHP5 use 128 bytes per route, EHP6 uses 448. Verify the
// original bytes. Never use an untrusted beat count to move the suffix.
static BOOL expandShot(Project *p,const U8 *raw,U32 stride){
    memset(p,0,sizeof *p);
    memcpy(p,raw,SECOND_PROJECT_BYTES);
    if((U32)p->drama.count>BEATS)return FALSE;
    const U8 *routes=raw+SECOND_PROJECT_BYTES;
    U32 bytes=stride==SIXTH_PROJECT_BYTES?448:128;
    for(int j=0;j<BEATS;j++){
        const U8 *old=routes+bytes*j;
        Route *r=p->routes+j;
        memcpy(r,old,bytes-4);
        memcpy(&r->cushion,old+bytes-4,4);
        if(j>=p->drama.count)continue;
        int action=p->drama.beats[j].action;
        if(action==STEADY_SELF||action==TUMBLE)r->drop.physique=(Physique){0};
        if(bytes==128&&action==WALK_TO){
            WalkPlan *w=&r->walk;
            const U8 *header=old+116;
            if(header[0]>14)return FALSE;
            memset(&w->goal[14],0,8);
            memcpy(&w->count,header,7);
            int wait=header[7];
            if(wait&&(!(wait>>4)||(wait&15)>=w->count))return FALSE;
            if(wait)w->pause[wait&15]=(U8)(wait>>4);
        }
    }
    U32 start=SECOND_PROJECT_BYTES+BEATS*bytes;
    memcpy((U8 *)p+FIELD_OFFSET(Project,prior),raw+start,stride-start);
    for(int i=0;i<OBJECTS;i++)p->profiles[i].physique=(Physique){0};
    return TRUE;
}
static BOOL loadData(const WCHAR *path,U32 magic,void *target,U32 size){
    HANDLE h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE)return FALSE;
    Header head={0};
    LARGE_INTEGER length;
    BOOL ok=GetFileSizeEx(h,&length)&&readAll(h,&head,sizeof head)&&head.version==1;
    int version=(int)(head.magic>>24)-'0';
    BOOL old=ok&&(magic==BOOK_MAGIC||magic==PROJECT_MAGIC)&&version>=3&&version<=6&&
        (head.magic&0xffffff)==(magic&0xffffff);
    U32 stride=version==3?THIRD_PROJECT_BYTES:version==4?FOURTH_PROJECT_BYTES:
        version==5?FIFTH_PROJECT_BYTES:SIXTH_PROJECT_BYTES;
    if(old)size=magic==BOOK_MAGIC?FIELD_OFFSET(Book,shots)+SHOTS*stride:stride;
    U8 *raw=old?allocate(size):target;
    ok=ok&&(head.magic==magic||old)&&head.length==size&&
        length.QuadPart>=(LONGLONG)size+(LONGLONG)sizeof head&&
        readAll(h,raw,size)&&digest(raw,size)==head.hash;
    if(old){
        if(ok&&magic==BOOK_MAGIC){
            Book *book=target;
            U32 start=FIELD_OFFSET(Book,shots);
            memset(book,0,sizeof *book);
            memcpy(book,raw,start);
            for(int i=0;i<SHOTS&&ok;i++)ok=expandShot(&book->shots[i],raw+start+i*stride,stride);
        }else if(ok)ok=expandShot(target,raw,stride);
        release(raw);
    }
    if(ok)ok=transferProofs(h,magic,target,FALSE,length.QuadPart-size-(LONGLONG)sizeof head);
    if(ok&&old&&version==4){
        // EHP4 stored a frontal original but no guide record. Restore its
        // projection without changing any saved measurements or colours.
        Book *book=target;
        int count=magic==BOOK_MAGIC?book->count:1;
        for(int j=0;j<count;j++){
            Project *p=magic==BOOK_MAGIC?book->shots+j:target;
            for(int k=0;k<p->count;k++)if(p->profiles[k].photo)
                estimateGuides(getPhoto(p->profiles[k].photo),FRONT_REF,p->faces[k].guides);
        }
    }
    CloseHandle(h);return ok;
}
BOOL loadProject(const WCHAR *path,Project *p){
    Project *trial=allocate(sizeof *trial);
    BOOL ok=loadData(path,PROJECT_MAGIC,trial,sizeof *trial);
    if(!ok){
        memset(trial,0,sizeof *trial);
        ok=loadData(path,0x32504845,trial,SECOND_PROJECT_BYTES);
        if(!ok){
            memset(trial,0,sizeof *trial);
            ok=loadData(path,0x31504845,trial,LEGACY_PROJECT_BYTES);
        }
    }
    ok=ok&&validProject(trial);
    if(ok)*p=*trial;
    release(trial);return ok;
}
static BOOL validBook(const Book *book){
    if(book->count<1||book->count>SHOTS||(U32)book->current>=(U32)book->count)return FALSE;
    for(int i=0;i<book->count;i++){
        if(!validProject(&book->shots[i])||book->episode[i]<1||book->episode[i]>SHOTS)return FALSE;
    }
    return TRUE;
}
BOOL loadBook(const WCHAR *path,Book *book){
    Book *candidate=allocate(sizeof *candidate);
    BOOL ok=loadData(path,BOOK_MAGIC,candidate,sizeof *candidate)&&validBook(candidate);
    for(int version=2;!ok&&version>=1;version--){
        // The previous books have the same header with shorter project records.
        U32 stride=version==2?SECOND_PROJECT_BYTES:LEGACY_PROJECT_BYTES;
        U32 start=FIELD_OFFSET(Book,shots),size=start+SHOTS*stride;
        U8 *old=allocate(size);
        if(loadData(path,version==2?0x32424845:0x31424845,old,size)){
            memset(candidate,0,sizeof *candidate);
            memcpy(candidate,old,start);
            for(int i=0;i<SHOTS;i++)memcpy(&candidate->shots[i],old+start+i*stride,stride);
            ok=validBook(candidate);
        }
        release(old);
    }
    if(!ok){
        memset(candidate,0,sizeof *candidate);
        candidate->count=candidate->episode[0]=1;
        ok=loadProject(path,candidate->shots);
    }
    if(ok)*book=*candidate;
    release(candidate);return ok;
}
static BOOL store(const WCHAR *path,U32 magic,const void *data,U32 size){
    WCHAR tmp[MAX_PATH],backup[MAX_PATH];
    HANDLE h=tempFile(tmp,path);
    if(h==INVALID_HANDLE_VALUE)return FALSE;
    Header head={magic,1,size,digest(data,size)};
    BOOL ok=writeAll(h,&head,sizeof head)&&writeAll(h,data,size)&&transferProofs(h,magic,data,TRUE,0);
    BOOL replace=magic==PROJECT_MAGIC||magic==BOOK_MAGIC;
    if(ok&&replace&&GetFileAttributesW(path)!=INVALID_FILE_ATTRIBUTES){
        Book *old=allocate(sizeof *old);
        if(loadBook(path,old)){
            wsprintfW(backup,L"%s.bak",path);
            ok=CopyFileW(path,backup,FALSE);
        }
        release(old);
    }
    if(ok)return finishFile(h,tmp,path,replace);
    CloseHandle(h);DeleteFileW(tmp);return FALSE;
}
BOOL saveBook(const WCHAR *path,const Book *book){
    return validBook(book)&&store(path,BOOK_MAGIC,book,sizeof *book);
}
BOOL saveProject(const WCHAR *path,const Project *p){
    return validProject(p)&&store(path,PROJECT_MAGIC,p,sizeof *p);
}
BOOL publishVersion(const WCHAR *path,Object *obj,BOOL forked,const WCHAR *tags,const WCHAR *note,int privateOnly){
    if(!validObject(obj))return FALSE;
    Asset a={0};
    FILETIME t;GetSystemTimeAsFileTime(&t);
    a.id=(((U64)t.dwHighDateTime<<32)|t.dwLowDateTime)^GetCurrentProcessId();
    a.parent=obj->source;a.parentVersion=obj->revision;
    a.version=1;
    if(a.parent&&!forked){a.id=a.parent;a.version=obj->revision+1;}
    if(a.version>1000000)return FALSE;
    DWORD length=COUNT(a.author);
    if(!GetUserNameW(a.author,&length))return FALSE;
    a.object=*obj;a.object.source=a.id;a.object.revision=a.version;
    a.object.privateOnly=privateOnly||obj->privateOnly;
    if(!a.object.originalAuthor[0])lstrcpyW(a.object.originalAuthor,a.author);
    lstrcpynW(a.tags,tags,COUNT(a.tags));lstrcpynW(a.note,note,COUNT(a.note));
    if(!store(path,ASSET_MAGIC,&a,sizeof a))return FALSE;
    *obj=a.object;
    return TRUE;
}
BOOL publish(const WCHAR *path,const Object *obj,BOOL forked){
    Object o=*obj;
    return publishVersion(path,&o,forked,L"",L"",0);
}
BOOL readAsset(const WCHAR *path,Asset *a){
    return loadData(path,ASSET_MAGIC,a,sizeof *a)&&validObject(&a->object)&&a->id&&
        a->version>0&&a->version==a->object.revision&&a->id==a->object.source&&
        !a->author[63]&&!a->tags[47]&&!a->note[95];
}
BOOL importAsset(const WCHAR *path,Project *p){
    Asset a;
    if(!readAsset(path,&a))return FALSE;
    if(a.object.type==STREET)for(int j=0;j<p->count;j++)if(p->obj[j].type==STREET)return FALSE;
    int i=insertObject(p,a.object.type,a.object.base.position);
    if(i<0)return FALSE;
    int id=p->obj[i].id;
    p->obj[i]=a.object;p->obj[i].id=id;return TRUE;
}
BOOL bitmap(const WCHAR *path,int w,int h,const U32 *pixels){
    WCHAR temp[MAX_PATH];
    HANDLE f=tempFile(temp,path);
    if(f==INVALID_HANDLE_VALUE)return FALSE;
    int stride=(3*w+3)&~3;
    BITMAPFILEHEADER head={0x4d42,(DWORD)(54+stride*h),0,0,54};
    BITMAPINFOHEADER info={40,w,h,1,24,BI_RGB,(DWORD)(stride*h),0,0,0,0};
    U8 *row=allocate((SIZE_T)stride);
    BOOL ok=writeAll(f,&head,sizeof head)&&writeAll(f,&info,sizeof info);
    for(int y=h-1;y>=0&&ok;y--){
        for(int x=0;x<w;x++){
            U32 c=pixels[y*w+x];
            row[x*3]=(U8)c;row[x*3+1]=(U8)(c>>8);row[x*3+2]=(U8)(c>>16);
        }
        ok=writeAll(f,row,(U32)stride);
    }
    release(row);
    if(ok)return finishFile(f,temp,path,TRUE);
    CloseHandle(f);DeleteFileW(temp);return FALSE;
}
BOOL shareBook(const WCHAR *path,const Book *book){
    if(!validBook(book))return FALSE;
    for(int i=0;i<book->count;i++){
        const Project *p=&book->shots[i];
        for(int j=0;j<p->count;j++)if(p->obj[j].privateOnly)return FALSE;
    }
    return saveBook(path,book);
}
typedef struct {
    int skeleton,walk,count;
    Pose base;
    Key keys[KEYS];
} Motion;
BOOL motionPreset(const WCHAR *path,Object *o,BOOL save){
    if(!o||o->type!=ACTOR)return FALSE;
    Motion m={0};
    if(save){
        if(!validObject(o)||o->privateOnly)return FALSE;
        m.skeleton=1;m.walk=o->walk;m.count=o->count;m.base=o->base;
        for(int i=0;i<o->count;i++)m.keys[i]=o->keys[i];
        return store(path,0x314d4845,&m,sizeof m);
    }
    if(!loadData(path,0x314d4845,&m,sizeof m)||m.skeleton!=1)return FALSE;
    Object trial=*o;
    trial.walk=m.walk;trial.base=m.base;trial.count=m.count;
    for(int i=0;i<KEYS;i++)trial.keys[i]=m.keys[i];
    if(!validObject(&trial))return FALSE;
    *o=trial;return TRUE;
}
BOOL lightingPreset(const WCHAR *path,Project *p,BOOL save){
    struct {int night,fog,season;float angle;} light={p->night,p->fog,p->season,p->lightAngle};
    if(save)return validProject(p)&&store(path,0x314c4845,&light,sizeof light);
    if(!loadData(path,0x314c4845,&light,sizeof light)||(U32)light.night>MAX_FRAMES||
       (U32)light.fog>MAX_FRAMES||(U32)light.season>3||
       !(light.angle>=-3600&&light.angle<=3600))return FALSE;
    p->night=light.night;p->fog=light.fog;p->season=light.season;p->lightAngle=light.angle;
    return TRUE;
}
BOOL saveCamera(const WCHAR *path,const Camera *c){
    return store(path,0x31434845,c,sizeof *c);
}
BOOL loadCamera(const WCHAR *path,Camera *c){
    Project *p=allocate(sizeof *p);
    setup(p,0);
    BOOL ok=loadData(path,0x31434845,p->cam,sizeof *c)&&validProject(p);
    if(ok)*c=p->cam[0];
    release(p);return ok;
}
BOOL privateFolder(WCHAR *path){
    DWORD n=GetEnvironmentVariableW(L"LOCALAPPDATA",path,MAX_PATH);
    if(!n||n>MAX_PATH-60)return FALSE;
    lstrcatW(path,L"\\ElectronicHollywood");
    return CreateDirectoryW(path,NULL)||GetLastError()==ERROR_ALREADY_EXISTS;
}
BOOL pick(HWND owner,WCHAR *path,int format,BOOL save){
    static const WCHAR *const filters[]={
        L"电子好莱坞工程 (*.ehp)\0*.ehp;*.ehp.bak\0",
        L"离线资产 (*.eha)\0*.eha\0",
        L"位图 (*.bmp)\0*.bmp\0",
        L"视频 (*.avi)\0*.avi\0",
        L"机位预设 (*.ehc)\0*.ehc\0",
        L"动作预设 (*.ehm)\0*.ehm\0",
        L"光照预设 (*.ehl)\0*.ehl\0",
        L"定妆原图 (*.png)\0*.png\0"
    };
    static const WCHAR *const ext[]={L"ehp",L"eha",L"bmp",L"avi",L"ehc",L"ehm",L"ehl",L"png"};
    OPENFILENAMEW dlg={0};
    dlg.lStructSize=sizeof dlg;dlg.hwndOwner=owner;
    dlg.lpstrFile=path;dlg.nMaxFile=MAX_PATH-32;
    if(format==ASSET_FILE&&!save)dlg.lpstrTitle=L"选择一个资产，以浏览同一文件夹的资产目录";
    dlg.lpstrFilter=filters[format];dlg.lpstrDefExt=ext[format];
    dlg.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|
        (save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
    if(!save)return GetOpenFileNameW(&dlg);
    if(!GetSaveFileNameW(&dlg))return FALSE;
    int n=lstrlenW(path);
    if(n>=4&&path[n-4]==L'.'&&!lstrcmpiW(path+n-3,ext[format]))return TRUE;
    MessageBoxW(owner,L"请选择与文件类型匹配的扩展名。",L"保存",MB_ICONWARNING);return FALSE;
}
