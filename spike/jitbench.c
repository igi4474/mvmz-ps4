// Phase 6 measurement (DESIGN 7, risk 1): does the PS4's CPU gain more or less from a JIT than the
// PC's? The same three small programs run three ways, on both machines:
//   interp  a bytecode interpreter in QuickJS's style (stack machine, computed-goto dispatch,
//           property reads by searching the object's shape, recursion through C calls)
//   jit     a template JIT (baseline tier: each bytecode becomes a fixed x86-64 sequence; operand
//           stack in memory, as interpreted; property reads through an inline cache filled from
//           the interpreter's feedback). Code goes into an RWX mmap (PS4 run 3: allowed).
//   native  the same kernels as C compiled ahead of time, with the guards an optimising JIT keeps:
//           a stand-in for the best case (register allocation, no stack traffic).
// Kernels: arith (loop of integer multiply-adds), props (two property reads per iteration on
// 1024 objects of one shape), calls (recursive fib). Reported: ms per kernel (best of 3) and the
// speed-ups jit/interp and native/interp. Compare the speed-ups between PC and PS4.
#include "spike/jitbench.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#include "host/clock.h"
#include "host/log.h"

#ifndef MAP_ANON
#define MAP_ANON MAP_ANONYMOUS
#endif

#if defined(__x86_64__)

enum { PUSHI, LOADL, STOREL, ADD, SUB, MUL, LT, JZ, JMP, ANDI, ARRGET, GETP, CALL, RET, NOPS };
// immediates per opcode
static const int k_imm[NOPS] = {[PUSHI] = 1, [LOADL] = 1, [STOREL] = 1, [JZ] = 1, [JMP] = 1, [ANDI] = 1,
                                [GETP] = 1, [CALL] = 2};

// ---------------------------------------------------------------- objects
typedef struct {
    uint32_t shape;
    uint32_t pad;
    int64_t slot[6];   // at offset 8
} Obj;
typedef struct {
    int n;
    uint32_t keys[6];
} Shape;
enum { ATOM_A = 101, ATOM_B, ATOM_X, ATOM_Y };
static Shape g_shapes[2] = {{4, {ATOM_A, ATOM_B, ATOM_X, ATOM_Y}}, {4, {ATOM_Y, ATOM_X, ATOM_B, ATOM_A}}};
#define NOBJ 1024
static Obj g_objs[NOBJ];
static Obj *g_objtab[NOBJ];

static int64_t get_prop_slow(const Obj *o, uint32_t atom)
{
    const Shape *s = &g_shapes[o->shape];
    for (int i = 0; i < s->n; i++)
        if (s->keys[i] == atom)
            return o->slot[i];
    return 0;
}

// ---------------------------------------------------------------- programs
typedef struct {
    const int32_t *code;
    int len;
    int nlocals;   // the first nargs locals are the arguments
    int nargs;
} Func;

// f0: arith(n): s = 0; for (i = 0; i < n; i++) s += i * i; return s      locals n, i, s
static const int32_t k_arith[] = {
    PUSHI, 0, STOREL, 1, PUSHI, 0, STOREL, 2,
    /* 8 */ LOADL, 1, LOADL, 0, LT, JZ, 34,
    LOADL, 2, LOADL, 1, LOADL, 1, MUL, ADD, STOREL, 2,
    LOADL, 1, PUSHI, 1, ADD, STOREL, 1, JMP, 8,
    /* 34 */ LOADL, 2, RET};
// f1: props(n): s = 0; for (i...) { o = objs[i & 1023]; s += o.x + o.y }   locals n, i, s
static const int32_t k_props[] = {
    PUSHI, 0, STOREL, 1, PUSHI, 0, STOREL, 2,
    /* 8 */ LOADL, 1, LOADL, 0, LT, JZ, 44,
    LOADL, 2,
    LOADL, 1, ANDI, NOBJ - 1, ARRGET, GETP, ATOM_X, ADD,
    LOADL, 1, ANDI, NOBJ - 1, ARRGET, GETP, ATOM_Y, ADD,
    STOREL, 2,
    LOADL, 1, PUSHI, 1, ADD, STOREL, 1, JMP, 8,
    /* 44 */ LOADL, 2, RET};
