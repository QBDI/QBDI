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
#ifndef PATCHGENERATOR_X86_64_H
#define PATCHGENERATOR_X86_64_H

#include <memory>
#include <stddef.h>
#include <vector>

#include "QBDI/State.h"
#include "Patch/PatchGenerator.h"
#include "Patch/PatchUtils.h"
#include "Patch/Types.h"

namespace QBDI {
class Patch;
class RelocatableInst;
class TempManager;

class GetPCOffset : public AutoClone<PatchGenerator, GetPCOffset> {

  Temp temp;
  Constant cst;
  Operand op;
  enum {
    ConstantType,
    OperandType,
  } type;

public:
  /*! Interpret a constant as a RIP relative offset and copy it in a temporary.
   * It can be used to obtain the current value of RIP by using a constant of 0.
   *
   * @param[in] temp     A temporary where the value will be copied.
   * @param[in] cst      The constant to be used.
   */
  GetPCOffset(Temp temp, Constant cst)
      : temp(temp), cst(cst), op(0), type(ConstantType) {}

  /*! Interpret an operand as a RIP relative offset and copy it in a temporary.
   * It can be used to obtain jump/call targets or relative memory access
   * addresses.
   *
   * @param[in] temp     A temporary where the value will be copied.
   * @param[in] op       The  operand index (relative to the instruction
   *                     LLVM MCInst representation) to be used.
   */
  GetPCOffset(Temp temp, Operand op)
      : temp(temp), cst(0), op(op), type(OperandType) {}

  /*! Output:
   *
   * If cst:
   * MOV REG64 temp, IMM64 (cst + address + instSize)

   * If op is an immediate:
   * MOV REG64 temp, IMM64 (op + address + instSize)
   *
  */
  std::vector<std::unique_ptr<RelocatableInst>>
  generate(const Patch &patch, TempManager &temp_manager) const override;
};

class SimulateCall : public AutoClone<PatchGenerator, SimulateCall> {

  Temp temp;

public:
  /*! Simulate the effects of a call to the address stored in a temporary. The
   * target address overwrites the stored value of RIP in the context part of
   * the data block and the return address is pushed onto the stack. This
   * generator signals a PC modification and triggers and end of basic block.
   *
   * @param[in] temp   Stores the call target address.
   *                   Overwritten by this generator.
   */
  SimulateCall(Temp temp) : temp(temp) {}

  /*! Output:
   *
   * MOV MEM64 DataBlock[Offset(RIP)], REG64 temp
   * MOV REG64 temp, IMM64 (address + InstSize)
   * PUSH REG64 temp
   */
  std::vector<std::unique_ptr<RelocatableInst>>
  generate(const Patch &patch, TempManager &temp_manager) const override;

  bool modifyPC() const override { return true; }
};

class SimulateRet : public AutoClone<PatchGenerator, SimulateRet> {

  Temp temp;

public:
  /*! Simulate the effects of a return instruction. First the return address is
   * popped from the stack into a temporary, then an optional stack deallocation
   * is performed and finally the return address is written in the stored value
   * of RIP in the context part of the data block. This generator signals a PC
   * modification and triggers an end of basic block.
   *
   * The optional deallocation is performed if the current instruction has one
   * single immediate operand (which is the case of RETIQ and RETIW).
   *
   * @param[in] temp   Any unused temporary, overwritten by this generator.
   */
  SimulateRet(Temp temp) : temp(temp) {}

  /*! Output:
   *
   * POP REG64 temp
   * ADD RSP, IMM64 deallocation # Optional
   * MOV MEM64 DataBlock[Offset(RIP)], REG64 temp
   */
  std::vector<std::unique_ptr<RelocatableInst>>
  generate(const Patch &patch, TempManager &temp_manager) const override;

  bool modifyPC() const override { return true; }
};

class SimulateLret : public AutoClone<PatchGenerator, SimulateLret> {

  Temp temp;

public:
  /*! Simulate the effects of a far return instruction. The return address
   * is read from the stack into a temporary (without popping it), the
   * discarded code-segment selector slot that follows it is accounted for
   * (QBDI does not track real segment registers, so a far return is only
   * ever simulated as a same-segment reload), an optional stack
   * deallocation is performed, and the whole consumed stack range (return
   * address + selector slot + optional deallocation) is reclaimed in a
   * single RSP adjustment. The return address is then written in the
   * stored value of RIP in the context part of the data block. This
   * generator signals a PC modification and triggers an end of basic
   * block.
   *
   * The optional deallocation is performed if the current instruction has
   * one single immediate operand (which is the case of LRETI64/LRETI32/
   * LRETI16).
   *
   * @param[in] temp   Any unused temporary, overwritten by this generator.
   */
  SimulateLret(Temp temp) : temp(temp) {}

  /*! Output:
   *
   * MOV REG64 temp, MEM64 [RSP]
   * ADD RSP, IMM64 (2 * operand-size + deallocation) # deallocation optional
   * MOV MEM64 DataBlock[Offset(RIP)], REG64 temp
   */
  std::vector<std::unique_ptr<RelocatableInst>>
  generate(const Patch &patch, TempManager &temp_manager) const override;

