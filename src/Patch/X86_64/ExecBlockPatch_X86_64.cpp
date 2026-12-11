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
#include <algorithm>
#include <stddef.h>
#include <vector>

#include "X86InstrInfo.h"

#include "QBDI/Config.h"
#include "QBDI/Options.h"
#include "QBDI/State.h"
#include "Engine/LLVMCPU.h"
#include "ExecBlock/Context.h"
#include "Patch/ExecBlockPatch.h"
#include "Patch/PatchGenerator.h"
#include "Patch/PatchUtils.h"
#include "Patch/RelocatableInst.h"
#include "Patch/Types.h"
#include "Patch/X86_64/ExecBlockFlags_X86_64.h"
#include "Patch/X86_64/Layer2_X86_64.h"
#include "Utility/LogSys.h"
#include "Utility/System.h"

namespace QBDI {

RelocatableInst::UniquePtrVec getExecBlockPrologue(const LLVMCPU &llvmcpu) {
  RelocatableInst::UniquePtrVec prologue;

  // Save host SP
  append(prologue, SaveReg(Reg(REG_SP), Offset(offsetof(Context, hostSp)))
                       .genReloc(llvmcpu));
  // Load ptrGlobalContext once: Reg(1) is kept as a pivot to GlobalContext for
  // the whole prologue (FPR restore, FS/GS, EFLAGS, GPR restore)
  append(prologue, LoadReg(Reg(1), Offset(offsetof(Context, ptrGlobalContext)))
                       .genReloc(llvmcpu));
  // Load executeFlags once into Reg(0): it is tested by the FPU and FS/GS
  // checks below and never clobbered in between
  bool needExecuteFlagsFPU =
      not llvmcpu.hasOptions(Options::OPT_DISABLE_FPR) and
      not llvmcpu.hasOptions(Options::OPT_DISABLE_OPTIONAL_FPR);
#if defined(QBDI_ARCH_X86_64)
  bool needExecuteFlagsFSGS = llvmcpu.hasOptions(Options::OPT_ENABLE_FS_GS);
#else
  bool needExecuteFlagsFSGS = false;
#endif
  if (needExecuteFlagsFPU or needExecuteFlagsFSGS) {
    append(prologue, LoadReg(Reg(0), Offset(offsetof(Context, executeFlags)))
                         .genReloc(llvmcpu));
  }
  // Restore FPR
  if (not llvmcpu.hasOptions(Options::OPT_DISABLE_FPR)) {
    auto FXSTORInst = Fxrstor(Reg(1), offsetof(GlobalContext, fprState));
    if (not llvmcpu.hasOptions(Options::OPT_DISABLE_OPTIONAL_FPR)) {
      prologue.push_back(Test(Reg(0), ExecBlockFlags::needFPU));
      prologue.push_back(Je(FXSTORInst->getSize(llvmcpu)));
    }
    prologue.push_back(std::move(FXSTORInst));
    // target je needFPU
    if (isHostCPUFeaturePresent("avx")) {
      QBDI_DEBUG("AVX support enabled in guest context switches");
      RelocatableInst::UniquePtrVec restoreYMM;
      restoreYMM.push_back(Vinsertf128(
          llvm::X86::YMM0, Reg(1),
          offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm0), 1));
      restoreYMM.push_back(Vinsertf128(
          llvm::X86::YMM1, Reg(1),
          offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm1), 1));
      restoreYMM.push_back(Vinsertf128(
          llvm::X86::YMM2, Reg(1),
          offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm2), 1));
      restoreYMM.push_back(Vinsertf128(
          llvm::X86::YMM3, Reg(1),
          offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm3), 1));
      restoreYMM.push_back(Vinsertf128(
          llvm::X86::YMM4, Reg(1),
          offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm4), 1));
      restoreYMM.push_back(Vinsertf128(
          llvm::X86::YMM5, Reg(1),
          offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm5), 1));
      restoreYMM.push_back(Vinsertf128(
          llvm::X86::YMM6, Reg(1),
          offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm6), 1));
      restoreYMM.push_back(Vinsertf128(
          llvm::X86::YMM7, Reg(1),
          offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm7), 1));
