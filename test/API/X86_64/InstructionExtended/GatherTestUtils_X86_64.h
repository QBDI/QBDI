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
#ifndef QBDI_TEST_GATHERTESTUTILS_X86_64_H
#define QBDI_TEST_GATHERTESTUTILS_X86_64_H

#include "MemAccessTestUtils_X86_64.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "API/APITest.h"

namespace QBDITestBatch2 {

enum class GatherRegWidth { XMM, YMM };

struct GatherInstInfo {
  const char *asmMnemonic;
  const char *opcodeName;
  GatherRegWidth destWidth;
  GatherRegWidth indexWidth;
  unsigned elemSize;
  unsigned idxElemSize;
  unsigned lanes;
};

[[maybe_unused]] inline void setLaneBytes(void *low16, void *high16,
                                          unsigned elemSize, unsigned lane,
                                          uint64_t value) {
  unsigned elemsPerReg = 16 / elemSize;
  uint8_t *base = static_cast<uint8_t *>((lane < elemsPerReg) ? low16 : high16);
  unsigned idx = lane % elemsPerReg;
  std::memcpy(base + idx * elemSize, &value, elemSize);
}

[[maybe_unused]] inline uint8_t gatherPatternByte(size_t i) {
  return (i % 2 == 0) ? static_cast<uint8_t>(0xaa ^ i)
                      : static_cast<uint8_t>(0xfc ^ i);
}

[[maybe_unused]] inline void fillGatherPattern(void *dst, size_t size) {
  uint8_t *p = static_cast<uint8_t *>(dst);
  for (size_t i = 0; i < size; i++) {
    p[i] = gatherPatternByte(i);
  }
}

[[maybe_unused]] inline uint64_t gatherPatternValue(size_t offset,
                                                    unsigned size) {
  uint64_t value = 0;
  for (unsigned i = 0; i < size; i++) {
    value |= static_cast<uint64_t>(gatherPatternByte(offset + i)) << (8 * i);
  }
  return value;
}

[[maybe_unused]] inline uint8_t readRegByte(const void *low16,
                                            const void *high16, unsigned i) {
  const uint8_t *base = static_cast<const uint8_t *>((i < 16) ? low16 : high16);
  return base[i % 16];
}

struct ExpectedLoadSize {
  uint32_t loadSize;
  bool see = false;
};

[[maybe_unused]] inline QBDI::VMAction checkLoadSize(QBDI::VMInstanceRef vm,
                                                     QBDI::GPRState *gprState,
                                                     QBDI::FPRState *fprState,
                                                     void *data) {
  ExpectedLoadSize *info = static_cast<ExpectedLoadSize *>(data);
  info->see = true;
  const QBDI::InstAnalysis *ana = vm->getInstAnalysis();
  CHECK(ana->loadSize == info->loadSize);
  return QBDI::VMAction::CONTINUE;
}

struct GatherScenario {
  std::vector<bool> activeMask;
  std::vector<uint64_t> indexValues;
};

[[maybe_unused]] inline GatherScenario gatherScenarioMaskNone(unsigned lanes) {
  GatherScenario s;
  s.activeMask.assign(lanes, false);
  s.indexValues.assign(lanes, 0);
  for (unsigned lane = 0; lane < lanes; lane++) {
    s.indexValues[lane] = lane * 16;
  }
  return s;
}

[[maybe_unused]] inline GatherScenario
gatherScenarioMaskPartial(unsigned lanes) {
  GatherScenario s;
  s.activeMask.assign(lanes, false);
  s.indexValues.assign(lanes, 0);
  for (unsigned lane = 0; lane < lanes; lane++) {
    s.activeMask[lane] = (lane % 2) == 0;
    s.indexValues[lane] = lane * 16;
  }
  return s;
}

[[maybe_unused]] inline GatherScenario
gatherScenarioMaskFull(unsigned lanes, unsigned scale = 1) {
  GatherScenario s;
  s.activeMask.assign(lanes, true);
  s.indexValues.assign(lanes, 0);
  for (unsigned lane = 0; lane < lanes; lane++) {
    s.indexValues[lane] = (lane * 16) / scale;
  }
  return s;
}

[[maybe_unused]] inline GatherScenario gatherScenarioSameIndex(unsigned lanes) {
  GatherScenario s = gatherScenarioMaskFull(lanes);
  s.indexValues[lanes - 1] = s.indexValues[0];
  return s;
}

[[maybe_unused]] inline void runGatherTest(APITest &self,
                                           const GatherInstInfo &info,
                                           const GatherScenario &scenario,
                                           unsigned scale = 1,
                                           int32_t disp = 0) {
  REQUIRE(scenario.activeMask.size() == info.lanes);
  REQUIRE(scenario.indexValues.size() == info.lanes);

  const char *destReg =
      (info.destWidth == GatherRegWidth::YMM) ? "ymm0" : "xmm0";
  const char *idxReg =
      (info.indexWidth == GatherRegWidth::YMM) ? "ymm1" : "xmm1";
  const char *maskReg =
      (info.destWidth == GatherRegWidth::YMM) ? "ymm2" : "xmm2";

  std::string source = (disp != 0 ? std::to_string(disp) : std::string()) +
                       "(%rbx,%" + idxReg + "," + std::to_string(scale) + ")";
  source = std::string(info.asmMnemonic) + " %" + maskReg + ", " + source +
           ", %" + destReg + "\n";

  alignas(32) uint8_t buffer[8 * 16 + 32];
  fillGatherPattern(buffer, sizeof(buffer));
  QBDI::rword bufferBase = (QBDI::rword)&buffer[0];

  ExpectedMemoryAccesses expectedPre;
  ExpectedMemoryAccesses expectedPost;
  for (unsigned lane = 0; lane < info.lanes; lane++) {
    if (!scenario.activeMask[lane]) {
      continue;
    }
    QBDI::rword offset =
        static_cast<QBDI::rword>(disp) +
        static_cast<QBDI::rword>(scenario.indexValues[lane]) * scale;
    QBDI::rword addr = bufferBase + offset;
    ExpectedMemoryAccess accessPre{
        addr, 0, static_cast<uint16_t>(info.elemSize), QBDI::MEMORY_READ,
        QBDI::MEMORY_UNKNOWN_VALUE};
    ExpectedMemoryAccess accessPost{
        addr, 0, static_cast<uint16_t>(info.elemSize), QBDI::MEMORY_READ,
        QBDI::MEMORY_UNKNOWN_VALUE};
    expectedPre.accesses.push_back(accessPre);
    expectedPost.accesses.push_back(accessPost);
  }

  ExpectedLoadSize expectedLoadSize{info.lanes * info.elemSize};

  self.vm.recordMemoryAccess(QBDI::MEMORY_READ_WRITE);
  self.vm.addMnemonicCB(info.opcodeName, QBDI::PREINST, checkLoadSize,
                        &expectedLoadSize);
  self.vm.addMnemonicCB(info.opcodeName, QBDI::PREINST, checkAccess,
                        &expectedPre);
  self.vm.addMnemonicCB(info.opcodeName, QBDI::POSTINST, checkAccess,
                        &expectedPost);

  QBDI::GPRState *gpr = self.vm.getGPRState();
  gpr->rbx = (QBDI::rword)&buffer[0];
  self.vm.setGPRState(gpr);

  QBDI::FPRState *fpr = self.vm.getFPRState();
  std::memset(&fpr->xmm0, 0x01, 16);
  std::memset(&fpr->ymm0, 0x01, 16);
  std::memset(&fpr->xmm1, 0x01, 16);
  std::memset(&fpr->ymm1, 0x01, 16);
  std::memset(&fpr->xmm2, 0x01, 16);
  std::memset(&fpr->ymm2, 0x01, 16);

  uint8_t idxExpected[32];
  std::memset(idxExpected, 0x01, sizeof(idxExpected));
  uint8_t destExpected[32];
  std::memset(destExpected, 0x01, sizeof(destExpected));

  for (unsigned lane = 0; lane < info.lanes; lane++) {
    uint64_t maskValue = scenario.activeMask[lane] ? ~0ULL : 0ULL;
    setLaneBytes(&fpr->xmm2, &fpr->ymm2, info.elemSize, lane, maskValue);
    setLaneBytes(&fpr->xmm1, &fpr->ymm1, info.idxElemSize, lane,
                 scenario.indexValues[lane]);
    setLaneBytes(&idxExpected[0], &idxExpected[16], info.idxElemSize, lane,
                 scenario.indexValues[lane]);
    if (scenario.activeMask[lane]) {
      QBDI::rword offset =
          static_cast<QBDI::rword>(disp) +
          static_cast<QBDI::rword>(scenario.indexValues[lane]) * scale;
      setLaneBytes(&destExpected[0], &destExpected[16], info.elemSize, lane,
                   gatherPatternValue(offset, info.elemSize));
    }
  }
  unsigned destWidthBytes = (info.destWidth == GatherRegWidth::YMM) ? 32 : 16;
  unsigned destDefinedBytes = info.lanes * info.elemSize;
  for (unsigned i = destDefinedBytes; i < destWidthBytes; i++) {
    destExpected[i] = 0;
  }
  self.vm.setFPRState(fpr);

  QBDI::rword retval;
  bool ran = self.runOnASM(&retval, source.c_str());
  CHECK(ran);
  CHECK(expectedPre.see);
  CHECK(expectedPost.see);
  CHECK(expectedLoadSize.see);

  QBDI::FPRState *fprPost = self.vm.getFPRState();
  for (unsigned i = 0; i < 32; i++) {
    CAPTURE(i);
    CHECK(readRegByte(&fprPost->xmm1, &fprPost->ymm1, i) == idxExpected[i]);
  }

  unsigned maskWidth = (info.destWidth == GatherRegWidth::YMM) ? 32 : 16;
  for (unsigned i = 0; i < maskWidth; i++) {
    CAPTURE(i);
    CHECK(readRegByte(&fprPost->xmm2, &fprPost->ymm2, i) == 0);
  }

  for (unsigned i = 0; i < destWidthBytes; i++) {
    CAPTURE(i);
    CHECK(readRegByte(&fprPost->xmm0, &fprPost->ymm0, i) == destExpected[i]);
  }
}

} // namespace QBDITestBatch2

#endif // QBDI_TEST_GATHERTESTUTILS_X86_64_H
