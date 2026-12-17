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
#include <mutex>
#include <utility>

#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringRef.h"
#include "llvm/ADT/Twine.h"
#include "llvm/MC/MCAsmBackend.h"
#include "llvm/MC/MCAsmInfo.h"
#include "llvm/MC/MCAssembler.h"
#include "llvm/MC/MCCodeEmitter.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCDisassembler/MCDisassembler.h"
#include "llvm/MC/MCExpr.h"
#include "llvm/MC/MCFixup.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCInstPrinter.h"
#include "llvm/MC/MCInstrInfo.h"
#include "llvm/MC/MCObjectFileInfo.h"
#include "llvm/MC/MCObjectWriter.h"
#include "llvm/MC/MCRegisterInfo.h"
#include "llvm/MC/MCSection.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/MC/MCTargetOptions.h"
#include "llvm/MC/MCValue.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/TargetSelect.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/TargetParser/Host.h"
#include "llvm/TargetParser/SubtargetFeature.h"
#include "llvm/TargetParser/Triple.h"

#include "devVariable.h"
#include "QBDI/Config.h"
#include "Engine/LLVMCPU.h"
#include "Patch/Types.h"
#include "Utility/LogSys.h"
#include "Utility/System.h"

#include "spdlog/fmt/bin_to_hex.h"

