# The part of the Windows watcher that runs inside the watched program. Every hooked call jumps here first. Two kinds of
# requests are only counted and go on at once: those outside the project, and names that the debugger has already found to be
# right or missing. Any other one reaches an int3, and the debugger takes over. When a pointer leads nowhere, the debugger sees that
# too, and carries on at "stop".
#
# filter_windows.hpp holds the assembled bytes, because Visual Studio cannot assemble this file. tests/filter.sh makes them.
        .intel_syntax noprefix
        .text

# The page shared with the debugger. Same numbers as struct FilterPage. A slot belongs to all threads with the same
# (thread id / 4) % 256.
        .set OUTSIDE, 0                 # requests that went on because they lie outside
        .set INSIDE, 4                  # and because their name is known to be right
        .set ROOT_BYTES, 8              # length of ROOT
        .set LISTEN, 12                 # not zero when a wrong name may still be explained by a right one
        .set SOCKETS, 0x18              # how many sockets the program opened
        .set PENDING, 0x40              # one byte per slot, not zero when the debugger wants the next call
        .set OPENED, 0x140              # per slot: where the last open that went on puts its handle
        .set FOLDED, 0x940              # per slot: the two hashes of that folder, zero when it lies outside
        .set EXACT, 0x1140
        .set CURRENT, 0x10              # the handle of the current folder, once the debugger has seen that its text is true
        .set ROOT, 0x1940               # the project folder from the drive letter on, A to Z in small letters
        .set KNOWN, 0x2000              # exact hashes of names that need no look, at the place that the folded hash gives

        .set SEED, 0x9e3779b97f4a7c15
        .set FACTOR, 0x5bd1e995
        .set BUFFER, 0x400              # for a relative path, on the stack of the program

page:   .quad 0

# Both hashes start behind the project folder. r9 is the folded one, rsi the exact one, rbx the letter.
        .macro mix
        xor     rsi, rbx
        rol     rsi, 23
        imul    rsi, rsi, FACTOR
        sub     ebx, 'A'
        cmp     ebx, 26
        jae     1f
        add     ebx, 'a' - 'A'
1:      add     ebx, 'A'
        xor     r9, rbx
        rol     r9, 23
        imul    r9, r9, FACTOR
        .endm

        .macro slot
        mov     r10d, gs:[0x48]         # thread id
        shr     r10d, 2
        movzx   r10d, r10b
        cmp     byte ptr [rdi + r10 + PENDING], 0
        jne     stop
        .endm

# Appends rsi bytes at r9 to rax. The registers with arguments of the call have to stay as they are, also when this crashes.
        .macro copy
        add     rsi, r9
1:      cmp     r9, rsi
        jae     2f
        mov     bx, [r9]
        mov     [rax], bx
        add     r9, 2
        add     rax, 2
        jmp     1b
2:
        .endm

# rbx has the ObjectAttributes. eax is not zero when the call makes files. Returns 0 in eax to stop, 1 for a path outside
# and 2 for a known one. Leaves the slot in r10 and the hashes in r9 and rsi.
judge:  slot
        test    rbx, rbx
        jz      stop
        mov     r11, [rbx + 16]
        test    r11, r11
        jz      stop
        mov     rsi, [rbx + 8]          # an open folder, when the path is relative
        mov     ebx, eax
        movzx   eax, word ptr [r11]
        mov     r11, [r11 + 8]
        test    r11, r11
        jz      stop
        test    rsi, rsi
        jnz     relative
whole:  cmp     dword ptr [rdi + ROOT_BYTES], 0
        je      stop
        cmp     eax, 8
        jb      away
        movabs  rsi, 0x005c003f003f005c # \??\
        cmp     [r11], rsi
        jne     device
        cmp     eax, 14                 # \??\C: is the drive, \??\C:\ its top folder
        jb      away
        cmp     dword ptr [r11 + 10], 0x005c003a
        je      drive
        cmp     eax, 16
        jb      away
        mov     rsi, [r11 + 8]
        movabs  r9, 0x0020002000200020  # small letters, and | for a backslash
        or      rsi, r9
        movabs  r9, 0x0065007000690070  # pipe
        cmp     rsi, r9
        je      stop
        movabs  r9, 0x007c0063006e0075  # UNC\
        cmp     rsi, r9
        je      stop
        jmp     away
