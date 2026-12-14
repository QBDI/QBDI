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
#include <memory>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <utility>
#include <vector>

#include "MCTargetDesc/X86BaseInfo.h"
#include "X86InstrInfo.h"
#include "llvm/ADT/ArrayRef.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCInstrDesc.h"
#include "llvm/MC/MCInstrInfo.h"

#include "Engine/LLVMCPU.h"
#include "ExecBlock/ExecBlock.h"
#include "Patch/InstInfo.h"
#include "Patch/InstMetadata.h"
#include "Patch/InstrRule.h"
#include "Patch/MemoryAccess.h"
#include "Patch/Patch.h"
#include "Patch/PatchCondition.h"
#include "Patch/PatchGenerator.h"
#include "Patch/PatchUtils.h"
#include "Patch/Types.h"
#include "Patch/X86_64/InstInfo_X86_64.h"
#include "Patch/X86_64/PatchGenerator_X86_64.h"
#include "Utility/LogSys.h"

#include "QBDI/Bitmask.h"
#include "QBDI/Callback.h"
#include "QBDI/State.h"

namespace llvm {
class MCInstrDesc;
}

namespace QBDI {

namespace {

enum MemoryTag : uint16_t {
  MEM_READ_ADDRESS_TAG = MEMORY_TAG_BEGIN + 0,
  MEM_WRITE_ADDRESS_TAG = MEMORY_TAG_BEGIN + 1,

  MEM_READ_VALUE_TAG = MEMORY_TAG_BEGIN + 2,
  MEM_WRITE_VALUE_TAG = MEMORY_TAG_BEGIN + 3,

  MEM_READ_0_BEGIN_ADDRESS_TAG = MEMORY_TAG_BEGIN + 4,
  MEM_READ_1_BEGIN_ADDRESS_TAG = MEMORY_TAG_BEGIN + 5,
  MEM_WRITE_BEGIN_ADDRESS_TAG = MEMORY_TAG_BEGIN + 6,

  MEM_READ_0_END_ADDRESS_TAG = MEMORY_TAG_BEGIN + 7,
  MEM_READ_1_END_ADDRESS_TAG = MEMORY_TAG_BEGIN + 8,
  MEM_WRITE_END_ADDRESS_TAG = MEMORY_TAG_BEGIN + 9,

