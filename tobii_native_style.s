/*
 * Dirt Town Tobii native Settings row styling, 27290801.
 * Windows x64 ABI, linked at DLL VA 0x180173800 (.tobii code cave).
 * Restores correct row padding and draws the leader as individual muted
 * ImDrawList rectangles, rather than font-dependent period glyphs.
 * Original Edit button call / tracking logic stays untouched.
 */
.intel_syntax noprefix
.text
.equ api_measure,    0x1801057d0
.equ api_draw_list,  0x1801057e0
.equ api_font_size,  0x1801057e8
.equ api_set_cursor, 0x1801057f8
.equ api_rect,       0x180105810
.equ row_label,      0x180171600
.equ resumed_shift,  0x180171885
.equ resumed_dots,   0x1801718d0

.global row_shift
row_shift:
    /* Splice at 0x171880: original mov [rsp+0x48], rax. */
    mov qword ptr [rsp + 0x48], rax
    sub rsp, 0x40
    mov qword ptr [rsp + 0x30], rax
    mov rax, qword ptr [rip + 0] /* patched to api_font_size RVA by build script */
    call rax
    mulss xmm0, dword ptr [rip + vertical_shift_factor]
    addss xmm0, dword ptr [rsp + 0x34]
    movss dword ptr [rsp + 0x34], xmm0
    lea rcx, [rsp + 0x30]
    mov rax, qword ptr [rip + 0] /* patched to api_set_cursor RVA by build script */
    call rax
    mov rax, qword ptr [rsp + 0x30]
    mov qword ptr [rsp + 0x88], rax /* overwrite parent's saved packed cursor */
    add rsp, 0x40
    jmp resumed_shift

.global leader_dots
leader_dots:
    /* Splice at 0x1718ca, after game's text draw call. */
    sub rsp, 0x80
    /* Measure label using the SAME native text measurement as label draw. */
    mov ecx, 2
    lea rdx, [rip + 0] /* patched to row_label RVA by build script */
    movss xmm2, dword ptr [rsp + 0xd0]  /* parent avail.x [rsp+0x50] */
    mov rax, qword ptr [rip + 0] /* patched to api_measure RVA by build script */
    call rax
    /* returned packed Vec2 = (width, height) */
    mov dword ptr [rsp + 0x4c], eax
    /* startX = anchor.x + measuredWidth + gap */
    movss xmm0, dword ptr [rsp + 0xc8]  /* parent originalX */
    addss xmm0, dword ptr [rsp + 0x4c]
    movss xmm1, dword ptr [rsp + 0xd8]  /* parent font size */
    mulss xmm1, dword ptr [rip + leader_left_gap]
    addss xmm0, xmm1
    movss dword ptr [rsp + 0x40], xmm0
    /* endX = anchor.x + avail.x - fontSize * (buttonRightFactor + gap) */
    movss xmm0, dword ptr [rsp + 0xc8]
    addss xmm0, dword ptr [rsp + 0xd0]
    movss xmm1, dword ptr [rsp + 0xd8]
    mulss xmm1, dword ptr [rip + leader_right_factor]
    subss xmm0, xmm1
    movss dword ptr [rsp + 0x44], xmm0
    /* dotY = row cursor.y + 0.49 * fontSize */
    movss xmm0, dword ptr [rsp + 0xcc]
    movss xmm1, dword ptr [rsp + 0xd8]
    mulss xmm1, dword ptr [rip + leader_y_factor]
    addss xmm0, xmm1
    movss dword ptr [rsp + 0x48], xmm0
    /* dot width and step scale with the game's UI font scale */
    movss xmm0, dword ptr [rsp + 0xd8]
    mulss xmm0, dword ptr [rip + dot_width_factor]
    movss dword ptr [rsp + 0x50], xmm0
    movss xmm0, dword ptr [rsp + 0xd8]
    mulss xmm0, dword ptr [rip + dot_step_factor]
    movss dword ptr [rsp + 0x54], xmm0
    mov rax, qword ptr [rip + 0] /* patched to api_draw_list RVA by build script */
    call rax
    test rax, rax
    jz dots_done
    mov qword ptr [rsp + 0x58], rax

dots_loop:
    movss xmm0, dword ptr [rsp + 0x40]
    ucomiss xmm0, dword ptr [rsp + 0x44]
    ja dots_done
    movss dword ptr [rsp + 0x30], xmm0 /* Vec2 min x */
    movss xmm1, dword ptr [rsp + 0x48]
    movss dword ptr [rsp + 0x34], xmm1 /* Vec2 min y */
    addss xmm0, dword ptr [rsp + 0x50]
    movss dword ptr [rsp + 0x38], xmm0 /* Vec2 max x */
    addss xmm1, dword ptr [rsp + 0x50]
    movss dword ptr [rsp + 0x3c], xmm1 /* Vec2 max y */
    mov rcx, qword ptr [rsp + 0x58]
    lea rdx, [rsp + 0x30]
    lea r8, [rsp + 0x38]
    mov r9d, 0x96556973   /* rgba(115,105,85,150), sampled native-like muted dots */
    mov dword ptr [rsp + 0x20], 0 /* rounding */
    mov dword ptr [rsp + 0x28], 0 /* flags */
    mov rax, qword ptr [rip + 0] /* patched to api_rect RVA by build script */
    call rax
    movss xmm0, dword ptr [rsp + 0x40]
    addss xmm0, dword ptr [rsp + 0x54]
    movss dword ptr [rsp + 0x40], xmm0
    jmp dots_loop

dots_done:
    add rsp, 0x80
    movss xmm0, dword ptr [rsp + 0x48] /* stolen original instruction */
    jmp resumed_dots

.align 4
vertical_shift_factor: .float 0.72
leader_left_gap:     .float 0.30
leader_right_factor: .float 3.12
leader_y_factor:    .float 0.49
dot_width_factor:   .float 0.060
dot_step_factor:    .float 0.255