device: cmp     eax, 22                 # \Device\Afd
        jb      away
        mov     rsi, [r11 + 14]
        movabs  r9, 0x0020002000200020
        or      rsi, r9
        movabs  r9, 0x006400660061007c
        cmp     rsi, r9
        jne     away
        lock inc dword ptr [rdi + SOCKETS]
        jmp     away
drive:  add     rax, r11                # end of the name
        add     r11, 8
        push    rbx
        lea     rsi, [rdi + ROOT]
        mov     r9d, [rdi + ROOT_BYTES]
        add     r9, rsi
.Lroot: cmp     rsi, r9
        jae     .Lwithin
        cmp     r11, rax
        jae     .Laway                  # a folder above the project
        movzx   ebx, word ptr [r11]
        cmp     bx, [rsi]
        je      .Lsame
        sub     ebx, 'A'
        cmp     ebx, 26
        jae     .Laway
        add     ebx, 'a'
        cmp     bx, [rsi]
        jne     .Laway
.Lsame: add     r11, 2
        add     rsi, 2
        jmp     .Lroot
.Laway: pop     rbx
away:   lock inc dword ptr [rdi + OUTSIDE]
        xor     r9d, r9d
        mov     eax, 1
        lea     rsp, [rbp - 8]
        ret
.Lwithin:
        pop     rbx
        test    ebx, ebx
        jnz     stop
        movabs  rsi, SEED
        mov     r9, rsi
        cmp     r11, rax
        jae     known
        cmp     word ptr [r11], '\\'    # another folder whose name only starts the same
        jne     stop
        cmp     word ptr [rax - 2], '\\'
        jne     hash
        sub     rax, 2                  # a search opens its folder with a backslash at the end
hash:   cmp     r11, rax
        jae     known
        movzx   ebx, word ptr [r11]
        mix
        add     r11, 2
        jmp     hash
known:  cmp     dword ptr [rdi + LISTEN], 0
        jne     stop
        mov     rbx, r9
        shr     rbx, 49
        cmp     [rdi + rbx * 8 + KNOWN], rsi
        jne     stop
        lock inc dword ptr [rdi + INSIDE]
        mov     eax, 2
        lea     rsp, [rbp - 8]
        ret
stop:   lea     rsp, [rbp - 8]
        xor     eax, eax
        ret

# Windows gives a path below the current folder as the handle of that folder and the rest. The folder's text is in the process
# parameters and ends in a backslash. Puts both together on the stack and goes on as with a whole path. rsi has the handle.
relative:
        cmp     rsi, [rdi + CURRENT]
        jne     stop
        test    eax, eax                # the folder itself
        jz      stop
        mov     r9, gs:[0x60]           # process environment block
        mov     r9, [r9 + 0x20]         # process parameters
        cmp     rsi, [r9 + 0x48]        # handle of the current folder
        jne     stop
        movzx   esi, word ptr [r9 + 0x38]       # its text: bytes, and where
        mov     r9, [r9 + 0x40]
        push    rbx
        push    rax
        push    r11
        lea     ebx, [rax + rsi]
        cmp     ebx, BUFFER - 16
        ja      stop
        sub     rsp, BUFFER
        movabs  rbx, 0x005c003f003f005c
        mov     [rsp], rbx
        lea     rax, [rsp + 8]
        copy
        mov     r9, [rsp + BUFFER]
        mov     rsi, [rsp + BUFFER + 8]
        copy
        mov     rbx, [rsp + BUFFER + 16]
        mov     r11, rsp
        sub     rax, rsp
        jmp     whole

# rcx has the folder handle. A search that goes on, or has a pattern, asks for no name.
search: slot
        mov     r11, [rbp + 0x78]       # tenth argument: 0x50, five registers deeper
        test    r11, r11
        jz      quiet
        movzx   eax, word ptr [r11]
        cmp     eax, 2
        jb      quiet
        mov     r11, [r11 + 8]
        test    r11, r11
        jz      quiet
        add     rax, r11
        push    r11