#if defined(QBDI_ARCH_X86_64)
      restoreYMM.push_back(Vinsertf128(
          llvm::X86::YMM8, Reg(1),
          offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm8), 1));
      restoreYMM.push_back(Vinsertf128(
          llvm::X86::YMM9, Reg(1),
          offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm9), 1));
      restoreYMM.push_back(Vinsertf128(
          llvm::X86::YMM10, Reg(1),
          offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm10), 1));
      restoreYMM.push_back(Vinsertf128(
          llvm::X86::YMM11, Reg(1),
          offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm11), 1));
      restoreYMM.push_back(Vinsertf128(
          llvm::X86::YMM12, Reg(1),
          offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm12), 1));
      restoreYMM.push_back(Vinsertf128(
          llvm::X86::YMM13, Reg(1),
          offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm13), 1));
      restoreYMM.push_back(Vinsertf128(
          llvm::X86::YMM14, Reg(1),
          offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm14), 1));
      restoreYMM.push_back(Vinsertf128(
          llvm::X86::YMM15, Reg(1),
          offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm15), 1));
#endif // QBDI_ARCH_X86_64

      // don't restore if not needed
      if (not llvmcpu.hasOptions(Options::OPT_DISABLE_OPTIONAL_FPR)) {
        prologue.push_back(Test(Reg(0), ExecBlockFlags::needAVX));
        prologue.push_back(Je(std::accumulate(
            restoreYMM.begin(), restoreYMM.end(), std::size_t{0},
            [&](std::size_t sum, const RelocatableInst::UniquePtr &p) {
              return sum + p->getSize(llvmcpu);
            })));
      }
      prologue.insert(prologue.end(),
                      std::make_move_iterator(restoreYMM.begin()),
                      std::make_move_iterator(restoreYMM.end()));
      // target je needAVX
    }
  }
#if defined(QBDI_ARCH_X86_64)
  // if enable FS GS
  if (llvmcpu.hasOptions(Options::OPT_ENABLE_FS_GS)) {
    QBDI_REQUIRE_ABORT(isHostCPUFeaturePresent("fsgsbase"),
                       "Need CPU feature fsgsbase");

    prologue.push_back(Test(Reg(0), ExecBlockFlags::needFSGS));

    // Reg(1) holds ptrGlobalContext and must not be clobbered: use Reg(0)
    // and Reg(2) for the current host fs/gs instead of Reg(1)/Reg(2)
    RelocatableInst::UniquePtrVec fsgsBody;
    fsgsBody.push_back(
        LoadRegOffset(Reg(3), Reg(1), offsetof(GlobalContext, gprState.fs)));
    fsgsBody.push_back(
        LoadRegOffset(Reg(4), Reg(1), offsetof(GlobalContext, gprState.gs)));
    fsgsBody.push_back(Rdfsbase(Reg(0)));
    fsgsBody.push_back(Rdgsbase(Reg(2)));
    fsgsBody.push_back(Wrfsbase(Reg(3)));
    fsgsBody.push_back(Wrgsbase(Reg(4)));
    append(
        fsgsBody,
        SaveReg(Reg(0), Offset(offsetof(Context, hostFs))).genReloc(llvmcpu));
    append(
        fsgsBody,
        SaveReg(Reg(2), Offset(offsetof(Context, hostGs))).genReloc(llvmcpu));

    prologue.push_back(Je(getUniquePtrVecSize(fsgsBody, llvmcpu)));
    prologue.insert(prologue.end(), std::make_move_iterator(fsgsBody.begin()),
                    std::make_move_iterator(fsgsBody.end()));
  }
#endif // QBDI_ARCH_X86_64
  // Restore EFLAGS (Reg(1) still holds ptrGlobalContext)
  prologue.push_back(
      LoadRegOffset(Reg(0), Reg(1), offsetof(GlobalContext, gprState.eflags)));
  prologue.push_back(Pushr(Reg(0)));
  prologue.push_back(Popf());
  // Restore GPR (Reg(1) still holds ptrGlobalContext and is used as a pivot;
  // its own value is restored last, overwriting the pivot)
  for (unsigned int i = 0; i < NUM_GPR - 1; i++) {
    if (i == 1) {
      continue;
    }
    prologue.push_back(LoadRegOffset(
        Reg(i), Reg(1), offsetof(GlobalContext, gprState) + i * sizeof(rword)));
  }
  prologue.push_back(LoadRegOffset(
      Reg(1), Reg(1), offsetof(GlobalContext, gprState) + 1 * sizeof(rword)));
  // Jump selector
  prologue.push_back(JmpM(Offset(offsetof(Context, selector))));

  return prologue;
}

