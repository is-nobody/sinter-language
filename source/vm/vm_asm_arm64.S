# source/vm/vm_asm_arm64.S
# Implementation of ASM arm64 VM for Sinter language
# https://github.com/is-nobody/sinter-language
# MIT license

# Minimal arm64 sibling of vm_asm_x86-64.S: same structure (dispatch table,
# helpers, per-handler replicated dispatch, gate-pair export) but only the
# math opcodes (OP_ADD..OP_DEC, 6..18) are implemented; every other slot is
# a stub that parks the kernel. The c interpreter loop drives it through
# vm_c_loop's VM_ASM_BURST_LABEL: whenever the c dispatch reaches an
# arithmetic opcode it calls vm_asm_arm64_run, the kernel consumes the
# whole consecutive run of math instructions natively, parks at the first
# non-arithmetic opcode, and the c loop continues from there. Math never
# executes in c, everything else runs in c at full speed.
#
# Note: '#' mid-line is an immediate prefix in arm64 gas, so every
# trailing comment here uses the '//' spelling.

# cross-platform layer, resolved by the C preprocessor on every host:
#   EXT(name)  exported symbol: Mach-O prefixes C symbols with _
#   CC(name)   call target: the arm64 procedure call standard is identical
#              on Linux, macOS and Windows-ARM, so the kernel calls the C
#              functions directly and needs no sysv_abi shim layer
#ifdef __APPLE__
#define EXT(n) _##n
#else
#define EXT(n) n
#endif
#define CC(n) n

# struct offsets shared by the dispatcher, handlers, and helpers
# (regenerated per host by the cmake offset target: pthread mutex sizes
# differ between x86-64 and arm64, so the values are host-specific)
#include "vm_asm_offsets.inc"

# bool vm_asm_arm64_handles(int opcode) — ownership query for the c side
    .globl  EXT(vm_asm_arm64_handles)
#if defined(__ELF__)
    .type   vm_asm_arm64_handles, @function
#endif
EXT(vm_asm_arm64_handles):
    cmp    w0, #6
    b.lo   1f
    cmp    w0, #18                       // 6..18 arith: ours
    b.hi   1f
    mov    w0, #1
    ret
1:  mov    w0, #0                        // everything else: c fallback
    ret
#if defined(__ELF__)
    .size EXT(vm_asm_arm64_handles), .-vm_asm_arm64_handles
#endif

# vm_asm_arm64_run(vm, ip): consumes the arithmetic run starting at ip
# (the caller guarantees ip is OP_ADD..OP_DEC) and returns the parked ip —
# the first non-arithmetic instruction, or wherever the run legally stops
#
# the kernel is a deliberately lean AAPCS64 function: all of its state
# rides in argument and caller-saved registers, and the hot path executes
# no bl at all — x30 survives from entry to the final ret untouched, so
# the kernel needs zero save/restore traffic and a burst entry costs
# little more than a plain call. the register residency:
#   x0   VM*
#   x1   ip — the current Instruction*
#   x2   regs — vm->registers (stable for the whole run: only CALL/RETURN
#         switch frames or grow the pool, and those opcodes park the kernel)
#   x3   dispatch table base
#   x4   QNAN_BITS nan-boxing mask
#   w5-w12, d0-d3 (x13-x15) caller-saved scratch — the hot path never
#   calls, so the values survive from instruction to instruction
# the only calls are the cold tails' .Ldec_ref (free / table_destroy /
# value_decref); SPILL_KERNEL parks x0-x4, x30 and the live result around
# them, so x29/x30 come back exactly as the c caller left them
    .globl  EXT(vm_asm_arm64_run)
#if defined(__ELF__)
    .type   vm_asm_arm64_run, @function
