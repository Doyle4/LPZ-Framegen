"""(06/12, diagnostico) gancho na funcao de alocacao do pool grande de memoria de video do jogo (vtable 0xa3d97a8, slot 0;
objeto 0xe0f0df0, pool indice 2). Anota cada pedido >= 1 MB (tamanho, retorno, retorno do chamador, objeto) num anel
logo depois do codigo (+0x100) e soma tudo; depois segue para a funcao original (ponteiro em anel+8).
Anel: +0 n (u32), +8 original, +0x10 bytes pedidos (u64), +0x18 chamadas (u64), +0x20 entradas de 32 B (ate 160).
Gera hook_alloc.h para o boot3 (so com diag_alloc=1 no config). Independente de posicao (rip-relative)."""
import os, subprocess, tempfile
src = """
.intel_syntax noprefix
push rax
push rcx
push rdx
lea rax, [rip + ring]
lock add qword ptr [rax + 0x10], rsi
lock inc qword ptr [rax + 0x18]
cmp rsi, 0x100000
jb out
mov ecx, 1
lock xadd dword ptr [rax], ecx
cmp ecx, 160
jae out
shl rcx, 5
lea rdx, [rax + rcx + 0x20]
mov qword ptr [rdx], rsi
mov rcx, qword ptr [rsp + 24]
mov qword ptr [rdx + 8], rcx
mov rcx, qword ptr [rbp + 8]
mov qword ptr [rdx + 16], rcx
mov qword ptr [rdx + 24], rdi
out:
pop rdx
pop rcx
pop rax
jmp qword ptr [rip + ring + 8]
.org 0x100
ring:
"""
llvm = 'C:/Program Files/LLVM/bin/'
d = tempfile.mkdtemp(); s = os.path.join(d, 'h.s'); o = os.path.join(d, 'h.o'); b = os.path.join(d, 'h.bin')
open(s, 'w').write(src)
subprocess.check_call([llvm + 'clang.exe', '-target', 'x86_64-unknown-none', '-c', s, '-o', o])
subprocess.check_call([llvm + 'llvm-objcopy.exe', '-O', 'binary', '--only-section=.text', o, b])
code = open(b, 'rb').read()
assert len(code) == 0x100, len(code)
here = os.path.dirname(os.path.abspath(__file__))
open(os.path.join(here, 'hook_alloc.h'), 'w').write(
    '/* gerado por mkhook_alloc.py (diagnostico de memoria de video) */\n'
    'static const uint8_t HOOK_ALLOC[%d] = {%s};\n' % (len(code), ','.join(str(x) for x in code)))
print('ok', len(code), code.rstrip(b'\0').hex())