RelocatableInst::UniquePtrVec getExecBlockEpilogue(const LLVMCPU &llvmcpu) {
  RelocatableInst::UniquePtrVec epilogue;

  // Save GPR. Reg(1) is kept as a pivot to GlobalContext for the whole
  // epilogue (GPR save, EFLAGS, FS/GS, FPR save). Its own real value is
  // stashed locally first, then written back last through the pivot itself.
  append(epilogue, SaveReg(Reg(1), Offset::savedTemporaryRegister(Reg(1)))
                       .genReloc(llvmcpu));
  append(epilogue, LoadReg(Reg(1), Offset(offsetof(Context, ptrGlobalContext)))
                       .genReloc(llvmcpu));
  for (unsigned int i = 0; i < NUM_GPR - 1; i++) {
    if (i == 1) {
      continue;
    }
    epilogue.push_back(SaveRegOffset(
        Reg(i), Reg(1), offsetof(GlobalContext, gprState) + i * sizeof(rword)));
  }
  append(epilogue, LoadReg(Reg(0), Offset::savedTemporaryRegister(Reg(1)))
                       .genReloc(llvmcpu));
  epilogue.push_back(SaveRegOffset(
      Reg(0), Reg(1), offsetof(GlobalContext, gprState) + 1 * sizeof(rword)));
  // Restore host SP
  append(epilogue, LoadReg(Reg(REG_SP), Offset(offsetof(Context, hostSp)))
                       .genReloc(llvmcpu));
  // Load executeFlags once into Reg(5): it is tested by the FS/GS and FPU
  // checks below, and must survive the FS/GS block which clobbers Reg(0)
#if defined(QBDI_ARCH_X86_64)
  bool needExecuteFlagsFSGS = llvmcpu.hasOptions(Options::OPT_ENABLE_FS_GS);
#else
  bool needExecuteFlagsFSGS = false;
#endif
  bool needExecuteFlagsFPU =
      not llvmcpu.hasOptions(Options::OPT_DISABLE_FPR) and
      not llvmcpu.hasOptions(Options::OPT_DISABLE_OPTIONAL_FPR);
  if (needExecuteFlagsFSGS or needExecuteFlagsFPU) {
    append(epilogue, LoadReg(Reg(5), Offset(offsetof(Context, executeFlags)))
                         .genReloc(llvmcpu));
  }
  // Save EFLAGS (Reg(1) still holds ptrGlobalContext)
  epilogue.push_back(Pushf());
  epilogue.push_back(Popr(Reg(0)));
  epilogue.push_back(
      SaveRegOffset(Reg(0), Reg(1), offsetof(GlobalContext, gprState.eflags)));
#if defined(QBDI_ARCH_X86_64)
  // if enable FS GS
  if (llvmcpu.hasOptions(Options::OPT_ENABLE_FS_GS)) {
    QBDI_REQUIRE_ABORT(isHostCPUFeaturePresent("fsgsbase"),
                       "Need CPU feature fsgsbase");

    epilogue.push_back(Test(Reg(5), ExecBlockFlags::needFSGS));

    // Reg(1) holds ptrGlobalContext and must not be clobbered: use Reg(0)
    // and Reg(2) for the current host fs/gs instead of Reg(1)/Reg(2)
    RelocatableInst::UniquePtrVec fsgsBody;
    append(
        fsgsBody,
        LoadReg(Reg(3), Offset(offsetof(Context, hostFs))).genReloc(llvmcpu));
    append(
        fsgsBody,
        LoadReg(Reg(4), Offset(offsetof(Context, hostGs))).genReloc(llvmcpu));
    fsgsBody.push_back(Rdfsbase(Reg(0)));
    fsgsBody.push_back(Rdgsbase(Reg(2)));
    fsgsBody.push_back(Wrfsbase(Reg(3)));
    fsgsBody.push_back(Wrgsbase(Reg(4)));
    fsgsBody.push_back(
        SaveRegOffset(Reg(0), Reg(1), offsetof(GlobalContext, gprState.fs)));
    fsgsBody.push_back(
        SaveRegOffset(Reg(2), Reg(1), offsetof(GlobalContext, gprState.gs)));

    epilogue.push_back(Je(getUniquePtrVecSize(fsgsBody, llvmcpu)));
    epilogue.insert(epilogue.end(), std::make_move_iterator(fsgsBody.begin()),
                    std::make_move_iterator(fsgsBody.end()));
  }
#endif // QBDI_ARCH_X86_64
  // Save FPR (Reg(1) still holds ptrGlobalContext)
  if (not llvmcpu.hasOptions(Options::OPT_DISABLE_FPR)) {
    auto FXSAVEInst = Fxsave(Reg(1), offsetof(GlobalContext, fprState));
    if (not llvmcpu.hasOptions(Options::OPT_DISABLE_OPTIONAL_FPR)) {
      epilogue.push_back(Test(Reg(5), ExecBlockFlags::needFPU));
      epilogue.push_back(Je(FXSAVEInst->getSize(llvmcpu)));
    }
    epilogue.push_back(std::move(FXSAVEInst));
    // target je needFPU
    if (isHostCPUFeaturePresent("avx")) {
      QBDI_DEBUG("AVX support enabled in guest context switches");
      RelocatableInst::UniquePtrVec saveYMM;
      saveYMM.push_back(Vextractf128(
          Reg(1), offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm0),
          llvm::X86::YMM0, 1));
      saveYMM.push_back(Vextractf128(
          Reg(1), offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm1),
          llvm::X86::YMM1, 1));
      saveYMM.push_back(Vextractf128(
          Reg(1), offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm2),
          llvm::X86::YMM2, 1));
      saveYMM.push_back(Vextractf128(
          Reg(1), offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm3),
          llvm::X86::YMM3, 1));
      saveYMM.push_back(Vextractf128(
          Reg(1), offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm4),
          llvm::X86::YMM4, 1));
      saveYMM.push_back(Vextractf128(
          Reg(1), offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm5),
          llvm::X86::YMM5, 1));
      saveYMM.push_back(Vextractf128(
          Reg(1), offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm6),
          llvm::X86::YMM6, 1));
      saveYMM.push_back(Vextractf128(
          Reg(1), offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm7),
          llvm::X86::YMM7, 1));