  bool modifyPC() const override { return true; }
};

class GetReadAddress : public AutoClone<PatchGenerator, GetReadAddress> {

  Temp temp;
  size_t index;

public:
  /*! Resolve the memory address where the instructions will read its value and
   * copy the address in a temporary. This PatchGenerator is only guaranteed to
   * work before the instruction has been executed.
   *
   * @param[in] temp      A temporary where the memory address will be copied.
   * @param[in] index     Index of access to saved when instruction
   *                      does many read access
   */
  GetReadAddress(Temp temp, size_t index = 0) : temp(temp), index(index) {}

  /*! Output:
   *
   * if stack access:
   * MOV REG64 temp, REG64 RSP
   *
   * else:
   * LEA REG64 temp, MEM64 addr
   */
  std::vector<std::unique_ptr<RelocatableInst>>
  generate(const Patch &patch, TempManager &temp_manager) const override;
};

class SaveGatherOperand : public AutoClone<PatchGenerator, SaveGatherOperand> {

  Shadow shadow;

public:
  /*! Save the index register of a gather instruction in one or more new
   * shadows. The operand position and the number of bytes to save (8, 16
   * or 32) are resolved from the current instruction.
   *
   * @param[in] shadow   The shadow (tag) used to store the value. One new
   *                     shadow is reserved for every 8 (resp. 4) bytes on
   *                     X86_64 (resp. X86).
   */
  SaveGatherOperand(Shadow shadow) : shadow(shadow) {}

  /*! Output:
   *
   * VMOVPQI2QImr / VMOVDQUmr / VMOVDQUYmr MEM[DataBlock[shadow]], index
   */
  std::vector<std::unique_ptr<RelocatableInst>>
  generate(const Patch &patch, TempManager &temp_manager) const override;
};

class GetGatherMask : public AutoClone<PatchGenerator, GetGatherMask> {

  Temp temp;

public:
  /*! Extract the per-lane mask of a gather instruction as a bitmask (bit i
   * set if lane i is active) and copy it in a temporary. The mask register
   * is read-only, this does not modify it.
   *
   * @param[in] temp   A temporary where the bitmask will be copied.
   */
  GetGatherMask(Temp temp) : temp(temp) {}

  /*! Output:
   *
   * VMOVMSKPS/VMOVMSKPSY/VMOVMSKPD/VMOVMSKPDY REG32 temp, mask
   */
  std::vector<std::unique_ptr<RelocatableInst>>
  generate(const Patch &patch, TempManager &temp_manager) const override;
};

class GetWriteAddress : public AutoClone<PatchGenerator, GetWriteAddress> {

  Temp temp;

public:
  /*! Resolve the memory address where the instructions will write its value and
   * copy the address in a temporary. This PatchGenerator is only guaranteed to
   * work before the instruction has been executed.
   *
   * @param[in] temp   A temporary where the memory address will be copied.
   */
  GetWriteAddress(Temp temp) : temp(temp) {}

  /*! Output:
   *
   * if stack access:
   * MOV REG64 temp, REG64 RSP
   *
   * else:
   * LEA REG64 temp, MEM64 addr
   */
  std::vector<std::unique_ptr<RelocatableInst>>
  generate(const Patch &patch, TempManager &temp_manager) const override;
};

class GetReadValue : public AutoClone<PatchGenerator, GetReadValue> {

  Temp temp;
  Temp address;

public:
  /*! Resolve the memory address where the instructions will read its value and
   * copy the value in a temporary. This PatchGenerator is only guaranteed to
   * work before the instruction has been executed.
   *
   * @param[in] temp      A temporary where the memory value will be copied.
   * @param[in] address   A temporary with the address to load. Unchanged
   *                      (except if also temp)
   */
  GetReadValue(Temp temp, Temp address) : temp(temp), address(address) {}

  /*! Output:
   *
   * MOV REG64 temp, MEM64 val
   */
  std::vector<std::unique_ptr<RelocatableInst>>
  generate(const Patch &patch, TempManager &temp_manager) const override;
};

class GetWriteValue : public AutoClone<PatchGenerator, GetWriteValue> {

  Temp temp;
  Temp address;

public:
  /*! Resolve the memory address where the instructions has written its value
   * and copy back the value in a temporary. This PatchGenerator is only
   * guaranteed to work after the instruction has been executed.
   *
   * @param[in] temp      A temporary where the memory value will be copied.
   *                      The written address must be in the tmp.
   * @param[in] address   A temporary with the address to load. Unchanged
   *                      (except if also temp)
   */
  GetWriteValue(Temp temp, Temp address) : temp(temp), address(address) {}

  /*! Output:
   *
   * MOV REG64 temp, MEM64 val
   */
  std::vector<std::unique_ptr<RelocatableInst>>
  generate(const Patch &patch, TempManager &temp_manager) const override;
};

} // namespace QBDI

#endif
