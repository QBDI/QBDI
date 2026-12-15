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

#include "GatherTestUtils_X86_64.h"

using QBDITestBatch2::checkFeature;
using QBDITestBatch2::GatherInstInfo;
using QBDITestBatch2::GatherRegWidth;
using QBDITestBatch2::gatherScenarioMaskFull;
using QBDITestBatch2::gatherScenarioMaskNone;
using QBDITestBatch2::gatherScenarioMaskPartial;
using QBDITestBatch2::gatherScenarioSameIndex;
using QBDITestBatch2::runGatherTest;

namespace {
constexpr GatherInstInfo VPGATHERDDrm{"vpgatherdd",
                                      "VPGATHERDDrm",
                                      GatherRegWidth::XMM,
                                      GatherRegWidth::XMM,
                                      4,
                                      4,
                                      4};
constexpr GatherInstInfo VPGATHERDDYrm{"vpgatherdd",
                                       "VPGATHERDDYrm",
                                       GatherRegWidth::YMM,
                                       GatherRegWidth::YMM,
                                       4,
                                       4,
                                       8};
constexpr GatherInstInfo VPGATHERDQrm{"vpgatherdq",
                                      "VPGATHERDQrm",
                                      GatherRegWidth::XMM,
                                      GatherRegWidth::XMM,
                                      8,
                                      4,
                                      2};
constexpr GatherInstInfo VPGATHERDQYrm{"vpgatherdq",
                                       "VPGATHERDQYrm",
                                       GatherRegWidth::YMM,
                                       GatherRegWidth::XMM,
                                       8,
                                       4,
                                       4};
constexpr GatherInstInfo VPGATHERQDrm{"vpgatherqd",
                                      "VPGATHERQDrm",
                                      GatherRegWidth::XMM,
                                      GatherRegWidth::XMM,
                                      4,
                                      8,
                                      2};
constexpr GatherInstInfo VPGATHERQDYrm{"vpgatherqd",
                                       "VPGATHERQDYrm",
                                       GatherRegWidth::XMM,
                                       GatherRegWidth::YMM,
                                       4,
                                       8,
                                       4};
constexpr GatherInstInfo VPGATHERQQrm{"vpgatherqq",
                                      "VPGATHERQQrm",
                                      GatherRegWidth::XMM,
                                      GatherRegWidth::XMM,
                                      8,
                                      8,
                                      2};
constexpr GatherInstInfo VPGATHERQQYrm{"vpgatherqq",
                                       "VPGATHERQQYrm",
                                       GatherRegWidth::YMM,
                                       GatherRegWidth::YMM,
                                       8,
                                       8,
                                       4};
} // namespace

#define GATHER_TEST_CASES(INFO)                                               \
  TEST_CASE_METHOD(APITest,                                                   \
                   "InstructionExtendedTest_X86_64-" #INFO "_MaskNone") {     \
    if (!checkFeature("avx2")) {                                              \
      return;                                                                 \
    }                                                                         \
    runGatherTest(*this, INFO, gatherScenarioMaskNone(INFO.lanes));           \
  }                                                                           \
  TEST_CASE_METHOD(APITest,                                                   \
                   "InstructionExtendedTest_X86_64-" #INFO "_MaskPartial") {  \
    if (!checkFeature("avx2")) {                                              \
      return;                                                                 \
    }                                                                         \
    runGatherTest(*this, INFO, gatherScenarioMaskPartial(INFO.lanes));        \
  }                                                                           \
  TEST_CASE_METHOD(APITest,                                                   \
                   "InstructionExtendedTest_X86_64-" #INFO "_MaskFull") {     \
    if (!checkFeature("avx2")) {                                              \
      return;                                                                 \
    }                                                                         \
    runGatherTest(*this, INFO, gatherScenarioMaskFull(INFO.lanes));           \
  }                                                                           \
  TEST_CASE_METHOD(APITest,                                                   \
                   "InstructionExtendedTest_X86_64-" #INFO "_SameIndex") {    \
    if (!checkFeature("avx2")) {                                              \
      return;                                                                 \
    }                                                                         \
    runGatherTest(*this, INFO, gatherScenarioSameIndex(INFO.lanes));          \
  }                                                                           \
  TEST_CASE_METHOD(APITest,                                                   \
                   "InstructionExtendedTest_X86_64-" #INFO "_ScaleDisp") {    \
    if (!checkFeature("avx2")) {                                              \
      return;                                                                 \
    }                                                                         \
    runGatherTest(*this, INFO, gatherScenarioMaskFull(INFO.lanes, 2), 2, 16); \
  }

GATHER_TEST_CASES(VPGATHERDDrm)
GATHER_TEST_CASES(VPGATHERDDYrm)
GATHER_TEST_CASES(VPGATHERDQrm)
GATHER_TEST_CASES(VPGATHERDQYrm)
GATHER_TEST_CASES(VPGATHERQDrm)
GATHER_TEST_CASES(VPGATHERQDYrm)
GATHER_TEST_CASES(VPGATHERQQrm)
GATHER_TEST_CASES(VPGATHERQQYrm)

#undef GATHER_TEST_CASES