#if defined(QBDI_ARCH_X86_64)
      saveYMM.push_back(Vextractf128(
          Reg(1), offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm8),
          llvm::X86::YMM8, 1));
      saveYMM.push_back(Vextractf128(
          Reg(1), offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm9),
          llvm::X86::YMM9, 1));
      saveYMM.push_back(Vextractf128(
          Reg(1), offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm10),
          llvm::X86::YMM10, 1));
      saveYMM.push_back(Vextractf128(
          Reg(1), offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm11),
          llvm::X86::YMM11, 1));
      saveYMM.push_back(Vextractf128(
          Reg(1), offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm12),
          llvm::X86::YMM12, 1));
      saveYMM.push_back(Vextractf128(
          Reg(1), offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm13),
          llvm::X86::YMM13, 1));
      saveYMM.push_back(Vextractf128(
          Reg(1), offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm14),
          llvm::X86::YMM14, 1));
      saveYMM.push_back(Vextractf128(
          Reg(1), offsetof(GlobalContext, fprState) + offsetof(FPRState, ymm15),
          llvm::X86::YMM15, 1));
#endif // QBDI_ARCH_X86_64

      // don't save if not needed
      if (not llvmcpu.hasOptions(Options::OPT_DISABLE_OPTIONAL_FPR)) {
        epilogue.push_back(Test(Reg(5), ExecBlockFlags::needAVX));
        epilogue.push_back(Je(std::accumulate(
            saveYMM.begin(), saveYMM.end(), std::size_t{0},
            [&](std::size_t sum, const RelocatableInst::UniquePtr &p) {
              return sum + p->getSize(llvmcpu);
            })));
      }
      epilogue.insert(epilogue.end(), std::make_move_iterator(saveYMM.begin()),
                      std::make_move_iterator(saveYMM.end()));
      // target je needAVX
    }
  }
  // return to host
  epilogue.push_back(Ret());

  return epilogue;
}

// Patch allowing to terminate a basic block early by writing address into
// DataBlock[Offset(RIP)]
RelocatableInst::UniquePtrVec getTerminator(const LLVMCPU &llvmcpu,
                                            rword address) {
  RelocatableInst::UniquePtrVec terminator;
  constexpr Offset reg0SavedOffset = Offset::savedTemporaryRegister(Reg(0));

  append(terminator, SaveReg(Reg(0), reg0SavedOffset).genReloc(llvmcpu));
  terminator.push_back(LoadImm::unique(Reg(0), address));
  append(terminator, SaveReg(Reg(0), Offset::savedPC()).genReloc(llvmcpu));
  append(terminator, LoadReg(Reg(0), reg0SavedOffset).genReloc(llvmcpu));

  return terminator;
}

} // namespace QBDI
