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

#include "Engine/LLVMCPU.h"

#include "Patch/ARM/ExecBlockPatch_ARM.h"
#include "Patch/ARM/Layer2_ARM.h"
#include "Patch/ARM/PatchGenerator_ARM.h"
#include "Patch/ARM/RelocatableInst_ARM.h"

#include "Utility/LogSys.h"
#include "Utility/System.h"

#include "QBDI/Options.h"
#include "QBDI/State.h"

namespace QBDI {

RelocatableInst::UniquePtrVec getExecBlockPrologue(const LLVMCPU &llvmcpu) {
  RelocatableInst::UniquePtrVec prologue;

  // prologue.push_back(Bkpt(CPUMode::ARM, 0));

  // Save host LR
  // ============
  prologue.push_back(Pushr1(CPUMode::ARM, Reg(REG_LR)));

  // Save host SP
  // ============
  append(prologue, SaveReg(Reg(REG_SP), Offset(offsetof(Context, hostSp)))
                       .genReloc(llvmcpu));

  // set R0 to the address of the dataBlock
  append(prologue, SetDataBlockAddress(Reg(0)).genReloc(llvmcpu));

  // set R0 to the address of the GlobalContext (begin of GPRState)
  // ===============================================================
  static_assert(offsetof(GlobalContext, gprState) == 0);
  prologue.push_back(NoReloc::unique(
      ldri12(Reg(0), Reg(0), offsetof(Context, ptrGlobalContext))));

  // Restore CPSR
  // ============
  prologue.push_back(
      NoReloc::unique(ldri12(Reg(1), Reg(0), offsetof(GPRState, cpsr))));
  prologue.push_back(Msr(CPUMode::ARM, Reg(1)));

  // Restore GPR
  // ===========

  prologue.push_back(
      LdmIA(CPUMode::ARM, Reg(0), /* R0-R12 + SP + LR */ 0b0111111111111111));

  // Jump selector
  // =============
  prologue.push_back(
      LoadDataBlock::unique(Reg(REG_PC), Offset(offsetof(Context, selector))));

  return prologue;
}

RelocatableInst::UniquePtrVec getExecBlockEpilogue(const LLVMCPU &llvmcpu) {
  RelocatableInst::UniquePtrVec epilogue;

  // R0 is used as a pivot register to address the GlobalContext: stash its
  // real value locally, then save it last through the pivot.
  constexpr Offset r0SavedOffset = Offset::savedTemporaryRegister(Reg(0));
  append(epilogue, SaveReg(Reg(0), r0SavedOffset).genReloc(llvmcpu));

  // set R0 to the address of the dataBlock, then load ptrGlobalContext
  append(epilogue, SetDataBlockAddress(Reg(0)).genReloc(llvmcpu));
  epilogue.push_back(NoReloc::unique(
      ldri12(Reg(0), Reg(0), offsetof(Context, ptrGlobalContext))));
  // Set R0 to GlobalContext::gprState.r1
  epilogue.push_back(Add(CPUMode::ARM, Reg(0), Reg(0),
                         Constant(offsetof(GlobalContext, gprState.r1))));

  // Save R1-R12 SP LR
  epilogue.push_back(
      StmIA(CPUMode::ARM, Reg(0), /* R1-R12 + SP + LR */ 0b0111111111111110));

  // Save CPSR
  // =========
  epilogue.push_back(Mrs(CPUMode::ARM, Reg(1)));
  epilogue.push_back(
      NoReloc::unique(stri12(Reg(1), Reg(0),
                             offsetof(GlobalContext, gprState.cpsr) -
                                 offsetof(GlobalContext, gprState.r1))));

  // Restore the real value of R0 and save it
  // =========================================
  append(epilogue, LoadReg(Reg(1), r0SavedOffset).genReloc(llvmcpu));
  epilogue.push_back(
      NoReloc::unique(stri12(Reg(1), Reg(0),
                             offsetof(GlobalContext, gprState.r0) -
                                 offsetof(GlobalContext, gprState.r1))));

  // Restore host SP
  // ===============
  append(epilogue, LoadReg(Reg(REG_SP), Offset(offsetof(Context, hostSp)))
                       .genReloc(llvmcpu));

  // Return to host
  // ==============
  epilogue.push_back(Popr1(CPUMode::ARM, Reg(REG_PC)));

  return epilogue;
}

// Patch allowing to terminate a basic block early by writing address into
// DataBlock[Offset(PC)]
RelocatableInst::UniquePtrVec getTerminator(const LLVMCPU &llvmcpu,
                                            rword address) {
  RelocatableInst::UniquePtrVec terminator;
  constexpr Offset lrSavedOffset = Offset::savedTemporaryRegister(Reg(REG_LR));

  // Set the LSB to the CPUMode
  if (llvmcpu.getCPUMode() == CPUMode::ARM) {
    address &= (~1);
  } else {
    address |= 1;
  }

  // for thumb, any register can be used to be the scratch register
  // except LR. Used LR to saved the next address
  append(terminator, SaveReg(Reg(REG_LR), lrSavedOffset).genReloc(llvmcpu));
  terminator.push_back(LoadImm::unique(Reg(REG_LR), address));
  append(terminator, SaveReg(Reg(REG_LR), Offset::savedPC()).genReloc(llvmcpu));
  append(terminator, LoadReg(Reg(REG_LR), lrSavedOffset).genReloc(llvmcpu));

  return terminator;
}

// Change ScratchRegister
RelocatableInst::UniquePtrVec
changeScratchRegister(const LLVMCPU &llvmcpu, RegLLVM oldSR, RegLLVM nextSR_) {

  QBDI_REQUIRE_ABORT(llvmcpu == CPUMode::Thumb,
                     "No scratch Register in ARM mode");

  QBDI_REQUIRE_ABORT(getGPRPosition(nextSR_) != ((size_t)-1),
                     "Unexpected next ScratchRegister {}",
                     llvmcpu.getRegisterName(nextSR_));

  Reg nextSR = getGPRPosition(nextSR_);

  // get another temporary register
  Reg tmp = 0;
  while (tmp == oldSR or tmp == nextSR) {
    tmp = tmp.getID() + 1;
  }

  RelocatableInst::UniquePtrVec changeReloc;

  changeReloc.push_back(RelocTag::unique(RelocTagChangeScratchRegister));

  // save the temporary register
  changeReloc.push_back(NoReloc::unique(
      t2stri12(tmp, oldSR, Offset::savedTemporaryRegister(tmp))));
  // load the real value of the old SR
  changeReloc.push_back(NoReloc::unique(
      t2ldri12(tmp, oldSR, offsetof(Context, scratchRegisterValue))));
  // backup the real value of the next SR
  changeReloc.push_back(NoReloc::unique(
      t2stri12(nextSR, oldSR, offsetof(Context, scratchRegisterValue))));
  // change the SR
  changeReloc.push_back(NoReloc::unique(tmovr(nextSR, oldSR)));
  // restore the value of the old SR
  changeReloc.push_back(NoReloc::unique(tmovr(oldSR, tmp)));
  // change the index of the SRregister
  changeReloc.push_back(NoReloc::unique(t2movi(tmp, nextSR.getID())));
  changeReloc.push_back(NoReloc::unique(
      t2stri12(tmp, nextSR, offsetof(Context, currentSROffset))));
  // restore the temporary register
  changeReloc.push_back(NoReloc::unique(
      t2ldri12(tmp, nextSR, Offset::savedTemporaryRegister(tmp))));

  return changeReloc;
}

} // namespace QBDI
