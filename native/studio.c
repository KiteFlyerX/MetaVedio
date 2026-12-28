#include "ui.h"
#include "forward.h"
#include "walk.h"
#include "tumble.h"
#include "drama.h"
#include "slip.h"

Editor app;
enum { HISTORY=32 };
static Project history[HISTORY],redo[HISTORY],before;
static Movie video;
static Surface output;
static int modal;
static WCHAR recovery[MAX_PATH];
static BOOL pendingRecovery;
static void tell(const WCHAR *s){lstrcpynW(app.notice,s,COUNT(app.notice));}
static void invalidate(void){
    app.renderNeeded=1;
    if(app.window)InvalidateRect(app.window,NULL,FALSE);
}
static void selectRow(int index){
    app.selected=index;
    int rows=maxI(1,(app.h-145-104-193)/32);
    if(app.first>index)app.first=maxI(0,index);
    if(index>=app.first+rows)app.first=index-rows+1;
}
static void remember(Project *list,int *count,const Project *p){
    if(*count==HISTORY){
        for(int i=1;i<HISTORY;i++)list[i-1]=list[i];
        --*count;
    }
    list[(*count)++]=*p;
}
static BOOL layoutChanged(const Object *a,const Object *b){
    return a->type!=b->type||a->count!=b->count||a->walk!=b->walk||
        digest(&a->base,sizeof a->base)!=digest(&b->base,sizeof b->base)||
        digest(&a->size,sizeof a->size)!=digest(&b->size,sizeof b->size)||
        digest(a->keys,sizeof a->keys)!=digest(b->keys,sizeof b->keys);
}
// A recorded take has fixed world-space paths. In a fresh continuation,
// reposition the seated actor together with the chair until movement is keyed.
static BOOL reconcileSeats(void){
    Project *p=&app.project;
    for(int i=0;i<p->count;i++){
        Object *o=&p->obj[i];
        int old=findObject(&before,o->id);
        if(old<0||!layoutChanged(o,&before.obj[old]))continue;
        if(i==app.selected&&o->type==ACTOR&&p->prior[i].seat){
            if(p->drama.count)return FALSE;
            p->prior[i].seat=0;p->prior[i].cushion=0;
        }
        if(!usedSeat(p,o))continue;
        if(p->drama.count)return FALSE;
        for(int k=0;k<p->count;k++){
            Continuity *c=&p->prior[k];
            if(!c->seat||(c->seat!=o->id&&!(o->type==STREET&&c->seat<0)))continue;
            if(o->count){
                c->seat=0;c->cushion=0;
                continue;
            }
            Pose a=o->base;
            if(o->type==STREET){
                Vec x=cafeChair(SEAT_BASE-c->seat);
                x=vec(x.x*o->size.x,x.y*o->size.y,x.z*o->size.z);
                a.position=add(a.position,turn(x,a.angle));
                a.angle+=chairYaw(SEAT_BASE-c->seat);
                if(a.angle>3600)a.angle-=360;
            }
            c->cushion=.465f*o->size.z;
            p->obj[k].base.position=a.position;
            p->obj[k].base.angle=a.angle;
        }
    }
    return TRUE;
}
static void changed(void){
    if(digest(&app.project,sizeof app.project)==digest(&before,sizeof before))return;
    if(!reconcileSeats()){
        app.project=before;tell(L"已录制的座位与动作绑定。请先选中演员按 A 清空本镜头排演。");invalidate();return;
    }
    BOOL valid=validProject(&app.project);
    const Object *edited=selected();
    if(!valid&&before.drama.count==app.project.drama.count&&edited&&
        (edited->type!=ACTOR||crossingTrack(&app.project,edited,app.frame))&&adaptWalk(&app.project,app.frame)){
        valid=TRUE;
        tell(L"路线有变化，已保留走过的步子并调整后续落脚。按 Ctrl+Z 可撤销。");
    }
    if(!valid){
        app.project=before;
        for(int j=0;j<before.drama.count;j++)if(before.drama.beats[j].action==HAUL||
            before.drama.beats[j].action==TEAM_LIFT||before.drama.beats[j].action==STUMBLE){
            tell(L"本次修改已撤回。请检查参数范围、搬运路线和演员体格，或选中演员按 A 清空排演。");
            invalidate();return;
        }
        int last=before.drama.count-1;
        tell(last>=0&&before.drama.beats[last].action==WALK_TO?
            L"无法保留当前站位并找到可通行路线，已撤回修改。请提前几帧调整障碍或改道。":
            L"已到参数范围或场景上限，原工程已保留。");invalidate();return;
    }
    remember(history,&app.history,&before);app.future=0;app.dirty=1;pendingRecovery=TRUE;
}
static void seekTo(int frame){
    app.frame=limit(frame,0,app.project.frames-1);
    invalidate();
}
static void resetEditor(void){
    app.history=app.future=app.frame=app.first=app.playing=app.dirty=app.tab=0;
    app.cam=-1;app.autoWidth=640;app.dropMenu=app.holdDrop=app.walkPick=0;
    selectRow(app.project.count?minI(1,app.project.count-1):-1);
    tell(L"点击画面选中对象，滚轮变焦。选择「按时间轴」播放完整镜头。");
    invalidate();
}
static void initBook(void);
// Only the built-in sample uses this convention. Never search the current
// folder for an actor or change the cast of a director's own project.
static void demoProject(Project *p){
    setup(p,1);
    WCHAR file[MAX_PATH];
    DWORD n=GetModuleFileNameW(NULL,file,COUNT(file));
    if(!n||n>=COUNT(file))return;
    while(n&&file[n-1]!=L'\\')n--;
    if(!n||n+COUNT(L"Harbor.ehp")>COUNT(file))return;
    lstrcpyW(file+n,L"Harbor.ehp");
    Project *sample=allocate(sizeof *sample);
    if(loadProject(file,sample)&&sample->count==p->count){
        for(int i=1;i<=2;i++)if(sample->obj[i].type==ACTOR&&
            !lstrcmpW(p->drama.roles[i].name,sample->drama.roles[i].name)&&
            sample->faces[i].guides[FRONT_REF].enabled)copyLook(p,i,sample,i);
    }
    release(sample);
}
static void initEditor(BOOL packaged){
    initBook();initSurface(&app.viewport);
    if(packaged)demoProject(&app.project);
    else setup(&app.project,1);
    resetEditor();
    app.renderNeeded=2;
}
static void initBook(void){
    memset(&app.book,0,sizeof app.book);
    app.book.count=1;app.book.episode[0]=1;
}
static BOOL storeBook(const WCHAR *path){
    app.book.shots[app.book.current]=app.project;
    return saveBook(path,&app.book);
}
static BOOL restoreBook(const WCHAR *path){
    if(!loadBook(path,&app.book))return FALSE;
    app.project=app.book.shots[app.book.current];return TRUE;
}
static BOOL saveAs(BOOL ask){
    WCHAR path[MAX_PATH];lstrcpyW(path,app.path);
    if((ask||!path[0])&&!pick(app.window,path,PROJECT_FILE,TRUE))return FALSE;
    if(!storeBook(path)){
        MessageBoxW(app.window,L"无法保存。请检查文件权限、路径长度和磁盘空间。",L"工程",MB_ICONWARNING);return FALSE;
    }
    lstrcpyW(app.path,path);app.dirty=0;tell(L"工程已保存。");
    return TRUE;
}
static BOOL canLeave(void){
    if(!app.dirty)return TRUE;
    int result=MessageBoxW(app.window,L"当前工程有未保存的更改，是否保存？",L"电子好莱坞",MB_YESNOCANCEL|MB_ICONQUESTION);
    return result==IDNO||(result==IDYES&&saveAs(FALSE));
}
static void clearRecovery(void){
    if(*recovery)DeleteFileW(recovery);
    pendingRecovery=FALSE;
}
static void guide(void){
    MessageBoxW(app.window,
        L"选中演员按 F2 查看人体。按 F 切换跟随表演和标准站姿。面部特写固定头部，保留表情。\n"
        L"拖动旋转，点名称单独查看，点方块切换显示，按 Esc 返回。\n\n"
        L"1   先打开示例，按空格播放，拖动时间轴定位。\n\n"
        L"2   点击人物或左侧对象，用右侧 + / − 修改参数。按住 Shift 可加大步长。先按 K 记录起点，再移动到另一帧修改位置，自动生成关键帧。\n\n"
        L"3   选择机位 B，在摄影机面板绑定演员，切换跟随模式。点击「按时间轴」检查切镜。滚轮调整视场角。\n\n"
        L"4   在镜头面板设置入夜和起雾帧。保存工程后可导出单帧、序列或 1080p 无声视频。停止后用原工程和原输出路径继续视频。\n\n"
        L"5   选中演员按 A，编辑角色档案、载入定妆照或调整三维造型。每位演员可分别选择表演、设计和图像连接。开放排演后可离线回放。\n\n"
        L"6   点击「+ 座椅」增加可交互的道具。镜头菜单中选「接续排演」，新镜头将继承站位、座位与每人的记忆。\n\n"
        L"7   选中站立的演员，在已有排演之后定位到空帧。按 Ctrl+1 拿空杯、Ctrl+2 拿瓶装水、Ctrl+3 搬重箱。每次追加 5 秒本地排演，无需联网。排演期间由排演层控制演员，原关键帧保留。\n\n"
        L"8   选中站立演员按 Ctrl+4 摆台放箱。选中箱子可调质量（1–40 kg）和右把手干湿。选回演员按 Ctrl+5 搬运。湿滑时可能补握成功，也可能失手落地，请在路线中段和身后留出空地。撤销动作或选中演员按 A 清空排演后可以重新布置。\n\n"
        L"9   落箱后选中目击者按 Ctrl+6 追加反应。选中领抬演员按 Ctrl+7 合抬，Ctrl+Shift+7 在明显打滑时优先放箱，Ctrl+8 试演同伴松力。直线横移前可将静态地面打湿并拖到落脚处。\n\n"
        L"10  选中受力演员，两人需同一平地、相距四米以内。Ctrl+9 搀扶，Ctrl+0 自己站稳。\n"
        L"     Ctrl+T 切换轻、中、重。Ctrl+U 推肩，Ctrl+L 抓袖牵拉，Ctrl+I 偏撞。受力侧靠墙时可伸手支撑。\n"
        L"     Ctrl+H 突然斜推，Ctrl+B 提前绷紧承受同一斜推。以上五项加按 Shift 可换侧。\n\n"
        L"11  按 F3 后用 Ctrl+方向键冲击，Ctrl+T 切换力度，Ctrl+R 选起身或留地。最后一段走位中先补步，持续失衡可接入跌倒。\n\n"
        L"12  按 F4 后用 Ctrl+T 选力度，Ctrl+方向键施力。静止时排演四秒，走位中直接施力，每段最多四次。\n\n"
        L"13  选中演员按 F5，再点地面或另一位演员。自动规划绕行、跨台和湿地步伐。再次按 F5 或 Esc 取消选点。\n\n"
        L"14  走位中按 F6 改道，按 F7 续走。保留已走的步子和即将落下的脚，再规划后续路线。\n\n"
        L"快捷键    左右键逐帧，Home 回到开头，Ctrl+Z 撤销，Ctrl+Y 重做，Ctrl+S 保存，Esc 停止导出。\n"
        L"资产文件包含所选对象和动画。发布时会写入 Windows 用户名，请只分享你有权分发的内容。",
        L"使用指南   /   电子好莱坞",MB_OK);
}
static BOOL openNextSegment(void){
    const Project *p=&app.project;
    while(app.done<p->frames){
        int first=app.done,count=minI(120,p->frames-first);
        WCHAR part[MAX_PATH];
        wsprintfW(part,L"%s\\%04d-%04d.avi",app.output,first,first+count-1);
        if(GetFileAttributesW(part)!=INVALID_FILE_ATTRIBUTES){
            if(!checkMovie(part,1920,1080,p->fps,count))return FALSE;
            app.done+=count;
            continue;
        }
        if(!openSegment(&video,part,p,1920,1080,first,count))return FALSE;
        app.done+=video.next;
        if(video.next<count)return TRUE;
        if(!finishMovie(&video))return FALSE;
    }
    return TRUE;
}
static BOOL segmentDirectory(void){
    if(lstrlenW(app.output)>MAX_PATH-48)return FALSE;
    WCHAR dir[MAX_PATH],snapshot[MAX_PATH];
    wsprintfW(dir,L"%s.segments",app.output);
    // An export directory may be shared. Do not put private scene data there.
    wsprintfW(snapshot,L"%s\\frames.id",dir);
    BOOL fresh=CreateDirectoryW(dir,NULL);
    HANDLE id=CreateFileW(snapshot,fresh?GENERIC_WRITE:GENERIC_READ,0,NULL,
        fresh?CREATE_NEW:OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if(id==INVALID_HANDLE_VALUE)return FALSE;
    U32 hash=digest(&app.project,sizeof app.project)^RENDER_VERSION,old;
    BOOL ok=fresh?(writeAll(id,&hash,sizeof hash)&&FlushFileBuffers(id)):
        (readAll(id,&old,sizeof old)&&old==hash);
    CloseHandle(id);
    if(!ok)return FALSE;
    lstrcpyW(app.output,dir);
    return openNextSegment();
}
static void endJob(const WCHAR *message){
    if(app.mode==VIDEO||app.mode==SEGMENTS)pauseMovie(&video);
    app.mode=0;
    tell(message);invalidate();
}
static void exportStep(void){
    Project *p=&app.project;
    int f=app.done;
    if(f<p->frames){
        render(&output,p,f,f>=p->cut,1920,1080);
        if(app.mode==VIDEO||app.mode==SEGMENTS){
            if(!appendMovie(&video,output.pixels)){endJob(L"视频写入失败或超出容量，进度已保留。长镜头可选分段导出。");return;}
        }else{
            WCHAR file[MAX_PATH];
            wsprintfW(file,L"%s\\%04d.bmp",app.output,f);
            if(!bitmap(file,1920,1080,output.pixels)){endJob(L"序列写入失败。已完成的图片保留。");return;}
        }
        app.done++;
        if(app.mode==SEGMENTS&&video.next==video.frames){
            if(!finishMovie(&video)||!openNextSegment()){
                endJob(L"分段失败。已有片段保留，请检查空间或选择新名称。");return;
            }
        }
    }
    if(app.done==p->frames){
        if(app.mode==VIDEO&&!finishMovie(&video)){endJob(L"视频封装失败，请检查空间和权限后重试。");return;}
        endJob(L"已完成导出。");
        wsprintfW(app.notice,L"已完成导出   %s",app.output);
    }
    InvalidateRect(app.window,NULL,FALSE);
}
static void beginJob(int mode){
    WCHAR path[MAX_PATH]=L"";
    if(mode==SHARE){
        app.book.shots[app.book.current]=app.project;
        for(int i=0;i<app.book.count;i++){
            const Project *p=&app.book.shots[i];
            for(int j=0;j<p->count;j++)if(p->obj[j].privateOnly){
                wsprintfW(app.notice,L"无法打包。镜头 %d 的实例 #%d 限个人使用。",i+1,p->obj[j].id);return;
            }
        }
        if(MessageBoxW(app.window,L"打包会包含全部角色档案、私人属性、记忆、对白与定妆原图（含原图元数据）。模型连接和密钥不会写入。是否继续打包？",
            L"检查分享内容",MB_YESNO|MB_DEFBUTTON2|MB_ICONINFORMATION)!=IDYES)return;
        if(pick(app.window,path,PROJECT_FILE,TRUE)){
            if(!lstrcmpiW(app.path,path)){tell(L"请另选文件名。");return;}
            tell(shareBook(path,&app.book)?L"已导出包含全部集和镜头的独立工程。":L"打包失败。");
        }
        return;
    }
    if(!pick(app.window,path,(mode==VIDEO||mode==SEGMENTS)?VIDEO_FILE:STILL_FILE,TRUE))return;
    if(!output.pixels)initSurface(&output);
    lstrcpyW(app.output,path);
    if(mode==STILL){
        render(&output,&app.project,app.frame,activeCam(),1920,1080);
        if(bitmap(path,1920,1080,output.pixels))wsprintfW(app.notice,L"已保存单帧   %s",path);
        else tell(L"单帧写入失败。");
        return;
    }
    WCHAR dir[MAX_PATH];lstrcpyW(dir,path);
    int sep=lstrlenW(dir)-1;while(sep>0&&dir[sep]!=L'\\')sep--;
    dir[sep+1]=0;
    ULARGE_INTEGER space;
    U64 raw=6220854ULL*(U32)app.project.frames;
    if(GetDiskFreeSpaceExW(dir,&space,NULL,NULL)&&space.QuadPart<raw){
        if(mode==SEQUENCE){tell(L"磁盘可用空间不足以保存完整序列。");return;}
        if(MessageBoxW(app.window,L"剩余空间小于未压缩画面的估算值，视频可能无法完成。继续？",L"导出",MB_YESNO)!=IDYES)return;
    }
    app.done=0;
    if(mode==SEGMENTS){
        if(!segmentDirectory()){
            pauseMovie(&video);tell(L"无法继续分段。请使用原镜头，或另选较短的新路径。");return;
        }
    }else if(mode==VIDEO){
        if(!openMovie(&video,path,&app.project,1920,1080)){
            tell(L"无法开始。请检查写权限或使用新文件名，旧进度只能由匹配的工程恢复。");return;
        }
        app.done=video.next;
    }else{
        lstrcatW(app.output,L".frames");
        if(!CreateDirectoryW(app.output,NULL)){tell(L"无法新建序列目录，请选择新文件名。");return;}
    }
    if(pendingRecovery&&*recovery&&storeBook(recovery))pendingRecovery=FALSE;
    app.mode=mode;
}
static int exportMenu(void){
    HMENU menu=CreatePopupMenu();
    AppendMenuW(menu,MF_STRING,STILL,L"保存当前机位单帧    BMP");
    AppendMenuW(menu,MF_STRING,SEQUENCE,L"按时间轴导出序列    BMP");
    AppendMenuW(menu,MF_STRING,VIDEO,L"导出或继续视频    AVI / MJPEG");
    AppendMenuW(menu,MF_STRING,SEGMENTS,L"长镜头分段与续作    每 120 帧一段");
    AppendMenuW(menu,MF_SEPARATOR,0,NULL);
    AppendMenuW(menu,MF_STRING,SHARE,L"打包分享整个工程    EHP");
    POINT pos;GetCursorPos(&pos);
    int choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTALIGN,pos.x,pos.y,0,app.window,NULL);
    DestroyMenu(menu);return choice;
}
static void autoKey(int id,float step){
    Object *o=selected();
    Camera *c=&app.project.cam[activeCam()];
    if(!o&&app.tab!=1)return;
    int *n=app.tab==1?&c->count:&o->count;
    Key *keys=app.tab==1?c->keys:o->keys;
    if(id==KEY_DELETE){
        if(!delKey(keys,n,app.frame))tell(L"当前帧没有关键帧。");
        return;
    }
    Pose base=app.tab==1?(Pose){c->eye,c->yaw,c->pitch}:o->base;
    Pose a=evaluate(&base,keys,*n,app.frame);
    switch(id){
        case POS_X:case EYE_X:a.position.x+=step;break;
        case POS_Y:case EYE_Y:a.position.y+=step;break;
        case POS_Z:case EYE_Z:a.position.z+=step;break;
        case ANGLE:case YAW:a.angle+=step*50;break;
        case PITCH:case JOINT:a.pose=clamp(a.pose+step*50,-89,89);break;
    }
    if(*n||id==KEY_ADD){
        if(setKey(keys,n,app.frame,a,app.hold)<0)tell(L"每条轨道最多 32 个关键帧。");
    }else if(app.tab==1){c->eye=a.position;c->yaw=a.angle;c->pitch=a.pose;}
    else o->base=a;
}
static void adjust(int field,float step){
    Object *o=selected();Camera *c=&app.project.cam[activeCam()];
    switch(field){
        case LIGHT_YAW:app.project.lightAngle+=step*100;break;
        case FOV:c->fov=clamp(c->fov+step*20,15,105);break;
        case OFF_X:c->offset.x+=step;break;
        case OFF_Y:c->offset.y+=step;break;
        case OFF_Z:c->offset.z+=step;break;
        case SMOOTH:c->smooth=clamp(c->smooth+step*.5f,0,5);break;
        case SCALE_X:if(o)o->size.x+=step;break;
        case SCALE_Y:if(o)o->size.y+=step;break;
        case SCALE_Z:if(o)o->size.z+=step;break;
        case CARGO_MASS:if(o&&o->type==CARGO)o->base.pose=clamp(o->base.pose+step*10,1,40);break;
        case DURATION:changeDuration(&app.project,app.project.frames+(step>0?1:-1)*app.project.fps);break;
        default:autoKey(field,step);break;
    }
}
static void assetAction(int id){
    WCHAR path[MAX_PATH]=L"";
    Asset a={0};
    Object *o=selected();
    if(id==IMPORT){
        if(!catalog(app.window,path))return;
        if(!readAsset(path,&a)){tell(L"资产损坏或格式不支持。");return;}
        int choice=assetDialog(app.window,path,&a,TRUE);
        if(!choice)return;
        if(choice==2&&o&&o->source==a.id){
            if((carryProp(o)&&usesCargo(&app.project,o->id))||haulActor(&app.project,o)){
                tell(L"对象已参与搬运。请撤销动作或选中演员按 A 清空排演后再替换。");return;
            }
            int instance=o->id;*o=a.object;o->id=instance;
            tell(L"所选实例已切换至指定版本，其他实例未变。");
        }else{
            Project *p=&app.project;
            if(a.object.type==STREET)for(int j=0;j<p->count;j++)if(p->obj[j].type==STREET){
                tell(L"当前场景已有街区。");return;
            }
            int index=insertObject(p,a.object.type,a.object.base.position);
            if(index<0){tell(L"场景已满。");return;}
            int instance=p->obj[index].id;
            p->obj[index]=a.object;p->obj[index].id=instance;
            selectRow(index);app.tab=0;tell(L"已导入，工程内嵌当前版本。");
        }
    }else{
        if(!o){tell(L"请先选择对象。");return;}
        if(!pick(app.window,path,ASSET_FILE,TRUE))return;
        a.object=*o;a.version=id==FORK?1:o->revision+1;
        a.parent=o->source;a.parentVersion=o->revision;
        if(!assetDialog(app.window,path,&a,FALSE))return;
        tell(publishVersion(path,o,id==FORK,a.tags,a.note,a.object.privateOnly)?
            L"已写入新版本并更新当前实例。":L"发布失败。已有版本不可覆盖，请使用新文件名。");
    }
}
static void localLift(Project *p,const Object *o,int kind){
    if(!o||o->type!=ACTOR){tell(L"请先选中一位站立的演员。");return;}
    const Drama *dr=&p->drama;
    if(dr->count>=BEATS){tell(L"本镜头的排演已满，请接续到新镜头。");return;}
    if(dr->count){
        int first=dr->beats[dr->count-1].last+1;
        if(app.frame<first){
            if(first>=p->frames)tell(L"已有排演占到镜头末尾。请先延长镜头或选择「接续排演」。");
            else wsprintfW(app.notice,L"已有排演，请从第 %d 帧起选择空帧追加。",first);
            return;
        }
    }
    if(seatAt(p,o->id,app.frame)){tell(L"演员已入座，请在起身后再拿取道具。");return;}
    Decision d={0};
    d.action=kind;
    Observation *s=allocate(sizeof *s);
    observeScene(p,app.selected,app.frame,s);
    BOOL added=planBeat(p,s,&d);
    release(s);
    if(!added){tell(L"请为动作留出 5 秒，镜头最长 60 秒。");return;}
    const Beat *b=&dr->beats[dr->count-1];
    wsprintfW(app.notice,L"本地排演   ·   %s   第 %d–%d 帧。排演层接管演员动作，原关键帧保留。空格播放，Ctrl+Z 撤销。",
        actionLabel(kind),b->first,b->last);
}
static void localHaul(Project *p,const Object *o,int id){
    if(!o||o->type!=ACTOR||seatAt(p,o->id,app.frame)){
        tell(L"请先选中一位站立的演员。");return;
    }
    if(id==CARRY_SET){
        tell(addCarrySet(p,app.selected,app.frame)?
            L"已放置两张工作台和一个 14 kg 搬运箱。选中箱子可调整质量，选中演员按 Ctrl+5 搬运。":
            L"请使用原始比例的演员，并为两张工作台和一个搬运箱留出空间与三个对象名额。");
        return;
    }
    WCHAR error[240]=L"";
    if(id==LOCAL_SKID||id==LOCAL_ALONE){
        if(!planSkid(p,app.selected,app.frame,0,0,id==LOCAL_SKID,error)){tell(error);return;}
        int n=p->drama.count-1;
        const Route *track=p->routes+n;
        Skid end=skidAt(track,4);
        wsprintfW(app.notice,L"第 %d 帧滑步   ·   %s   %s   空格播放，Ctrl+Z 撤销。",
            app.frame+(int)((testStart(track)-.18f)*p->fps+.5f),
            end.arm.first?L"同伴扶住上臂。":track->carry.skid.assist?L"同伴距离过远。":L"无人接应。",
            end.release?(end.arm.first?L"箱子已落地。":L"箱子落地，左手撑台。"):L"稳住后送到空台。");
        return;
    }
    if(!planHaul(p,app.selected,app.frame,0,0,error)){tell(error);return;}
    int i=p->drama.count-1;
    const Beat *b=&p->drama.beats[i];
    const Route *r=&p->routes[i];
    wsprintfW(app.notice,L"第 %d–%d 帧   ·   %s   空格播放，Ctrl+Z 撤销。",
        b->first,b->last,dropped(r)?L"右手打滑，箱子落地，演员退开。":r->cushion?L"演员补握后把箱子搬到了空台。":r->carry.mass>r->carry.capacity?
        L"搬运箱过重，演员尝试后放弃，箱子留在原台。":L"演员将搬运箱移至空台。");
}
static int selectedLift(int id,BOOL shift){
    if(id==LOCAL_YIELD)return shift?TEAM_INDEPENDENT:TEAM_YIELD;
    return shift?TEAM_CAUTIOUS:TEAM_NORMAL;
}
static void edit(int id){
    Project *p=&app.project;
    Camera *c=&p->cam[activeCam()];
    Object *o=selected();
    WCHAR path[MAX_PATH]=L"";
    if(id>=LESS){
        float step=(GetKeyState(VK_SHIFT)&0x8000)?1.f:.1f;
        adjust(id%100,id>=MORE?step:-step);return;
    }
    if(id>=ADD&&id<ADD+TYPES){
        if(id==ADD+STREET)for(int j=0;j<p->count;j++)if(p->obj[j].type==STREET){
            tell(L"当前场景已包含街区。");return;
        }
        int i=insertObject(p,id-ADD,vec(0,0,0));
        if(i<0){tell(L"场景对象已达上限。");return;}
        selectRow(i);app.tab=0;return;
    }
    switch(id){
        case REMOVE:
            if(o){
                if(usedSeat(p,o)&&MessageBoxW(app.window,L"删除已使用座位将清空本镜头的排演并释放相关座位，是否继续？",L"删除道具",MB_YESNO|MB_DEFBUTTON2)!=IDYES)break;
                if(o->type==ACTOR&&p->drama.count&&MessageBoxW(app.window,L"删除演员将同时清空本镜头的排演，是否继续？",L"删除演员",MB_YESNO|MB_DEFBUTTON2)!=IDYES)break;
                for(int k=0;k<2;k++)if(p->cam[k].target==o->id&&p->cam[k].mode!=FREE){
                    View last=cameraAt(p,app.frame,k);
                    Camera *cam=&p->cam[k];
                    cam->eye=last.eye;cam->count=0;
                    // Keep the last valid look direction in fixed-camera angles.
                    Vec dir=unit(sub(last.aim,last.eye));float best=-2;
                    for(int j=-180;j<=180;j++){
                        float score=dot(turn(vec(0,1,0),(float)j),dir);
                        if(score>best){best=score;cam->yaw=(float)j;}
                    }
                    best=-2;
                    for(int j=-89;j<=89;j++){
                        float score=dot(turn(vec(0,cosine(j*DEG),sine(j*DEG)),cam->yaw),dir);
                        if(score>best){best=score;cam->pitch=(float)j;}
                    }
                }
                removeObject(p,app.selected);selectRow(minI(app.selected,p->count-1));
            }break;
        case DUPLICATE:
            if(o&&o->type!=STREET){
                int i=insertObject(p,o->type,o->base.position);
                if(i<0){tell(L"场景对象已达上限。");break;}
                int key=p->obj[i].id;p->obj[i]=*o;
                if(o->type==ACTOR){
                    Role *role=&p->drama.roles[i];
                    *role=p->drama.roles[app.selected];
                    p->profiles[i]=p->profiles[app.selected];
                    p->faces[i]=p->faces[app.selected];
                    // Clones inherit casting and wardrobe, not personal secrets.
                    memset(p->profiles[i].privateFacts,0,sizeof p->profiles[i].privateFacts);
                    memset(role->memory,0,sizeof role->memory);
                    wsprintfW(role->name,L"演员%d",key);
                }
                p->obj[i].id=key;p->obj[i].base.position.x+=1;
                for(int k=0;k<o->count;k++)p->obj[i].keys[k].pose.position.x+=1;
                selectRow(i);
            }else tell(L"请选择街区以外的对象进行复制。");
            break;
        case IMPORT:case PUBLISH:case FORK:assetAction(id);break;
        case MOTION_SAVE:case MOTION_LOAD:
            if(!o||o->type!=ACTOR){tell(L"请选择使用内置骨架的演员。");break;}
            if(pick(app.window,path,MOTION_FILE,id==MOTION_SAVE))
                tell(motionPreset(path,o,id==MOTION_SAVE)?L"动作预设已处理。":L"请检查骨架版本、授权和文件名。");
            break;
        case LIGHT_SAVE:case LIGHT_LOAD:
            if(pick(app.window,path,LIGHT_FILE,id==LIGHT_SAVE))
                tell(lightingPreset(path,p,id==LIGHT_SAVE)?L"光照预设已处理。":L"请检查文件格式或改用新文件名。");
            break;
        case PRESET_SAVE:
            if(pick(app.window,path,CAMERA_FILE,TRUE))
                tell(saveCamera(path,c)?L"机位预设已保存。":L"保存失败，请使用新文件名。");
            break;
        case PRESET_LOAD:
            if(pick(app.window,path,CAMERA_FILE,FALSE)){
                if(!loadCamera(path,c))tell(L"无效机位预设。");
                else if(c->mode!=FREE)c->target=o?o->id:0;
            }break;
        case COLOR:
            if(o){
                static const U32 colors[]={0xe46540,0xf7bc54,0x47aa93,0x478bc0,0x89579b,0xd36389,0xf7e4ce,0x444253};
                int i=0;while(i<COUNT(colors)&&colors[i]!=o->color)i++;
                o->color=colors[(i+1)%COUNT(colors)];
            }break;
        case LOCAL_CUP:case LOCAL_BOTTLE:case LOCAL_CRATE:
            localLift(p,o,LIFT_CUP+id-LOCAL_CUP);break;
        case LOCAL_SKID:case LOCAL_ALONE:
        case CARRY_SET:case LOCAL_HAUL:localHaul(p,o,id);break;
        case DROP_FORWARD:case DROP_BACKWARD:case DROP_LATERAL:case DROP_OTHER:{
            int n=p->drama.count;
            int first=n?maxI(app.frame,p->drama.beats[n-1].last+1):app.frame;
            int level=app.effort?app.effort:2;
            const Beat *b=speakingAt(p,app.frame);
            if(b&&o&&b->actor==o->id&&b->action==WALK_TO&&app.frame<b->last){
                int power=level+(app.dropMenu==BALANCE_MENU?0:3);
                if(!pushWalkingActor(p,app.selected,app.frame,id-DROP_FORWARD,power,!app.holdDrop))
                    tell(L"未施力。请在最后一段走位的平地上操作，给落脚与起身留出空间和时间。原动作已保留。");
                else if(p->drama.count>n)tell(p->routes[n].drop.rise?
                    L"行走失衡，接入保护性跌倒和起身。Ctrl+Z 撤销。":
                    L"行走失衡，已保留落姿。可检查起身空间、剩余时长与 Ctrl+R 设置。");
                else wsprintfW(app.notice,L"第 %d 帧行走受力。保留已走步伐，演员自行调整落脚与上身。Ctrl+Z 撤销。",app.frame);
                break;
            }
            if(app.dropMenu==BALANCE_MENU){
                if(!planBalance(p,app.selected,first,id-DROP_FORWARD,level)){
                    tell(L"请选择站立的原比例演员，预留四秒和一块干燥、空旷的平地。");
                    break;
                }
                app.frame=first;
                wsprintfW(app.notice,L"从第 %d 帧开始受力站稳。空格播放，F2 观察肌肉和骨骼，Ctrl+Z 撤销。",first);
                break;
            }
            BOOL rise=!app.holdDrop&&planRise(p,app.selected,first,id-DROP_FORWARD,level);
            if(!rise&&!planDrop(p,app.selected,first,id-DROP_FORWARD,level)){
                tell(L"请选择原比例站立演员，给跌倒留出三秒。已有跌倒可先按 Ctrl+Z 撤销。");
                break;
            }
            app.frame=first;
            wsprintfW(app.notice,rise?L"第 %d 帧起跌倒并自主起身。按空格播放，F2 对照骨骼。":
                app.holdDrop?L"第 %d 帧起自由跌倒，保留落姿。Ctrl+Z 撤销。":
                L"第 %d 帧起保留落姿。请检查七秒时长、地面抓地力和起身空间。",first);
            break;
        }
        case LOCAL_SURPRISE:case LOCAL_PREPARE:
        case LOCAL_PUSH:case LOCAL_PULL:case LOCAL_HIT:case LOCAL_BRACE:case LOCAL_RECOVER:{
            int n=p->drama.count;
            int first=n?maxI(app.frame,p->drama.beats[n-1].last+1):app.frame;
            WCHAR msg[200]={0};
            int event=id==LOCAL_SURPRISE?OBLIQUE_PUSH:id==LOCAL_PREPARE?PREPARED_PUSH:
                id==LOCAL_PUSH?PARTNER_PUSH:id==LOCAL_PULL?PARTNER_PULL:id==LOCAL_HIT?OFF_AXIS_HIT:STEADY;
            int mirror=event&&GetKeyState(VK_SHIFT)<0;
            int level=event>=PARTNER_PUSH&&event<=OFF_AXIS_HIT?(app.effort?app.effort:2):0;
            if(!planEffort(p,app.selected,0,first,id!=LOCAL_RECOVER,event,mirror,level,msg)){tell(msg);break;}
            BOOL slick=id==LOCAL_BRACE&&GetKeyState(VK_SHIFT)<0;
            p->routes[n+2].brace.slick=slick;
            app.frame=first;
            wsprintfW(app.notice,L"第 %d 帧就位，%s  空格播放，Ctrl+Z 撤销整次动作。",
                p->drama.beats[n+2].first,event==OBLIQUE_PUSH?L"突受斜推，观察身体回正。":
                event==PREPARED_PUSH?L"提前绷紧，承受相同斜推。":event==PARTNER_PUSH?L"同伴推肩，演员后撤。":event==PARTNER_PULL?
                L"同伴抓袖牵拉。":event==OFF_AXIS_HIT?L"演员偏身撞入同伴手中。":slick?L"袖料光滑，留意掌心滑动。":id==LOCAL_BRACE?L"同伴伸手扶稳。":L"演员自己跨步站稳。");
            if(level){
                const struct Recovery *f=&exchangeAt(&p->routes[n+2].brace,3.4f)->balance;
                wsprintfW(app.notice,L"第 %d 帧就位，%s力，%s，补步 %d 次。空格播放，Ctrl+Z 撤销。",
                    p->drama.beats[n+2].first,level==1?L"轻":level==2?L"中":L"重",
                    f->fall.start?L"脚下打滑，双手撑地后起身":f->release?L"扶墙支撑":f->steps?L"转身恢复":L"原地稳住",f->steps);
            }
            break;
        }
        case LOCAL_TEAM:case LOCAL_YIELD:{
            int first=app.frame;
            if(p->drama.count)first=maxI(first,p->drama.beats[p->drama.count-1].last+1);
            WCHAR msg[200]={0};
            int strategy=selectedLift(id,GetKeyState(VK_SHIFT)<0);
            if(!planTeam(p,app.selected,0,0,first,strategy,msg)){tell(msg);break;}
            const Beat *b=&p->drama.beats[p->drama.count-1];
            app.frame=first;
            const TeamLift *t=&p->routes[p->drama.count-1].team;
            wsprintfW(app.notice,L"第 %d 帧开始走位，第 %d 帧合抬。%s  空格播放，Ctrl+Z 撤销整次动作。",
                first,b->first,teamAssisted(t)?L"放稳箱子，扶起撑地的同伴。":
                t->crossing.knees==3?L"放稳箱子，两人各自撑地起身。":
                t->crossing.knees?L"放稳箱子，失衡者自己撑地起身。":
                t->crossing.lower?L"两人失衡，把箱子放回地面。":
                t->crossing.stride?L"踩滑后补步站稳，送到空台。":
                strategy==TEAM_YIELD?L"同伴短暂松力，两人重新扶稳。":L"两人共同搬到空台。");
            break;
        }
        case LOCAL_WITNESS:
            if(respondToDrop(p,app.selected)){
                const Beat *b=&p->drama.beats[p->drama.count-1];
                app.frame=b->first;
                tell(b->action==APPROACH?L"目击者走近询问。空格播放。":L"目击者留在原处询问。空格播放。");
            }else tell(L"请在落箱后选中看到这一幕的另一位演员。需留出两秒，距离不超过 6 米。");
            break;
        case HANDLE_WET:
            if(o&&(o->type==CARGO||(o->type==GROUND&&!o->count)))o->appearance=!o->appearance;
            break;
        case AI_CAST:
            if(!o||o->type!=ACTOR){tell(L"请先选中一位演员，再打开 AI 排演。");break;}
            if(castDialog(app.window,p,app.selected,&app.frame)){
                app.cam=-1;
                tell(L"角色与排演已更新。按空格回放，Ctrl+S 保存工程。");
            }
            break;
        case APPEARANCE:if(o&&(o->type==ACTOR||o->type==BOX))o->appearance=!o->appearance;break;
        case WALK:if(o)o->walk=!o->walk;break;
        case MODE:c->mode=(c->mode+1)%4;break;
        case BIND:if(o){c->target=o->id;if(!c->mode)c->mode=LOOK;}else tell(L"请先选中目标。");break;
        case KEY_ADD:case KEY_DELETE:
            if(app.tab==1&&c->mode>=CHASE)tell(L"跟随机位由目标轨道驱动。");
            else autoKey(id,0);break;
        case INTERPOLATION:
            app.hold=!app.hold;
            if(app.tab==1){
                for(int i=0;i<c->count;i++)if(c->keys[i].frame==app.frame)c->keys[i].hold=app.hold;
            }else if(o)for(int i=0;i<o->count;i++)if(o->keys[i].frame==app.frame)o->keys[i].hold=app.hold;
            break;
        case CUT:p->cut=p->cut==app.frame?MAX_FRAMES:app.frame;app.cam=-1;break;
        case NIGHT:p->night=p->night==app.frame?MAX_FRAMES:app.frame;break;
        case FOG:p->fog=p->fog==app.frame?MAX_FRAMES:app.frame;break;
        case SEASON:p->season=(p->season+1)%4;break;
        case FPS:
            for(int j=0;j<p->drama.count;j++)if(p->drama.beats[j].action==HAUL||p->drama.beats[j].action==TEAM_LIFT||
                p->drama.beats[j].action==STUMBLE){
                tell(L"受力动作与帧率绑定。要更改帧率，请先选中演员按 A 清空排演。");return;
            }
            p->fps=p->fps==24?25:p->fps==25?30:24;changeDuration(p,p->frames);break;
    }
}

