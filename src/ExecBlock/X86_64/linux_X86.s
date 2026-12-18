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
    mov eax, [esp+4]
    mov ecx, [esp+8]
    mov edx, [esp+12]
    test ecx, 2;
    jz _skip_save_fpu;
    sub esp, 8;
    stmxcsr [esp];
    fnstcw [esp+4];
_skip_save_fpu:
    pushad;
    test ecx, 2
    jz .Lqbdi_skip_fpr_restore
    fxrstor [edx]
    test ecx, 1
    jz .Lqbdi_skip_fpr_restore
    vinsertf128 ymm0, ymm0, xmmword ptr [edx+512], 1
    vinsertf128 ymm1, ymm1, xmmword ptr [edx+528], 1
    vinsertf128 ymm2, ymm2, xmmword ptr [edx+544], 1
    vinsertf128 ymm3, ymm3, xmmword ptr [edx+560], 1
    vinsertf128 ymm4, ymm4, xmmword ptr [edx+576], 1
    vinsertf128 ymm5, ymm5, xmmword ptr [edx+592], 1
    vinsertf128 ymm6, ymm6, xmmword ptr [edx+608], 1
    vinsertf128 ymm7, ymm7, xmmword ptr [edx+624], 1
.Lqbdi_skip_fpr_restore:
    call eax;
    popad;
    test ecx, 2
    jz .Lqbdi_skip_fpr_backup
    fxsave [edx]
    test ecx, 1
    jz .Lqbdi_skip_fpr_backup
    vextractf128 xmmword ptr [edx+512], ymm0, 1
    vextractf128 xmmword ptr [edx+528], ymm1, 1
    vextractf128 xmmword ptr [edx+544], ymm2, 1
    vextractf128 xmmword ptr [edx+560], ymm3, 1
    vextractf128 xmmword ptr [edx+576], ymm4, 1
    vextractf128 xmmword ptr [edx+592], ymm5, 1
    vextractf128 xmmword ptr [edx+608], ymm6, 1
    vextractf128 xmmword ptr [edx+624], ymm7, 1
.Lqbdi_skip_fpr_backup:
    test ecx, 2;
    jz _skip_restore_fpu;
    fninit;
    fldcw [esp+4];
    ldmxcsr [esp];
    add esp, 8;
_skip_restore_fpu:
    cld;
    ret;

# mark stack as no-exec
.section	.note.GNU-stack,"",@progbits
