; MS x64 /GS helper. Preserve all registers on the success path.
EXTERN __security_cookie:QWORD
PUBLIC __security_check_cookie
PUBLIC __GSHandlerCheck
PUBLIC __report_rangecheckfailure
.code
__report_rangecheckfailure PROC
    mov ecx, 8
    int 29h
__report_rangecheckfailure ENDP
; No language-level exception recovery in the editor. Fail closed if the OS
; tries to unwind a protected frame rather than returning through unknown data.
__GSHandlerCheck PROC
    mov ecx, 7
    int 29h
__GSHandlerCheck ENDP
__security_check_cookie PROC
    cmp rcx, __security_cookie
    jne failed
    ret
failed:
    mov ecx, 2
    int 29h
__security_check_cookie ENDP
END
