.intel_syntax noprefix
.text
.p2align 4
/* Microsoft x64 ABI, RCX = result, R8 = live game base. Keep the input
   registers intact for the existing resolver if this profile fails. */
.global resolve_dec13
resolve_dec13:
    test r8, r8
    je reject_profile
    .include "camera.inc"
    mov rax, rcx
    ret
reject_profile:
    jmp legacy_resolver

/* The host module was already hashed by the native plugin. Verify the
   full 64-byte SHA-256 string before exposing the native menu profile. */
identify_ui:
    cmp dword ptr [rip+profile], 3
    jne earlier_ui
    lea rdx, [rip+exe_digest]
    mov r8d, 64
    mov rcx, r14
    call compare_bytes
    test eax, eax
    jne earlier_ui
    mov ebp, 3
    jmp store_ui_profile
earlier_ui:
    lea rdx, [rip+first_digest]
    jmp original_ui_lookup
.include "identity.inc"