static int shotsMenu(void){
    HMENU menu=CreatePopupMenu();
    for(int i=0;i<app.book.count;i++){
        WCHAR title[72];
        wsprintfW(title,L"第 %d 集    镜头 %02d",app.book.episode[i],i+1);
        AppendMenuW(menu,MF_STRING|(app.book.current==i?MF_CHECKED:0),SHOT_SELECT+i,title);
    }
    AppendMenuW(menu,MF_SEPARATOR,0,NULL);
    AppendMenuW(menu,MF_STRING,SHOT_NEW,L"新增空白镜头");
    AppendMenuW(menu,MF_STRING,SHOT_COPY,L"复制为新镜头");
    AppendMenuW(menu,MF_STRING,SHOT_CONTINUE,L"接续排演 · 保留站位和记忆");
    AppendMenuW(menu,MF_STRING,EPISODE_NEW,L"新建一集");
    AppendMenuW(menu,MF_STRING,SHOT_DELETE,L"删除当前镜头");
    POINT pos;GetCursorPos(&pos);
    int choice=TrackPopupMenu(menu,TPM_RETURNCMD,pos.x,pos.y,0,app.window,NULL);
    DestroyMenu(menu);return choice;
}
static void switchShot(int command){
    Book *b=&app.book;
    if(!command)return;
    int dirty=app.dirty;
    b->shots[b->current]=app.project;
    if(command>=SHOT_SELECT&&command<SHOT_SELECT+b->count)b->current=command-SHOT_SELECT;
    else if(command==SHOT_DELETE){
        if(b->count==1){tell(L"工程至少保留一个镜头。");return;}
        if(MessageBoxW(app.window,L"永久删除当前镜头？此操作不可撤销。",L"工程",MB_YESNO|MB_DEFBUTTON2)!=IDYES)return;
        for(int i=b->current;i+1<b->count;i++){
            b->shots[i]=b->shots[i+1];b->episode[i]=b->episode[i+1];
        }
        b->count--;b->current=minI(b->current,b->count-1);
        memset(&b->shots[b->count],0,sizeof(Project));b->episode[b->count]=0;dirty=1;
    }else{
        if(b->count>=SHOTS){tell(L"本版每个工程最多 12 个镜头。");return;}
        int episode=b->episode[b->current];
        if(command==EPISODE_NEW){
            int maxEpisode=0;
            for(int i=0;i<b->count;i++)maxEpisode=maxI(maxEpisode,b->episode[i]);
            if(maxEpisode>=SHOTS){tell(L"已到集数上限。");return;}
            episode=maxEpisode+1;
        }
        if(command==SHOT_CONTINUE){
            if(!continueShot(&app.project,&b->shots[b->count])){
                tell(L"当前镜头没有完整的表演回合，请先恢复镜头长度。");return;
            }
        }else if(command==SHOT_COPY)b->shots[b->count]=app.project;
        else setup(&b->shots[b->count],0);
        b->current=b->count++;b->episode[b->current]=episode;
        dirty=1;
    }
    app.project=b->shots[b->current];resetEditor();
    app.dirty=dirty;pendingRecovery=dirty;
    tell(command==SHOT_CONTINUE?L"已接续站位、座位和个人记忆。选中演员按 A 开始下一场。":L"已切换镜头。撤销记录仅保留在当前镜头内。导出作用于当前镜头。");
}
static int nextActor(int start){
    Project *p=&app.project;
    for(int j=0;j<p->count;j++){
        int i=(start+j)%p->count;
        if(p->obj[i].type==ACTOR)return i;
    }
    return -1;
}
static BOOL studyAction(int id,int x,int y){
    Inspection *v=&app.body;
    if(id==INSPECT||(app.studying&&id==STOP_JOB)){
        if(!app.studying){
            app.actor=nextActor(maxI(0,app.selected));
            if(app.actor<0){tell(L"请先向片场添加一位演员，再按 F2 查看人体。");invalidate();return TRUE;}
            *v=(Inspection){ORGAN_MASK,-1,0,0,0,1,TRUE};
            app.previousMask=ORGAN_MASK;
        }
        app.studying=!app.studying;app.refineAt=0;app.playing=0;invalidate();return TRUE;
    }
    if(!app.studying)return FALSE;
    if(id==PLAY||id==PREV||id==NEXT||id==SEEK||id==REWIND||id==END_FRAME)return FALSE;
    if(id==STUDY_AREA){
        RECT a=app.area;
        if(!PtInRect(&a,(POINT){x,y}))return TRUE;
        int u=(x-a.left)*app.viewport.w/(a.right-a.left);
        int t=(y-a.top)*app.viewport.h/(a.bottom-a.top);
        int k=t*app.viewport.w+u;
        if(!app.viewport.depth[k]||!app.viewport.ids[k])return TRUE;
        id=STUDY_CHOOSE+app.viewport.ids[k]-1;
    }
    if(id>=STUDY_BONES&&id<=STUDY_ALL){
        static const U32 masks[]={BONES_MASK,MUSCLE_MASK,ORGAN_MASK,ALL_PARTS};
        *v=(Inspection){masks[id-STUDY_BONES],-1,0,v->yaw,v->pitch,1,TRUE};
    }else if(id==STUDY_FACE){
        *v=(Inspection){FACE_MASK,-1,0,0,0,1,v->follow};
    }else if(id>=STUDY_HIDE&&id<STUDY_HIDE+PART_COUNT){
        U32 mask=v->visible^PART_BIT(id-STUDY_HIDE);
        if(!mask){tell(L"至少保留一个部件。");return TRUE;}
        v->visible=mask;v->selected=-1;v->zoom=1;
    }else if(id==STUDY_BACK||id==STUDY_CHOOSE+v->selected){
        v->selected=-1;v->visible=app.previousMask;v->zoom=1;
    }else if(id>=STUDY_CHOOSE&&id<STUDY_CHOOSE+PART_COUNT){
        if(v->selected<0)app.previousMask=v->visible;
        v->selected=id-STUDY_CHOOSE;v->visible=PART_BIT(v->selected);v->zoom=1;
    }else switch(id){
        case STUDY_FOLLOW:case STUDY_REST:
            if(!(v->visible&~FACE_MASK))return TRUE;
            v->follow=id==STUDY_FOLLOW;break;
        case STUDY_IN:v->zoom=clamp(v->zoom*1.18f,.44f,4);break;
        case STUDY_OUT:v->zoom=clamp(v->zoom/1.18f,.44f,4);break;
        case STUDY_NEXT:app.actor=nextActor(app.actor+1);break;
        case STUDY_FRONT:v->yaw=v->pitch=0;break;
        case STUDY_SIDE:v->yaw=90;v->pitch=0;break;
        case STUDY_REAR:v->yaw=180;v->pitch=0;break;
        case STUDY_RESET:v->yaw=v->pitch=0;v->zoom=1;break;
        case STUDY_OPEN:
            if(v->selected>=0){v->visible=app.previousMask;v->selected=-1;v->zoom=1;}
            v->explode=clamp(v->explode+.25f,0,1);break;
        case STUDY_CLOSE:v->explode=0;break;
        default:return TRUE;
    }
    invalidate();return TRUE;
}
static void pickWalkGoal(Project *p,int u,int v,int index){
    Surface *s=&app.viewport;
    Object *o=selected();
    if(!o||o->type!=ACTOR||index==app.selected){tell(L"请在地面上选择落脚位置，或点选另一位演员。");return;}
    int n=p->drama.count;
    BOOL redirect=app.walkPick>=2;
    int first=n&&!redirect?maxI(app.frame,p->drama.beats[n-1].last+1):app.frame;
    Vec ray=add(s->forward,add(mul(s->right,(u+.5f-s->w*.5f)/s->focal),
        mul(s->up,(s->h*.5f-v-.5f)/s->focal)));
    int target=0;
    Vec goal;
    const Object *object=index>=0?p->obj+index:NULL;
    if(object&&object->type!=STREET&&object->type!=GROUND&&
        !(object->type==BOX&&object->size.z<=.17f)){
        goal=stagePose(p,object,first,NULL).position;target=object->id;
    }else if(object&&s->depth[v*s->w+u]>0){
        goal=add(s->eye,mul(ray,1/s->depth[v*s->w+u]));
    }else{
        float height=stagePose(p,o,first,NULL).position.z-s->eye.z;
        if(ray.z>=-.001f||height>=0){tell(L"请点选视野内的地面。");return;}
        goal=add(s->eye,mul(ray,height/ray.z));
    }
    before=*p;
    if(redirect){
        BOOL extend=app.walkPick==3;
        if(!(extend?extendWalk(p,app.selected,first,goal,target):redirectWalk(p,app.selected,first,goal,target))){
            tell(L"剩余步数或转弯空间不足。请换一个较近的落点，或按 Esc 保留原路线。");return;
        }
        app.walkPick=0;changed();
        wsprintfW(app.notice,extend?L"已将原终点改为途经点，连续走 %d 步，第 %d 帧站稳。":
            L"已在第 %d 帧改道，保留原动作历史。预计第 %d 帧站稳。",
            extend?p->routes[n-1].walk.count:first,p->drama.beats[n-1].last);
        return;
    }
    if(!planWalk(p,app.selected,first,goal,target)){
        tell(L"未找到可站稳的路线。请选择更近的空地，避开台阶边缘，或按 Esc 取消。");return;
    }
    app.walkPick=0;app.frame=first;changed();
    wsprintfW(app.notice,L"走到目的地   ·   %d 次落脚，第 %d 至 %d 帧。空格播放，F2 跟随表演，Ctrl+Z 撤销。",
        p->routes[n].walk.count,first,p->drama.beats[n].last);
}
void dispatch(int id,int x,int y){
    if(app.mode){
        if(id==STOP_JOB)endJob(L"已停止。视频可用原工程和原文件名续作，序列保留已完成的图片。");
        return;
    }
    if(!id)return;
    if(studyAction(id,x,y))return;
    if((id==WALK_REDIRECT||id==WALK_EXTEND)&&!app.walkPick){
        int n=app.project.drama.count;
        const Beat *b=n?app.project.drama.beats+n-1:NULL;
        if(!b||!selected()||b->actor!=selected()->id||b->action!=WALK_TO||app.frame<b->first||app.frame>=b->last){
            tell(L"请选择正在执行最后一段走位的演员。按 F5 可以新建走位。");invalidate();return;
        }
        app.walkPick=id==WALK_EXTEND?3:2;app.dropMenu=0;
        tell(id==WALK_EXTEND?L"连续走位   ·   保留原终点作为途经点。请点击下一个目的地，Esc 取消。":
            L"途中改道   ·   点击新的目标，或按 Esc 取消。");invalidate();return;
    }
    if(id==WALK_POINT||id==WALK_REDIRECT||id==WALK_EXTEND||(app.walkPick&&id==STOP_JOB)){
        if(!selected()||selected()->type!=ACTOR){tell(L"请先选中站立演员。");invalidate();return;}
        app.walkPick=!app.walkPick;app.dropMenu=0;app.playing=0;
        tell(app.walkPick?L"走到   ·   点选地面、台面或另一位演员。按 Esc 取消。":L"已取消选点。");
        invalidate();return;
    }
    if(id!=VIEWPORT)app.walkPick=0;
    if(id==DROP_ENDING){
        if(app.dropMenu==BALANCE_MENU)return;
        app.holdDrop=!app.holdDrop;
        tell(app.holdDrop?L"下一次跌倒保持落姿，需三秒。":L"下一次跌倒尝试自主起身，需七秒。");
        invalidate();return;
    }
    if(id==DROP_MENU||id==BALANCE_MENU){
        app.dropMenu=app.dropMenu==id?0:id;
        tell(app.dropMenu==BALANCE_MENU?L"受力   Ctrl+方向键施力，Ctrl+T 切换力度。走位中直接受力，静止时排演四秒。":
            app.dropMenu?L"行走中先尝试站稳，失衡可接跌倒。Ctrl+方向键施力，Ctrl+T 切换力度，Ctrl+R 选起身或留地。":L"返回动作面板。");
        invalidate();return;
    }
    if(id==LOCAL_EFFORT){
        app.effort=(app.effort?app.effort:2)%3+1;
        if(app.dropMenu==BALANCE_MENU)tell(L"已切换力度。用 Ctrl+方向键或点击按钮排演受力站稳。");
        else if(app.dropMenu)tell(L"已切换力度。用 Ctrl+方向键或点击按钮排演自由跌倒。");
        else tell(app.effort==1?L"轻力度   Ctrl+U 推肩，Ctrl+L 牵拉，Ctrl+I 偏撞":
            app.effort==2?L"中力度   Ctrl+U 推肩，Ctrl+L 牵拉，Ctrl+I 偏撞":
            L"重力度   Ctrl+U 推肩，Ctrl+L 牵拉，Ctrl+I 偏撞。加按 Shift 换侧。");
        invalidate();return;
    }
    Object *o=selected();
    int field=id>=LESS?id%100:-1;
    BOOL scaling=field>=SCALE_X&&field<=SCALE_Z;
    if(carryProp(o)){
        if((app.tab!=1&&(id==KEY_ADD||id==KEY_DELETE||id==INTERPOLATION))||
            id==WALK||field==JOINT||scaling){
            tell(L"工作台和搬运箱尺寸固定，位置由布景和搬运动作控制，不支持关键帧。");invalidate();return;
        }
        if((id==REMOVE||id==DUPLICATE||id==HANDLE_WET||(field>=POS_X&&field<=ANGLE)||field==CARGO_MASS)&&
           usesCargo(&app.project,o->id)){
            tell(L"道具已参与搬运。请撤销动作或选中演员按 A 清空排演后再调整。");invalidate();return;
        }
    }
    if(scaling&&haulActor(&app.project,o)){
        tell(L"演员已参与搬运。请撤销动作或按 A 清空排演后再缩放。");invalidate();return;
    }
    if(app.tab!=1&&o&&o->type==ACTOR&&app.project.drama.count&&
        app.frame>=app.project.drama.beats[0].first&&!crossingTrack(&app.project,o,app.frame)&&
        (id==KEY_ADD||id==KEY_DELETE||id==WALK||id==MOTION_LOAD||id==INTERPOLATION||
         (id>=LESS&&id%100<=JOINT))){
        tell(L"该帧由排演层控制。按 A 清空排演后可调整原始轨道。");invalidate();return;
    }
    int wasPlaying=app.playing;app.playing=0;
    Project *p=&app.project;
    if(id>=CHOOSE&&id<CHOOSE+OBJECTS){selectRow(id-CHOOSE);app.tab=0;}
    else switch(id){
        case NEW_PROJECT:case SAMPLE:case OPEN:
            if(canLeave()){
                WCHAR path[MAX_PATH]=L"";
                if(id==OPEN){
                    if(!pick(app.window,path,PROJECT_FILE,FALSE))break;
                    if(!restoreBook(path)){tell(L"工程损坏或版本不兼容，原工程已保留。");break;}
                }else {initBook();if(id==SAMPLE)demoProject(p);else setup(p,0);}
                clearRecovery();resetEditor();lstrcpyW(app.path,path);
            }break;
        case SAVE:case SAVE_AS:if(saveAs(id==SAVE_AS))clearRecovery();break;
        case GUIDE:guide();break;
        case SHOTS_MENU:switchShot(shotsMenu());break;
        case SHOT_COPY:case SHOT_NEW:case EPISODE_NEW:case SHOT_CONTINUE:switchShot(id);break;
        case EXPORT:{int mode=exportMenu();if(mode)beginJob(mode);break;}
        case PLAY:
            if(!wasPlaying){
                if(app.frame==p->frames-1)app.frame=0;
                app.started=ticks();app.startFrame=app.frame;app.playing=1;
            }break;
        case PREV:app.frame--;break;
        case NEXT:app.frame++;break;
        case REWIND:app.frame=0;break;
        case END_FRAME:app.frame=p->frames-1;break;
        case SEEK:{
            int width=maxI(1,app.track.right-app.track.left);
            app.frame=((x-app.track.left)*(p->frames-1)+width/2)/width;break;
        }
        case VIEWPORT:{
            RECT a=app.area;
            int u=(x-a.left)*app.viewport.w/(a.right-a.left);
            int v=(y-a.top)*app.viewport.h/(a.bottom-a.top);
            if(u>=0&&v>=0&&u<app.viewport.w&&v<app.viewport.h){
                int i=findObject(p,app.viewport.ids[v*app.viewport.w+u]);
                if(app.walkPick){
                    BOOL resume=wasPlaying&&app.walkPick>=2;
                    pickWalkGoal(p,u,v,i);
                    if(resume&&!app.walkPick){app.started=ticks();app.startFrame=app.frame;app.playing=1;}
                }
                else if(i>=0){selectRow(i);app.tab=0;}
            }
            break;
        }
        case UNDO:case REDO:{
            int *n=id==UNDO?&app.history:&app.future;
            if(*n){
                remember(id==UNDO?redo:history,id==UNDO?&app.future:&app.history,p);
                *p=(id==UNDO?history:redo)[--*n];app.dirty=1;pendingRecovery=TRUE;
                selectRow(minI(p->count-1,app.selected));
            }break;
        }
        case SCROLL_UP:app.first--;break;
        case SCROLL_DOWN:app.first++;break;
        case QUALITY:app.quality=(app.quality+1)%4;break;
        case CAM_A:case CAM_B:app.cam=id-CAM_A;app.tab=1;break;
        case AUTO_CAM:app.cam=-1;break;
        case TAB_ITEM:case TAB_CAMERA:case TAB_SHOT:app.tab=id-TAB_ITEM;break;
        default:
            before=*p;edit(id);changed();
            if(wasPlaying&&app.dropMenu&&id>=DROP_FORWARD&&id<=DROP_OTHER&&
               speakingAt(p,app.frame)&&speakingAt(p,app.frame)->action==WALK_TO){
                app.started=ticks();app.startFrame=app.frame;app.playing=1;
            }
            break;
    }
    seekTo(app.frame);
}
static void action(int id,int x,int y){
    if(modal||(app.drag==2&&id!=SEEK))return;
    modal=1;dispatch(id,x,y);modal=0;
}
static int shortcut(WPARAM key,BOOL control){
    if(control){
        switch(key){
            case '1':return LOCAL_CUP;
            case VK_UP:return DROP_FORWARD;
            case VK_DOWN:return DROP_BACKWARD;
            case VK_LEFT:return DROP_LATERAL;
            case VK_RIGHT:return DROP_OTHER;
            case 'R':return DROP_ENDING;
            case '2':return LOCAL_BOTTLE;
            case '3':return LOCAL_CRATE;
            case '4':return CARRY_SET;
            case '5':return LOCAL_HAUL;
            case '6':return LOCAL_WITNESS;
            case '7':return LOCAL_TEAM;
            case '8':return LOCAL_YIELD;
            case '9':return LOCAL_BRACE;
            case '0':return LOCAL_RECOVER;
            case 'G':return LOCAL_SKID;
            case 'J':return LOCAL_ALONE;
            case 'U':return LOCAL_PUSH;
            case 'L':return LOCAL_PULL;
            case 'I':return LOCAL_HIT;
            case 'T':return LOCAL_EFFORT;
            case 'H':return LOCAL_SURPRISE;
            case 'B':return LOCAL_PREPARE;
            case 'O':return OPEN;
            case 'N':return NEW_PROJECT;
            case 'S':return SAVE;
            case 'Z':return UNDO;
            case 'Y':return REDO;
        }
    }else switch(key){
        case VK_SPACE:return PLAY;
        case VK_LEFT:return PREV;
        case VK_RIGHT:return NEXT;
        case VK_HOME:return REWIND;
        case VK_END:return END_FRAME;
        case VK_DELETE:return REMOVE;
        case VK_ESCAPE:return STOP_JOB;
        case VK_F1:return GUIDE;
        case VK_F3:return DROP_MENU;
        case VK_F4:return BALANCE_MENU;
        case VK_F5:return WALK_POINT;
        case VK_F6:return WALK_REDIRECT;
        case VK_F7:return WALK_EXTEND;
        case VK_F2:return INSPECT;
        case 'F':return app.studying?(app.body.follow?STUDY_REST:STUDY_FOLLOW):0;
        case 'A':return AI_CAST;
        case 'K':return KEY_ADD;
    }
    return 0;
}
// Keep the original camera while dragging, even when it tracks the selection.
static Vec dragRight,dragUp,dragHit;
static int dragX,dragY;
static void beginDrag(int x,int y){
    Object *o=selected();Surface *s=&app.viewport;
    if(!o||o->type==STREET||(o->type==GROUND&&!o->appearance)||app.mode)return;
    if(carryProp(o)&&usesCargo(&app.project,o->id))return;
    if(o->type==ACTOR&&app.project.drama.count&&app.frame>=app.project.drama.beats[0].first&&
       !crossingTrack(&app.project,o,app.frame))return;
    int u=(x-app.area.left)*s->w/(app.area.right-app.area.left);
    int v=(y-app.area.top)*s->h/(app.area.bottom-app.area.top);
    if((U32)u>=(U32)s->w||(U32)v>=(U32)s->h||s->ids[v*s->w+u]!=o->id)return;
    float scale=(float)s->h/((float)(app.area.bottom-app.area.top)*s->focal*s->depth[v*s->w+u]);
    dragRight=mul(s->right,scale);dragUp=mul(s->up,scale);
    if(carryProp(o)||o->type==GROUND){
        Vec ray=add(s->forward,add(mul(s->right,(u+.5f-s->w*.5f)/s->focal),
            mul(s->up,(s->h*.5f-v-.5f)/s->focal)));
        dragHit=mul(ray,1/s->depth[v*s->w+u]);
    }
    dragX=x;dragY=y;before=app.project;app.drag=2;
    SetCapture(app.window);
}
static void moveDrag(int x,int y){
    if(x==dragX&&y==dragY)return;
    Object *o=selected();
    if(!o)return;
    Pose a=atFrame(&before.obj[app.selected],app.frame);
    Vec delta=add(mul(dragRight,(float)(x-dragX)),mul(dragUp,(float)(dragY-y)));
    if(carryProp(o)||o->type==GROUND){
        // Intersect the cursor ray with the horizontal plane at the grab point.
        Vec ray=add(dragHit,delta);
        if(dragHit.z*dragHit.z>.0004f){
            if(ray.z*dragHit.z<=.1f*dragHit.z*dragHit.z)return;
            delta=sub(mul(ray,dragHit.z/ray.z),dragHit);
        }
        delta.z=0;
    }
    a.position=add(a.position,delta);
    if(o->count){
        if(setKey(o->keys,&o->count,app.frame,a,app.hold)<0)tell(L"已达到关键帧上限。");
    }else o->base=a;
    if(!validObject(o))*o=before.obj[app.selected];
    invalidate();
}
static void finishDrag(void){
    if(app.drag==2)changed();
    app.drag=0;
}
static LRESULT CALLBACK procedure(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp){
    int x=(short)LOWORD(lp),y=(short)HIWORD(lp);
    switch(msg){
        case WM_GETMINMAXINFO:{
            MINMAXINFO *m=(MINMAXINFO *)lp;
            m->ptMinTrackSize.x=1040;m->ptMinTrackSize.y=675;return 0;
        }
        case WM_SIZE:
            if(wp!=SIZE_MINIMIZED){
                app.w=LOWORD(lp);app.h=HIWORD(lp);
                if(app.studying)app.renderNeeded=1;
                InvalidateRect(hwnd,NULL,FALSE);
            }
            return 0;
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:{
            PAINTSTRUCT ps;HDC dc=BeginPaint(hwnd,&ps);
            if(app.w&&app.h){
                paint();BitBlt(dc,0,0,app.w,app.h,app.dc,0,0,SRCCOPY);
            }
            EndPaint(hwnd,&ps);return 0;
        }
        case WM_TIMER:
            if(modal||app.drag)return 0;
            if(wp==2){
                if(*recovery&&pendingRecovery){
                    if(storeBook(recovery))pendingRecovery=FALSE;
                    else tell(L"自动恢复文件写入失败，请手动保存。");
                }
            }else if(app.mode)exportStep();
            else if(app.playing){
                int i=app.startFrame+(int)((ticks()-app.started)*(U32)app.project.fps/1000);
                if(i>=app.project.frames)app.playing=0;
                if(i!=app.frame)seekTo(i);
            }else if(!app.quality&&!app.renderNeeded&&app.refineAt&&ticks()>=app.refineAt){
                app.renderNeeded=2;
                InvalidateRect(hwnd,NULL,FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN:{
            int id=hitAt(x,y);
            if(id==STUDY_AREA&&app.studying){
                app.turnX=x;app.turnY=y;app.drag=3;SetCapture(hwnd);return 0;
            }
            if(id==SEEK){SetCapture(hwnd);app.drag=1;}
            BOOL wasPicking=app.walkPick;
            action(id,x,y);
            if(id==VIEWPORT&&!wasPicking)beginDrag(x,y);
            return 0;
        }
        case WM_LBUTTONUP:
            if(app.drag==3&&app.studying)action(STUDY_AREA,x,y);
            finishDrag();ReleaseCapture();return 0;
        case WM_CAPTURECHANGED:finishDrag();return 0;
        case WM_MOUSEMOVE:{
            if(app.drag>=3&&app.studying){
                int dx=x-app.turnX,dy=y-app.turnY;
                if(app.drag==3&&dx*dx+dy*dy<16)return 0;
                app.drag=4;app.turnX=x;app.turnY=y;
                app.body.yaw+=.48f*dx;
                app.body.pitch=clamp(app.body.pitch+.36f*dy,-78,78);
                invalidate();return 0;
            }
            int id=hitAt(x,y);
            if(app.drag==1)action(SEEK,x,y);
            if(app.drag==2)moveDrag(x,y);
            if(id!=app.hover){app.hover=id;InvalidateRect(hwnd,NULL,FALSE);}
            return 0;
        }
        case WM_MOUSEWHEEL:
            if(app.studying)action((short)HIWORD(wp)>0?STUDY_IN:STUDY_OUT,0,0);
            else action((short)HIWORD(wp)>0?LESS+FOV:MORE+FOV,0,0);
            return 0;
        case WM_KEYUP:
            if(wp==VK_SHIFT||wp==VK_CONTROL)InvalidateRect(hwnd,NULL,FALSE);
            return 0;
        case WM_KEYDOWN:{
            if(modal)return 0;
            if(wp==VK_SHIFT||wp==VK_CONTROL){if(!(lp&(1L<<30)))InvalidateRect(hwnd,NULL,FALSE);return 0;}
            BOOL control=(GetKeyState(VK_CONTROL)&0x8000)!=0;
            if(!(lp&(1L<<30))||(!control&&(wp==VK_LEFT||wp==VK_RIGHT)))action(shortcut(wp,control),0,0);
            return 0;
        }
        case WM_CLOSE:
            if(modal)return 0;
            finishDrag();modal=1;
            if(!app.mode||MessageBoxW(hwnd,L"停止当前导出并退出？",L"导出",MB_YESNO)==IDYES){
                if(canLeave()){
                    if(app.mode==VIDEO||app.mode==SEGMENTS)pauseMovie(&video);
                    clearRecovery();DestroyWindow(hwnd);
                }
            }
            modal=0;return 0;
        case WM_DESTROY:PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
int studio(void){
    SetProcessDPIAware();
    HINSTANCE instance=GetModuleHandleW(NULL);
    WNDCLASSW wc={0};
    wc.lpfnWndProc=procedure;wc.hInstance=instance;wc.lpszClassName=L"EH.Studio.Native";
    wc.hCursor=LoadCursorW(NULL,IDC_ARROW);
    if(!RegisterClassW(&wc))return 2;
    initEditor(TRUE);
    WCHAR folder[MAX_PATH];
    HANDLE lock=NULL;
    if(privateFolder(folder)){
        WCHAR path[MAX_PATH];wsprintfW(path,L"%s\\editor.lock",folder);
        lock=CreateFileW(path,GENERIC_WRITE,0,NULL,OPEN_ALWAYS,0,NULL);
        if(lock!=INVALID_HANDLE_VALUE){
            wsprintfW(recovery,L"%s\\recovery.ehp",folder);
            if(GetFileAttributesW(recovery)!=INVALID_FILE_ATTRIBUTES&&
                MessageBoxW(NULL,L"检测到上次中断的编辑。恢复工程？",L"电子好莱坞",MB_YESNO)==IDYES&&
                restoreBook(recovery)){resetEditor();app.dirty=1;}
        }
    }
    app.window=CreateWindowW(wc.lpszClassName,L"电子好莱坞    /    Electronic Hollywood",
        WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,1280,760,NULL,NULL,instance,NULL);
    if(!app.window)return 3;
    ULONGLONG installedKiB=0;
    if(GetPhysicallyInstalledSystemMemory(&installedKiB)&&installedKiB<16ULL*1024*1024)
        tell(L"最低支持 16 GB 安装内存。系统报告的安装容量偏低，请及时保存。");
    if(!*recovery)tell(L"此窗口自动恢复不可用，请及时手动保存。");
    ShowWindow(app.window,SW_MAXIMIZE);UpdateWindow(app.window);
    SetTimer(app.window,1,12,NULL);SetTimer(app.window,2,10000,NULL);
    MSG msg;
    while(GetMessageW(&msg,NULL,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    disposeUI();
    if(lock&&lock!=INVALID_HANDLE_VALUE)CloseHandle(lock);
    return 0;
}
// Click actual hit targets so an obscured control fails the UI check.
static BOOL clickControl(HWND w,int id){
    for(int i=0;i<app.hitCount;i++)if(app.hits[i].id==id){
        RECT r=app.hits[i].rect;
        int x=(r.left+r.right)/2,y=(r.top+r.bottom)/2;
        if(hitAt(x,y)!=id)return FALSE;
        SendMessageW(w,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));
        SendMessageW(w,WM_LBUTTONUP,0,MAKELPARAM(x,y));
        return TRUE;
    }
    return FALSE;
}
static BOOL localLiftTest(HWND w){
    Project *p=&app.project;
    setup(p,1);resetEditor();
    p->fps=25;p->frames=p->night=p->fog=300;
    dispatch(CHOOSE,0,0);
    U32 initial=digest(p,sizeof *p);
    dispatch(LOCAL_CUP,0,0);dispatch(CARRY_SET,0,0);dispatch(LOCAL_HAUL,0,0);
    if(app.history||initial!=digest(p,sizeof *p))return FALSE;
    dispatch(CHOOSE+1,0,0);
    p->prior[1].seat=SEAT_BASE;p->prior[1].cushion=.465f;
    U32 seated=digest(p,sizeof *p);
    dispatch(LOCAL_BOTTLE,0,0);dispatch(CARRY_SET,0,0);dispatch(LOCAL_HAUL,0,0);
    if(app.history||seated!=digest(p,sizeof *p))return FALSE;
    p->prior[1]=(Continuity){0};
    app.w=1040;app.h=675;paint();
    U32 tracks=digest(p->obj,sizeof p->obj),saved=initial;
    for(int i=0;i<3;i++){
        int start=11+i*5*p->fps,end=start+5*p->fps;
        seekTo(start);
        int id=shortcut('1'+i,TRUE);
        if(shortcut('1'+i,FALSE)||id!=LOCAL_CUP+i||!clickControl(w,id))return FALSE;
        const Beat *b=&p->drama.beats[i];
        if(p->drama.count!=i+1||b->action!=LIFT_CUP+i||b->actor!=p->obj[1].id||
           b->first!=start||b->last!=end-1||p->frames!=maxI(300,end)||app.frame!=start||
           p->cut!=48||p->night<p->frames||p->fog<p->frames||tracks!=digest(p->obj,sizeof p->obj))return FALSE;
        U32 added=digest(p,sizeof *p);
        dispatch(id,0,0); // An overlap must not replace a beat or consume an undo.
        if(app.history!=i+1||added!=digest(p,sizeof *p))return FALSE;
        dispatch(UNDO,0,0);
        if(saved!=digest(p,sizeof *p))return FALSE;
        dispatch(REDO,0,0);
        if(added!=digest(p,sizeof *p))return FALSE;
        saved=added;
    }
    changeDuration(p,60*p->fps);seekTo(55*p->fps+1);
    saved=digest(p,sizeof *p);
    dispatch(LOCAL_CRATE,0,0);
    if(app.history!=3||saved!=digest(p,sizeof *p))return FALSE;
    logLine(L"Local lift controls, five-second beats, overlap, seating, trim and undo PASS\r\n");
    return TRUE;
}
static BOOL localHaulTest(HWND w){
    Project *p=&app.project;
    setup(p,0);insertObject(p,ACTOR,vec(0,0,0));resetEditor();
    app.w=1024;app.h=636;paint(); // Client area inside the minimum window frame.
    U32 initial=digest(p,sizeof *p);
    dispatch(LOCAL_HAUL,0,0);
    if(app.history||initial!=digest(p,sizeof *p)||shortcut('4',FALSE)||shortcut('5',FALSE)||
       shortcut('4',TRUE)!=CARRY_SET||shortcut('5',TRUE)!=LOCAL_HAUL||!clickControl(w,CARRY_SET))return FALSE;
    if(p->count!=4||app.selected||p->drama.count||app.history!=1)return FALSE;
    U32 placed=digest(p,sizeof *p);
    dispatch(UNDO,0,0);
    if(initial!=digest(p,sizeof *p))return FALSE;
    dispatch(REDO,0,0);
    if(placed!=digest(p,sizeof *p))return FALSE;
    int box=-1;
    for(int i=1;i<4;i++){
        dispatch(CHOOSE+i,0,0);
        if(!carryProp(selected()))return FALSE;
        if(selected()->type==CARGO)box=i;
        dispatch(KEY_ADD,0,0);dispatch(MORE+SCALE_X,0,0);
        if(app.history!=1||placed!=digest(p,sizeof *p))return FALSE;
        dispatch(MORE+POS_X,0,0);
        if(app.history!=2)return FALSE;
        dispatch(UNDO,0,0);
    }
    if(box<0||p->obj[box].base.pose!=14)return FALSE;
    dispatch(CHOOSE+box,0,0);paint();
    if(!clickControl(w,HANDLE_WET)||!p->obj[box].appearance)return FALSE;
    dispatch(UNDO,0,0);paint();
    if(!clickControl(w,MORE+CARGO_MASS)||p->obj[box].base.pose<=14)return FALSE;
    dispatch(UNDO,0,0);
    if(placed!=digest(p,sizeof *p))return FALSE;
    dispatch(CHOOSE,0,0);paint();
    if(!clickControl(w,LOCAL_HAUL)||app.history!=2||p->drama.count!=1||
       p->drama.beats[0].action!=HAUL||p->routes[0].carry.mass!=14||
       p->routes[0].carry.capacity<14)return FALSE;
    U32 recorded=digest(p,sizeof *p);
    dispatch(LOCAL_HAUL,0,0);dispatch(MORE+SCALE_Z,0,0);dispatch(FPS,0,0);
    for(int i=1;i<4;i++){
        dispatch(CHOOSE+i,0,0);
        if(!usesCargo(p,selected()->id))return FALSE;
        dispatch(MORE+POS_X,0,0);dispatch(LESS+ANGLE,0,0);
        dispatch(MORE+CARGO_MASS,0,0);dispatch(HANDLE_WET,0,0);dispatch(REMOVE,0,0);
    }
    if(app.history!=2||recorded!=digest(p,sizeof *p))return FALSE;
    dispatch(UNDO,0,0);
    if(placed!=digest(p,sizeof *p))return FALSE;
    dispatch(REDO,0,0);
    if(recorded!=digest(p,sizeof *p))return FALSE;
    dispatch(UNDO,0,0);dispatch(CHOOSE+box,0,0);
    for(int i=0;i<3;i++)adjust(CARGO_MASS,1);
    dispatch(CHOOSE,0,0);dispatch(LOCAL_HAUL,0,0);
    if(p->drama.count!=1||p->routes[0].carry.mass!=40||p->routes[0].carry.capacity>=40)return FALSE;
    setup(p,0);insertObject(p,ACTOR,vec(-1,0,0));p->obj[0].appearance=0;
    if(!addCarrySet(p,0,0))return FALSE;
    p->obj[3].base.pose=20;p->obj[3].appearance=1;
    int viewer=insertObject(p,ACTOR,vec(2,-1,0));p->obj[viewer].base.angle=65;
    resetEditor();dispatch(CHOOSE,0,0);dispatch(LOCAL_HAUL,0,0);
    if(!dropped(p->routes)||shortcut('6',TRUE)!=LOCAL_WITNESS)return FALSE;
    dispatch(CHOOSE+viewer,0,0);paint();
    if(!clickControl(w,LOCAL_WITNESS)||p->drama.count!=2||p->drama.beats[1].action!=APPROACH)return FALSE;
    if(shortcut('7',TRUE)!=LOCAL_TEAM||shortcut('8',TRUE)!=LOCAL_YIELD)return FALSE;
    if(selectedLift(shortcut('7',TRUE),TRUE)!=TEAM_CAUTIOUS||
       selectedLift(shortcut('8',TRUE),TRUE)!=TEAM_INDEPENDENT)return FALSE;
    dispatch(CHOOSE,0,0);paint();
    if(!clickControl(w,LOCAL_TEAM)||p->drama.count!=5||!validProject(p)||p->routes[4].team.strategy!=TEAM_NORMAL)return FALSE;
    dispatch(UNDO,0,0);paint();
    if(p->drama.count!=2||!clickControl(w,LOCAL_YIELD)||p->drama.count!=5||p->routes[4].team.strategy!=TEAM_YIELD)return FALSE;
    dispatch(UNDO,0,0);
    if(p->drama.count!=2)return FALSE;
    logLine(L"Team lift, partner load loss and atomic undo PASS\r\n");
    dispatch(UNDO,0,0);
    if(p->drama.count!=1||!validProject(p))return FALSE;
    logLine(L"Carry set, mass, haul, overload, locked props and undo/redo PASS\r\n");
    setup(p,0);resetEditor();dispatch(ADD+GROUND,0,0);paint();
    if(!clickControl(w,HANDLE_WET)||!p->obj[0].appearance)return FALSE;
    dispatch(UNDO,0,0);if(p->obj[0].appearance)return FALSE;
    logLine(L"Wet ground material control and undo PASS\r\n");
    setup(p,0);insertObject(p,ACTOR,vec(0,0,0));resetEditor();dispatch(CHOOSE,0,0);
    dispatch(shortcut(VK_F3,FALSE),0,0);paint();
    if(!app.dropMenu||shortcut(VK_RIGHT,TRUE)!=DROP_OTHER)return FALSE;
    U32 idle=digest(p,sizeof *p);
    if(!clickControl(w,DROP_LATERAL)||p->drama.count!=1||!validProject(p)||p->routes[0].drop.direction!=DROP_LEFT)return FALSE;
    dispatch(UNDO,0,0);
    if(digest(p,sizeof *p)!=idle)return FALSE;
    dispatch(REDO,0,0);
    if(p->drama.count!=1||p->drama.beats[0].action!=TUMBLE||!p->routes[0].drop.rise)return FALSE;
    dispatch(UNDO,0,0);paint();
    if(shortcut('R',TRUE)!=DROP_ENDING||!clickControl(w,DROP_ENDING)||!app.holdDrop)return FALSE;
    if(!clickControl(w,DROP_FORWARD)||p->routes[0].drop.rise||p->drama.beats[0].last!=3*p->fps)return FALSE;
    dispatch(UNDO,0,0);dispatch(DROP_MENU,0,0);
    logLine(L"Free fall panel, direction keys and undo/redo PASS\r\n");
    paint();
    if(shortcut(VK_F4,FALSE)!=BALANCE_MENU||!clickControl(w,BALANCE_MENU))return FALSE;
    paint();
    if(app.dropMenu!=BALANCE_MENU||!clickControl(w,DROP_OTHER))return FALSE;
    if(p->drama.count!=1||p->drama.beats[0].action!=STEADY_SELF||!validProject(p))return FALSE;
    dispatch(UNDO,0,0);if(digest(p,sizeof *p)!=idle)return FALSE;
    dispatch(REDO,0,0);if(!validProject(p)||p->routes[0].drop.direction!=DROP_RIGHT)return FALSE;
    dispatch(UNDO,0,0);dispatch(BALANCE_MENU,0,0);
    logLine(L"Forward balance menu and undo/redo PASS\r\n");
    paint();
    if(shortcut(VK_F5,FALSE)!=WALK_POINT||!clickControl(w,WALK_POINT)||!app.walkPick)return FALSE;
    dispatch(shortcut(VK_ESCAPE,FALSE),0,0);
    if(app.walkPick||digest(p,sizeof *p)!=idle)return FALSE;
    dispatch(WALK_POINT,0,0);
    Surface *screen=&app.viewport;
    Vec targetPoint=sub(vec(0,2.1f,0),screen->eye);
    float scale=screen->focal/dot(screen->forward,targetPoint);
    int x=(int)(screen->w*.5f+scale*dot(targetPoint,screen->right));
    int y=(int)(screen->h*.5f-scale*dot(targetPoint,screen->up));
    RECT area=app.area;
    dispatch(VIEWPORT,area.left+x*(area.right-area.left)/screen->w,area.top+y*(area.bottom-area.top)/screen->h);
    if(app.walkPick||p->drama.count!=1||p->drama.beats->action!=WALK_TO||!validProject(p))return FALSE;
    dispatch(UNDO,0,0);if(digest(p,sizeof *p)!=idle)return FALSE;
    dispatch(REDO,0,0);if(!validProject(p)||p->drama.count!=1)return FALSE;
    logLine(L"Walking point picker, cancel, ground projection and undo/redo PASS\r\n");
    U32 straight=digest(p,sizeof *p);
    seekTo(p->fps);dispatch(BALANCE_MENU,0,0);paint();
    dispatch(PLAY,0,0);dispatch(shortcut(VK_RIGHT,TRUE),0,0);
    if(!app.playing||p->drama.count!=1||!p->routes->walk.pushes[0].level||!validProject(p))return FALSE;
    dispatch(UNDO,0,0);if(digest(p,sizeof *p)!=straight)return FALSE;
    dispatch(REDO,0,0);if(!validProject(p)||p->routes->walk.pushes[0].direction!=DROP_RIGHT)return FALSE;
    dispatch(UNDO,0,0);dispatch(BALANCE_MENU,0,0);
    logLine(L"Mobile F4 force, playback, undo and redo PASS\r\n");
    int previousEffort=app.effort,hold=app.holdDrop;
    dispatch(DROP_MENU,0,0);app.effort=3;app.holdDrop=0;
    dispatch(shortcut(VK_RIGHT,TRUE),0,0);
    if(p->drama.count!=2||!p->routes->walk.interrupted||!p->routes[1].drop.rise||!validProject(p))return FALSE;
    dispatch(UNDO,0,0);if(digest(p,sizeof *p)!=straight)return FALSE;
    dispatch(REDO,0,0);if(!validProject(p)||p->drama.count!=2)return FALSE;
    dispatch(UNDO,0,0);dispatch(DROP_MENU,0,0);
    app.effort=previousEffort;app.holdDrop=hold;
    logLine(L"Moving F3 fall and rise, single undo and redo PASS\r\n");
    seekTo(5);paint();
    if(shortcut(VK_F6,FALSE)!=WALK_REDIRECT||!clickControl(w,WALK_REDIRECT)||app.walkPick!=2)return FALSE;
    dispatch(STOP_JOB,0,0);
    if(app.walkPick||digest(p,sizeof *p)!=straight)return FALSE;
    dispatch(PLAY,0,0);dispatch(WALK_REDIRECT,0,0);
    if(!app.playing||app.walkPick!=2)return FALSE;
    targetPoint=sub(vec(1.2f,3.3f,0),screen->eye);
    scale=screen->focal/dot(screen->forward,targetPoint);
    x=(int)(screen->w*.5f+scale*dot(targetPoint,screen->right));
    y=(int)(screen->h*.5f-scale*dot(targetPoint,screen->up));
    dispatch(VIEWPORT,area.left+x*(area.right-area.left)/screen->w,area.top+y*(area.bottom-area.top)/screen->h);
    if(!app.playing||app.walkPick||p->drama.count!=1||p->drama.beats->to.position.x<1||!validProject(p))return FALSE;
    U32 turned=digest(p,sizeof *p);
    dispatch(UNDO,0,0);if(digest(p,sizeof *p)!=straight)return FALSE;
    dispatch(REDO,0,0);if(digest(p,sizeof *p)!=turned)return FALSE;
    logLine(L"Replan F6 while playing, cancel, seamless redirect and undo/redo PASS\r\n");
    dispatch(UNDO,0,0);seekTo(5);paint();
    if(shortcut(VK_F7,FALSE)!=WALK_EXTEND||!clickControl(w,WALK_EXTEND)||app.walkPick!=3)return FALSE;
    dispatch(STOP_JOB,0,0);
    if(app.walkPick||digest(p,sizeof *p)!=straight)return FALSE;
    targetPoint=sub(vec(.18f,3.3f,0),screen->eye);
    scale=screen->focal/dot(screen->forward,targetPoint);
    x=(int)(screen->w*.5f+scale*dot(targetPoint,screen->right));
    y=(int)(screen->h*.5f-scale*dot(targetPoint,screen->up));
    dispatch(WALK_EXTEND,0,0);
    dispatch(VIEWPORT,area.left+x*(area.right-area.left)/screen->w,area.top+y*(area.bottom-area.top)/screen->h);
    if(app.walkPick||p->drama.count!=1||p->drama.beats->to.position.y<3||!validProject(p))return FALSE;
    dispatch(UNDO,0,0);if(digest(p,sizeof *p)!=straight)return FALSE;
    logLine(L"Continuous F7 waypoint picking, cancel and joint undo PASS\r\n");
    setup(p,0);insertObject(p,ACTOR,vec(0,0,0));
    if(!planWalk(p,0,0,vec(0,3.8f,0),0)||insertObject(p,ACTOR,vec(-2.1f,2.6f,0))!=1)return FALSE;
    Object *pedestrian=p->obj+1;
    pedestrian->walk=0;pedestrian->base.angle=-90;
    Pose finish={vec(2.1f,2.6f,0),-90};
    if(setKey(pedestrian->keys,&pedestrian->count,0,pedestrian->base,0)<0||
       setKey(pedestrian->keys,&pedestrian->count,p->drama.beats->last,finish,0)<0||!validProject(p))return FALSE;
    resetEditor();seekTo(p->fps/2);dispatch(CHOOSE,0,0);
    U32 emptyStreet=digest(p,sizeof *p);
    dispatch(WALK,0,0);if(digest(p,sizeof *p)!=emptyStreet)return FALSE;
    dispatch(CHOOSE+1,0,0);paint();
    if(!clickControl(w,WALK)||!pedestrian->walk||firstPause(&p->routes->walk)<0||!validProject(p))return FALSE;
    U32 yielding=digest(p,sizeof *p);
    dispatch(UNDO,0,0);if(digest(p,sizeof *p)!=emptyStreet)return FALSE;
    dispatch(REDO,0,0);if(digest(p,sizeof *p)!=yielding)return FALSE;
    logLine(L"Replan after enabling a keyed pedestrian, protected lead and joint undo/redo PASS\r\n");
    setup(p,0);insertObject(p,ACTOR,vec(0,0,0));insertObject(p,ACTOR,vec(0,1.5f,0));
    resetEditor();dispatch(CHOOSE,0,0);paint();
    if(shortcut('9',TRUE)!=LOCAL_BRACE||shortcut('0',TRUE)!=LOCAL_RECOVER)return FALSE;
    U32 start=digest(p,sizeof *p);
    if(shortcut('T',TRUE)!=LOCAL_EFFORT)return FALSE;
    dispatch(LOCAL_EFFORT,0,0);
    if(app.effort!=3||digest(p,sizeof *p)!=start)return FALSE;
    for(int i=0;i<5;i++){
        int id=shortcut("ULIHB"[i],TRUE);
        if(id!=(i<3?LOCAL_PUSH+i:LOCAL_SURPRISE+i-3))return FALSE;
        dispatch(id,0,0);
        if(p->drama.count!=3||!validProject(p)||p->routes[2].brace.event!=PARTNER_PUSH+i)return FALSE;
        if(p->routes[2].brace.level!=(i<3?3:0))return FALSE;
        dispatch(UNDO,0,0);
        if(digest(p,sizeof *p)!=start)return FALSE;
    }
    if(!clickControl(w,LOCAL_BRACE)||p->drama.count!=3||!p->routes[2].brace.assist)return FALSE;
    dispatch(UNDO,0,0);paint();
    if(digest(p,sizeof *p)!=start||!clickControl(w,LOCAL_RECOVER)||p->drama.count!=3||p->routes[2].brace.assist)return FALSE;
    dispatch(UNDO,0,0);dispatch(REDO,0,0);
    if(p->drama.count!=3||!validProject(p))return FALSE;
    logLine(L"Brace comparison controls and atomic undo/redo PASS\r\n");
    setup(p,0);insertObject(p,ACTOR,vec(-1,0,0));p->obj[0].appearance=0;
    if(!addCarrySet(p,0,0))return FALSE;
    p->obj[3].base.pose=20;
    insertObject(p,ACTOR,vec(0,-.94f,0));
    resetEditor();dispatch(CHOOSE,0,0);paint();start=digest(p,sizeof *p);
    if(shortcut('G',TRUE)!=LOCAL_SKID||shortcut('J',TRUE)!=LOCAL_ALONE)return FALSE;
    if(!clickControl(w,LOCAL_SKID)||p->drama.count!=1||p->routes[0].cushion!=SKID_HELD||
       !haulActor(p,p->obj+4))return FALSE;
    dispatch(UNDO,0,0);paint();
    if(digest(p,sizeof *p)!=start||!clickControl(w,LOCAL_ALONE)||p->drama.count!=1||
       p->routes[0].cushion!=SKID_LOST)return FALSE;
    dispatch(UNDO,0,0);dispatch(REDO,0,0);
    if(p->drama.count!=1||!validProject(p))return FALSE;
    logLine(L"Skid spotter and solo controls, undo and redo PASS\r\n");
    return TRUE;
}
BOOL drawTest(const WCHAR *path){
    initEditor(FALSE);app.w=1366;app.h=705;paint();GdiFlush();
    if(app.viewport.w!=1280||!bitmap(path,app.w,app.h,app.image))return FALSE;
    dispatch(APPEARANCE,0,0);
    if(!app.project.obj[1].appearance)return FALSE;
    dispatch(UNDO,0,0);
    if(app.project.obj[1].appearance)return FALSE;
    U32 original=digest(&app.project,sizeof app.project);
    dispatch(ADD+BOX,0,0);dispatch(MORE+POS_X,0,0);dispatch(UNDO,0,0);dispatch(UNDO,0,0);
    if(original!=digest(&app.project,sizeof app.project))return FALSE;
    dispatch(SEEK,app.track.right,0);
    if(app.frame!=119||activeCam()!=1)return FALSE;
    dispatch(CHOOSE+1,0,0);dispatch(REMOVE,0,0);paint();
    if(!app.viewport.missing)return FALSE;
    dispatch(UNDO,0,0);dispatch(CAM_A,0,0);dispatch(KEY_ADD,0,0);
    if(app.project.cam[0].count!=1)return FALSE;
    dispatch(SHOT_COPY,0,0);
    if(app.book.count!=2||app.book.current!=1)return FALSE;
    dispatch(ADD+COLUMN,0,0);
    dispatch(EPISODE_NEW,0,0);
    if(app.book.episode[2]!=2||app.project.count||!storeBook(L"Series.ehp"))return FALSE;
    initBook();
    if(!restoreBook(L"Series.ehp")||app.book.shots[1].count!=4||app.book.shots[0].count!=3)return FALSE;
    switchShot(SHOT_SELECT);
    if(app.project.count!=3||app.frame!=0)return FALSE;
    if(!shareBook(L"Public.ehp",&app.book))return FALSE;
    app.book.shots[1].obj[1].privateOnly=1;
    if(shareBook(L"Restricted.ehp",&app.book))return FALSE;
    // Exercise the real window procedure, including Win32 input routing, without showing a GUI.
    HINSTANCE inst=GetModuleHandleW(NULL);
    WNDCLASSW wc={0};wc.hInstance=inst;wc.lpfnWndProc=procedure;wc.lpszClassName=L"EH.Smoke";
    if(!RegisterClassW(&wc))return FALSE;
    HWND w=CreateWindowW(wc.lpszClassName,L"Smoke",WS_OVERLAPPEDWINDOW,0,0,1366,740,NULL,NULL,inst,NULL);
    if(!w)return FALSE;
    app.window=w;
    if(!castControlTest(w)||shortcut('A',FALSE)!=AI_CAST||hitAt(450,78)!=AI_CAST)return FALSE;
    U32 saved=digest(&app.project,sizeof app.project);
    int past=app.history,ahead=app.future,edited=app.dirty;
    SendMessageW(w,WM_KEYDOWN,VK_F2,0);
    if(!app.studying||!app.body.follow)return FALSE;
    paint();GdiFlush();
    if(!bitmap(L"Anatomy.bmp",app.w,app.h,app.image))return FALSE;
    if(!clickControl(w,STUDY_REST)||app.body.follow||!app.renderNeeded)return FALSE;
    dispatch(STUDY_IN,0,0);dispatch(STUDY_SIDE,0,0);
    if(!clickControl(w,STUDY_FOLLOW)||!app.body.follow)return FALSE;
    SendMessageW(w,WM_KEYDOWN,'F',0);
    if(app.body.follow||app.body.zoom<=1||app.body.yaw!=90)return FALSE;
    dispatch(STUDY_RESET,0,0);dispatch(STUDY_OPEN,0,0);dispatch(STUDY_CLOSE,0,0);
    dispatch(UNDO,0,0);dispatch(REDO,0,0);
    if(app.body.follow||app.body.zoom!=1||app.body.yaw||app.body.explode)return FALSE;
    dispatch(STUDY_ALL,0,0);
    if(!app.body.follow)return FALSE;
    for(int n=0;n<4;n++)dispatch(STUDY_OPEN,0,0);
    paint();GdiFlush();
    if(!bitmap(L"Assembly.bmp",app.w,app.h,app.image))return FALSE;
    dispatch(STUDY_CLOSE,0,0);dispatch(STUDY_BONES,0,0);paint();GdiFlush();
    if(!bitmap(L"Bones.bmp",app.w,app.h,app.image))return FALSE;
    dispatch(STUDY_MUSCLE,0,0);paint();GdiFlush();
    if(!bitmap(L"Muscles.bmp",app.w,app.h,app.image))return FALSE;
    dispatch(STUDY_CHOOSE+HEART,0,0);paint();GdiFlush();
    if(!bitmap(L"Heart.bmp",app.w,app.h,app.image))return FALSE;
    SendMessageW(w,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(420,210));
    SendMessageW(w,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(490,250));
    SendMessageW(w,WM_LBUTTONUP,0,MAKELPARAM(490,250));
    if(!app.body.yaw||!app.body.pitch||app.body.selected!=HEART)return FALSE;
    dispatch(STUDY_REST,0,0);dispatch(STUDY_BACK,0,0);
    if(app.body.visible!=MUSCLE_MASK||app.body.explode||app.body.follow)return FALSE;
    dispatch(STUDY_FACE,0,0);
    for(int n=0;n<4;n++)dispatch(STUDY_OPEN,0,0);
    paint();GdiFlush();
    if(app.body.visible!=FACE_MASK||!bitmap(L"FaceLayers.bmp",app.w,app.h,app.image))return FALSE;
    SendMessageW(w,WM_KEYDOWN,'F',0);
    if(app.body.follow)return FALSE;
    dispatch(STUDY_CHOOSE+CHEEK_FAT,0,0);dispatch(STUDY_FOLLOW,0,0);dispatch(STUDY_BACK,0,0);
    if(app.body.visible!=FACE_MASK||app.body.follow)return FALSE;
    dispatch(STUDY_BONES,0,0);
    if(!app.body.follow)return FALSE;
    SendMessageW(w,WM_KEYDOWN,VK_ESCAPE,0);
    if(app.studying||saved!=digest(&app.project,sizeof app.project)||
       app.history!=past||app.future!=ahead||app.dirty!=edited)return FALSE;
    logLine(L"Inspector follow and rest controls, facial isolation and undo isolation PASS\r\n");
    logLine(L"Inspector layers, orbit, explode, restore and project isolation PASS\r\n");
    SendMessageW(w,WM_KEYDOWN,VK_RIGHT,0);
    if(app.frame!=1)return FALSE;
    SendMessageW(w,WM_KEYDOWN,VK_HOME,0);
    paint();
    if(hitAt(214,78)!=AUTO_CAM||hitAt(30,118)!=CHOOSE)return FALSE;
    app.refineAt=1;SendMessageW(w,WM_TIMER,1,0);
    paint();
    if(app.viewport.w!=1280||app.refineAt)return FALSE;
    SendMessageW(w,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(30,118));
    if(app.selected!=0)return FALSE;
    dispatch(CAM_B,0,0);dispatch(END_FRAME,0,0);paint();GdiFlush();
    if(!bitmap(L"Follow.bmp",app.w,app.h,app.image))return FALSE;
    app.project.frames=121;
    lstrcpyW(app.output,L"Long.avi");
    app.done=0;
    if(!segmentDirectory()||video.frames!=120)return FALSE;
    // A changed shot must never inherit the former segment directory.
    pauseMovie(&video);
    lstrcpyW(app.output,L"Long.avi");app.project.frames=122;
    if(segmentDirectory())return FALSE;
    if(!loadProject(L"Harbor-AI.ehp",&app.project))return FALSE;
    resetEditor();app.frame=66;app.renderNeeded=2;
    tell(L"排演回放   ·   中文对白和行动已保存在镜头中。按 A 查看角色记忆。");
    paint();GdiFlush();
    if(!bitmap(L"AI-Studio.bmp",app.w,app.h,app.image))return FALSE;
    initBook();
    if(!loadProject(L"Cafe.ehp",&app.project))return FALSE;
    resetEditor();app.frame=110;app.renderNeeded=2;
    tell(L"咖啡馆排演   ·   点击镜头菜单中的「接续排演」保留角色站位和个人记忆。");
    paint();GdiFlush();
    if(hitAt(559,76)!=ADD+CHAIR||!bitmap(L"Cafe-Studio.bmp",app.w,app.h,app.image))return FALSE;
    dispatch(SHOT_CONTINUE,0,0);
    if(app.book.count!=2||app.project.drama.count||seatAt(&app.project,2,0)!=-4)return FALSE;
    if(!storeBook(L"Cafe-series.ehp")||!restoreBook(L"Cafe-series.ehp"))return FALSE;
    if(app.book.shots[0].drama.count!=4||!app.project.prior[1].notes[0])return FALSE;
    dispatch(CHOOSE,0,0);
    float seatX=app.project.obj[1].base.position.x;
    dispatch(MORE+POS_X,0,0);
    if(seatAt(&app.project,2,0)!=-4||app.project.obj[1].base.position.x<=seatX)return FALSE;
    dispatch(UNDO,0,0);
    if(seatAt(&app.project,2,0)!=-4||app.project.obj[1].base.position.x!=seatX)return FALSE;
    dispatch(ADD+CHAIR,0,0);
    if(!selected()||selected()->type!=CHAIR||!localLiftTest(w)||!localHaulTest(w))return FALSE;
    DestroyWindow(w);disposeUI();return TRUE;
}
