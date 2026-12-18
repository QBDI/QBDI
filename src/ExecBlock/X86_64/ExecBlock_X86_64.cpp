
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
#include <errno.h>
#include <memory>
#include <stdint.h>
#include <vector>

#include "llvm/Support/Memory.h"

#include "QBDI/Config.h"
#include "QBDI/State.h"
#include "QBDI/VM.h"
#include "Engine/LLVMCPU.h"
#include "ExecBlock/ExecBlock.h"
#include "ExecBlock/X86_64/Context_X86_64.h"
#include "Patch/Patch.h"
#include "Patch/RelocatableInst.h"
#include "Patch/X86_64/ExecBlockFlags_X86_64.h"
#include "Utility/LogSys.h"
#include "Utility/System.h"

#if defined(QBDI_PLATFORM_WINDOWS)
extern "C" void qbdi_runCodeBlock(void *codeBlock, QBDI::rword execflags,
                                  QBDI::FPRState *fprState);
#else
extern void
qbdi_runCodeBlock(void *codeBlock, QBDI::rword execflags,
                  QBDI::FPRState *fprState) asm("__qbdi_runCodeBlock");
#endif

static const uint32_t MINIMAL_BLOCK_SIZE = 64;
static const uint32_t MINIMAL_SHADOW_RESERVE = 0;

namespace QBDI {

void ExecBlock::selectSeq(uint16_t seqID, GlobalContext *globalCtx) {
  QBDI_REQUIRE(seqID < seqRegistry.size());
  currentSeq = seqID;
  currentInst = seqRegistry[currentSeq].startInstID;
  context->selector = reinterpret_cast<rword>(codeBlock.base()) +
                      static_cast<rword>(instRegistry[currentInst].offset);
  context->executeFlags = seqRegistry[currentSeq].executeFlags;

  static_assert(sizeof(globalCtx) == sizeof(rword));
  context->ptrGlobalContext = reinterpret_cast<rword>(globalCtx);
}

void ExecBlock::run() {
  if constexpr (is_ios) {
    if (isRWRXSupported()) {
      if (not isRX()) {
        makeRX();
      }
    } else {
      // Pages are RWX on iOS
      llvm::sys::Memory::InvalidateInstructionCache(codeBlock.base(),
                                                    codeBlock.allocatedSize());
    }
  } else {
    if (not isRX()) {
      makeRX();
    }
  }
  GlobalContext *globalCtx =
      reinterpret_cast<GlobalContext *>(context->ptrGlobalContext);
#ifdef QBDI_ARCH_X86_64
  context->savedPC = globalCtx->gprState.rip;
#else
  context->savedPC = globalCtx->gprState.eip;
#endif
  static const bool hostHasAVX = isHostCPUFeaturePresent("avx");
  static_assert(ExecBlockFlags::needAVX == 1 and ExecBlockFlags::needFPU == 2,
                "qbdi_runCodeBlock uses literal ExecBlockFlags values");
  static_assert(offsetof(FPRState, ymm0) == 512,
                "qbdi_runCodeBlock uses a literal offset for ymm0");
  rword execFlags = context->executeFlags;
  if (not hostHasAVX) {
    execFlags &= ~static_cast<rword>(ExecBlockFlags::needAVX);
  }
  if (not llvmCPUs.hasOptions(Options::OPT_DISABLE_ERRNO_BACKUP)) {
    errno = vminstance->getErrno();
    qbdi_runCodeBlock(codeBlock.base(), execFlags, &globalCtx->fprState);
    vminstance->setErrno(errno);
  } else {
    qbdi_runCodeBlock(codeBlock.base(), execFlags, &globalCtx->fprState);
  }
#ifdef QBDI_ARCH_X86_64
  globalCtx->gprState.rip = context->savedPC;
#else
  globalCtx->gprState.eip = context->savedPC;
#endif
}

bool ExecBlock::writePatch(std::vector<Patch>::const_iterator seqCurrent,
                           std::vector<Patch>::const_iterator seqEnd,
                           const LLVMCPU &llvmcpu) {
  const Patch &p = *seqCurrent;

  QBDI_REQUIRE(p.finalize);

  if (getEpilogueOffset() <= MINIMAL_BLOCK_SIZE) {
    isFull = true;
    return false;
  }

  if (not applyRelocatedInst(p.insts, &tagRegistry, llvmcpu, MINIMAL_BLOCK_SIZE,
                             MINIMAL_SHADOW_RESERVE)) {
    QBDI_DEBUG("Not enough space left: rollback");
    return false;
  }
  return true;
}

void ExecBlock::initScratchRegisterForPatch(
    std::vector<Patch>::const_iterator seqStart,
    std::vector<Patch>::const_iterator seqEnd) {}

void ExecBlock::finalizeScratchRegisterForPatch() {}

} // namespace QBDI