#endif
EXT(vm_asm_arm64_run):
    ldr    x2, [x0, #VM_registers]
    adrp   x3, EXT(vm_asm_opcode_table)
    add    x3, x3, :lo12:EXT(vm_asm_opcode_table)
    movz   x4, #((QNAN_BITS >> 48) & 0xFFFF), lsl #48
.Ldispatch:
    // entry point only: per-slice, not per-instruction, so the shared site
    // costs nothing here
    ldr    w9, [x1]                      // opcode
    ldr    x10, [x3, w9, uxtw #3]
    br     x10
asm_kernel_done:
    mov    x0, x1                        // return the parked ip to the c loop
    ret                                   // x30 still holds the c return address
#if defined(__ELF__)
    .size EXT(vm_asm_arm64_run), .-vm_asm_arm64_run
#endif

# dispatch — decode and jump to the next handler. replicated at every call
# site instead of shared: each instantiation gets its own indirect branch
# and therefore its own predictor entry, so opcode transitions stop
# aliasing through one history slot
    .macro DISPATCH
    ldr    w9, [x1]
    ldr    x10, [x3, w9, uxtw #3]
    br     x10
    .endm

# nexti — advance one 16-byte instruction, decode, dispatch
    .macro NEXTI
    add    x1, x1, #16
    ldr    w9, [x1]
    ldr    x10, [x3, w9, uxtw #3]
    br     x10
    .endm

# spill/refill — the cold tails' frame around their single .Ldec_ref call:
# parks the kernel state, the link register, the fp-domain result (d2) and
# the gpr-domain result (x6). sp stays 16-byte aligned for the c call.
# .Ldec_ref preserves w9-w11, so the handler operand indices survive too
    .macro SPILL_KERNEL
    stp    x0, x1, [sp, #-64]!
    stp    x2, x3, [sp, #16]
    stp    x4, x30, [sp, #32]
    str    d2, [sp, #48]
    str    x6, [sp, #56]
    .endm
    .macro REFILL_KERNEL
    ldr    d2, [sp, #48]
    ldr    x6, [sp, #56]
    ldp    x4, x30, [sp, #32]
    ldp    x2, x3, [sp, #16]
    ldp    x0, x1, [sp], #64
    .endm

# .Ldec_ref — inline value_decref
# in: x0 = value, x4 = QNAN_BITS; preserves w9-w11; clobbers x0-x8. each
# path that calls C keeps sp 16-byte aligned and saves x30, which a plain
# local bl would otherwise destroy
.Ldec_ref:
    and    x1, x0, x4
    cmp    x1, x4
    b.ne   .Ldec_ret                      // plain number: no-op
    lsr    x1, x0, #48
    and    x1, x1, #7                     // tag = (v >> 48) & 7
    cmp    w1, #TAG_STRING
    b.eq   .Ldec_string
    cmp    w1, #TAG_TABLE
    b.eq   .Ldec_table
    cmp    w1, #TAG_FUTURE
    b.eq   .Ldec_future
.Ldec_ret:
    ret                                   // none/BOOL/FUNCTION/NAN: no-op
.Ldec_string:
    str    x30, [sp, #-16]!               // keep sp 16-aligned for the call
    movz   x2, #(PTR_MASK & 0xFFFF)
    movk   x2, #((PTR_MASK >> 16) & 0xFFFF), lsl #16
    movk   x2, #((PTR_MASK >> 32) & 0xFFFF), lsl #32
    and    x0, x0, x2
    ldr    w1, [x0]                       // header.ref_count
    movz   x3, #0x7FFF
    movk   x3, #0x7FFF, lsl #16           // 0x7FFFFFFF: interned immortal
    cmp    w1, w3
    b.eq   .Ldec_string_done
    sub    w1, w1, #1
    str    w1, [x0]
    cbnz   w1, .Ldec_string_done
    bl     CC(free)                       // free the string object
.Ldec_string_done:
    ldr    x30, [sp], #16
    ret
.Ldec_table:
    str    x30, [sp, #-16]!
    movz   x2, #(PTR_MASK & 0xFFFF)
    movk   x2, #((PTR_MASK >> 16) & 0xFFFF), lsl #16
    movk   x2, #((PTR_MASK >> 32) & 0xFFFF), lsl #32
    and    x0, x0, x2
    ldr    w1, [x0]                       // header.ref_count
    sub    w1, w1, #1                     // --header.ref_count
    str    w1, [x0]
    cbnz   w1, .Ldec_table_done
    bl     CC(table_destroy)              // destroy the table
.Ldec_table_done:
    ldr    x30, [sp], #16
    ret
.Ldec_future:
    // rare: full c semantics with the tagged value
    str    x30, [sp, #-16]!
    bl     CC(value_decref)
    ldr    x30, [sp], #16
    ret

# shared cold tails for the arithmetic handlers. contracts:
#   .Lbin_decold  old dest was tagged; w9 = dst, d2 = result
#   .Lbin_nan_reg NaN result, register form; w10 = a-idx, w11 = b-idx,
#                 d2 = raw result bits (both operands get the tag test)
#   .Lbin_nan_imm NaN result, immediate form; w10 = a-idx only
.Lbin_decold:
    SPILL_KERNEL
    ldr    x0, [x2, w9, uxtw #3]         // old value — slot untouched by the call
    bl     .Ldec_ref
    REFILL_KERNEL
    str    d2, [x2, w9, uxtw #3]
    NEXTI
.Lbin_nan_reg:
    fmov   x6, d2                        // raw NaN bits
    ldr    x7, [x2, w10, uxtw #3]        // av
    ldr    x8, [x2, w11, uxtw #3]        // bv
    orr    x7, x7, x8
    and    x7, x7, x4
    cmp    x7, x4
    b.ne   .Lbin_nan_reenc                // plain operands: tag the NaN
    mov    x7, x4                         // TAG_NONE_ENC == QNAN_BITS
    b      .Lbin_nan_store
.Lbin_nan_imm:
    fmov   x6, d2
    ldr    x7, [x2, w10, uxtw #3]        // av
    and    x7, x7, x4
    cmp    x7, x4
    b.ne   .Lbin_nan_reenc
    mov    x7, x4                         // tagged operand -> NONE
    b      .Lbin_nan_store
.Lbin_nan_reenc:
    movz   x7, #((TAG_NAN_ENC >> 48) & 0xFFFF), lsl #48
    lsr    x6, x6, #63                    // sign bit of the hardware NaN
    orr    x7, x7, x6
.Lbin_nan_store:
    ldr    x8, [x2, w9, uxtw #3]         // old value — slot untouched by the call
    and    x8, x8, x4
    cmp    x8, x4
    b.ne   .Lbin_nan_plain                // plain old: store only
    mov    x6, x7                         // park the final value across the call
    SPILL_KERNEL
    ldr    x0, [x2, w9, uxtw #3]
    bl     .Ldec_ref                      // tagged old
    REFILL_KERNEL
    mov    x7, x6
.Lbin_nan_plain:
    str    x7, [x2, w9, uxtw #3]
    NEXTI

# handler template macro, instantiated below in opcode order. binop \NAME \INS
# computes regs[dst] = regs[a] OP regs[b] as doubles. a self-compare sieves
# NaN results out of the fast path; the integer tag test of the old value
# issues between the fcmp and its consumer, filling the fp-flag latency
# (arm64 has one NZCV: the two tests must not interleave their compares)
    .macro BINOP NAME, INS
.Lop_\NAME:
    ldp    w9, w10, [x1, #4]              // dst, a — one fused pair load
    ldr    w11, [x1, #12]                 // b
    ldr    d0, [x2, w10, uxtw #3]
    ldr    d1, [x2, w11, uxtw #3]
    \INS   d2, d0, d1                     // d2 = a OP b
    ldr    x12, [x2, w9, uxtw #3]         // old value — test copy only
    fcmp   d2, d2                         // unordered iff the result is NaN
    and    x12, x12, x4
    b.vs   .Lnan_\NAME                    // rare: classify below
    cmp    x12, x4
    b.eq   .Ldecold_\NAME                 // rare: tagged old -> deferred store
    str    d2, [x2, w9, uxtw #3]          // regs[dst] = result, straight from fp
    NEXTI
.Ldecold_\NAME:
    b      .Lbin_decold                   // shared tail
.Lnan_\NAME:
    b      .Lbin_nan_reg                  // shared tail
    .endm

# immop \NAME \INS — immediate math: regs[dst] = regs[a] OP (double)imm
    .macro IMMOP NAME, INS
.Lop_\NAME:
    ldp    w9, w10, [x1, #4]              // dst, a
    ldr    w11, [x1, #12]                 // imm (0-65535 per the bytecode spec)
    ldr    d0, [x2, w10, uxtw #3]
    scvtf  d3, w11                        // d3 = (double)imm, signed like the c
    \INS   d2, d0, d3                     // d2 = a OP imm
    ldr    x12, [x2, w9, uxtw #3]         // old value — test copy only
    fcmp   d2, d2
    and    x12, x12, x4
    b.vs   .Lnan_\NAME
    cmp    x12, x4
    b.eq   .Ldecold_\NAME
    str    d2, [x2, w9, uxtw #3]
    NEXTI
.Ldecold_\NAME:
    b      .Lbin_decold
.Lnan_\NAME:
    b      .Lbin_nan_imm
    .endm

# OP_ADD (6) / OP_SUB (7) / OP_MUL (8) / OP_DIV (9)
    .p2align 4
    BINOP add, fadd
    .p2align 4
    BINOP sub, fsub
    .p2align 4
    BINOP mul, fmul
    .p2align 4
    BINOP div, fdiv

# OP_MOD (10): fmod via trunc-remainder, r = a - trunc(a/b)*b, exact in
# double — the same identity the x86-64 kernel uses (vroundsd $11) so both
# asm kernels agree bit-for-bit; avoids the libm call on the hot path
    .p2align 4
.Lop_mod:
    ldp    w9, w10, [x1, #4]
    ldr    w11, [x1, #12]
    ldr    d0, [x2, w10, uxtw #3]
    ldr    d1, [x2, w11, uxtw #3]
    fdiv   d2, d0, d1                     // q = a / b
    frintz d3, d2                         // n = trunc(q)
    fmul   d3, d3, d1                     // n * b
    fsub   d2, d0, d3                     // r = a - n*b == fmod(a,b)
    ldr    x12, [x2, w9, uxtw #3]
    fcmp   d2, d2
    and    x12, x12, x4
    b.vs   .Lnan_mod
    cmp    x12, x4
    b.eq   .Ldecold_mod
    str    d2, [x2, w9, uxtw #3]
    NEXTI
.Ldecold_mod:
    b      .Lbin_decold
.Lnan_mod:
    b      .Lbin_nan_reg

# OP_ADD_IMM (11) / OP_SUB_IMM (12) / OP_MUL_IMM (13) / OP_DIV_IMM (14)
    .p2align 4
    IMMOP add_imm, fadd
    .p2align 4
    IMMOP sub_imm, fsub
    .p2align 4
    IMMOP mul_imm, fmul
    .p2align 4
    IMMOP div_imm, fdiv

# OP_MOD_IMM (15)
    .p2align 4
.Lop_mod_imm:
    ldp    w9, w10, [x1, #4]
    ldr    w11, [x1, #12]
    ldr    d0, [x2, w10, uxtw #3]
    scvtf  d3, w11                        // (double)imm
    fdiv   d4, d0, d3                     // q = a / imm
    frintz d4, d4                         // n = trunc(q)
    fmul   d4, d4, d3                     // n * imm
    fsub   d2, d0, d4                     // r = a - n*imm
    ldr    x12, [x2, w9, uxtw #3]
    fcmp   d2, d2
    and    x12, x12, x4
    b.vs   .Lnan_mod_imm
    cmp    x12, x4
    b.eq   .Ldecold_mod_imm
    str    d2, [x2, w9, uxtw #3]
    NEXTI
.Ldecold_mod_imm:
    b      .Lbin_decold
.Lnan_mod_imm:
    b      .Lbin_nan_imm

# OP_NEG (16): plain doubles flip the sign bit in the integer domain —
# exact for every non-NaN input, and register slots never hold a raw
# hardware NaN (MAKE_NUMBER re-encodes NaN with the TAG_NAN tag)
    .p2align 4
.Lop_neg:
    ldp    w9, w10, [x1, #4]              // dst, src
    ldr    x12, [x2, w10, uxtw #3]        // av bits — kept for the flip
    and    x13, x12, x4
    ldr    x14, [x2, w9, uxtw #3]        // old value — test copy only
    cmp    x13, x4
    b.eq   .Lneg_tagged                   // av tagged: c yields none
    and    x14, x14, x4
    cmp    x14, x4
    b.eq   .Lneg_dec                      // old tagged: release before store
    movz   x5, #0x8000, lsl #48           // sign mask, rebuilt: only NEG uses it
    eor    x12, x12, x5                   // flip sign bit: exact -a
    str    x12, [x2, w9, uxtw #3]
    NEXTI
.Lneg_dec:
    movz   x5, #0x8000, lsl #48
    eor    x12, x12, x5
    mov    x6, x12                        // park the flipped value
    SPILL_KERNEL
    ldr    x0, [x2, w9, uxtw #3]         // old copy is intact
    bl     .Ldec_ref
    REFILL_KERNEL
    str    x6, [x2, w9, uxtw #3]
    NEXTI
.Lneg_tagged:
    and    x14, x14, x4
    cmp    x14, x4
    b.eq   1f                             // old tagged: release
    str    x4, [x2, w9, uxtw #3]         // TAG_NONE_ENC == QNAN_BITS
    NEXTI
1:  SPILL_KERNEL
    ldr    x0, [x2, w9, uxtw #3]
    bl     .Ldec_ref
    REFILL_KERNEL
    str    x4, [x2, w9, uxtw #3]         // none
    NEXTI

# OP_INC (17) / OP_DEC (18) — whole op stays in the fp domain: load as a
# scalar double, tag-test by self-compare (raw numbers are never NaN, so
# unordered <=> tagged), add/subtract, store. a gpr detour for the tag test
# would cost a domain crossing on every loop-counter bump
    .macro INCDEC NAME, INS
.Lop_\NAME:
    ldr    w9, [x1, #4]
    ldr    d0, [x2, w9, uxtw #3]         // fp load: no gpr detour
    fcmp   d0, d0                         // unordered <=> the slot holds a tag
    b.vs   .Ltagged_\NAME
    fmov   d1, #1.0
    \INS   d0, d0, d1
    str    d0, [x2, w9, uxtw #3]
    NEXTI
.Ltagged_\NAME:
    SPILL_KERNEL
    ldr    x0, [x2, w9, uxtw #3]         // value (dec_ref arg)
    bl     .Ldec_ref
    REFILL_KERNEL
    str    x4, [x2, w9, uxtw #3]         // TAG_NONE_ENC == QNAN_BITS
    NEXTI
    .endm

    .p2align 4
    INCDEC inc, fadd
    .p2align 4
    INCDEC dec, fsub

# .Lop_stub — the fallback for every opcode the kernel does not implement
# (yet): park immediately, exactly like the x86-64 kernel's .Lop_bail. the
# c interpreter loop calls the kernel from its VM_ASM_BURST_LABEL with a
# math opcode in hand; parking hands the non-arithmetic ip back and the c
# loop continues from there, so no c fallback runs inside the kernel
    .p2align 4
.Lop_stub:
    b      asm_kernel_done

# 256-slot opcode dispatch table: math opcodes run in the kernel, every
# other slot parks through the c-fallback stub until it is implemented natively
    .data
    .balign 16
    .globl  EXT(vm_asm_opcode_table)
EXT(vm_asm_opcode_table):
    .quad .Lop_stub               // 0 OP_MOVE
    .quad .Lop_stub               // 1 OP_LOAD_CONST
    .quad .Lop_stub               // 2 OP_LOAD_NUM_IMM
    .quad .Lop_stub               // 3 OP_LOAD_NUM
    .quad .Lop_stub               // 4 OP_LOAD_BOOL
    .quad .Lop_stub               // 5 OP_LOAD_NONE
    .quad .Lop_add                // 6 OP_ADD
    .quad .Lop_sub                // 7 OP_SUB
    .quad .Lop_mul                // 8 OP_MUL
    .quad .Lop_div                // 9 OP_DIV
    .quad .Lop_mod                // 10 OP_MOD
    .quad .Lop_add_imm            // 11 OP_ADD_IMM
    .quad .Lop_sub_imm            // 12 OP_SUB_IMM
    .quad .Lop_mul_imm            // 13 OP_MUL_IMM
    .quad .Lop_div_imm            // 14 OP_DIV_IMM
    .quad .Lop_mod_imm            // 15 OP_MOD_IMM
    .quad .Lop_neg                // 16 OP_NEG
    .quad .Lop_inc                // 17 OP_INC
    .quad .Lop_dec                // 18 OP_DEC
    .quad .Lop_stub               // 19 OP_JUMP
    .quad .Lop_stub               // 20 OP_JUMP_IF_FALSE
    .quad .Lop_stub               // 21 OP_JUMP_IF_EQ
    .quad .Lop_stub               // 22 OP_JUMP_IF_NEQ
    .quad .Lop_stub               // 23 OP_JUMP_IF_EQ_NUM
    .quad .Lop_stub               // 24 OP_JUMP_IF_NEQ_NUM
    .quad .Lop_stub               // 25 OP_JUMP_IF_LT
    .quad .Lop_stub               // 26 OP_JUMP_IF_GT
    .quad .Lop_stub               // 27 OP_JUMP_IF_LTE
    .quad .Lop_stub               // 28 OP_JUMP_IF_GTE
    .quad .Lop_stub               // 29 OP_JUMP_IF_EQ_IMM
    .quad .Lop_stub               // 30 OP_JUMP_IF_NEQ_IMM
    .quad .Lop_stub               // 31 OP_JUMP_IF_LT_IMM
    .quad .Lop_stub               // 32 OP_JUMP_IF_GT_IMM
    .quad .Lop_stub               // 33 OP_JUMP_IF_LTE_IMM
    .quad .Lop_stub               // 34 OP_JUMP_IF_GTE_IMM
    .quad .Lop_stub               // 35 OP_JUMP_IF_NONE
    .quad .Lop_stub               // 36 OP_JUMP_IF_NOT_NONE
    .quad .Lop_stub               // 37 OP_JUMP_MATCH_NUM
    .quad .Lop_stub               // 38 OP_JUMP_MATCH_STR
    .quad .Lop_stub               // 39 OP_JUMP_MATCH_BOOL
    .quad .Lop_stub               // 40 OP_JUMP_MATCH_NONE
    .quad .Lop_stub               // 41 OP_JUMP_TABLE
    .quad .Lop_stub               // 42 OP_SWITCH_STR
    .quad .Lop_stub               // 43 OP_SWITCH_NUM
    .quad .Lop_stub               // 44 OP_CMP_EQ
    .quad .Lop_stub               // 45 OP_CMP_NEQ
    .quad .Lop_stub               // 46 OP_CMP_EQ_NUM
    .quad .Lop_stub               // 47 OP_CMP_NEQ_NUM
    .quad .Lop_stub               // 48 OP_CMP_LT
    .quad .Lop_stub               // 49 OP_CMP_GT
    .quad .Lop_stub               // 50 OP_CMP_LTE
    .quad .Lop_stub               // 51 OP_CMP_GTE
    .quad .Lop_stub               // 52 OP_FOR_INIT
    .quad .Lop_stub               // 53 OP_FOR_NEXT
    .quad .Lop_stub               // 54 OP_FOR_NEXT_LOOP
    .quad .Lop_stub               // 55 OP_TABLE_ITER_INIT
    .quad .Lop_stub               // 56 OP_TABLE_ITER_NEXT
    .quad .Lop_stub               // 57 OP_TABLE_ITER_NEXT_KV
    .quad .Lop_stub               // 58 OP_POP_ITER
    .quad .Lop_stub               // 59 OP_POP_TABLE_ITER
    .quad .Lop_stub               // 60 OP_TABLE_GET
    .quad .Lop_stub               // 61 OP_TABLE_GET_CONST
    .quad .Lop_stub               // 62 OP_TABLE_GET_INT
    .quad .Lop_stub               // 63 OP_TABLE_GET_NUM
    .quad .Lop_stub               // 64 OP_TABLE_GET_KEY_STR
    .quad .Lop_stub               // 65 OP_TABLE_SET
    .quad .Lop_stub               // 66 OP_TABLE_SET_CONST
    .quad .Lop_stub               // 67 OP_TABLE_SET_INT
    .quad .Lop_stub               // 68 OP_TABLE_SET_NUM
    .quad .Lop_stub               // 69 OP_TABLE_SET_KEY_STR
    .quad .Lop_stub               // 70 OP_TABLE_APPEND
    .quad .Lop_stub               // 71 OP_NEW_TABLE
    .quad .Lop_stub               // 72 OP_LOAD_TABLE
    .quad .Lop_stub               // 73 OP_CONCAT
    .quad .Lop_stub               // 74 OP_AND
    .quad .Lop_stub               // 75 OP_OR
    .quad .Lop_stub               // 76 OP_PUSH_ARG
    .quad .Lop_stub               // 77 OP_CALL
    .quad .Lop_stub               // 78 OP_CALL_BUILTIN
    .quad .Lop_stub               // 79 OP_CALL_0
    .quad .Lop_stub               // 80 OP_CALL_1
    .quad .Lop_stub               // 81 OP_CALL_2
    .quad .Lop_stub               // 82 OP_RETURN
    .quad .Lop_stub               // 83 OP_RETURN_NUM
    .quad .Lop_stub               // 84 OP_RETURN_NUM_IMM
    .quad .Lop_stub               // 85 OP_RETURN_BOOL
    .quad .Lop_stub               // 86 OP_RETURN_NONE
    .quad .Lop_stub               // 87 OP_AWAIT
    .quad .Lop_stub               // 88 OP_ASYNC_CALL_BUILTIN
    .quad .Lop_stub               // 89 OP_ASYNC_CALL
    .quad .Lop_stub               // 90 OP_LOAD_GLOBAL
    .quad .Lop_stub               // 91 OP_STORE_GLOBAL
    .quad .Lop_stub               // 92 OP_HALT
    .rept  163                      // 93..255: unused opcodes
    .quad .Lop_stub
    .endr

# vm_asm_gate_pairs — {opcode, gated entry, gate-CC(free) entry}
# the arm64 kernel implements no loop-entry opcodes (they all run through
# the c fallback, where the jit hooks gate themselves), so the list is empty
    .globl  EXT(vm_asm_gate_pairs)
    .balign 8
EXT(vm_asm_gate_pairs):
    .quad  -1, 0, 0

# mark the stack non-executable
#if defined(__ELF__)
    .section .note.GNU-stack,"",@progbits
#endif
