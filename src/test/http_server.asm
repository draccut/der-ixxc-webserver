; ============================================================================================
; PROXYTEST HELPER
; Network sockets are just registers filled with parameters. This is a way to spin up many
; fast HTTP servers that each expose port-specific HTML kept in the .data segment.
;
; Intended test workflow (event-queue style):
;   1. A driver/test harness copies this binary (or a variant) with a new port + message
;      baked into .data, then executes that copy.
;   2. Each live instance binds its port, serves fixed 64-byte "pages", and can remove its
;      own on-disk image after it is fully loaded in memory (unlink).
;   3. A reverse proxy (or curl) hits the ports; when GET /api/<port> is seen, that child
;      answers once and exits ("destroy mode").
;   4. If a later "create new binary + exec" job was only queued and never ran, no extra
;      file appears ,  useful for large-scale local proxy tests (theoretically many ports)
;      without leaving binaries behind.
;
; This file is a fixed 4-port demo (8110 - 8113), syscall-only (no libc), Linux x86-64.
; ============================================================================================

; --------------------------------------------------------------------------------------------
BITS 64
DEFAULT REL

; ============================================================================================
; Linux x86-64 syscalls & constants
; ============================================================================================
%define SYS_READ    0
%define SYS_WRITE   1
%define SYS_CLOSE   3
%define SYS_FORK    57
%define SYS_SOCKET  41
%define SYS_ACCEPT  43
%define SYS_BIND    49
%define SYS_LISTEN  50
%define SYS_EXIT    60
%define SYS_UNLINK  87

%define AF_INET     2
%define SOCK_STREAM 1
%define INADDR_ANY  0
%define PAGE_LEN    64

struc sockaddr_in
    .sin_family resw 1
    .sin_port   resw 1
    .sin_addr   resd 1
    .sin_zero   resb 8
endstruc

SECTION .text
    global _start

; ============================================================================================
; Step 1: Replication loop over all ports
; Parent forks one child per entry in ports_for_net, then exits.
; Each child keeps its index in rbx and becomes an independent tiny HTTP server.
; ============================================================================================
_start:
    xor     rbx, rbx                                ; rbx index for port list
.fork_loop:
    cmp     rbx, 4                                  ; 4 is nr of elements: port
    je      .parent_exit
    mov     rax, SYS_FORK
    syscall
    cmp     rax, 0
    je      .child_process
    inc     rbx
    jmp     .fork_loop
.parent_exit:
    mov     rax, SYS_EXIT
    xor     rdi, rdi
    syscall

; ============================================================================================
; Child: pick port from index rbx, create TCP socket, bind, listen.
; Then unlink(self_path) so the on-disk binary can disappear while the process keeps
; running from the already-mapped image
; ============================================================================================
.child_process:
    lea     rcx, [rel ports_for_net]
    movzx   r14, word [rcx + rbx * 2]               ; r14 is port nr
    mov     [rel current_port], r14w
    mov     rax, SYS_SOCKET
    mov     rdi, AF_INET
    mov     rsi, SOCK_STREAM
    xor     rdx, rdx
    syscall
    cmp     rax, 0
    jl      .exit_child
    mov     r12, rax                                ; r12 is FD for network socket
    mov     ax, r14w                                ; R14 16bit moved for port
    xchg    ah, al                                  ; Network Byte Order
    mov     word [sockaddr + sockaddr_in.sin_family], AF_INET
    mov     word [sockaddr + sockaddr_in.sin_port], ax
    mov     dword [sockaddr + sockaddr_in.sin_addr], INADDR_ANY
    mov     rax, SYS_BIND
    mov     rdi, r12
    lea     rsi, [rel sockaddr]
    mov     rdx, sockaddr_in_size
    syscall
    cmp     rax, 0
    jl      .exit_child
    mov     rax, SYS_LISTEN
    mov     rdi, r12
    mov     rsi, 10
    syscall
    cmp     rax, 0
    jl      .exit_child
    mov     rax, SYS_UNLINK
    lea     rdi, [rel self_path]
    syscall                                         ; remove binary

; ============================================================================================
; Accept loop (syscall-only HTTP):
;   - read request
;   - if it starts with "GET /api/" and next char is a digit  ->  set destroy flag
;   - always write a tiny HTTP header + the 64-byte page for this port
;   - close client
;   - if destroy flag set  ->  exit process ("destroy mode" / kill-self via endpoint)
; ============================================================================================
.server_loop:
    mov     rax, SYS_ACCEPT
    mov     rdi, r12
    xor     rsi, rsi
    xor     rdx, rdx
    syscall
    cmp     rax, 0
    jl      .server_loop
    mov     r13, rax                                ; Client-FD
    mov     rax, SYS_READ
    mov     rdi, r13
    lea     rsi, [rel request_buf]
    mov     rdx, 0x1000
    syscall
    xor     r15, r15
    lea     rsi, [rel request_buf]
    lea     rdi, [rel api_prefix]
    mov     rcx, api_prefix_len
.check_api:
    mov     al, [rsi]
    cmp     al, [rdi]
    jne     .not_api
    inc     rsi
    inc     rdi
    dec     rcx
    jnz     .check_api
    mov     al, [rsi]
    cmp     al, '0'
    jb      .not_api
    cmp     al, '9'
    ja      .not_api
    mov     r15, 1                                  ; flag after response --> exit 0
.not_api:                                           ; HTTP-Header senden
    mov     rax, SYS_WRITE
    mov     rdi, r13
    lea     rsi, [rel http_header]
    mov     rdx, http_header_len
    syscall                                         ; response data calculatet by offset
    movzx   rax, word [rel current_port]
    movzx   r8, word [rel smalest_port]
    sub     rax, r8
    imul    rax, PAGE_LEN
    lea     rsi, [rel pages_buffer]
    add     rsi, rax
    mov     rax, SYS_WRITE
    mov     rdi, r13
    mov     rdx, PAGE_LEN
    syscall
    mov     rax, SYS_CLOSE
    mov     rdi, r13
    syscall                                         ; if resived GET /api/<port>
    test    r15, r15                                ; --->
    jnz     .exit_child_ok                          ; send ixxc proxy message back then exit
    jmp     .server_loop
.exit_child_ok:
    mov     rax, SYS_EXIT
    xor     rdi, rdi
    syscall
.exit_child:
    mov     rax, SYS_EXIT
    mov     rdi, 1
    syscall

SECTION .data
    self_path     db "./http0", 0
    ports_for_net dw 8110, 8111, 8112, 8113
    smalest_port  dw 8110

    api_prefix    db "GET /api/"
    api_prefix_len equ $ - api_prefix

    http_header   db "HTTP/1.0 200 OK", 13, 10, \
                     "Content-Length: 64", 13, 10, \
                     "Connection: close", 13, 10, \
                     13, 10
    http_header_len equ $ - http_header

    ; 4 × 64 Byte Pages (Offset 0..3)
    pages_buffer  db "Page0 <html>this is the reverse proxy test response</html>       "
                  db "Page1 <html>this is the reverse proxy test response</html>       "
                  db "Page2 <html>this is the reverse proxy test response</html>       "
                  db "Page3 <html>this is the reverse proxy test response</html>       "

SECTION .bss
    current_port  resw 1
    sockaddr      resb sockaddr_in_size
    request_buf   resb 0x1000

; ============================================================================================
; nasm -f elf64 http_server.asm -o http0.o && ld http0.o -o http0 && rm http0.o && ./http0
; Test:
;   curl -v http://127.0.0.1:8110/
;   curl -v http://127.0.0.1:8110/api/8110   # this kill the server
; ============================================================================================
