.intel_syntax noprefix
.text
.include "offsets.inc"
/* Use one pose for the world and nameplates only on the same camera,
   simulation instance and tick. The game owns both draws. */
.macro namecheck
 mov r10,[rip+base]
 add r10,PLATE_RETURN
 cmp [rbp+0x238],r10
.endm
install:
 cmp dword ptr [rip+profile],3
 jne done
 mov rcx,[rip+base]
 movabs rax,PLATE_CODE
 cmp [rcx+PLATE_CALL],rax
 jne done
 add rcx,PLATE_DRAW
 movabs rax,0x5441554156415741
 cmp [rcx],rax
 jne done
 lea rdx,[rip+entry]
 lea r8,[rip+original]
 call create
 test eax,eax
 jne done
 mov rcx,[rip+base]
 add rcx,PLATE_DRAW
 mov [rip+target],rcx
 call enable
 test eax,eax
 jne done
 lea rcx,[rip+message]
 mov rax,[rip+logger]
 test rax,rax
 jz done
 call rax
done:
 mov byte ptr [rip+ready],1
 jmp installed
remove_hook:
 mov ebx,ecx
 mov rcx,[rip+target]
 test rcx,rcx
 jz cleanup
 call disable
 test bl,bl
 jz cleanup
 mov rcx,[rip+target]
 call remove
cleanup:
 mov rcx,[rip+targets]
 jmp removed
entry:
 mov rax,[rip+base]
 add rax,PLATE_RETURN
 cmp [rsp],rax
 jne plain
 cmp byte ptr [rip+ready],1
 jne plain
 mov eax,[rip+tls]
 mov r10,gs:[0x58]
 mov r10,[r10+rax*8]
 cmp byte ptr [r10+8],0
 jne plain
 mov r9,r8
 lea r8,[r9-CAMERA_FIELD]
 jmp render
plain:
 jmp [rip+original]
gate:
 cmp rcx,PLATE_RETURN
 je accepted
 mov edx,[rip+caller]
 jmp gate_next
sample:
 mov qword ptr [rsp+0x50],0
 namecheck
 je fresh
 xor eax,eax
 xchg [rip+pending],rax
 cmp rax,r14
 jne fresh
 cmp [rip+sim],rsi
 jne fresh
 mov edx,[rsi+TICK_FIELD]
 cmp [rip+tick],edx
 jne fresh
 lea rdx,[rip+pose]
 lea rcx,[rsp+0xe8]
 call copy56
 jmp checks
fresh:
 jmp normal
save:
 namecheck
 jne checks
 mov [rip+sim],rsi
 mov edx,[rsi+TICK_FIELD]
 mov [rip+tick],edx
 lea rcx,[rip+pose]
 lea rdx,[rsp+0xe8]
 call copy56
 mov rax,r14
 xchg [rip+pending],rax
checks:
 mov dword ptr [rsp+0x4c],-1
 jmp checked
copy56:
 movups xmm0,[rdx]
 movups xmm1,[rdx+16]
 movups xmm2,[rdx+32]
 mov rax,[rdx+48]
 movups [rcx],xmm0
 movups [rcx+16],xmm1
 movups [rcx+32],xmm2
 mov [rcx+48],rax
 ret
adjust:
 movsd xmm0,[rsp+0x110]
 namecheck
 jne world
 mulsd xmm0,[rip+rad]
 cvtsd2ss xmm0,xmm0
 movss [r12+0x2c],xmm0
 mov r14,r12
 jmp draw
dispatch:
 namecheck
 je draw
 mov ecx,[rip+tls]
 jmp world_next
draw:
 mov rcx,rbx
 mov rdx,rdi
 mov r8,r14
 call [rip+original]
 jmp finish
message: .asciz "Multiplayer nameplate camera sync enabled (27345207)."
