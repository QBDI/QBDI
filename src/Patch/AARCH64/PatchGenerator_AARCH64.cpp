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
#include <stdint.h>
#include <stdlib.h>
#include <utility>

#include "Target/AArch64/AArch64Subtarget.h"
#include "Target/AArch64/MCTargetDesc/AArch64AddressingModes.h"
#include "llvm/MC/MCInst.h"

#include "Engine/LLVMCPU.h"
#include "Patch/AARCH64/InstInfo_AARCH64.h"
#include "Patch/AARCH64/Layer2_AARCH64.h"
#include "Patch/AARCH64/MemoryAccess_AARCH64.h"
#include "Patch/AARCH64/PatchGenerator_AARCH64.h"
#include "Patch/AARCH64/RelocatableInst_AARCH64.h"
#include "Patch/InstInfo.h"
#include "Patch/Patch.h"
#include "Patch/RelocatableInst.h"
#include "Patch/TempManager.h"
#include "Patch/Types.h"
#include "Utility/LogSys.h"

namespace QBDI {

constexpr Offset x28SavedOffset = Offset::savedTemporaryRegister(Reg(28));

template <typename T>
RelocatableInst::UniquePtrVec
PureEval<T>::generate(const Patch &patch, TempManager &temp_manager) const {
  return this->genReloc(*patch.llvmcpu);
}

template RelocatableInst::UniquePtrVec
PureEval<AutoClone<PatchGenerator, FullRegisterRestore>>::generate(
    const Patch &patch, TempManager &temp_manager) const;
template RelocatableInst::UniquePtrVec
PureEval<AutoClone<PatchGenerator, FullRegisterReset>>::generate(
    const Patch &patch, TempManager &temp_manager) const;
template RelocatableInst::UniquePtrVec
PureEval<AutoClone<PatchGenerator, GenBTI>>::generate(
    const Patch &patch, TempManager &temp_manager) const;

// Generic PatchGenerator that must be implemented by each target

// TargetPrologue
// ==============

RelocatableInst::UniquePtrVec
TargetPrologue::genReloc(const Patch &patch) const {

  RelocatableInst::UniquePtrVec p = GenBTI().genReloc(*patch.llvmcpu);

  // If the instruction uses X28, restore it
  if (patch.regUsage[28] != 0) {
    append(p, LoadReg(Reg(28), x28SavedOffset).genReloc(*patch.llvmcpu));
  }

  return p;
}

// JmpEpilogue
// ===========

RelocatableInst::UniquePtrVec
JmpEpilogue::genReloc(const LLVMCPU &llvmcpu) const {

  return conv_unique<RelocatableInst>(EpilogueAddrRel::unique(branch(0), 0, 0));
}

// Target Specific PatchGenerator

// SimulateLink
// ============

RelocatableInst::UniquePtrVec
SimulateLink::generate(const Patch &patch, TempManager &temp_manager) const {

  Reg tmp = temp_manager.getRegForTemp(temp);
  return conv_unique<RelocatableInst>(
      LoadImm::unique(tmp, Constant(patch.metadata.endAddress())),
      MovReg::unique(Reg(REG_LR), tmp));
}

// GetPCOffset
// ===========

RelocatableInst::UniquePtrVec
GetPCOffset::generate(const Patch &patch, TempManager &temp_manager) const {

  RegLLVM dst(0);
  const llvm::MCInst &inst = patch.metadata.inst;

  switch (type) {
    case TempConstantType:
    case TempOperandType:
      dst = temp_manager.getRegForTemp(temp);
      break;
    case OperandOperandType:
      QBDI_REQUIRE_ABORT(opdst < inst.getNumOperands(), "Invalid operand {} {}",
                         opdst, patch);
      QBDI_REQUIRE_ABORT(inst.getOperand(opdst).isReg(),
                         "Unexpected operand type {}", patch);
      dst = inst.getOperand(opdst).getReg();
      break;
    default:
      QBDI_ABORT("Logical Error {}", patch);
  }
  switch (type) {
    case TempConstantType: {
      rword value = patch.metadata.address + cst;
      return conv_unique<RelocatableInst>(
          LoadImm::unique(dst, Constant(value)));
    }
    case OperandOperandType:
    case TempOperandType: {
      QBDI_REQUIRE_ABORT(opsrc < inst.getNumOperands(), "Invalid operand {} {}",
                         opsrc, patch);
      if (inst.getOperand(opsrc).isImm()) {
        sword imm = inst.getOperand(opsrc).getImm();
        switch (inst.getOpcode()) {
          case llvm::AArch64::ADRP:
            imm = imm * 0x1000;
            break;
          case llvm::AArch64::B:
          case llvm::AArch64::BL:
          case llvm::AArch64::Bcc:
          case llvm::AArch64::BCcc:
          case llvm::AArch64::CBNZW:
          case llvm::AArch64::CBNZX:
          case llvm::AArch64::CBZW:
          case llvm::AArch64::CBZX:
          case llvm::AArch64::TBNZW:
          case llvm::AArch64::TBNZX:
          case llvm::AArch64::TBZW:
          case llvm::AArch64::TBZX:
          case llvm::AArch64::LDRSl:
          case llvm::AArch64::LDRDl:
          case llvm::AArch64::LDRQl:
          case llvm::AArch64::LDRXl:
          case llvm::AArch64::LDRWl:
          case llvm::AArch64::LDRSWl:
          case llvm::AArch64::CBGTWrr:
          case llvm::AArch64::CBGTXrr:
          case llvm::AArch64::CBGEWrr:
          case llvm::AArch64::CBGEXrr:
          case llvm::AArch64::CBHIWrr:
          case llvm::AArch64::CBHIXrr:
          case llvm::AArch64::CBHSWrr:
          case llvm::AArch64::CBHSXrr:
          case llvm::AArch64::CBEQWrr:
          case llvm::AArch64::CBEQXrr:
          case llvm::AArch64::CBNEWrr:
          case llvm::AArch64::CBNEXrr:
          case llvm::AArch64::CBGTWri:
          case llvm::AArch64::CBGTXri:
          case llvm::AArch64::CBLTWri:
          case llvm::AArch64::CBLTXri:
          case llvm::AArch64::CBHIWri:
          case llvm::AArch64::CBHIXri:
          case llvm::AArch64::CBLOWri:
          case llvm::AArch64::CBLOXri:
          case llvm::AArch64::CBEQWri:
          case llvm::AArch64::CBEQXri:
          case llvm::AArch64::CBNEWri:
          case llvm::AArch64::CBNEXri:
          case llvm::AArch64::CBHGTWrr:
          case llvm::AArch64::CBHGEWrr:
          case llvm::AArch64::CBHHIWrr:
          case llvm::AArch64::CBHHSWrr:
          case llvm::AArch64::CBHEQWrr:
          case llvm::AArch64::CBHNEWrr:
          case llvm::AArch64::CBBGTWrr:
          case llvm::AArch64::CBBGEWrr:
          case llvm::AArch64::CBBHIWrr:
          case llvm::AArch64::CBBHSWrr:
          case llvm::AArch64::CBBEQWrr:
          case llvm::AArch64::CBBNEWrr:
          case llvm::AArch64::AUTIASPPCi:
          case llvm::AArch64::AUTIBSPPCi:
            imm = imm * 4;
            break;
          default:
            break;
        }
        rword real_addr = patch.metadata.address;
        if (inst.getOpcode() == llvm::AArch64::ADRP) {
          // Clear the lower 12-bits
          real_addr = patch.metadata.address & ~(0xFFFllu);
        }
        rword value = real_addr + imm;
        return conv_unique<RelocatableInst>(
            LoadImm::unique(dst, Constant(value)));
      }

      // if (inst.getOperand(opsrc).isReg()) {
      //   RegLLVM reg = inst.getOperand(opsrc).getReg();

      //   return conv_unique<RelocatableInst>(
      //       LoadImm::unique(dst, Constant(patch.metadata.address)),
      //       Add(dst, reg));
      // }
      QBDI_ABORT("Unsupported Operand type {}", patch);
    }
    default: {
      QBDI_ABORT("Logical Error {}", patch);
    }
  }
  _QBDI_UNREACHABLE();
}

// SaveX28IfSet
// ============
RelocatableInst::UniquePtrVec
SaveX28IfSet::generate(const Patch &patch, TempManager &temp_manager) const {

  const Patch &p = temp_manager.getPatch();
  if ((p.regUsage[28] & RegisterSet) != 0) {
    return SaveReg(Reg(28), x28SavedOffset).genReloc(*patch.llvmcpu);
  }

  return RelocatableInst::UniquePtrVec();
}

// ClearGlobalOffset
// =================
RelocatableInst::UniquePtrVec
ClearGlobalOffset::generate(const Patch &patch,
                            TempManager &temp_manager) const {

  return conv_unique<RelocatableInst>(
      StoreGlobalOffset::unique(RegLLVM(llvm::AArch64::XZR),
                                temp_manager.getRegForTemp(addrTemp), offset));
}

// CondExclusifLoad
// ================
RelocatableInst::UniquePtrVec
CondExclusifLoad::generate(const Patch &patch,
                           TempManager &temp_manager) const {

  Reg tmpReg = temp_manager.getRegForTemp(temp);
  Reg tmp2Reg = temp_manager.getRegForTemp(temp2);

  sword expectedSize;
  switch (patch.metadata.inst.getOpcode()) {
    case llvm::AArch64::STXRB:
    case llvm::AArch64::STLXRB:
      expectedSize = 1;
      break;
    case llvm::AArch64::STXRH:
    case llvm::AArch64::STLXRH:
      expectedSize = 2;
      break;
    case llvm::AArch64::STXRW:
    case llvm::AArch64::STLXRW:
      expectedSize = 4;
      break;
    case llvm::AArch64::STXRX:
    case llvm::AArch64::STLXRX:
      expectedSize = 8;
      break;
    case llvm::AArch64::STXPW:
    case llvm::AArch64::STLXPW:
      expectedSize = 0x800;
      break;
    case llvm::AArch64::STXPX:
    case llvm::AArch64::STLXPX:
      expectedSize = 16;
      break;
    default:
      QBDI_ABORT("Unexpected opcode {} {}", patch.metadata.inst.getOpcode(),
                 patch);
  }

  RelocatableInst::UniquePtrVec loadPatch;

  auto bitForSize = [](sword size) -> unsigned {
    switch (size) {
      case 1:
        return 0;
      case 2:
        return 1;
      case 4:
        return 2;
      case 8:
        return 3;
      case 16:
        return 4;
      default:
        return 11;
    }
  };

  auto addCase = [&](sword size, RelocatableInst::UniquePtrVec block) {
    int remaining = getUniquePtrVecSize(loadPatch, *patch.llvmcpu);
    if (remaining > 0) {
      block.push_back(Branch(4 + remaining));
    }

    RelocatableInst::UniquePtrVec cond;
    cond.push_back(Tbz(tmpReg, bitForSize(size),
                       4 + getUniquePtrVecSize(block, *patch.llvmcpu)));

    prepend(block, std::move(cond));
    prepend(loadPatch, std::move(block));
  };

  auto blockFor = [&](sword size) {
    switch (size) {
      case 16:
        return conv_unique<RelocatableInst>(Ldxp(tmpReg, tmp2Reg, tmp2Reg));
      case 0x800:
        return conv_unique<RelocatableInst>(Ldxpw(tmpReg, tmp2Reg, tmp2Reg));
      case 8:
        return conv_unique<RelocatableInst>(Ldxr(tmpReg, tmp2Reg));
      case 4:
        return conv_unique<RelocatableInst>(Ldxrw(tmpReg, tmp2Reg));
      case 2:
        return conv_unique<RelocatableInst>(Ldxrh(tmpReg, tmp2Reg));
      default:
        return conv_unique<RelocatableInst>(Ldxrb(tmpReg, tmp2Reg));
    }
  };

  for (sword size : {16, 0x800, 8, 4, 2, 1}) {
    if (size == expectedSize) {
      continue;
    }
    addCase(size, blockFor(size));
  }
  addCase(expectedSize, blockFor(expectedSize));

  RelocatableInst::UniquePtrVec p;
  p.push_back(Ldr(tmp2Reg, Offset(offsetof(Context, ptrGlobalContext))));
  p.push_back(Ldr(tmpReg, tmp2Reg,
                  offsetof(GlobalContext, gprState.localMonitor.enable)));
  p.push_back(Str(RegLLVM(llvm::AArch64::XZR), tmp2Reg,
                  offsetof(GlobalContext, gprState.localMonitor.enable)));
  p.push_back(Ldr(tmp2Reg, tmp2Reg,
                  offsetof(GlobalContext, gprState.localMonitor.addr)));
  append(p, std::move(loadPatch));

  return p;
}

// GetReadAddress
// ==============

RelocatableInst::UniquePtrVec
GetReadAddress::generate(const Patch &patch, TempManager &temp_manager) const {

  Reg tmpRegister = temp_manager.getRegForTemp(temp);
  return generateAddressPatch(patch, false, tmpRegister);
}

// GetWrittenAddress
// =================

RelocatableInst::UniquePtrVec
GetWrittenAddress::generate(const Patch &patch,
                            TempManager &temp_manager) const {

  Reg tmpRegister = temp_manager.getRegForTemp(temp);
  return generateAddressPatch(patch, true, tmpRegister);
}

// GetReadValue
// ============

RelocatableInst::UniquePtrVec
GetReadValue::generate(const Patch &patch, TempManager &temp_manager) const {

  Reg tmpRegister = temp_manager.getRegForTemp(temp);

  if (patch.llvmcpu->hasOptions(Options::OPT_DISABLE_MEMORYACCESS_VALUE)) {
    if (index == 0) {
      return conv_unique<RelocatableInst>(Mov(tmpRegister, Constant(0)));
    } else {
      return {};
    }
  }

  Reg addrRegister = temp_manager.getRegForTemp(addr);
  unsigned readSize = getReadSize(patch.metadata.inst, *patch.llvmcpu);
  switch (readSize) {
    case 1:
      return conv_unique<RelocatableInst>(Ldrb(tmpRegister, addrRegister, 0));
    case 2:
      return conv_unique<RelocatableInst>(Ldrh(tmpRegister, addrRegister, 0));
    case 3: {
      Reg orRegister = temp_manager.getRegForTemp(Temp(0xffff));
      return conv_unique<RelocatableInst>(
          Ldrb(orRegister, addrRegister, 2), Ldrh(tmpRegister, addrRegister, 0),
          Orrs(tmpRegister, tmpRegister, orRegister, 16));
    }
    case 4:
      return conv_unique<RelocatableInst>(Ldrw(tmpRegister, addrRegister, 0));
    case 6: {
      Reg orRegister = temp_manager.getRegForTemp(Temp(0xffff));
      return conv_unique<RelocatableInst>(
          Ldrh(orRegister, addrRegister, 4), Ldrw(tmpRegister, addrRegister, 0),
          Orrs(tmpRegister, tmpRegister, orRegister, 32));
    }
    case 8:
    case 16:
    case 24:
    case 32:
    case 48:
    case 64:
      return conv_unique<RelocatableInst>(
          Ldr(tmpRegister, addrRegister, index * 8));
    case 12:
      if (index == 0) {
        return conv_unique<RelocatableInst>(Ldr(tmpRegister, addrRegister, 0));
      } else {
        return conv_unique<RelocatableInst>(Ldrw(tmpRegister, addrRegister, 8));
      }
    default:
      QBDI_ABORT("Unexpected Read Size {} {}", readSize, patch);
  }
}

// GetWrittenValue
// ===============

RelocatableInst::UniquePtrVec
GetWrittenValue::generate(const Patch &patch, TempManager &temp_manager) const {

  Reg tmpRegister = temp_manager.getRegForTemp(temp);

  if (patch.llvmcpu->hasOptions(Options::OPT_DISABLE_MEMORYACCESS_VALUE)) {
    if (index == 0) {
      return conv_unique<RelocatableInst>(Mov(tmpRegister, Constant(0)));
    } else {
      return {};
    }
  }

  Reg addrRegister = temp_manager.getRegForTemp(addr);
  unsigned writtenSize = getWriteSize(patch.metadata.inst, *patch.llvmcpu);
  switch (writtenSize) {
    case 1:
      return conv_unique<RelocatableInst>(Ldrb(tmpRegister, addrRegister, 0));
    case 2:
      return conv_unique<RelocatableInst>(Ldrh(tmpRegister, addrRegister, 0));
    case 3: {
      Reg orRegister = temp_manager.getRegForTemp(Temp(0xffff));
      return conv_unique<RelocatableInst>(
          Ldrb(orRegister, addrRegister, 2), Ldrh(tmpRegister, addrRegister, 0),
          Orrs(tmpRegister, tmpRegister, orRegister, 16));
    }
    case 4:
      return conv_unique<RelocatableInst>(Ldrw(tmpRegister, addrRegister, 0));
    case 6: {
      Reg orRegister = temp_manager.getRegForTemp(Temp(0xffff));
      return conv_unique<RelocatableInst>(
          Ldrh(orRegister, addrRegister, 4), Ldrw(tmpRegister, addrRegister, 0),
          Orrs(tmpRegister, tmpRegister, orRegister, 32));
    }
    case 8:
    case 16:
    case 24:
    case 32:
    case 48:
    case 64:
      return conv_unique<RelocatableInst>(
          Ldr(tmpRegister, addrRegister, index * 8));
    case 12:
      if (index == 0) {
        return conv_unique<RelocatableInst>(Ldr(tmpRegister, addrRegister, 0));
      } else {
        return conv_unique<RelocatableInst>(Ldrw(tmpRegister, addrRegister, 8));
      }
    default:
      QBDI_ABORT("Unexpected Written Size {} {}", writtenSize, patch);
  }
}

// GetReadValueX2
// ==============

RelocatableInst::UniquePtrVec
GetReadValueX2::generate(const Patch &patch, TempManager &temp_manager) const {

  Reg tmpRegister = temp_manager.getRegForTemp(temp);
  Reg tmpRegister2 = temp_manager.getRegForTemp(temp2);

  if (patch.llvmcpu->hasOptions(Options::OPT_DISABLE_MEMORYACCESS_VALUE)) {
    if (index == 0) {
      return conv_unique<RelocatableInst>(Mov(tmpRegister, Constant(0)),
                                          Mov(tmpRegister2, Constant(0)));
    } else {
      return {};
    }
  }

  Reg addrRegister = temp_manager.getRegForTemp(addr);
  unsigned readSize = getReadSize(patch.metadata.inst, *patch.llvmcpu);
  switch (readSize) {
    case 24:
      if (index == 0) {
        return conv_unique<RelocatableInst>(
            Ldp(tmpRegister, tmpRegister2, addrRegister, index * 8));
      } else {
        QBDI_ABORT("Unsupported index {} for read size 24 {}", index, patch);
      }
    case 16:
    case 32:
    case 48:
    case 64:
      return conv_unique<RelocatableInst>(
          Ldp(tmpRegister, tmpRegister2, addrRegister, index * 8));
    case 1:
    case 2:
    case 3:
    case 4:
    case 6:
    case 8:
    case 12:
      QBDI_ABORT("Unsupported Read Size {} {}", readSize, patch);
    default:
      QBDI_ABORT("Unexpected Read Size {} {}", readSize, patch);
  }
}

// GetWrittenValueX2
// =================

RelocatableInst::UniquePtrVec
GetWrittenValueX2::generate(const Patch &patch,
                            TempManager &temp_manager) const {

  Reg tmpRegister = temp_manager.getRegForTemp(temp);
  Reg tmpRegister2 = temp_manager.getRegForTemp(temp2);

  if (patch.llvmcpu->hasOptions(Options::OPT_DISABLE_MEMORYACCESS_VALUE)) {
    if (index == 0) {
      return conv_unique<RelocatableInst>(Mov(tmpRegister, Constant(0)),
                                          Mov(tmpRegister2, Constant(0)));
    } else {
      return {};
    }
  }

  Reg addrRegister = temp_manager.getRegForTemp(addr);
  unsigned writtenSize = getWriteSize(patch.metadata.inst, *patch.llvmcpu);
  switch (writtenSize) {
    case 24:
      if (index == 0) {
        return conv_unique<RelocatableInst>(
            Ldp(tmpRegister, tmpRegister2, addrRegister, index * 8));
      } else {
        QBDI_ABORT("Unsupported index {} for written size 24 {}", index, patch);
      }
    case 16:
    case 32:
    case 48:
    case 64:
      return conv_unique<RelocatableInst>(
          Ldp(tmpRegister, tmpRegister2, addrRegister, index * 8));
    case 1:
    case 2:
    case 3:
    case 4:
    case 6:
    case 8:
    case 12:
      QBDI_ABORT("Unsupported Writren Size {} {}", writtenSize, patch);
    default:
      QBDI_ABORT("Unexpected Written Size {} {}", writtenSize, patch);
  }
}

// FullRegisterRestore
// ===================

RelocatableInst::UniquePtrVec
FullRegisterRestore::genReloc(const LLVMCPU &llvmcpu) const {

  if (restoreX28) {
    return conv_unique<RelocatableInst>(
        ReadTPIDR(Reg(28)), Str(Reg(28), Offset(offsetof(Context, tpidr))),
        Ldr(Reg(28), x28SavedOffset), RestoreScratchRegister::unique());
  } else {
    return conv_unique<RelocatableInst>(RestoreScratchRegister::unique());
  }
}

// FullRegisterReset
// =================

RelocatableInst::UniquePtrVec
FullRegisterReset::genReloc(const LLVMCPU &llvmcpu) const {
  if (restoreX28) {
    return conv_unique<RelocatableInst>(
        WriteSRinTPIDR(), ResetScratchRegister::unique(),
        Str(Reg(28), x28SavedOffset), ReadTPIDR(Reg(28)),
        Str(Reg(28), Offset(offsetof(Context, scratchRegisterValue))),
        Ldr(Reg(28), Offset(offsetof(Context, tpidr))), WriteTPIDR(Reg(28)));
  } else {
    return conv_unique<RelocatableInst>(
        SetScratchRegister::unique(movrr(Reg(28), 0), 2),
        ResetScratchRegister::unique(),
        Str(Reg(28), Offset(offsetof(Context, scratchRegisterValue))));
  }
}

// GetAddrAuth
// ===========

RelocatableInst::UniquePtrVec
GetAddrAuth::generate(const Patch &patch, TempManager &temp_manager) const {

  RegLLVM dst(0);
  const llvm::MCInst &inst = patch.metadata.inst;
  switch (type) {
    case TempType:
      dst = temp_manager.getRegForTemp(temp);
      break;
    case OperandType:
      QBDI_REQUIRE_ABORT(op < inst.getNumOperands(), "Invalid operand {} {}",
                         op, patch);
      QBDI_REQUIRE_ABORT(inst.getOperand(op).isReg(),
                         "Unexpected operand type {}", patch);
      dst = inst.getOperand(op).getReg();
      break;
    default:
      QBDI_ABORT("unexpected type {}", patch);
  }

  if (bypass) {
    switch (inst.getOpcode()) {
      case llvm::AArch64::LDRAAindexed:
      case llvm::AArch64::LDRABindexed: {
        QBDI_REQUIRE_ABORT(2 < inst.getNumOperands(), "Invalid operand {}",
                           patch);
        QBDI_REQUIRE_ABORT(inst.getOperand(1).isReg(),
                           "Unexpected operand type {}", patch);
        QBDI_REQUIRE_ABORT(inst.getOperand(2).isImm(),
                           "Unexpected operand type {}", patch);
        RegLLVM src = inst.getOperand(1).getReg();
        sword imm = inst.getOperand(2).getImm() * 8;
        if (src != dst)
          return conv_unique<RelocatableInst>(MovReg::unique(dst, src),
                                              Xpaci(dst),
                                              Add(dst, dst, Constant(imm)));
        else
          return conv_unique<RelocatableInst>(Xpaci(dst),
                                              Add(dst, dst, Constant(imm)));
      }
      case llvm::AArch64::LDRAAwriteback:
      case llvm::AArch64::LDRABwriteback: {
        QBDI_REQUIRE_ABORT(3 < inst.getNumOperands(), "Invalid operand {}",
                           patch);
        QBDI_REQUIRE_ABORT(inst.getOperand(2).isReg(),
                           "Unexpected operand type {}", patch);
        QBDI_REQUIRE_ABORT(inst.getOperand(3).isImm(),
                           "Unexpected operand type {}", patch);
        RegLLVM src = inst.getOperand(2).getReg();
        sword imm = inst.getOperand(3).getImm() * 8;
        if (src != dst)
          return conv_unique<RelocatableInst>(MovReg::unique(dst, src),
                                              Xpaci(dst),
                                              Add(dst, dst, Constant(imm)));
        else
          return conv_unique<RelocatableInst>(Xpaci(dst),
                                              Add(dst, dst, Constant(imm)));
      }
      case llvm::AArch64::BRAA:
      case llvm::AArch64::BRAB:
      case llvm::AArch64::BRAAZ:
      case llvm::AArch64::BRABZ:
      case llvm::AArch64::BLRAA:
      case llvm::AArch64::BLRAB:
      case llvm::AArch64::BLRAAZ:
      case llvm::AArch64::BLRABZ: {
        QBDI_REQUIRE_ABORT(0 < inst.getNumOperands(), "Invalid operand {}",
                           patch);
        QBDI_REQUIRE_ABORT(inst.getOperand(0).isReg(),
                           "Unexpected operand type {}", patch);
        RegLLVM src = inst.getOperand(0).getReg();
        if (src != dst)
          return conv_unique<RelocatableInst>(MovReg::unique(dst, src),
                                              Xpaci(dst));
        else
          return conv_unique<RelocatableInst>(Xpaci(dst));
      }
      case llvm::AArch64::RETAA:
      case llvm::AArch64::RETAB:
      case llvm::AArch64::RETAASPPCi:
      case llvm::AArch64::RETABSPPCi:
      case llvm::AArch64::RETAASPPCr:
      case llvm::AArch64::RETABSPPCr:
        QBDI_REQUIRE_ABORT(dst != Reg(30),
                           "Temp register must not be LR for {}", patch);
        return conv_unique<RelocatableInst>(MovReg::unique(dst, Reg(30)),
                                            Xpaci(dst));
      default:
        QBDI_ABORT("Unexpected opcode {} {}", inst.getOpcode(), patch);
    }
  } else {
    switch (inst.getOpcode()) {
      case llvm::AArch64::BRAA:
      case llvm::AArch64::BLRAA: {
        QBDI_REQUIRE_ABORT(1 < inst.getNumOperands(), "Invalid operand {}",
                           patch);
        QBDI_REQUIRE_ABORT(inst.getOperand(0).isReg(),
                           "Unexpected operand type {}", patch);
        QBDI_REQUIRE_ABORT(inst.getOperand(1).isReg(),
                           "Unexpected operand type {}", patch);
        RegLLVM src = inst.getOperand(0).getReg();
        RegLLVM ctx = inst.getOperand(1).getReg();
        if (src != dst)
          return conv_unique<RelocatableInst>(MovReg::unique(dst, src),
                                              Autia(dst, ctx));
        else
          return conv_unique<RelocatableInst>(Autia(dst, ctx));
      }
      case llvm::AArch64::BRAB:
      case llvm::AArch64::BLRAB: {
        QBDI_REQUIRE_ABORT(1 < inst.getNumOperands(), "Invalid operand {}",
                           patch);
        QBDI_REQUIRE_ABORT(inst.getOperand(0).isReg(),
                           "Unexpected operand type {}", patch);
        QBDI_REQUIRE_ABORT(inst.getOperand(1).isReg(),
                           "Unexpected operand type {}", patch);
        RegLLVM src = inst.getOperand(0).getReg();
        RegLLVM ctx = inst.getOperand(1).getReg();
        if (src != dst)
          return conv_unique<RelocatableInst>(MovReg::unique(dst, src),
                                              Autib(dst, ctx));
        else
          return conv_unique<RelocatableInst>(Autib(dst, ctx));
      }
      case llvm::AArch64::BRAAZ:
      case llvm::AArch64::BLRAAZ: {
        QBDI_REQUIRE_ABORT(0 < inst.getNumOperands(), "Invalid operand {}",
                           patch);
        QBDI_REQUIRE_ABORT(inst.getOperand(0).isReg(),
                           "Unexpected operand type {}", patch);
        RegLLVM src = inst.getOperand(0).getReg();
        if (src != dst)
          return conv_unique<RelocatableInst>(MovReg::unique(dst, src),
                                              Autiza(dst));
        else
          return conv_unique<RelocatableInst>(Autiza(dst));
      }
      case llvm::AArch64::BRABZ:
      case llvm::AArch64::BLRABZ: {
        QBDI_REQUIRE_ABORT(0 < inst.getNumOperands(), "Invalid operand {}",
                           patch);
        QBDI_REQUIRE_ABORT(inst.getOperand(0).isReg(),
                           "Unexpected operand type {}", patch);
        RegLLVM src = inst.getOperand(0).getReg();
        if (src != dst)
          return conv_unique<RelocatableInst>(MovReg::unique(dst, src),
                                              Autizb(dst));
        else
          return conv_unique<RelocatableInst>(Autizb(dst));
      }
      case llvm::AArch64::RETAA:
      case llvm::AArch64::RETAB: {
        QBDI_REQUIRE_ABORT(dst != Reg(30),
                           "Temp register must not be LR for {}", patch);
        RegLLVM savedLR = temp_manager.getRegForTemp(0xffff);
        RelocatableInst::UniquePtr authInst =
            (inst.getOpcode() == llvm::AArch64::RETAA) ? Autiasp() : Autibsp();

        RelocatableInst::UniquePtrVec insts;
        insts.push_back(
            Ldr(savedLR, Offset(offsetof(Context, ptrGlobalContext))));
        insts.push_back(
            Ldr(dst, savedLR, offsetof(GlobalContext, gprState.pacm)));
        insts.push_back(Str(RegLLVM(llvm::AArch64::XZR), savedLR,
                            offsetof(GlobalContext, gprState.pacm)));
        insts.push_back(MovReg::unique(savedLR, Reg(30)));
        insts.push_back(Cbz(dst, Constant(8)));
        insts.push_back(Pacm());
        insts.push_back(std::move(authInst));
        insts.push_back(MovReg::unique(dst, Reg(30)));
        insts.push_back(MovReg::unique(Reg(30), savedLR));
        return insts;
      }

      case llvm::AArch64::RETAASPPCi:
      case llvm::AArch64::RETABSPPCi:
      case llvm::AArch64::RETAASPPCr:
      case llvm::AArch64::RETABSPPCr: {
        QBDI_REQUIRE_ABORT(dst != Reg(30),
                           "Temp register must not be LR for {}", patch);
        QBDI_REQUIRE_ABORT(0 < inst.getNumOperands(), "Invalid operand {}",
                           patch);

        RegLLVM savedLR = temp_manager.getRegForTemp(0xffff);
        RegLLVM addrReg;
        RelocatableInst::UniquePtr addrLoad;
        bool useKeyA;

        switch (inst.getOpcode()) {
          case llvm::AArch64::RETAASPPCi:
          case llvm::AArch64::RETABSPPCi: {
            QBDI_REQUIRE_ABORT(inst.getOperand(0).isImm(),
                               "Unexpected operand type {}", patch);
            sword imm = inst.getOperand(0).getImm() * 4;
            addrReg = dst;
            addrLoad = Mov(addrReg, Constant(patch.metadata.address + imm));
            useKeyA = (inst.getOpcode() == llvm::AArch64::RETAASPPCi);
            break;
          }
          case llvm::AArch64::RETAASPPCr:
          case llvm::AArch64::RETABSPPCr: {
            QBDI_REQUIRE_ABORT(inst.getOperand(0).isReg(),
                               "Unexpected operand type {}", patch);
            addrReg = inst.getOperand(0).getReg();
            useKeyA = (inst.getOpcode() == llvm::AArch64::RETAASPPCr);
            break;
          }
          default:
            QBDI_ABORT("Unexpected opcode {} {}", inst.getOpcode(), patch);
        }

        RelocatableInst::UniquePtrVec insts;
        insts.push_back(MovReg::unique(savedLR, Reg(30)));
        if (addrLoad) {
          insts.push_back(std::move(addrLoad));
        }
        insts.push_back(useKeyA ? AutiaSPPCr(addrReg) : AutibSPPCr(addrReg));
        insts.push_back(MovReg::unique(dst, Reg(30)));
        insts.push_back(MovReg::unique(Reg(30), savedLR));
        return insts;
      }

      default:
        QBDI_ABORT("Unexpected opcode {} {}", inst.getOpcode(), patch);
    }
  }
}

// SignLRSPPC
// ==========

RelocatableInst::UniquePtrVec
SignLRSPPC::generate(const Patch &patch, TempManager &temp_manager) const {

  const llvm::MCInst &inst = patch.metadata.inst;

  temp_manager.associatedReg(tempX17, Reg(17));
  temp_manager.associatedReg(tempX16, Reg(16));
  temp_manager.associatedReg(tempX15, Reg(15));

  RegLLVM x17 = temp_manager.getRegForTemp(tempX17);
  RegLLVM x16 = temp_manager.getRegForTemp(tempX16);
  RegLLVM x15 = temp_manager.getRegForTemp(tempX15);

  RelocatableInst::UniquePtr signInst;
  switch (inst.getOpcode()) {
    case llvm::AArch64::PACIASPPC:
      signInst = Pacia171615();
      break;
    case llvm::AArch64::PACIBSPPC:
      signInst = Pacib171615();
      break;
    default:
      QBDI_ABORT("Unexpected opcode {} {}", inst.getOpcode(), patch);
  }

  return conv_unique<RelocatableInst>(
      Mov(x17, Reg(30)), Mov(x16, Reg(31)),
      Mov(x15, Constant(patch.metadata.address)), std::move(signInst),
      Mov(Reg(30), x17));
}

// SignLRSP
// ========

RelocatableInst::UniquePtrVec
SignLRSP::generate(const Patch &patch, TempManager &temp_manager) const {

  const llvm::MCInst &inst = patch.metadata.inst;

  temp_manager.associatedReg(tempX17, Reg(17));
  temp_manager.associatedReg(tempX16, Reg(16));
  temp_manager.associatedReg(tempX15, Reg(15));

  RegLLVM x17 = temp_manager.getRegForTemp(tempX17);
  RegLLVM x16 = temp_manager.getRegForTemp(tempX16);
  RegLLVM x15 = temp_manager.getRegForTemp(tempX15);

  RelocatableInst::UniquePtr signInst;
  switch (inst.getOpcode()) {
    case llvm::AArch64::PACIASP:
      signInst = Pacia1716();
      break;
    case llvm::AArch64::PACIBSP:
      signInst = Pacib1716();
      break;
    default:
      QBDI_ABORT("Unexpected opcode {} {}", inst.getOpcode(), patch);
  }

  RelocatableInst::UniquePtrVec signBlock;
  signBlock.push_back(
      StoreGlobalOffset::unique(RegLLVM(llvm::AArch64::XZR), x16,
                                offsetof(GlobalContext, gprState.pacm)));
  signBlock.push_back(Mov(x17, Reg(30)));
  signBlock.push_back(Mov(x16, Reg(31)));
  signBlock.push_back(Mov(x15, Constant(patch.metadata.address)));
  signBlock.push_back(Pacm());
  signBlock.push_back(std::move(signInst));
  signBlock.push_back(Mov(Reg(30), x17));
  signBlock.push_back(Branch(Constant(8)));

  RelocatableInst::UniquePtrVec insts;
  insts.push_back(Ldr(x16, Offset(offsetof(Context, ptrGlobalContext))));
  insts.push_back(Ldr(x17, x16, offsetof(GlobalContext, gprState.pacm)));
  insts.push_back(Cbz(x17, 4 + getUniquePtrVecSize(signBlock, *patch.llvmcpu)));
  append(insts, std::move(signBlock));
  insts.push_back(NoReloc::unique(llvm::MCInst(inst)));
  return insts;
}

// GenCbz
// ======

RelocatableInst::UniquePtrVec
GenCbz::generate(const Patch &patch, TempManager &temp_manager) const {
  RegLLVM reg = temp_manager.getRegForTemp(temp);
  return conv_unique<RelocatableInst>(Cbz(reg, offset));
}

// GenPACM
// =======

RelocatableInst::UniquePtrVec GenPACM::genReloc(const LLVMCPU &llvmcpu) const {
  return conv_unique<RelocatableInst>(Pacm());
}

// GenBTI
// ======

RelocatableInst::UniquePtrVec GenBTI::genReloc(const LLVMCPU &llvmcpu) const {

  if (llvmcpu.hasOptions(Options::OPT_ENABLE_BTI)) {
    return conv_unique<RelocatableInst>(BTIj());
  }
  return {};
}

} // namespace QBDI
