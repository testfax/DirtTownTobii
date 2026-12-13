/* Linux x86-64 tests for the actual release assembly. The game is data only.
   Stand-ins for the Windows kernel, original callbacks and legacy resolver
   provide isolated, deterministic branch results. */
.intel_syntax noprefix
.include "profile.s"
.include "sync.s"
.text
.global resolve_test, identity_test, plate_test, pose_test
resolve_test:
    mov rcx,rdi
    mov r8,rsi
    jmp resolve_dec13
legacy_resolver:
    xor eax,eax
    ret
identity_test:
    push rbp
    push r14
    sub rsp,40
    mov r14,rdi
    mov [rip+profile],esi
    jmp identify_ui
compare_bytes:
    xor eax,eax
1:
    mov r9b,[rcx+rax]
    cmp r9b,[rdx+rax]
    jne 2f
    inc rax
    cmp rax,r8
    jb 1b
    xor eax,eax
    ret
2:
    mov eax,1
    ret
store_ui_profile:
    mov eax,ebp
    jmp finish_identity
original_ui_lookup:
    xor eax,eax
finish_identity:
    add rsp,40
    pop r14
    pop rbp
    ret

plate_test:
    sub rsp,40
    mov [rip+base],rdi
    mov [rip+profile],esi
    mov qword ptr [rip+target],0
    mov byte ptr [rip+ready],0
    jmp install
create:
    cmp rdi,[rip+base]
    jne 3f
    lea rax,[rdi+PLATE_DRAW]
    cmp rcx,rax
    jne 3f
    lea rax,[rip+entry]
    cmp rdx,rax
    jne 3f
    xor eax,eax
    ret
3:
    mov eax,1
    ret
enable:
    xor eax,eax
    ret
installed:
    mov rax,[rip+target]
    test rax,rax
    jz 4f
    sub rax,rdi
4:
    add rsp,40
    ret

/* mode 0 saves the plate pose, mode 1 tries to reuse it for the world,
   mode 2 verifies that a plate draw always requests a fresh sample. */
pose_test:
    push rbp
    push r14
    sub rsp,0x248
    mov rbp,rsp
    mov r14,rdx
    mov r11,rcx
    mov rax,[rip+base]
    add rax,PLATE_RETURN
    mov [rbp+0x238],rax
    test edi,edi
    jne 5f
    mov rdx,r11
    lea rcx,[rsp+0xe8]
    call copy56
    jmp save
5:
    cmp edi,1
    jne sample
    mov qword ptr [rbp+0x238],0
    jmp sample
normal:
    xor eax,eax
    jmp result
checked:
    lea rdx,[rsp+0xe8]
    mov rcx,r11
    call copy56
    mov eax,1
result:
    add rsp,0x248
    pop r14
    pop rbp
    ret

/* Unused continuations never run in these tests. */
render:
disable:
remove:
removed:
accepted:
gate_next:
world:
world_next:
finish:
    ud2
.data
.p2align 3
base: .quad 0
profile: .long 0
ready: .long 0
logger: .quad 0
original: .quad 0
target: .quad 0
targets: .quad 0
pending: .quad 0
sim: .quad 0
tick: .quad 0
pose: .zero 56
tls: .quad 0
caller: .quad 0
rad: .quad 0
first_digest: .zero 64
.section .note.GNU-stack,"",@progbits