namespace QBDI {

LLVMCPUs::LLVMCPUs(const std::string &_cpu,
                   const std::vector<std::string> &_mattrs, Options opts) {
#if defined(QBDI_ARCH_ARM)
  llvmcpu[CPUMode::ARM] =
      std::make_unique<LLVMCPU>(_cpu, "arm", _mattrs, opts, CPUMode::ARM);
  llvmcpu[CPUMode::Thumb] =
      std::make_unique<LLVMCPU>(_cpu, "thumb", _mattrs, opts, CPUMode::Thumb);
#elif defined(QBDI_ARCH_AARCH64)
  llvmcpu[CPUMode::AARCH64] = std::make_unique<LLVMCPU>(
      _cpu, "aarch64", _mattrs, opts, CPUMode::AARCH64);
#elif defined(QBDI_ARCH_X86_64) || defined(QBDI_ARCH_X86)
  llvmcpu[CPUMode::DEFAULT] =
      std::make_unique<LLVMCPU>(_cpu, "", _mattrs, opts, CPUMode::DEFAULT);
#endif
}

LLVMCPUs::~LLVMCPUs() = default;

void LLVMCPUs::setOptions(Options opts) {
  for (int i = 0; i < CPUMode::COUNT; i++) {
    llvmcpu[i]->setOptions(opts);
  }
}

void LLVMCPUs::resetMCContext() const {
  for (int i = 0; i < CPUMode::COUNT; i++) {
    llvmcpu[i]->resetMCContext();
  }
}

LLVMCPU::LLVMCPU(const std::string &_cpu, const std::string &_arch,
                 const std::vector<std::string> &_mattrs, Options opts,
                 CPUMode cpumode)
    : cpu(_cpu), arch(_arch), mattrs(_mattrs), options(opts), cpumode(cpumode) {

  std::string error;
  std::string featuresStr;

  static std::once_flag initializeLLVMOnce;
  std::call_once(initializeLLVMOnce, []() {
    llvm::InitializeAllTargetInfos();
    llvm::InitializeAllTargetMCs();
    llvm::InitializeAllAsmParsers();
    llvm::InitializeAllDisassemblers();
  });

  // Build features string
  if (cpu.empty()) {
    cpu = QBDI::getHostCPUName();
    // If API is broken on ARM, we are facing big problems...
    if constexpr (is_arm) {
      QBDI_REQUIRE(!cpu.empty() && cpu != "generic");
    }
  }
  if (mattrs.empty()) {
    mattrs = getHostCPUFeatures();
  }
  if (!mattrs.empty()) {
    llvm::SubtargetFeatures features;
    for (unsigned i = 0; i != mattrs.size(); ++i) {
      features.AddFeature(mattrs[i]);
    }
    featuresStr = features.getString();
  }

  // lookup target
  tripleName = llvm::Triple::normalize(llvm::sys::getDefaultTargetTriple());
  llvm::Triple processTriple(tripleName);
  target = llvm::TargetRegistry::lookupTarget(arch, processTriple, error);

  // get the new triple name once the arch has been set
  tripleName = processTriple.getTriple();
  QBDI_DEBUG("Initialized LLVM for target {}", tripleName.c_str());

  // Allocate all LLVM classes
  llvm::MCTargetOptions MCOptions;
  MRI = std::unique_ptr<llvm::MCRegisterInfo>(
      target->createMCRegInfo(processTriple));
  MAI = std::unique_ptr<llvm::MCAsmInfo>(
      target->createMCAsmInfo(*MRI, processTriple, MCOptions));
  MCII = std::unique_ptr<llvm::MCInstrInfo>(target->createMCInstrInfo());
  MSTI = std::unique_ptr<llvm::MCSubtargetInfo>(
      target->createMCSubtargetInfo(processTriple, cpu, featuresStr));
  MCTX = std::make_unique<llvm::MCContext>(processTriple, MAI.get(), MRI.get(),
                                           MSTI.get(), nullptr, &MCOptions);
  MOFI = std::unique_ptr<llvm::MCObjectFileInfo>(
      target->createMCObjectFileInfo(*MCTX, false));
  MCTX->setObjectFileInfo(MOFI.get());
  QBDI_DEBUG("Initialized LLVM subtarget with cpu {} and features {}",
             cpu.c_str(), featuresStr.c_str());

  auto MAB = std::unique_ptr<llvm::MCAsmBackend>(
      target->createMCAsmBackend(*MSTI, *MRI, MCOptions));

  // assembler, disassembler and printer
  null_ostream = std::make_unique<llvm::raw_null_ostream>();

  disassembler = std::unique_ptr<llvm::MCDisassembler>(
      target->createMCDisassembler(*MSTI, *MCTX));

  auto codeEmitter = std::unique_ptr<llvm::MCCodeEmitter>(
      target->createMCCodeEmitter(*MCII, *MCTX));

  auto objectWriter = std::unique_ptr<llvm::MCObjectWriter>(
      MAB->createObjectWriter(*null_ostream));

  assembler = std::make_unique<llvm::MCAssembler>(
      *MCTX, std::move(MAB), std::move(codeEmitter), std::move(objectWriter));

  unsigned int variant = 0;
#if defined(QBDI_ARCH_X86_64) || defined(QBDI_ARCH_X86)
  variant = ((options & Options::OPT_ATT_SYNTAX) == 0) ? 1 : 0;
#else
  variant = MAI->getAssemblerDialect();
#endif

  asmPrinter = std::unique_ptr<llvm::MCInstPrinter>(target->createMCInstPrinter(
      MSTI->getTargetTriple(), variant, *MAI, *MCII, *MRI));
  asmPrinter->setPrintImmHex(true);
  asmPrinter->setPrintHexStyle(llvm::HexStyle::C);
}

LLVMCPU::~LLVMCPU() = default;

bool LLVMCPU::getInstruction(llvm::MCInst &instr, uint64_t &size,
                             llvm::ArrayRef<uint8_t> bytes,
                             uint64_t address) const {
  auto status =
      disassembler->getInstruction(instr, size, bytes, address, llvm::nulls());
  if (status == llvm::MCDisassembler::SoftFail) {
    std::string dissas = showInst(instr, address);
    QBDI_WARN("Disassembly softfail on 0x{:x} : {} (CPUMode {}) ({:n})",
              address, dissas, getCPUMode(),
              spdlog::to_hex(bytes.data(), bytes.data() + size));
  }
  return status != llvm::MCDisassembler::Fail;
}

void LLVMCPU::writeInstruction(const llvm::MCInst &inst,
                               llvm::SmallVectorImpl<char> &CB,
                               rword address) const {
  // MCCodeEmitter needs a fixups array
  llvm::SmallVector<llvm::MCFixup, 4> fixups;

#if CHECK_NUM_OPERANDS
  auto opcode = inst.getOpcode();
  const llvm::MCInstrDesc &desc = MCII->get(opcode);
  if (desc.isVariadic() and inst.getNumOperands() < desc.getNumOperands()) {
    QBDI_CRITICAL(
        "Invalid number of operand (get {}, expect at least {}) for {} ({})",
        inst.getNumOperands(), desc.getNumOperands(), getInstOpcodeName(opcode),
        opcode);
    std::abort();
  } else if (!desc.isVariadic() and
             inst.getNumOperands() != desc.getNumOperands()) {
    QBDI_CRITICAL("Invalid number of operand (get {}, expect {}) for {} ({})",
                  inst.getNumOperands(), desc.getNumOperands(),
                  getInstOpcodeName(opcode), opcode);
    std::abort();
  }
#endif

  uint64_t pos = CB.size();
  QBDI_DEBUG_BLOCK({
    std::string disass = showInst(inst, address);
    QBDI_DEBUG("Assembling {} for 0x{:x}", disass.c_str(), address);
  });
  assembler->getEmitter().encodeInstruction(inst, CB, fixups, *MSTI);
  auto buffRef = llvm::MutableArrayRef<char>(CB).drop_front(pos);

  if (fixups.size() > 0) {
    llvm::MCValue target = llvm::MCValue();
    llvm::MCFixup fixup = fixups.pop_back_val();
    int64_t value;
    if (fixup.getValue()->evaluateAsAbsolute(value)) {
      llvm::MCFragment dummyFragment;
      assembler->getBackend().applyFixup(
          dummyFragment, fixup, target,
          reinterpret_cast<uint8_t *>(buffRef.data()) + fixup.getOffset(),
          (uint64_t)value, true);
    } else {
      QBDI_WARN("Could not evalutate fixup, might crash!");
    }
  }

  QBDI_DEBUG("Assembly result for 0x{:x} is: {:n}", address,
             spdlog::to_hex(buffRef));
}

void LLVMCPU::resetMCContext() const { MCTX->reset(); }

std::string LLVMCPU::showInst(const llvm::MCInst &inst, rword address) const {
  std::string out;
  llvm::raw_string_ostream rso(out);

  llvm::StringRef unusedAnnotations;
  asmPrinter->printInst(&inst, address, unusedAnnotations, *MSTI, rso);

  rso.flush();
  return out;
}

const char *LLVMCPU::getRegisterName(RegLLVM r) const {
  return MRI->getName(r.getValue());
}

const char *LLVMCPU::getInstOpcodeName(const llvm::MCInst &inst) const {
  return getInstOpcodeName(inst.getOpcode());
}

const char *LLVMCPU::getInstOpcodeName(unsigned opcode) const {
  /* llvm::StringRef can return a no null terminate pointer
   * However, in the case of opcode name, that seems to be always the case
   * see <ARM|AArch64|X86>InstrNameData
   */
  return MCII->getName(opcode).data();
}

void LLVMCPU::setOptions(Options opts) {
#if defined(QBDI_ARCH_X86_64) || defined(QBDI_ARCH_X86)
  if (((opts ^ options) & Options::OPT_ATT_SYNTAX) != 0) {
    asmPrinter =
        std::unique_ptr<llvm::MCInstPrinter>(target->createMCInstPrinter(
            MSTI->getTargetTriple(),
            ((opts & Options::OPT_ATT_SYNTAX) == 0) ? 1 : 0, *MAI, *MCII,
            *MRI));
    asmPrinter->setPrintImmHex(true);
    asmPrinter->setPrintHexStyle(llvm::HexStyle::C);
  }
#endif
  options = opts;
}

int LLVMCPU::getMCInstSize(const llvm::MCInst &inst) const {
  llvm::SmallVector<char, 16> stream;

  writeInstruction(inst, stream);

  return stream.size();
}

} // namespace QBDI