// f2: fib(n): n < 2 ? n : fib(n - 1) + fib(n - 2)                          locals n
static const int32_t k_fib[] = {
    LOADL, 0, PUSHI, 2, LT, JZ, 10,
    LOADL, 0, RET,
    /* 10 */ LOADL, 0, PUSHI, 1, SUB, CALL, 2, 1,
    LOADL, 0, PUSHI, 2, SUB, CALL, 2, 1,
    ADD, RET};
#define NFUNC 3
static const Func k_funcs[NFUNC] = {
    {k_arith, (int)(sizeof k_arith / 4), 3, 1},
    {k_props, (int)(sizeof k_props / 4), 3, 1},
    {k_fib, (int)(sizeof k_fib / 4), 1, 1},
};
// interpreter feedback for GETP: per function and pc, the shape seen (+1; 0 = none) and slot
static uint32_t g_fb_shape[NFUNC][64], g_fb_slot[NFUNC][64];

// ---------------------------------------------------------------- interpreter
static int64_t interp(int fi, int64_t *lb)
{
    static void *const dispatch[NOPS] = {&&op_PUSHI, &&op_LOADL, &&op_STOREL, &&op_ADD, &&op_SUB, &&op_MUL, &&op_LT,
                                         &&op_JZ, &&op_JMP, &&op_ANDI, &&op_ARRGET, &&op_GETP, &&op_CALL, &&op_RET};
    const int32_t *code = k_funcs[fi].code, *pc = code;
    int64_t *sp = lb + k_funcs[fi].nlocals;
#define NEXT goto *dispatch[*pc++]
    NEXT;
op_PUSHI:
    *sp++ = *pc++;
    NEXT;
op_LOADL:
    *sp++ = lb[*pc++];
    NEXT;
op_STOREL:
    lb[*pc++] = *--sp;
    NEXT;
op_ADD:
    sp--;
    sp[-1] += sp[0];
    NEXT;
op_SUB:
    sp--;
    sp[-1] -= sp[0];
    NEXT;
op_MUL:
    sp--;
    sp[-1] *= sp[0];
    NEXT;
op_LT:
    sp--;
    sp[-1] = sp[-1] < sp[0];
    NEXT;
op_JZ:
    if (!*--sp) {
        pc = code + *pc;
        NEXT;
    }
    pc++;
    NEXT;
op_JMP:
    pc = code + *pc;
    NEXT;
op_ANDI:
    sp[-1] &= *pc++;
    NEXT;
op_ARRGET:
    sp[-1] = (int64_t)(intptr_t)g_objtab[sp[-1]];
    NEXT;
op_GETP: {
    const Obj *o = (const Obj *)(intptr_t)sp[-1];
    uint32_t atom = (uint32_t)*pc;
    const Shape *s = &g_shapes[o->shape];
    int64_t v = 0;
    for (int i = 0; i < s->n; i++)
        if (s->keys[i] == atom) {
            v = o->slot[i];
            int at = (int)(pc - 1 - code);
            g_fb_shape[fi][at] = o->shape + 1;
            g_fb_slot[fi][at] = (uint32_t)i;
            break;
        }
    sp[-1] = v;
    pc++;
    NEXT;
}
op_CALL: {
    int callee = *pc++, nargs = *pc++;
    sp -= nargs;
    int64_t r = interp(callee, sp);
    *sp++ = r;
    NEXT;
}
op_RET:
    return sp[-1];
#undef NEXT
}

// ---------------------------------------------------------------- template JIT (x86-64, SysV)
// r12 = operand stack top (next free slot), r13 = locals of the current function.
typedef struct {
    uint8_t *buf;
    size_t len, cap;
} Asm;
static void emit(Asm *a, const void *bytes, size_t n)
{
    if (a->len + n <= a->cap)
        memcpy(a->buf + a->len, bytes, n);
    a->len += n;
}
#define E(...)                                       \
    do {                                             \
        static const uint8_t b_[] = {__VA_ARGS__};   \
        emit(a, b_, sizeof b_);                      \
    } while (0)
