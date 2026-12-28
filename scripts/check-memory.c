// Development-only test. Run beside the editor and the five sample PNGs.
// This is a per-process commit limit, not a physical-memory simulation.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

static int failed(const char *name){
    fprintf(stderr,"%s failed (%lu)\n",name,GetLastError());
    return 1;
}
int main(int argc,char **argv){
    int movingFall=argc==2&&!strcmp(argv[1],"--stumble");
    int autonomy=argc==2&&!strcmp(argv[1],"--autonomy");
    int continuous=argc==2&&!strcmp(argv[1],"--continuous");
    int crossing=argc==2&&!strcmp(argv[1],"--crossing");
    int walk=argc==2&&!strcmp(argv[1],"--walk");
    int forward=argc==2&&!strcmp(argv[1],"--forward");
    int stride=argc==2&&!strcmp(argv[1],"--stride");
    int movement=argc==2&&!strcmp(argv[1],"--movement");
    int reach=argc==2&&!strcmp(argv[1],"--reach");
    int loads=argc==2&&!strcmp(argv[1],"--loads");
    int slip=argc==2&&!strcmp(argv[1],"--slip");
    int skid=argc==2&&!strcmp(argv[1],"--skid");
    int tandem=argc==2&&!strcmp(argv[1],"--tandem");
    int contact=argc==2&&!strcmp(argv[1],"--contact");
    int torque=argc==2&&!strcmp(argv[1],"--torque");
    int muscle=argc==2&&!strcmp(argv[1],"--muscle");
    int recovery=argc==2&&!strcmp(argv[1],"--recovery");
    int tumble=argc==2&&!strcmp(argv[1],"--tumble");
    int rise=argc==2&&!strcmp(argv[1],"--rise");
    int falling=argc==2&&!strcmp(argv[1],"--fall");
    int balance=argc==2&&!strcmp(argv[1],"--balance");
    int protect=argc==2&&!strcmp(argv[1],"--protect");
    int brace=argc==2&&!strcmp(argv[1],"--brace");
    int team=argc==2&&!strcmp(argv[1],"--team");
    int haul=argc==2&&!strcmp(argv[1],"--haul");
    if(argc>1&&!movingFall&&!autonomy&&!continuous&&!crossing&&!walk&&!forward&&!stride&&!movement&&!reach&&!loads&&!haul&&!slip&&!team&&!brace&&!skid&&!tandem&&!protect&&!contact&&!balance&&!torque&&!muscle&&!recovery&&!falling&&!tumble&&!rise){
        fprintf(stderr,"Usage: check-memory.exe [--stumble | --autonomy | --continuous | --crossing | --walk | --forward | --stride | --movement | --reach | --loads | --haul | --slip | --team | --brace | --skid | --tandem | --protect | --contact | --balance | --torque | --muscle | --recovery | --fall | --tumble | --rise]\n");
        return 2;
    }
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits={0};
    STARTUPINFOW startup={0};
    PROCESS_INFORMATION child={0};
    WCHAR fit[]=L"ElectronicHollywood.exe --fit";
    WCHAR take[]=L"ElectronicHollywood.exe --movement";
    WCHAR movingTake[]=L"ElectronicHollywood.exe --stumble";
    WCHAR autonomyTake[]=L"ElectronicHollywood.exe --autonomy";
    WCHAR continuousTake[]=L"ElectronicHollywood.exe --continuous";
    WCHAR crossingTake[]=L"ElectronicHollywood.exe --crossing";
    WCHAR walkTake[]=L"ElectronicHollywood.exe --walk";
    WCHAR forwardTake[]=L"ElectronicHollywood.exe --forward";
    WCHAR strideTake[]=L"ElectronicHollywood.exe --stride";
    WCHAR shoulder[]=L"ElectronicHollywood.exe --reach";
    WCHAR lift[]=L"ElectronicHollywood.exe --loads";
    WCHAR drop[]=L"ElectronicHollywood.exe --slip";
    WCHAR stumble[]=L"ElectronicHollywood.exe --skid";
    WCHAR paired[]=L"ElectronicHollywood.exe --tandem";
    WCHAR passage[]=L"ElectronicHollywood.exe --contact";
    WCHAR rotateActors[]=L"ElectronicHollywood.exe --torque";
    WCHAR pushTrials[]=L"ElectronicHollywood.exe --muscle";
    WCHAR stepTrials[]=L"ElectronicHollywood.exe --recovery";
    WCHAR dropTrials[]=L"ElectronicHollywood.exe --tumble";
    WCHAR standTrials[]=L"ElectronicHollywood.exe --rise";
    WCHAR fallTrials[]=L"ElectronicHollywood.exe --fall";
    WCHAR reaction[]=L"ElectronicHollywood.exe --balance";
    WCHAR guarded[]=L"ElectronicHollywood.exe --protect";
    WCHAR steady[]=L"ElectronicHollywood.exe --brace";
    WCHAR pair[]=L"ElectronicHollywood.exe --team";
    WCHAR moveBox[]=L"ElectronicHollywood.exe --haul";
    DWORD status=1;
    HANDLE job=CreateJobObjectW(NULL,NULL);
    if(!job)return failed("CreateJobObject");
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_PROCESS_MEMORY;
    limits.ProcessMemoryLimit=(SIZE_T)512*1024*1024;
    if(!SetInformationJobObject(job,JobObjectExtendedLimitInformation,&limits,sizeof limits))
        return failed("SetInformationJobObject");
    // Assign this small test runner first. Its child inherits the job
    // from startup, so even the initial allocations are subject to the cap.
    if(!AssignProcessToJobObject(job,GetCurrentProcess()))return failed("AssignProcessToJobObject");
    startup.cb=sizeof startup;
    startup.dwFlags=STARTF_USESHOWWINDOW;
    startup.wShowWindow=SW_HIDE;
    if(!CreateProcessW(L".\\ElectronicHollywood.exe",rise?standTrials:tumble?dropTrials:falling?fallTrials:recovery?stepTrials:muscle?pushTrials:torque?rotateActors:balance?reaction:contact?passage:protect?guarded:tandem?paired:skid?stumble:brace?steady:team?pair:slip?drop:haul?moveBox:loads?lift:reach?shoulder:movingFall?movingTake:autonomy?autonomyTake:continuous?continuousTake:crossing?crossingTake:walk?walkTake:forward?forwardTake:stride?strideTake:movement?take:fit,NULL,NULL,TRUE,0,NULL,NULL,&startup,&child))
        return failed("CreateProcess");
    CloseHandle(child.hThread);
    if(WaitForSingleObject(child.hProcess,INFINITE)!=WAIT_OBJECT_0||
       !GetExitCodeProcess(child.hProcess,&status))return failed("Wait for editor");
    CloseHandle(child.hProcess);
    if(!QueryInformationJobObject(job,JobObjectExtendedLimitInformation,&limits,sizeof limits,NULL))
        return failed("QueryInformationJobObject");
    CloseHandle(job);
    printf("%s exit %lu, per-process commit limit %zu bytes, largest process peak %zu bytes\n",
        rise?"rise":tumble?"tumble":falling?"fall":recovery?"recovery":muscle?"muscle":torque?"torque":balance?"balance":contact?"contact":protect?"protect":tandem?"tandem":skid?"skid":brace?"brace":team?"team":slip?"slip":haul?"haul":loads?"loads":reach?"reach":movingFall?"stumble":autonomy?"autonomy":continuous?"continuous":crossing?"crossing":walk?"walk":forward?"forward":stride?"stride":movement?"movement":"fit",status,limits.ProcessMemoryLimit,limits.PeakProcessMemoryUsed);
    return status||!limits.PeakProcessMemoryUsed||limits.PeakProcessMemoryUsed>limits.ProcessMemoryLimit;
}
