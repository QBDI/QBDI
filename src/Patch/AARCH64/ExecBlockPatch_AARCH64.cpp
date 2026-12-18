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
#include "AArch64InstrInfo.h"

#include "Engine/LLVMCPU.h"
#include "Patch/AARCH64/ExecBlockPatch_AARCH64.h"
#include "Patch/AARCH64/Layer2_AARCH64.h"
#include "Patch/AARCH64/PatchGenerator_AARCH64.h"
#include "Patch/AARCH64/RelocatableInst_AARCH64.h"
#include "Patch/ExecBlockPatch.h"
#include "Patch/RelocatableInst.h"

#include "Utility/LogSys.h"
#include "Utility/System.h"

#include "QBDI/Options.h"

namespace QBDI {

RelocatableInst::UniquePtrVec getExecBlockPrologue(const LLVMCPU &llvmcpu) {
  RelocatableInst::UniquePtrVec prologue;

  prologue.push_back(BTIc());

  // X28 is used to address the DataBlock
  prologue.push_back(SetBaseAddress::unique(Reg(28)));

  // Save return address
  // ===================
  prologue.push_back(StrPre(Reg(REG_LR), Reg(REG_SP), Constant(-16)));

  // Save Host SP
  // ============
  prologue.push_back(Mov(Reg(0), Reg(REG_SP)));
  prologue.push_back(Str(Reg(0), Reg(28), Offset(offsetof(Context, hostSp))));

  // Load GlobalContext pointer
  // ==========================
  prologue.push_back(
      Ldr(Reg(0), Reg(28), Constant(offsetof(Context, ptrGlobalContext))));

  static_assert(offsetof(GlobalContext, gprState) == 0);

  // Restore Stack and NZCV
  // ======================
  static_assert(offsetof(GPRState, sp) + 8 == offsetof(GPRState, nzcv));
  prologue.push_back(Ldp(Reg(1), Reg(2), Reg(0), offsetof(GPRState, sp)));
  prologue.push_back(WriteNZCV(Reg(2)));
  prologue.push_back(Mov(Reg(REG_SP), Reg(1)));

  // Restore LR and X29
  // ==================
  prologue.push_back(Ldp(Reg(29), Reg(30), Reg(0), offsetof(GPRState, x29)));

  // Skip restore of X28. It will be restore by the instrumented block if
  // needed.

  // Load other registers
  // ====================
  for (int i = 26; i >= 0; i -= 2) {
    if constexpr (is_macos or is_ios) {
      if (i == 18) {
        // skip x18 that is platform reserved
        prologue.push_back(Ldr(Reg(i + 1), Reg(0), (i + 1) * sizeof(rword)));
      } else {
        prologue.push_back(Ldp(Reg(i), Reg(i + 1), Reg(0), i * sizeof(rword)));
      }
    } else {
      prologue.push_back(Ldp(Reg(i), Reg(i + 1), Reg(0), i * sizeof(rword)));
    }
  }

  // Jump selector
  // =============
  prologue.push_back(
      Ldr(Reg(28), Reg(28), Offset(offsetof(Context, selector))));

  prologue.push_back(Br(Reg(28)));

  return prologue;
}

RelocatableInst::UniquePtrVec getExecBlockEpilogue(const LLVMCPU &llvmcpu) {
  RelocatableInst::UniquePtrVec epilogue;

  // X28 is used to address the DataBlock
  // The saved value of X28 is saved by the instrumented block
  // The epilogue is jitted at the end of the block
  epilogue.push_back(SetBaseAddress::unique(Reg(28)));

  // Save GPR from the guest
  // =======================
  // X0 is used as a pivot register to address the GlobalContext: stash its
  // real value locally, then save it last through the pivot.
  constexpr Offset reg0SavedOffset = Offset::savedTemporaryRegister(Reg(0));
  epilogue.push_back(Str(Reg(0), Reg(28), reg0SavedOffset));

  epilogue.push_back(
      Ldr(Reg(0), Reg(28), Constant(offsetof(Context, ptrGlobalContext))));
  static_assert(offsetof(GlobalContext, gprState) == 0);

  for (unsigned i = 2; i < 28; i += 2) {
    if constexpr (is_macos or is_ios) {
      if (i == 18) {
        // skip x18 that is platform reserved
        epilogue.push_back(Str(Reg(i + 1), Reg(0), (i + 1) * sizeof(rword)));
      } else {
        epilogue.push_back(Stp(Reg(i), Reg(i + 1), Reg(0), i * sizeof(rword)));
      }
    } else {
      epilogue.push_back(Stp(Reg(i), Reg(i + 1), Reg(0), i * sizeof(rword)));
    }
  }

  // Save X29 and LR
  // ===============
  epilogue.push_back(Stp(Reg(29), Reg(30), Reg(0), offsetof(GPRState, x29)));

  // Restore the real value of X0 and save it with X1
  // =================================================
  epilogue.push_back(Ldr(Reg(2), Reg(28), reg0SavedOffset));
  epilogue.push_back(Stp(Reg(2), Reg(1), Reg(0), 0));

  // Save stack and NZCV
  // ===================
  static_assert(offsetof(GPRState, sp) + 8 == offsetof(GPRState, nzcv));
  epilogue.push_back(ReadNZCV(Reg(2)));
  epilogue.push_back(Mov(Reg(1), Reg(REG_SP)));
  epilogue.push_back(Stp(Reg(1), Reg(2), Reg(0), offsetof(GPRState, sp)));

  // Restore Host SP
  // ===============
  epilogue.push_back(Ldr(Reg(0), Reg(28), Offset(offsetof(Context, hostSp))));

  epilogue.push_back(Mov(Reg(REG_SP), Reg(0)));

  // Return to host
  // ==============
  epilogue.push_back(LdrPost(Reg(REG_LR), Reg(REG_SP), Constant(16)));

  epilogue.push_back(Ret());
  return epilogue;
}

// Patch allowing to terminate a basic block early by writing address into
// DataBlock[Offset(PC)]
RelocatableInst::UniquePtrVec getTerminator(const LLVMCPU &llvmcpu,
                                            rword address) {
  RelocatableInst::UniquePtrVec terminator;

  // X28 is never restore by the prologue/epilogue.
  // It can be used as a temp register without needed to restore it
  // except when the instruction uses X28.
  // The Terminator is never include in a Patch, X28 is always available

  terminator.push_back(Mov(Reg(28), Constant(address)));
  terminator.push_back(Str(Reg(28), Offset::savedPC()));

  return terminator;
}

// Change ScratchRegister
RelocatableInst::UniquePtrVec
changeScratchRegister(const LLVMCPU &llvmcpu, RegLLVM oldSR, RegLLVM nextSR_) {

  QBDI_REQUIRE_ABORT(getGPRPosition(nextSR_) != ((size_t)-1),
                     "Unexpected next ScratchRegister {}",
                     llvmcpu.getRegisterName(nextSR_));

  Reg nextSR = getGPRPosition(nextSR_);

  // use X28
  Reg tmp = 28;
  QBDI_REQUIRE_ABORT(tmp != oldSR,
                     "Unexpected use of X28 as a ScratchRegister");
  QBDI_REQUIRE_ABORT(tmp != nextSR,
                     "Unexpected use of X28 as a ScratchRegister");

  RelocatableInst::UniquePtrVec changeReloc;

  changeReloc.push_back(RelocTag::unique(RelocTagChangeScratchRegister));

  // load the real value of the old SR
  changeReloc.push_back(NoReloc::unique(
      ldr(tmp, oldSR, offsetof(Context, scratchRegisterValue))));
  // backup the real value of the next SR
  changeReloc.push_back(NoReloc::unique(
      str(nextSR, oldSR, offsetof(Context, scratchRegisterValue))));
  // change the SR
  changeReloc.push_back(NoReloc::unique(movrr(nextSR, oldSR)));
  // restore the value of the old SR
  changeReloc.push_back(NoReloc::unique(movrr(oldSR, tmp)));
  // change the index of the SRregister
  changeReloc.push_back(NoReloc::unique(movri(tmp, nextSR.getID())));
  changeReloc.push_back(
      NoReloc::unique(str(tmp, nextSR, offsetof(Context, currentSROffset))));

  return changeReloc;
}

} // namespace QBDI