static void emit32(Asm *a, uint32_t v) { emit(a, &v, 4); }
static void emit64(Asm *a, uint64_t v) { emit(a, &v, 8); }
static void emit8(Asm *a, uint8_t v) { emit(a, &v, 1); }

#define POP_RAX() E(0x49, 0x83, 0xEC, 0x08, 0x49, 0x8B, 0x04, 0x24)    // sub r12,8; mov rax,[r12]
#define PUSH_RAX() E(0x49, 0x89, 0x04, 0x24, 0x49, 0x83, 0xC4, 0x08)   // mov [r12],rax; add r12,8

typedef struct {
    size_t at;     // where the rel32 is
    int target;    // bytecode pc, or function index for calls
    int fn;        // function the jump belongs to (-1 = call)
} Fix;

static size_t g_entry[NFUNC];
static size_t g_tramp;

static int jit_compile(Asm *a)
{
    static size_t pcmap[NFUNC][64];
    static Fix fix[256];
    int nfix = 0;
    for (int fi = 0; fi < NFUNC; fi++) {
        const Func *f = &k_funcs[fi];
        g_entry[fi] = a->len;
        E(0x4D, 0x8D, 0x65);   // lea r12, [r13 + nlocals*8]
        emit8(a, (uint8_t)(f->nlocals * 8));
        for (int pc = 0; pc < f->len;) {
            pcmap[fi][pc] = a->len;
            int op = f->code[pc], imm = k_imm[op] ? f->code[pc + 1] : 0;
            switch (op) {
            case PUSHI:
                E(0x48, 0xB8);
                emit64(a, (uint64_t)(int64_t)imm);
                PUSH_RAX();
                break;
            case LOADL:
                E(0x49, 0x8B, 0x45);   // mov rax, [r13 + d8]
                emit8(a, (uint8_t)(imm * 8));
                PUSH_RAX();
                break;
            case STOREL:
                POP_RAX();
                E(0x49, 0x89, 0x45);   // mov [r13 + d8], rax
                emit8(a, (uint8_t)(imm * 8));
                break;
            case ADD:
                POP_RAX();
                E(0x49, 0x01, 0x44, 0x24, 0xF8);   // add [r12-8], rax
                break;
            case SUB:
                POP_RAX();
                E(0x49, 0x29, 0x44, 0x24, 0xF8);   // sub [r12-8], rax
                break;
            case MUL:
                POP_RAX();
                E(0x49, 0x8B, 0x4C, 0x24, 0xF8,   // mov rcx, [r12-8]
                  0x48, 0x0F, 0xAF, 0xC8,         // imul rcx, rax
                  0x49, 0x89, 0x4C, 0x24, 0xF8);  // mov [r12-8], rcx
                break;
            case LT:
                POP_RAX();
                E(0x49, 0x8B, 0x4C, 0x24, 0xF8,   // mov rcx, [r12-8]
                  0x31, 0xD2,                     // xor edx, edx
                  0x48, 0x39, 0xC1,               // cmp rcx, rax
                  0x0F, 0x9C, 0xC2,               // setl dl
                  0x49, 0x89, 0x54, 0x24, 0xF8);  // mov [r12-8], rdx
                break;
            case JZ:
                POP_RAX();
                E(0x48, 0x85, 0xC0, 0x0F, 0x84);   // test rax, rax; jz rel32
                fix[nfix++] = (Fix){a->len, imm, fi};
                emit32(a, 0);
                break;
            case JMP:
                E(0xE9);
                fix[nfix++] = (Fix){a->len, imm, fi};
                emit32(a, 0);
                break;
            case ANDI:
                E(0x49, 0x81, 0x64, 0x24, 0xF8);   // and qword [r12-8], imm32
                emit32(a, (uint32_t)imm);
                break;
            case ARRGET:
                E(0x49, 0x8B, 0x44, 0x24, 0xF8, 0x48, 0xB9);   // mov rax, [r12-8]; mov rcx, imm64
                emit64(a, (uint64_t)(uintptr_t)g_objtab);
                E(0x48, 0x8B, 0x04, 0xC1,                      // mov rax, [rcx + rax*8]
                  0x49, 0x89, 0x44, 0x24, 0xF8);               // mov [r12-8], rax
                break;
            case GETP: {
                POP_RAX();
                uint32_t shape = g_fb_shape[fi][pc], slot = g_fb_slot[fi][pc];
                size_t jslow = 0, jdone = 0;
                if (shape) {   // inline cache from the interpreter's feedback
                    E(0x81, 0x38);   // cmp dword [rax], imm32
                    emit32(a, shape - 1);
                    E(0x0F, 0x85);   // jne slow
                    jslow = a->len;
                    emit32(a, 0);
                    E(0x48, 0x8B, 0x40);   // mov rax, [rax + 8 + slot*8]
                    emit8(a, (uint8_t)(8 + slot * 8));
                    E(0xE9);   // jmp done
                    jdone = a->len;
                    emit32(a, 0);
                    if (a->len <= a->cap)
                        *(int32_t *)(a->buf + jslow) = (int32_t)(a->len - (jslow + 4));
                }
                E(0x48, 0x89, 0xC7, 0xBE);   // mov rdi, rax; mov esi, imm32
                emit32(a, (uint32_t)imm);
                E(0x48, 0x83, 0xEC, 0x08, 0x48, 0xB8);   // sub rsp, 8; mov rax, imm64
                emit64(a, (uint64_t)(uintptr_t)get_prop_slow);
                E(0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x08);   // call rax; add rsp, 8
                if (shape && a->len <= a->cap)
                    *(int32_t *)(a->buf + jdone) = (int32_t)(a->len - (jdone + 4));
                PUSH_RAX();
                break;
            }
            case CALL: {
                int callee = imm, nargs = f->code[pc + 2];
                E(0x41, 0x55, 0x4D, 0x8D, 0x6C, 0x24);   // push r13; lea r13, [r12 - nargs*8]
                emit8(a, (uint8_t)(int8_t)(-nargs * 8));
                E(0xE8);   // call rel32
                fix[nfix++] = (Fix){a->len, callee, -1};
                emit32(a, 0);
                E(0x4D, 0x89, 0xEC, 0x41, 0x5D);   // mov r12, r13; pop r13
                PUSH_RAX();
                break;
            }
            case RET:
                POP_RAX();
                E(0xC3);
                break;
            }
            pc += 1 + (op == CALL ? 2 : k_imm[op]);
        }
    }
    // trampoline: int64_t (*)(int64_t *locals, void *fn)
    g_tramp = a->len;
    E(0x53, 0x41, 0x54, 0x41, 0x55,   // push rbx; push r12; push r13
      0x49, 0x89, 0xFD,               // mov r13, rdi
      0xFF, 0xD6,                     // call rsi
      0x41, 0x5D, 0x41, 0x5C, 0x5B,   // pop r13; pop r12; pop rbx
      0xC3);
    if (a->len > a->cap)
        return -1;
    for (int i = 0; i < nfix; i++) {
        size_t target = fix[i].fn < 0 ? g_entry[fix[i].target] : pcmap[fix[i].fn][fix[i].target];
        *(int32_t *)(a->buf + fix[i].at) = (int32_t)(target - (fix[i].at + 4));
    }
    return 0;
}

