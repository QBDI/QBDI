/*
 * This file is part of pyQBDI (python binding for QBDI).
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

#include <set>

#include "callback_python.h"
#include "pyqbdi.hpp"

namespace QBDI {
namespace pyQBDI {

static std::set<VM *> trackedVMs;

struct VMDeleter {
  void operator()(VM *vm) const {
    trackedVMs.erase(vm);
    delete vm;
  }
};

static void clearAllVMInstrumentations() {
  for (VM *vm : trackedVMs) {
    vm->deleteAllInstrumentations();
    vm->clearAllCache();
  }
  trackedVMs.clear();
}

static py::object trackInstrumentation(VM &vm, uint32_t id) {
  if (id != VMError::INVALID_EVENTID) {
    trackedVMs.insert(&vm);
  }
  return py::cast(id);
}

static InstCbLambda makeInstCbLambda(PyInstCallback cbk, py::object obj) {
  return [cbk, obj](VMInstanceRef vm, GPRState *gprState,
                    FPRState *fprState) mutable {
    VMAction res;
    try {
      res = cbk(vm, gprState, fprState, obj);
    } catch (const std::exception &e) {
      std::cerr << "Error during InstCallback : " << e.what() << std::endl;
      exit(1);
    }
    return res;
  };
}

static VMCbLambda makeVMCbLambda(PyVMCallback cbk, py::object obj) {
  return [cbk, obj](VMInstanceRef vm, const VMState *vmState,
                    GPRState *gprState, FPRState *fprState) mutable {
    VMAction res;
    try {
      res = cbk(vm, vmState, gprState, fprState, obj);
    } catch (const std::exception &e) {
      std::cerr << "Error during VMCallback : " << e.what() << std::endl;
      exit(1);
    }
    return res;
  };
}

static InstrRuleCbLambda makeInstrRuleCbLambda(PyInstrRuleCallback cbk,
                                               py::object obj) {
  return [cbk, obj](VMInstanceRef vm, const InstAnalysis *analysis) mutable {
    std::vector<InstrRuleDataCBKPython> resCB;
    try {
      resCB = cbk(vm, analysis, obj);
    } catch (const std::exception &e) {
      std::cerr << "Error during InstrRuleCallback : " << e.what() << std::endl;
      exit(1);
    }
    std::vector<InstrRuleDataCBK> res;
    for (const InstrRuleDataCBKPython &cb : resCB) {
      res.emplace_back(cb.position, makeInstCbLambda(cb.cbk, cb.data),
                       cb.priority);
    }
    return res;
  };
}

void init_binding_VM(py::module_ &m) {

  py::module_ atexit = py::module_::import("atexit");
  atexit.attr("register")(std::function<void()>(clearAllVMInstrumentations));

  py::class_<VM, std::unique_ptr<VM, VMDeleter>>(m, "VM")
      .def(py::init([](const std::string &cpu,
                       const std::vector<std::string> &mattrs, Options opts) {
             return std::unique_ptr<VM, VMDeleter>(new VM(cpu, mattrs, opts));
           }),
           "Construct a new VM for a given CPU with specific attributes",
           "cpu"_a = "", "mattrs"_a = std::vector<std::string>(),
           "options"_a = NO_OPT)
      .def_property("options", &VM::getOptions, &VM::setOptions,
                    "Options of the VM")
      .def("getGPRState", &VM::getGPRState,
           py::return_value_policy::reference_internal,
           "Obtain the current general purpose register state.")
      .def("getFPRState", &VM::getFPRState,
           py::return_value_policy::reference_internal,
           "Obtain the current floating point register state.")
      .def("getErrno", &VM::getErrno, "Get the backuped errno.")
      .def("setGPRState", &VM::setGPRState, "Set the GPR state.", "gprState"_a)
      .def("setFPRState", &VM::setFPRState, "Set the FPR state.", "fprState"_a)
      .def("setErrno", &VM::setErrno, "Set the backuped errno.", "errno"_a)
      .def("addInstrumentedRange", &VM::addInstrumentedRange,
           "Add an address range to the set of instrumented address ranges.",
           "start"_a, "end"_a)
      .def("addInstrumentedModule", &VM::addInstrumentedModule,
           "Add the executable address ranges of a module to the set of "
           "instrumented address ranges.",
           "name"_a)
      .def("addInstrumentedModuleFromAddr", &VM::addInstrumentedModuleFromAddr,
           "Add the executable address ranges of a module to the set of "
           "instrumented address ranges "
           "using an address belonging to the module.",
           "addr"_a)
      .def("instrumentAllExecutableMaps", &VM::instrumentAllExecutableMaps,
           "Adds all the executable memory maps to the instrumented range set.")
      .def("removeInstrumentedRange", &VM::removeInstrumentedRange,
           "Remove an address range from the set of instrumented address "
           "ranges.",
           "start"_a, "end"_a)
      .def("removeInstrumentedModule", &VM::removeInstrumentedModule,
           "Remove the executable address ranges of a module from the set of "
           "instrumented address ranges.",
           "name"_a)
      .def("removeInstrumentedModuleFromAddr",
           &VM::removeInstrumentedModuleFromAddr,
           "Remove the executable address ranges of a module from the set of "
           "instrumented address ranges "
           "using an address belonging to the module.",
           "addr"_a)
      .def("removeAllInstrumentedRanges", &VM::removeAllInstrumentedRanges,
           "Remove all instrumented ranges.")
      .def("run", &VM::run, "Start the execution by the DBI.", "start"_a,
           "stop"_a)
      .def(
          "call",
          [](VM &vm, rword function, std::vector<rword> &args) {
            rword retvalue;
            bool ret = vm.call(&retvalue, function, args);
            return std::make_tuple(ret, retvalue);
          },
          "Call a function using the DBI (and its current state).",
          "function"_a, "args"_a)
      .def(
          "addInstrRule",
          [](VM &vm, PyInstrRuleCallback &cbk, AnalysisType type,
             py::object &obj) {
            uint32_t n = vm.addInstrRule(makeInstrRuleCbLambda(cbk, obj), type);
            return trackInstrumentation(vm, n);
          },
          "Add a custom instrumentation rule to the VM.", "cbk"_a, "type"_a,
          "data"_a)
      .def(
          "addInstrRuleRange",
          [](VM &vm, rword start, rword end, PyInstrRuleCallback &cbk,
             AnalysisType type, py::object &obj) {
            uint32_t n = vm.addInstrRuleRange(
                start, end, makeInstrRuleCbLambda(cbk, obj), type);
            return trackInstrumentation(vm, n);
          },
          "Add a custom instrumentation rule to the VM on a specify range.",
          "start"_a, "end"_a, "cbk"_a, "type"_a, "data"_a)
      .def(
          "addMnemonicCB",
          [](VM &vm, const char *mnemonic, InstPosition pos,
             PyInstCallback &cbk, py::object &obj, int priority) {
            uint32_t n = vm.addMnemonicCB(mnemonic, pos,
                                          makeInstCbLambda(cbk, obj), priority);
            return trackInstrumentation(vm, n);
          },
          "Register a callback event if the instruction matches the mnemonic.",
          "mnemonic"_a, "pos"_a, "cbk"_a, "data"_a,
          "priority"_a = PRIORITY_DEFAULT)
      .def(
          "addCodeCB",
          [](VM &vm, InstPosition pos, PyInstCallback &cbk, py::object &obj,
             int priority) {
            uint32_t n =
                vm.addCodeCB(pos, makeInstCbLambda(cbk, obj), priority);
            return trackInstrumentation(vm, n);
          },
          "Register a callback event for every instruction executed.", "pos"_a,
          "cbk"_a, "data"_a, "priority"_a = PRIORITY_DEFAULT)
      .def(
          "addCodeAddrCB",
          [](VM &vm, rword address, InstPosition pos, PyInstCallback &cbk,
             py::object &obj, int priority) {
            uint32_t n = vm.addCodeAddrCB(address, pos,
                                          makeInstCbLambda(cbk, obj), priority);
            return trackInstrumentation(vm, n);
          },
          "Register a callback for when a specific address is executed.",
          "address"_a, "pos"_a, "cbk"_a, "data"_a,
          "priority"_a = PRIORITY_DEFAULT)
      .def(
          "addCodeRangeCB",
          [](VM &vm, rword start, rword end, InstPosition pos,
             PyInstCallback &cbk, py::object &obj, int priority) {
            uint32_t n = vm.addCodeRangeCB(
                start, end, pos, makeInstCbLambda(cbk, obj), priority);
            return trackInstrumentation(vm, n);
          },
          "Register a callback for when a specific address range is executed.",
          "start"_a, "end"_a, "pos"_a, "cbk"_a, "data"_a,
          "priority"_a = PRIORITY_DEFAULT)
      .def(
          "addMemAccessCB",
          [](VM &vm, MemoryAccessType type, PyInstCallback &cbk,
             py::object &obj, int priority) {
            uint32_t n =
                vm.addMemAccessCB(type, makeInstCbLambda(cbk, obj), priority);
            return trackInstrumentation(vm, n);
          },
          "Register a callback event for every memory access matching the type "
          "bitfield made by the instructions.",
          "type"_a, "cbk"_a, "data"_a, "priority"_a = PRIORITY_DEFAULT)
      .def(
          "addMemAddrCB",
          [](VM &vm, rword address, MemoryAccessType type, PyInstCallback &cbk,
             py::object &obj) {
            uint32_t n =
                vm.addMemAddrCB(address, type, makeInstCbLambda(cbk, obj));
            return trackInstrumentation(vm, n);
          },
          "Add a virtual callback which is triggered for any memory access at "
          "a specific address "
          "matching the access type. Virtual callbacks are called via callback "
          "forwarding by a "
          "gate callback triggered on every memory access. This incurs a high "
          "performance cost.",
          "address"_a, "type"_a, "cbk"_a, "data"_a)
      .def(
          "addMemRangeCB",
          [](VM &vm, rword start, rword end, MemoryAccessType type,
             PyInstCallback &cbk, py::object &obj) {
            uint32_t n =
                vm.addMemRangeCB(start, end, type, makeInstCbLambda(cbk, obj));
            return trackInstrumentation(vm, n);
          },
          "Add a virtual callback which is triggered for any memory access at "
          "a specific address range "
          "matching the access type. Virtual callbacks are called via callback "
          "forwarding by a "
          "gate callback triggered on every memory access. This incurs a high "
          "performance cost.",
          "start"_a, "end"_a, "type"_a, "cbk"_a, "data"_a)
      .def(
          "addVMEventCB",
          [](VM &vm, VMEvent mask, PyVMCallback &cbk, py::object &obj) {
            uint32_t n = vm.addVMEventCB(mask, makeVMCbLambda(cbk, obj));
            return trackInstrumentation(vm, n);
          },
          "Register a callback event for a specific VM event.", "mask"_a,
          "cbk"_a, "data"_a)
      .def(
          "deleteInstrumentation",
          [](VM &vm, uint32_t id) { vm.deleteInstrumentation(id); },
          "Remove an instrumentation.", "id"_a)
      .def(
          "deleteAllInstrumentations",
          [](VM &vm) { vm.deleteAllInstrumentations(); },
          "Remove all the registered instrumentations.")
      .def(
          "getInstAnalysis",
          [](const VM &vm, AnalysisType type) {
            return vm.getInstAnalysis(type);
          },
          "Obtain the analysis of the current instruction. Analysis results "
          "are cached in the VM.",
          py::arg_v("type",
                    AnalysisType::ANALYSIS_INSTRUCTION |
                        AnalysisType::ANALYSIS_DISASSEMBLY,
                    "AnalysisType.ANALYSIS_INSTRUCTION|AnalysisType.ANALYSIS_"
                    "DISASSEMBLY"),
          py::return_value_policy::copy)
      .def(
          "getJITInstAnalysis",
          [](const VM &vm, rword address, AnalysisType type) {
            return vm.getJITInstAnalysis(address, type);
          },
          "Obtain the analysis of a JITed instruction. Analysis results are "
          "cached in the VM. This API may be used to determine if a given "
          "address of the current process memory correspond to the JIT patch "
          "from this VM.",
          "address"_a,
          py::arg_v("type",
                    AnalysisType::ANALYSIS_INSTRUCTION |
                        AnalysisType::ANALYSIS_DISASSEMBLY,
                    "AnalysisType.ANALYSIS_INSTRUCTION|AnalysisType.ANALYSIS_"
                    "DISASSEMBLY"),
          py::return_value_policy::copy)
      .def(
          "getCachedInstAnalysis",
          [](const VM &vm, rword address, AnalysisType type) {
            return vm.getCachedInstAnalysis(address, type);
          },
          "Obtain the analysis of a cached instruction. Analysis results are "
          "cached in the VM.",
          "address"_a,
          py::arg_v("type",
                    AnalysisType::ANALYSIS_INSTRUCTION |
                        AnalysisType::ANALYSIS_DISASSEMBLY |
                        AnalysisType::ANALYSIS_JIT,
                    "AnalysisType.ANALYSIS_INSTRUCTION|AnalysisType.ANALYSIS_"
                    "DISASSEMBLY|AnalysisType.ANALYSIS_JIT"),
          py::return_value_policy::copy)
      .def("recordMemoryAccess", &VM::recordMemoryAccess,
           "Add instrumentation rules to log memory access using inline "
           "instrumentation and instruction shadows.",
           "type"_a)
      .def("getInstMemoryAccess", &VM::getInstMemoryAccess,
           "Obtain the memory accesses made by the last executed instruction.",
           py::return_value_policy::copy)
      .def("getBBMemoryAccess", &VM::getBBMemoryAccess,
           "Obtain the memory accesses made by the last executed sequence.",
           py::return_value_policy::copy)
      .def("precacheBasicBlock", &VM::precacheBasicBlock,
           "Pre-cache a known basic block", "pc"_a)
      .def("clearCache", &VM::clearCache,
           "Clear a specific address range from the translation cache.",
           "start"_a, "end"_a)
      .def("clearAllCache", &VM::clearAllCache,
           "Clear the entire translation cache.")
      .def("getNbExecBlock", &VM::getNbExecBlock,
           "Get the number of ExecBlock in the cache. Each block uses 2 memory "
           "pages and some heap allocations.")
      .def("reduceCacheTo", &VM::reduceCacheTo,
           "Reduce the cache to X ExecBlock.", "nb"_a);
}

} // namespace pyQBDI
} // namespace QBDI