.Lchar: cmp     r11, rax
        jae     .Lname
        movzx   ebx, word ptr [r11]
        cmp     ebx, '*'
        je      .Lpattern
        cmp     ebx, '?'
        je      .Lpattern
        cmp     ebx, '<'
        je      .Lpattern
        cmp     ebx, '>'
        je      .Lpattern
        cmp     ebx, '"'
        je      .Lpattern
        add     r11, 2
        jmp     .Lchar
.Lpattern:
        pop     r11
quiet:  mov     eax, 1
        ret
.Lname: pop     r11
        mov     rsi, [rdi + r10 * 8 + OPENED]
        cmp     rsi, gs:[0x10]          # only on this thread's own stack. The place may belong to another one by now, and
        jb      stop                    # touching the guard page of its stack would break that thread later.
        cmp     rsi, gs:[8]
        jae     stop
        cmp     [rsi], rcx
        jne     stop
        mov     r9, [rdi + r10 * 8 + FOLDED]
        test    r9, r9
        jz      away
        mov     rsi, [rdi + r10 * 8 + EXACT]
        mov     ebx, '\\'
        mix
        jmp     hash

        .macro enter
        push    rbp
        push    rbx
        push    rsi
        push    rdi
        push    r9
        mov     rbp, rsp
        mov     rdi, [rip + page]
        .endm

        .macro leave name
        test    eax, eax
        pop     r9
        pop     rdi
        pop     rsi
        pop     rbx
        pop     rbp
        jz      stop_\name
go_\name:
        .fill   8, 1, 0x90              # the first two instructions of the call
        .byte   0xe9, 0, 0, 0, 0        # jmp to the rest of it
stop_\name:
        int3
        jmp     go_\name
        .endm

        .macro asks name, attributes
\name:  enter
        mov     rbx, \attributes
        xor     eax, eax
        call    judge
        leave   \name
        .endm

        .macro opened name
        call    judge
        xor     ebx, ebx
        test    eax, eax
        cmovnz  rbx, rcx
        mov     [rdi + r10 * 8 + OPENED], rbx
        mov     [rdi + r10 * 8 + FOLDED], r9
        mov     [rdi + r10 * 8 + EXACT], rsi
        leave   \name
        .endm

        .macro searches name
\name:  enter
        call    search
        leave   \name
        .endm

NtCreateFile:
        enter
        mov     rbx, r8
        mov     eax, [rbp + 0x68]       # eighth argument: 0x40, five registers deeper
        cmp     eax, 1                  # FILE_OPEN
        je      2f
        cmp     eax, 4                  # FILE_OVERWRITE
        jne     3f
2:      xor     eax, eax
        jmp     4f
3:      mov     eax, 1
4:      opened  NtCreateFile

NtOpenFile:
        enter
        mov     rbx, r8
        xor     eax, eax
        opened  NtOpenFile

        asks     NtQueryAttributesFile, rcx
        asks     NtQueryFullAttributesFile, rcx
        asks     NtQueryInformationByName, rcx
        searches NtQueryDirectoryFile
        searches NtQueryDirectoryFileEx

# Renames go through NtSetInformationFile, and so does every move of a file position. Only the four kinds that give a new
# name stop: rename, link, and both with flags.
NtSetInformationFile:
        cmp     dword ptr [rsp + 0x28], 10
        je      stop_NtSetInformationFile
        cmp     dword ptr [rsp + 0x28], 11
        je      stop_NtSetInformationFile
        cmp     dword ptr [rsp + 0x28], 65
        je      stop_NtSetInformationFile
        cmp     dword ptr [rsp + 0x28], 72
        je      stop_NtSetInformationFile
go_NtSetInformationFile:
        .fill   8, 1, 0x90
        .byte   0xe9, 0, 0, 0, 0
stop_NtSetInformationFile:
        int3
        jmp     go_NtSetInformationFile
