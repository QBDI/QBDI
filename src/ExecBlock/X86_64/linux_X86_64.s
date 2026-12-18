/*
 * This file is part of QBDI.
 *
 * Copyright 2017 - 2026 Quarkslab
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
.intel_syntax noprefix

.text

.hidden __qbdi_runCodeBlock
.globl  __qbdi_runCodeBlock

__qbdi_runCodeBlock:
    test rsi, 2;
    jz _skip_save_fpu;
    sub rsp, 8;
    stmxcsr [rsp];
    fnstcw [rsp+4];
_skip_save_fpu:
    push r15;
    push r14;
    push r13;
    push r12;
    push rbp;
    push rdx;
    push rsi;
    push rbx;
    test rsi, 2
    jz .Lqbdi_skip_fpr_restore
    fxrstor [rdx]
    test rsi, 1
    jz .Lqbdi_skip_fpr_restore
    vinsertf128 ymm0, ymm0, xmmword ptr [rdx+512], 1
    vinsertf128 ymm1, ymm1, xmmword ptr [rdx+528], 1
    vinsertf128 ymm2, ymm2, xmmword ptr [rdx+544], 1
    vinsertf128 ymm3, ymm3, xmmword ptr [rdx+560], 1
    vinsertf128 ymm4, ymm4, xmmword ptr [rdx+576], 1
    vinsertf128 ymm5, ymm5, xmmword ptr [rdx+592], 1
    vinsertf128 ymm6, ymm6, xmmword ptr [rdx+608], 1
    vinsertf128 ymm7, ymm7, xmmword ptr [rdx+624], 1
    vinsertf128 ymm8, ymm8, xmmword ptr [rdx+640], 1
    vinsertf128 ymm9, ymm9, xmmword ptr [rdx+656], 1
    vinsertf128 ymm10, ymm10, xmmword ptr [rdx+672], 1
    vinsertf128 ymm11, ymm11, xmmword ptr [rdx+688], 1
    vinsertf128 ymm12, ymm12, xmmword ptr [rdx+704], 1
    vinsertf128 ymm13, ymm13, xmmword ptr [rdx+720], 1
    vinsertf128 ymm14, ymm14, xmmword ptr [rdx+736], 1
    vinsertf128 ymm15, ymm15, xmmword ptr [rdx+752], 1
.Lqbdi_skip_fpr_restore:
    call rdi;
    pop rbx;
    pop rsi;
    pop rdx;
    pop rbp;
    pop r12;
    pop r13;
    pop r14;
    pop r15;
    test rsi, 2
    jz .Lqbdi_skip_fpr_backup
    fxsave [rdx]
    test rsi, 1
    jz .Lqbdi_skip_fpr_backup
    vextractf128 xmmword ptr [rdx+512], ymm0, 1
    vextractf128 xmmword ptr [rdx+528], ymm1, 1
    vextractf128 xmmword ptr [rdx+544], ymm2, 1
    vextractf128 xmmword ptr [rdx+560], ymm3, 1
    vextractf128 xmmword ptr [rdx+576], ymm4, 1
    vextractf128 xmmword ptr [rdx+592], ymm5, 1
    vextractf128 xmmword ptr [rdx+608], ymm6, 1
    vextractf128 xmmword ptr [rdx+624], ymm7, 1
    vextractf128 xmmword ptr [rdx+640], ymm8, 1
    vextractf128 xmmword ptr [rdx+656], ymm9, 1
    vextractf128 xmmword ptr [rdx+672], ymm10, 1
    vextractf128 xmmword ptr [rdx+688], ymm11, 1
    vextractf128 xmmword ptr [rdx+704], ymm12, 1
    vextractf128 xmmword ptr [rdx+720], ymm13, 1
    vextractf128 xmmword ptr [rdx+736], ymm14, 1
    vextractf128 xmmword ptr [rdx+752], ymm15, 1
.Lqbdi_skip_fpr_backup:
    test rsi, 2;
    jz _skip_restore_fpu;
    fninit;
    fldcw [rsp+4];
    ldmxcsr [rsp];
    add rsp, 8;
_skip_restore_fpu:
    cld;
    ret;

# mark stack as no-exec
.section	.note.GNU-stack,"",@progbits