  MEM_READ_GATHER_ADDRESS_TAG = MEMORY_TAG_BEGIN + 10,
  MEM_READ_GATHER_INDEX_TAG = MEMORY_TAG_BEGIN + 11,
  MEM_READ_GATHER_MASK_TAG = MEMORY_TAG_BEGIN + 12,
};

void analyseMemoryAccessAddrValue(const ExecBlock &curExecBlock,
                                  llvm::ArrayRef<ShadowInfo> &shadows,
                                  std::vector<MemoryAccess> &dest,
                                  const LLVMCPU &llvmcpu) {
  if (shadows.size() < 1) {
    return;
  }

  auto access = MemoryAccess();
  access.flags = MEMORY_NO_FLAGS;

  uint16_t expectValueTag;
  const llvm::MCInst &inst = curExecBlock.getOriginalMCInst(shadows[0].instID);
  switch (shadows[0].tag) {
    default:
      return;
    case MEM_READ_ADDRESS_TAG:
      access.type = MEMORY_READ;
      access.size = getReadSize(inst, llvmcpu);
      expectValueTag = MEM_READ_VALUE_TAG;
      if (isMinSizeRead(inst)) {
        access.flags |= MEMORY_MINIMUM_SIZE;
      }
      break;
    case MEM_WRITE_ADDRESS_TAG:
      access.type = MEMORY_WRITE;
      access.size = getWriteSize(inst, llvmcpu);
      expectValueTag = MEM_WRITE_VALUE_TAG;
      if (isMinSizeRead(inst)) {
        access.flags |= MEMORY_MINIMUM_SIZE;
      }
      break;
  }

  access.accessAddress = curExecBlock.getShadow(shadows[0].shadowID);
  access.instAddress = curExecBlock.getInstAddress(shadows[0].instID);

  if (access.size > sizeof(rword) or
      llvmcpu.hasOptions(Options::OPT_DISABLE_MEMORYACCESS_VALUE)) {
    access.flags |= MEMORY_UNKNOWN_VALUE;
    access.value = 0;
    dest.push_back(std::move(access));
    return;
  }

  size_t index = 0;
  // search the index of MEM_x_VALUE_TAG. For most instruction, it's the next
  // shadow.
  do {
    index += 1;
    if (index >= shadows.size()) {
      QBDI_ERROR("Not found shadow tag {:x} for instruction {:x}",
                 expectValueTag, access.instAddress);
      return;
    }
    QBDI_REQUIRE_ACTION(shadows[0].instID == shadows[index].instID, return);
  } while (shadows[index].tag != expectValueTag);

  access.value = curExecBlock.getShadow(shadows[index].shadowID);

  dest.push_back(std::move(access));
}

void analyseMemoryAccessAddrRange(const ExecBlock &curExecBlock,
                                  llvm::ArrayRef<ShadowInfo> &shadows,
                                  bool postInst,
                                  std::vector<MemoryAccess> &dest,
                                  const LLVMCPU &llvmcpu) {
  if (shadows.size() < 1) {
    return;
  }
  auto access = MemoryAccess();
  access.flags = MEMORY_NO_FLAGS;

  uint16_t expectValueTag;
  unsigned accessAtomicSize;
  switch (shadows[0].tag) {
    default:
      return;
    case MEM_READ_0_BEGIN_ADDRESS_TAG:
      access.type = MEMORY_READ;
      expectValueTag = MEM_READ_0_END_ADDRESS_TAG;
      accessAtomicSize = getReadSize(
          curExecBlock.getOriginalMCInst(shadows[0].instID), llvmcpu);
      break;
    case MEM_READ_1_BEGIN_ADDRESS_TAG:
      access.type = MEMORY_READ;
      expectValueTag = MEM_READ_1_END_ADDRESS_TAG;
      accessAtomicSize = getReadSize(
          curExecBlock.getOriginalMCInst(shadows[0].instID), llvmcpu);
      break;
    case MEM_WRITE_BEGIN_ADDRESS_TAG:
      access.type = MEMORY_WRITE;
      expectValueTag = MEM_WRITE_END_ADDRESS_TAG;
      accessAtomicSize = getWriteSize(
          curExecBlock.getOriginalMCInst(shadows[0].instID), llvmcpu);
      break;
  }

  access.instAddress = curExecBlock.getInstAddress(shadows[0].instID);
  access.flags |= MEMORY_UNKNOWN_VALUE;
  access.value = 0;

  if (not postInst) {
    access.accessAddress = curExecBlock.getShadow(shadows[0].shadowID);
    access.flags |= MEMORY_UNKNOWN_SIZE;
    access.size = 0;
    dest.push_back(std::move(access));
    return;
  }

  size_t index = 0;
  // search the index of MEM_x_VALUE_TAG. For most instruction, it's the next
  // shadow.
  do {
    index += 1;
    if (index >= shadows.size()) {
      QBDI_ERROR("Not found shadow tag {:x} for instruction {:x}",
                 expectValueTag, access.instAddress);
      return;
    }
    QBDI_REQUIRE_ACTION(shadows[0].instID == shadows[index].instID, return);
  } while (shadows[index].tag != expectValueTag);

  rword beginAddress = curExecBlock.getShadow(shadows[0].shadowID);
  rword endAddress = curExecBlock.getShadow(shadows[index].shadowID);

  if (endAddress >= beginAddress) {
    access.accessAddress = beginAddress;
    access.size = endAddress - beginAddress;
  } else {
    // the endAddress is lesser than the begin address, this may be the case
    // in X86 with REP prefix and DF=1
    // In this case, the memory have been access between [endAddress +
    // accessSize, beginAddress + accessAtomicSize)
    access.accessAddress = endAddress + accessAtomicSize;
    access.size = beginAddress - endAddress;
  }

  dest.push_back(std::move(access));
}

rword gatherScale(const llvm::MCInst &inst, const LLVMCPU &llvmcpu) {
  const llvm::MCInstrDesc &desc = llvmcpu.getMCII().get(inst.getOpcode());
  int memIndex = llvm::X86II::getMemoryOperandNo(desc.TSFlags);
  QBDI_REQUIRE_ACTION(memIndex >= 0, return 1);
  unsigned realMemIndex = memIndex + llvm::X86II::getOperandBias(desc);
  return inst.getOperand(realMemIndex + 1).getImm();
}

rword signExtend(uint64_t value, unsigned size) {
  if (size == 4) {
    return static_cast<rword>(static_cast<int64_t>(
        static_cast<int32_t>(static_cast<uint32_t>(value))));
  }
  return static_cast<rword>(static_cast<int64_t>(value));
}

bool gatherLaneIsActive(rword mask, unsigned lane) {
  return (mask & (static_cast<rword>(1) << lane)) != 0;
}

void analyseMemoryAccessGather(const ExecBlock &curExecBlock,
                               llvm::ArrayRef<ShadowInfo> &shadows,
                               std::vector<MemoryAccess> &dest,
                               const LLVMCPU &llvmcpu) {
  if (shadows.size() < 1) {
    return;
  }

  const llvm::MCInst &inst = curExecBlock.getOriginalMCInst(shadows[0].instID);
  rword instAddress = curExecBlock.getInstAddress(shadows[0].instID);
  rword baseAddr = curExecBlock.getShadow(shadows[0].shadowID);

  GatherInfo info = getGatherInfo(inst);
  rword scale = gatherScale(inst, llvmcpu);

  unsigned indexBytes = info.lanes * info.indexSize;
  unsigned nbIndexShadow = indexBytes / sizeof(rword);

  uint8_t indexBuf[32];
  bool indexFound = false;
  bool maskFound = false;
  uint16_t indexShadowID = 0;
  uint16_t maskShadowID = 0;
  rword mask = 0;

  for (size_t i = 1;
       i < shadows.size() and shadows[i].instID == shadows[0].instID; i++) {
    if (shadows[i].tag == MEM_READ_GATHER_INDEX_TAG and not indexFound) {
      for (unsigned k = 0; k < nbIndexShadow; k++) {
        rword v = curExecBlock.getShadow(shadows[i].shadowID + k);
        memcpy(indexBuf + k * sizeof(rword), &v, sizeof(rword));
      }
      indexShadowID = shadows[i].shadowID;
      indexFound = true;
    } else if (shadows[i].tag == MEM_READ_GATHER_MASK_TAG and not maskFound) {
      mask = curExecBlock.getShadow(shadows[i].shadowID);
      maskShadowID = shadows[i].shadowID;
      maskFound = true;
    }
  }

  if (not indexFound or not maskFound) {
    QBDI_ERROR("Missing gather index/mask shadow for instruction {:x}",
               instAddress);
    return;
  }

  if (maskShadowID - indexShadowID != nbIndexShadow) {
    QBDI_ERROR(
        "Unexpected gather mask shadowID for instruction {:x} (expected {}, "
        "got {})",
        instAddress, indexShadowID + nbIndexShadow, maskShadowID);
    return;
  }

  for (unsigned lane = 0; lane < info.lanes; lane++) {
    if (not gatherLaneIsActive(mask, lane)) {
      continue;
    }
    uint64_t idxRaw = 0;
    memcpy(&idxRaw, indexBuf + lane * info.indexSize, info.indexSize);
    rword offset = signExtend(idxRaw, info.indexSize) * scale;

    auto access = MemoryAccess();
    access.type = MEMORY_READ;
    access.accessAddress = baseAddr + offset;
    access.instAddress = instAddress;
    access.size = info.laneValueSize;
    access.flags = MEMORY_UNKNOWN_VALUE;
    access.value = 0;
    dest.push_back(std::move(access));
  }
}

} // anonymous namespace

void analyseMemoryAccess(const ExecBlock &curExecBlock, uint16_t instID,
                         bool afterInst, std::vector<MemoryAccess> &dest) {

  llvm::ArrayRef<ShadowInfo> shadows = curExecBlock.getShadowByInst(instID);
  const LLVMCPU &llvmcpu = curExecBlock.getLLVMCPUByInst(instID);
  QBDI_DEBUG("Got {} shadows for Instruction {:x}", shadows.size(), instID);

  while (not shadows.empty()) {
    QBDI_REQUIRE(shadows[0].instID == instID);

    switch (shadows[0].tag) {
      default:
        break;
      case MEM_READ_ADDRESS_TAG:
        analyseMemoryAccessAddrValue(curExecBlock, shadows, dest, llvmcpu);
        break;
      case MEM_READ_GATHER_ADDRESS_TAG:
        analyseMemoryAccessGather(curExecBlock, shadows, dest, llvmcpu);
        break;
      case MEM_WRITE_ADDRESS_TAG:
        if (afterInst) {
          analyseMemoryAccessAddrValue(curExecBlock, shadows, dest, llvmcpu);
        }
        break;
      case MEM_READ_0_BEGIN_ADDRESS_TAG:
      case MEM_READ_1_BEGIN_ADDRESS_TAG:
        analyseMemoryAccessAddrRange(curExecBlock, shadows, afterInst, dest,
                                     llvmcpu);
        break;
      case MEM_WRITE_BEGIN_ADDRESS_TAG:
        if (afterInst) {
          analyseMemoryAccessAddrRange(curExecBlock, shadows, afterInst, dest,
                                       llvmcpu);
        }
        break;
    }
    shadows = shadows.drop_front();
  }
}

namespace {

const PatchGenerator::UniquePtrVec &
generatePreReadInstrumentPatchForGatherInst(Patch &patch,
                                            const LLVMCPU &llvmcpu) {
  static const PatchGenerator::UniquePtrVec r = conv_unique<PatchGenerator>(
      GetReadAddress::unique(Temp(0)),
      WriteTemp::unique(Temp(0), Shadow(MEM_READ_GATHER_ADDRESS_TAG)),
      SaveGatherOperand::unique(Shadow(MEM_READ_GATHER_INDEX_TAG)),
      GetGatherMask::unique(Temp(0)),
      WriteTemp::unique(Temp(0), Shadow(MEM_READ_GATHER_MASK_TAG)));
  return r;
}

const PatchGenerator::UniquePtrVec &
generatePreReadInstrumentPatch(Patch &patch, const LLVMCPU &llvmcpu) {

  bool doubleRead = false;
  switch (needSpecialMemoryHandler(patch.metadata.inst)) {
    case SpecialMemoryHandler::None:
      break;
    case SpecialMemoryHandler::DoubleRead:
      doubleRead = true;
      break;
    case SpecialMemoryHandler::GATHERInst:
      return generatePreReadInstrumentPatchForGatherInst(patch, llvmcpu);
    default:
      QBDI_WARN("Unsupported memory access for instruction {}",
                llvmcpu.getInstOpcodeName(patch.metadata.inst));
      static const PatchGenerator::UniquePtrVec r;
      return r;
  }

  // REP prefix
  if (hasREPPrefix(patch.metadata.inst)) {
    if (doubleRead) {
      static const PatchGenerator::UniquePtrVec r = conv_unique<PatchGenerator>(
          GetReadAddress::unique(Temp(0), 0),
          WriteTemp::unique(Temp(0), Shadow(MEM_READ_0_BEGIN_ADDRESS_TAG)),
          GetReadAddress::unique(Temp(0), 1),
          WriteTemp::unique(Temp(0), Shadow(MEM_READ_1_BEGIN_ADDRESS_TAG)));
      return r;
    } else {
      static const PatchGenerator::UniquePtrVec r = conv_unique<PatchGenerator>(
          GetReadAddress::unique(Temp(0)),
          WriteTemp::unique(Temp(0), Shadow(MEM_READ_0_BEGIN_ADDRESS_TAG)));
      return r;
    }
  }
  // instruction with double read
  else if (doubleRead) {
    if (getReadSize(patch.metadata.inst, llvmcpu) > sizeof(rword) or
        llvmcpu.hasOptions(Options::OPT_DISABLE_MEMORYACCESS_VALUE)) {
      static const PatchGenerator::UniquePtrVec r = conv_unique<PatchGenerator>(
          GetReadAddress::unique(Temp(0), 0),
          WriteTemp::unique(Temp(0), Shadow(MEM_READ_ADDRESS_TAG)),
          GetReadAddress::unique(Temp(0), 1),
          WriteTemp::unique(Temp(0), Shadow(MEM_READ_ADDRESS_TAG)));
      return r;
    } else {
      static const PatchGenerator::UniquePtrVec r = conv_unique<PatchGenerator>(
          GetReadAddress::unique(Temp(0), 0),
          WriteTemp::unique(Temp(0), Shadow(MEM_READ_ADDRESS_TAG)),
          GetReadValue::unique(Temp(0), Temp(0)),
          WriteTemp::unique(Temp(0), Shadow(MEM_READ_VALUE_TAG)),
          GetReadAddress::unique(Temp(0), 1),
          WriteTemp::unique(Temp(0), Shadow(MEM_READ_ADDRESS_TAG)),
          GetReadValue::unique(Temp(0), Temp(0)),
          WriteTemp::unique(Temp(0), Shadow(MEM_READ_VALUE_TAG)));
      return r;
    }
  } else {
    if (getReadSize(patch.metadata.inst, llvmcpu) > sizeof(rword) or
        llvmcpu.hasOptions(Options::OPT_DISABLE_MEMORYACCESS_VALUE)) {
      static const PatchGenerator::UniquePtrVec r = conv_unique<PatchGenerator>(
          GetReadAddress::unique(Temp(0)),
          WriteTemp::unique(Temp(0), Shadow(MEM_READ_ADDRESS_TAG)));
      return r;
    } else {
      static const PatchGenerator::UniquePtrVec r = conv_unique<PatchGenerator>(
          GetReadAddress::unique(Temp(0)),
          WriteTemp::unique(Temp(0), Shadow(MEM_READ_ADDRESS_TAG)),
          GetReadValue::unique(Temp(0), Temp(0)),
          WriteTemp::unique(Temp(0), Shadow(MEM_READ_VALUE_TAG)));
      return r;
    }
  }
}

const PatchGenerator::UniquePtrVec &
generatePostReadInstrumentPatch(Patch &patch, const LLVMCPU &llvmcpu) {

  bool doubleRead = false;
  switch (needSpecialMemoryHandler(patch.metadata.inst)) {
    case SpecialMemoryHandler::None:
      break;
    case SpecialMemoryHandler::DoubleRead:
      doubleRead = true;
      break;
    case SpecialMemoryHandler::GATHERInst: {
      // the gather instrumentation is only done in PREINST
      static const PatchGenerator::UniquePtrVec r;
      return r;
    }
    default:
      QBDI_WARN("Unsupported memory access for instruction {}",
                llvmcpu.getInstOpcodeName(patch.metadata.inst));
      static const PatchGenerator::UniquePtrVec r;
      return r;
  }

  // REP prefix
  if (hasREPPrefix(patch.metadata.inst)) {
    if (doubleRead) {
      static const PatchGenerator::UniquePtrVec r = conv_unique<PatchGenerator>(
          GetReadAddress::unique(Temp(0), 0),
          WriteTemp::unique(Temp(0), Shadow(MEM_READ_0_END_ADDRESS_TAG)),
          GetReadAddress::unique(Temp(0), 1),
          WriteTemp::unique(Temp(0), Shadow(MEM_READ_1_END_ADDRESS_TAG)));
      return r;
    } else {
      static const PatchGenerator::UniquePtrVec r = conv_unique<PatchGenerator>(
          GetReadAddress::unique(Temp(0)),
          WriteTemp::unique(Temp(0), Shadow(MEM_READ_0_END_ADDRESS_TAG)));
      return r;
    }
  } else {
    static const PatchGenerator::UniquePtrVec r;
    return r;
  }
}

const PatchGenerator::UniquePtrVec &
generatePreWriteInstrumentPatch(Patch &patch, const LLVMCPU &llvmcpu) {

  switch (needSpecialMemoryHandler(patch.metadata.inst)) {
    case SpecialMemoryHandler::None:
      break;
    default:
      QBDI_WARN("Unsupported memory access for instruction {}",
                llvmcpu.getInstOpcodeName(patch.metadata.inst));
      static const PatchGenerator::UniquePtrVec r;
      return r;
  }

  const llvm::MCInstrDesc &desc =
      llvmcpu.getMCII().get(patch.metadata.inst.getOpcode());

  if (hasREPPrefix(patch.metadata.inst)) {
    static const PatchGenerator::UniquePtrVec r = conv_unique<PatchGenerator>(
        GetWriteAddress::unique(Temp(0)),
        WriteTemp::unique(Temp(0), Shadow(MEM_WRITE_BEGIN_ADDRESS_TAG)));
    return r;
  }
  // Some instruction need to have the address get before the instruction
  else if (mayChangeWriteAddr(patch.metadata.inst, desc) and
           not isStackWrite(patch.metadata.inst)) {
    static const PatchGenerator::UniquePtrVec r = conv_unique<PatchGenerator>(
        GetWriteAddress::unique(Temp(0)),
        WriteTemp::unique(Temp(0), Shadow(MEM_WRITE_ADDRESS_TAG)));
    return r;
  } else {
    static const PatchGenerator::UniquePtrVec r;
    return r;
  }
}

const PatchGenerator::UniquePtrVec &
generatePostWriteInstrumentPatch(Patch &patch, const LLVMCPU &llvmcpu) {

  switch (needSpecialMemoryHandler(patch.metadata.inst)) {
    case SpecialMemoryHandler::None:
      break;
    default:
      QBDI_WARN("Unsupported memory access for instruction {}",
                llvmcpu.getInstOpcodeName(patch.metadata.inst));
      static const PatchGenerator::UniquePtrVec r;
      return r;
  }

  const llvm::MCInstrDesc &desc =
      llvmcpu.getMCII().get(patch.metadata.inst.getOpcode());

  if (hasREPPrefix(patch.metadata.inst)) {
    static const PatchGenerator::UniquePtrVec r = conv_unique<PatchGenerator>(
        GetWriteAddress::unique(Temp(0)),
        WriteTemp::unique(Temp(0), Shadow(MEM_WRITE_END_ADDRESS_TAG)));
    return r;
  }
  // Some instruction need to have the address get before the instruction
  else if (mayChangeWriteAddr(patch.metadata.inst, desc) and
           not isStackWrite(patch.metadata.inst)) {
    if (getWriteSize(patch.metadata.inst, llvmcpu) > sizeof(rword) or
        llvmcpu.hasOptions(Options::OPT_DISABLE_MEMORYACCESS_VALUE)) {
      static const PatchGenerator::UniquePtrVec r;
      return r;
    } else {
      static const PatchGenerator::UniquePtrVec r = conv_unique<PatchGenerator>(
          ReadTemp::unique(Temp(0), Shadow(MEM_WRITE_ADDRESS_TAG)),
          GetWriteValue::unique(Temp(0), Temp(0)),
          WriteTemp::unique(Temp(0), Shadow(MEM_WRITE_VALUE_TAG)));
      return r;
    }
  } else {
    if (getWriteSize(patch.metadata.inst, llvmcpu) > sizeof(rword) or
        llvmcpu.hasOptions(Options::OPT_DISABLE_MEMORYACCESS_VALUE)) {
      static const PatchGenerator::UniquePtrVec r = conv_unique<PatchGenerator>(
          GetWriteAddress::unique(Temp(0)),
          WriteTemp::unique(Temp(0), Shadow(MEM_WRITE_ADDRESS_TAG)));
      return r;
    } else {
      static const PatchGenerator::UniquePtrVec r = conv_unique<PatchGenerator>(
          GetWriteAddress::unique(Temp(0)),
          WriteTemp::unique(Temp(0), Shadow(MEM_WRITE_ADDRESS_TAG)),
          GetWriteValue::unique(Temp(0), Temp(0)),
          WriteTemp::unique(Temp(0), Shadow(MEM_WRITE_VALUE_TAG)));
      return r;
    }
  }
}

} // anonymous namespace

std::vector<std::unique_ptr<InstrRule>> getInstrRuleMemAccessRead() {
  return conv_unique<InstrRule>(
      InstrRuleDynamic::unique(
          DoesReadAccess::unique(), generatePreReadInstrumentPatch, PREINST,
          false, PRIORITY_MEMACCESS_LIMIT + 1, RelocTagPreInstMemAccess),
      InstrRuleDynamic::unique(
          DoesReadAccess::unique(), generatePostReadInstrumentPatch, POSTINST,
          false, PRIORITY_MEMACCESS_LIMIT + 1, RelocTagPostInstMemAccess));
}

std::vector<std::unique_ptr<InstrRule>> getInstrRuleMemAccessWrite() {
  return conv_unique<InstrRule>(
      InstrRuleDynamic::unique(
          DoesWriteAccess::unique(), generatePreWriteInstrumentPatch, PREINST,
          false, PRIORITY_MEMACCESS_LIMIT, RelocTagPreInstMemAccess),
      InstrRuleDynamic::unique(
          DoesWriteAccess::unique(), generatePostWriteInstrumentPatch, POSTINST,
          false, PRIORITY_MEMACCESS_LIMIT, RelocTagPostInstMemAccess));
}

} // namespace QBDI