typedef int64_t (*Tramp)(int64_t *locals, void *fn);

// ---------------------------------------------------------------- native C (optimising-JIT stand-in)
__attribute__((noinline)) static int64_t nat_arith(int64_t n)
{
    int64_t s = 0;
    for (int64_t i = 0; i < n; i++) {
        s += i * i;
        __asm__ volatile("" : "+r"(s));   // keep the loop (no closed form, no vectorising)
    }
    return s;
}
__attribute__((noinline)) static int64_t nat_props(int64_t n)
{
    int64_t s = 0;
    for (int64_t i = 0; i < n; i++) {
        const Obj *o = g_objtab[i & (NOBJ - 1)];
        int64_t x = o->shape == 0 ? o->slot[2] : get_prop_slow(o, ATOM_X);   // shape guards stay
        int64_t y = o->shape == 0 ? o->slot[3] : get_prop_slow(o, ATOM_Y);
        s += x + y;
        __asm__ volatile("" : "+r"(s));
    }
    return s;
}
__attribute__((noinline)) static int64_t nat_fib(int64_t n)
{
    return n < 2 ? n : nat_fib(n - 1) + nat_fib(n - 2);
}

// ---------------------------------------------------------------- run
static int64_t g_stack[1 << 16];

static double best_of(int reps, int64_t (*fn)(int, int64_t), int k, int64_t arg, int64_t *out)
{
    double best = 1e30;
    for (int r = 0; r < reps; r++) {
        double t0 = mvmz_mono_ms();
        *out = fn(k, arg);
        double dt = mvmz_mono_ms() - t0;
        if (dt < best)
            best = dt;
    }
    return best;
}
static int64_t run_interp(int k, int64_t arg)
{
    g_stack[0] = arg;
    return interp(k, g_stack);
}
static Tramp g_tramp_fn;
static uint8_t *g_code;
static int64_t run_jit(int k, int64_t arg)
{
    g_stack[0] = arg;
    return g_tramp_fn(g_stack, g_code + g_entry[k]);
}
static int64_t run_native(int k, int64_t arg)
{
    volatile int64_t va = arg;   // not a compile-time constant (clang would fold fib(27))
    int64_t a = va;
    return k == 0 ? nat_arith(a) : k == 1 ? nat_props(a) : nat_fib(a);
}

