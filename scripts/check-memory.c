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
    int movement=argc==2&&!strcmp(argv[1],"--movement");
    if(argc>1&&!movement){
        fprintf(stderr,"Usage: check-memory.exe [--movement]\n");
        return 2;
    }
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits={0};
    STARTUPINFOW startup={0};
    PROCESS_INFORMATION child={0};
    WCHAR fit[]=L"ElectronicHollywood.exe --fit";
    WCHAR take[]=L"ElectronicHollywood.exe --movement";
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
    if(!CreateProcessW(L".\\ElectronicHollywood.exe",movement?take:fit,NULL,NULL,TRUE,0,NULL,NULL,&startup,&child))
        return failed("CreateProcess");
    CloseHandle(child.hThread);
    if(WaitForSingleObject(child.hProcess,INFINITE)!=WAIT_OBJECT_0||
       !GetExitCodeProcess(child.hProcess,&status))return failed("Wait for editor");
    CloseHandle(child.hProcess);
    if(!QueryInformationJobObject(job,JobObjectExtendedLimitInformation,&limits,sizeof limits,NULL))
        return failed("QueryInformationJobObject");
    CloseHandle(job);
    printf("%s exit %lu, per-process commit limit %zu bytes, largest process peak %zu bytes\n",
        movement?"movement":"fit",status,limits.ProcessMemoryLimit,limits.PeakProcessMemoryUsed);
    return status||!limits.PeakProcessMemoryUsed||limits.PeakProcessMemoryUsed>limits.ProcessMemoryLimit;
}