int jitbench_run(void)
{
    for (int i = 0; i < NOBJ; i++) {
        g_objs[i].shape = 0;
        for (int s = 0; s < 4; s++)
            g_objs[i].slot[s] = i * 4 + s;
        g_objtab[i] = &g_objs[i];
    }
    static const char *names[NFUNC] = {"arith", "props", "calls"};
    static const int64_t args[NFUNC] = {4000000, 2000000, 27};
    // warm-up interpreter run: fills the GETP feedback the JIT specialises on
    for (int k = 0; k < NFUNC; k++)
        run_interp(k, k == 2 ? 10 : 1000);

    const size_t cap = 65536;
    void *mem = mmap(NULL, cap, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (mem == MAP_FAILED) {
        mvmz_log("jitbench: mmap RWX failed: no JIT numbers");
        return -1;
    }
    Asm a = {mem, 0, cap};
    if (jit_compile(&a) != 0) {
        mvmz_log("jitbench: code buffer too small");
        munmap(mem, cap);
        return -1;
    }
    g_code = mem;
    g_tramp_fn = (Tramp)(void *)(g_code + g_tramp);
    mvmz_log("jitbench: %zu bytes of code; best of 3 runs per kernel", a.len);
    int ok = 1;
    for (int k = 0; k < NFUNC; k++) {
        int64_t ri, rj, rn;
        double ti = best_of(3, run_interp, k, args[k], &ri);
        double tj = best_of(3, run_jit, k, args[k], &rj);
        double tn = best_of(3, run_native, k, args[k], &rn);
        int same = ri == rj && ri == rn;
        ok &= same;
        mvmz_log("jitbench: %-5s interp %8.2f ms | jit %8.2f ms (%.2fx) | native %8.2f ms (%.2fx)%s", names[k], ti, tj,
                 ti / tj, tn, ti / tn, same ? "" : " RESULTS DIFFER");
    }
    munmap(mem, cap);
    return ok ? 0 : -1;
}

#else
int jitbench_run(void)
{
    mvmz_log("jitbench: x86-64 only");
    return -1;
}
#endif
