#include <cassert>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#include "gpu_cmd_parser.h"
#include "emulator_diagnostics.h"
#include "partition_fs.h"
#include "nca_reader.h"
#include "romfs_reader.h"
#include "nro_loader.h"
#include "nso_loader.h"
#include "cpu.h"
#include "memory.h"
#include "aarch64_decoder.h"
#include "aarch64_executor.h"
#include "system_timer.h"
#include "vfs_archive.h"
#include "gpu_state.h"
#include "maxwell_3d.h"
#include "vertex_fetch.h"
#include "gpu_cmd_queue.h"
#include "hid_input.h"
#include "service_manager.h"
#include "svc_dispatcher.h"
#include "emulator_loop.h"
#include "aarch64_runner.h"
#include "cpu_context.h"
#include "scheduler.h"

static void pushWordLe(std::vector<uint8_t>& out, uint32_t value) {
    out.push_back(static_cast<uint8_t>(value));
    out.push_back(static_cast<uint8_t>(value >> 8U));
    out.push_back(static_cast<uint8_t>(value >> 16U));
    out.push_back(static_cast<uint8_t>(value >> 24U));
}

int main() {
    Memory mem(0x10100000ULL);
    Cpu legacyCpu;
    CpuContext cpu;
    ServiceManager services;
    HidInput hid;
    GpuCmdQueue queue;
    GpuState gpu;
    VfsArchive vfs;

    // movz x0, #0x1234 -> 0xD2824680
    // rev32 w1, w0     -> 0x5AC00801
    // ret              -> 0xD65F03C0
    mem.write32(0x0, 0xD2824680U);
    mem.write32(0x4, 0x5AC00801U);
    mem.write32(0x8, 0xD65F03C0U);

    Aarch64ExecStats stats = runAarch64Basic(legacyCpu, mem, 0x0, 16);
    assert(stats.stoppedOnRet);
    assert(legacyCpu.x[0] == 0x1234ULL);
    assert(legacyCpu.x[1] == 0x34120000ULL);

    // Queue rejects malformed submissions and enforces a fixed upper bound.
    {
        GpuCmdQueue bounded;
        assert(!bounded.submit(0U, 4U));
        assert(!bounded.submit(0x1000U, 0U));
        assert(!bounded.submit(0x1000U, 3U));
        assert(!bounded.submit(0x1000U, GpuCmdQueue::kMaxPushbufferBytes + 4U));
        for (size_t i = 0; i < GpuCmdQueue::kMaxPending; ++i)
            assert(bounded.submit(0x1000U + i * 4U, 4U));
        assert(bounded.pendingCount() == GpuCmdQueue::kMaxPending);
        assert(!bounded.submit(0x2000U, 4U));
        GpuSubmission first{};
        assert(bounded.pop(first));
        assert(first.fenceId == 1U && first.addr == 0x1000U);
        assert(bounded.submit(0x3000U, 4U));
    }

    // Maxwell draw packets preserve the first-vertex offset for the renderer.
    {
        const uint64_t pushbuffer = 0x100E0000ULL;
        std::vector<uint8_t> commands;
        const auto method = [&](uint16_t address, uint32_t value) {
            const uint32_t header = (1U << 29U) | (1U << 16U) |
                                    ((static_cast<uint32_t>(address) >> 2U) & 0x1FFFU);
            pushWordLe(commands, header);
            pushWordLe(commands, value);
        };
        method(0x0000U, 0xB197U); // Bind Maxwell 3D class.
        method(0x0D74U, 7U);      // First vertex.
        method(0x0D78U, 3U);      // Draw three vertices.
        assert(mem.writeBytes(pushbuffer, commands) == commands.size());
        Maxwell3DProcessor maxwell;
        GpuState drawState;
        assert(maxwell.submit(mem, pushbuffer, commands.size(), drawState));
        const DrawCallState draw = drawState.lastDraw();
        assert(draw.firstVertex == 7U);
        assert(draw.vertexCount == 3U && draw.instanceCount == 1U);
        assert(drawState.drawCalls() == 1U && drawState.totalVertices() == 3U);
    }

    // Vertex fetch validates guest ranges and decodes interleaved position/color data.
    {
        const uint64_t vertexAddress = 0x100D8000ULL;
        std::vector<uint8_t> bytes;
        const auto appendFloat = [&](float value) {
            uint8_t raw[sizeof(float)];
            std::memcpy(raw, &value, sizeof(value));
            bytes.insert(bytes.end(), raw, raw + sizeof(value));
        };
        appendFloat(1.0f); appendFloat(-2.0f); appendFloat(3.5f);
        bytes.insert(bytes.end(), {255U, 128U, 0U, 255U});
        appendFloat(-4.0f); appendFloat(5.0f); appendFloat(6.0f);
        bytes.insert(bytes.end(), {0U, 64U, 192U, 255U});
        assert(mem.writeBytes(vertexAddress, bytes) == bytes.size());
        VertexStreamDesc desc;
        desc.address = vertexAddress; desc.stride = 16U; desc.vertexCount = 2U;
        std::vector<DecodedVertex> vertices;
        assert(fetchVertexStream(mem, desc, vertices));
        assert(vertices.size() == 2U);
        assert(vertices[0].position[0] == 1.0f && vertices[0].position[1] == -2.0f);
        assert(vertices[1].position[0] == -4.0f && vertices[1].position[2] == 6.0f);
        assert(vertices[0].color[0] == 1.0f && vertices[0].color[2] == 0.0f);
        assert(vertices[1].color[1] > 0.25f && vertices[1].color[1] < 0.26f);
        const size_t preserved = vertices.size();
        desc.stride = 8U;
        assert(!fetchVertexStream(mem, desc, vertices));
        assert(vertices.size() == preserved); // Failed fetch is transactional.
        desc.stride = 16U; desc.address = static_cast<uint64_t>(mem.size()) - 8U;
        assert(!fetchVertexStream(mem, desc, vertices)); // Range cannot cross guest memory end.
    }

    SystemTimer timer;
    timer.advanceFrames(60, 60);
    assert(timer.elapsedMs() == 1000ULL);


    // 6. Aarch64Runner execution loop (MOVZ, ADD imm, SVC)
    const uint64_t codeAddr = 0x10008000ULL;
    std::vector<uint8_t> program;
    pushWordLe(program, 0xD28000A0U); // MOVZ X0, #5
    pushWordLe(program, 0x91001C00U); // ADD  X0, X0, #7
    pushWordLe(program, 0xD4000301U); // SVC  #0x18
    assert(mem.writeBytes(codeAddr, program));

    cpu.reset(codeAddr, 0x1000F000ULL);
    Aarch64Runner runner;
    Aarch64RunResult runRes = runner.run(cpu, mem, 16ULL);
    assert(runRes.stopReason == Aarch64StopReason::SvcCall);
    assert(runRes.lastSvcImm == 0x18U);
    assert(cpu.getX(0) == 12ULL);
    assert(runRes.stepsExecuted == 3ULL);


    // 7. SvcDispatcher connected to ServiceManager & HidInput
    const uint64_t svcNameAddr = 0x10009000ULL;
    const char hidSvcName[] = "hid";
    std::vector<uint8_t> hidNameBytes(hidSvcName, hidSvcName + sizeof(hidSvcName));
    assert(mem.writeBytes(svcNameAddr, hidNameBytes));

    hid.setButtons(HID_BTN_A | HID_BTN_X);
    hid.setLeftStick(4096, -2048);

    const uint64_t svcProgAddr = 0x1000A000ULL;
    std::vector<uint8_t> svcProg;
    // MOVZ X0, #0x9000 (0x10009000 -> MOVZ X0, #0x9000 + MOVK X0, #0x1000, LSL #16)
    pushWordLe(svcProg, 0xD2920000U); // MOVZ X0, #0x9000
    pushWordLe(svcProg, 0xF2A20000U); // MOVK X0, #0x1000, LSL #16
    pushWordLe(svcProg, 0xD2800081U); // MOVZ X1, #4
    pushWordLe(svcProg, 0xD4000021U); // SVC  #0x01 (SVC_QUERY_SERVICE_PORT)
    assert(mem.writeBytes(svcProgAddr, svcProg));

    cpu.reset(svcProgAddr, 0x1000F000ULL);
    Aarch64RunResult svcStep = runner.run(cpu, mem, 8ULL);
    assert(svcStep.stopReason == Aarch64StopReason::SvcCall);
    assert(svcStep.lastSvcImm == SVC_QUERY_SERVICE_PORT);

    SvcDispatcher dispatcher(services, hid, mem, &timer, &queue, &gpu, &vfs);
    SvcDispatchOutcome outcome = dispatcher.dispatch(svcStep.lastSvcImm, cpu);
    assert(outcome.handled);
    assert(outcome.resultCode == 0U);
    assert(cpu.getX(0) == 0ULL);
    assert(cpu.getX(1) == static_cast<uint64_t>(services.getPort("hid")));

    // Test SVC_GET_HID_STATE (0x02)
    cpu.setPc(svcProgAddr + 12ULL); // ponto após SVC #0x01
    SvcDispatchOutcome hidOutcome = dispatcher.dispatch(SVC_GET_HID_STATE, cpu);
    assert(hidOutcome.handled);
    assert(cpu.getX(1) == (HID_BTN_A | HID_BTN_X));


    // 8. Unified EmulatorLoop (Aarch64Runner + SvcDispatcher)
    const uint64_t loopProgAddr = 0x1000B000ULL;
    std::vector<uint8_t> loopProg;
    pushWordLe(loopProg, 0xD2800060U); // MOVZ X0, #3 (HID_BTN_A | HID_BTN_B)
    pushWordLe(loopProg, 0xD4000061U); // SVC  #0x03 (SVC_SET_HID_BUTTONS)
    pushWordLe(loopProg, 0xD4000041U); // SVC  #0x02 (SVC_GET_HID_STATE)
    pushWordLe(loopProg, 0xD4000301U); // SVC  #0x18 (SVC_EXIT_THREAD)
    assert(mem.writeBytes(loopProgAddr, loopProg));

    cpu.reset(loopProgAddr, 0x1000F000ULL);
    EmulatorLoop emuLoop(runner, dispatcher, &timer);
    EmulatorLoopResult loopRes = emuLoop.run(cpu, mem, 32ULL, 10ULL);
    assert(loopRes.stopReason == EmulatorStopReason::ExitedByGuest);
    assert(loopRes.svcCount == 3ULL);
    assert(loopRes.lastSvcImm == SVC_EXIT_THREAD);
    assert(cpu.getX(1) == 3ULL);

    // Runtime faults retain the guest address through the unified execution loop.
    {
        const uint64_t faultCode = 0x1000B800ULL;
        std::vector<uint8_t> faultProgram;
        pushWordLe(faultProgram, 0xB9400020U); // LDR W0, [X1]
        assert(mem.writeBytes(faultCode, faultProgram));
        cpu.reset(faultCode, 0x1000F000ULL);
        const uint64_t badGuestAddress = static_cast<uint64_t>(mem.size()) + 0x40ULL;
        cpu.setX(1, badGuestAddress);
        EmulatorLoopResult faultResult = emuLoop.run(cpu, mem, 4ULL, 1ULL);
        assert(faultResult.stopReason == EmulatorStopReason::MemoryFault);
        assert(faultResult.faultAddress == badGuestAddress);
        assert(cpu.getPc() == faultCode); // faulting instruction is not retired
    }
    {
        cpu.reset(0x1000B801ULL, 0x1000F000ULL); // AArch64 PC must be 4-byte aligned.
        Aarch64RunResult alignmentFault = runner.stepOnce(cpu, mem);
        assert(alignmentFault.stopReason == Aarch64StopReason::MemoryFault);
        assert(alignmentFault.faultAddress == 0x1000B801ULL);
    }


    // 9. LDR / STR 64-bit unsigned immediate in guest memory
    const uint64_t dataAddr = 0x1000C000ULL;
    const uint64_t lsProgAddr = 0x1000D000ULL;
    std::vector<uint8_t> lsProg;
    // MOVZ X1, #0xC000
    pushWordLe(lsProg, 0xD2980001U);
    // MOVK X1, #0x1000, LSL #16 -> X1 = 0x1000C000
    pushWordLe(lsProg, 0xF2A20001U);
    // MOVZ X0, #0x2A (42)
    pushWordLe(lsProg, 0xD2800540U);
    // STR X0, [X1, #8] -> 0xF9000420 (imm12=1 -> offset=8, Rn=1, Rt=0)
    pushWordLe(lsProg, 0xF9000420U);
    // LDR X2, [X1, #8] -> 0xF9400422 (imm12=1 -> offset=8, Rn=1, Rt=2)
    pushWordLe(lsProg, 0xF9400422U);
    // SVC #0x18 (exit)
    pushWordLe(lsProg, 0xD4000301U);
    assert(mem.writeBytes(lsProgAddr, lsProg));
    (void)dataAddr;

    cpu.reset(lsProgAddr, 0x1000F000ULL);
    EmulatorLoopResult lsRes = emuLoop.run(cpu, mem, 16ULL, 1ULL);
    assert(lsRes.stopReason == EmulatorStopReason::ExitedByGuest);
    assert(cpu.getX(2) == 42ULL);


    // 28. SetHeapSize writes the heap base through the guest output pointer.
    {
        Memory heapMemory(16ULL * 1024ULL * 1024ULL);
        SvcDispatcher heapDispatcher(services, hid, heapMemory, &timer, &queue, &gpu, &vfs);
        const uint64_t outAddr = 0x3000ULL;
        cpu.setX(0, outAddr);
        cpu.setX(1, 0x2000ULL);
        SvcDispatchOutcome heap = heapDispatcher.dispatch(SVC_SET_HEAP_SIZE, cpu);
        assert(heap.handled && heap.resultCode == 0U && cpu.getX(0) == 0U);
        uint8_t baseBytes[8]{};
        assert(heapMemory.readBytes(outAddr, baseBytes, sizeof(baseBytes)) == sizeof(baseBytes));
        uint64_t heapBase = 0;
        for (size_t i=0;i<8;i++) heapBase |= uint64_t(baseBytes[i]) << (i*8U);
        assert(heapBase == 0x00A00000ULL);
        assert(heapMemory.regions().back().base == heapBase && heapMemory.regions().back().size == 0x2000U);

        // A second heap request must not silently alias the first allocation.
        cpu.setX(0, outAddr);
        cpu.setX(1, 0x1000ULL);
        SvcDispatchOutcome duplicateHeap = heapDispatcher.dispatch(SVC_SET_HEAP_SIZE, cpu);
        assert(duplicateHeap.handled && duplicateHeap.resultCode != 0U);
        assert(heapMemory.regions().size() == 1U);

        cpu.setX(0, heapMemory.size() - 4U);
        cpu.setX(1, 0x1000U);
        SvcDispatchOutcome badHeap = heapDispatcher.dispatch(SVC_SET_HEAP_SIZE, cpu);
        assert(badHeap.handled && badHeap.resultCode != 0U);

        SvcDispatchOutcome unsupportedThread = heapDispatcher.dispatch(SVC_CREATE_THREAD, cpu);
        assert(!unsupportedThread.handled);

        // Unknown SVCs must return an explicit unsupported result, never success.
        cpu.setX(0, 0x12345678ULL);
        SvcDispatchOutcome unknownSvc = heapDispatcher.dispatch(0x7FFFU, cpu);
        assert(!unknownSvc.handled);
        assert(unknownSvc.resultCode == 0xE03U);
        assert(cpu.getX(0) == 0xE03U);
    }

    // 10. SVC_SUBMIT_GPU_PUSHBUFFER (0x05) -> GpuCmdQueue + GpuState
    const uint64_t svcPbAddr = 0x10002000ULL;
    std::vector<uint8_t> svcPb;
    pushWordLe(svcPb, 0x00010000U); // SET_VIEWPORT
    pushWordLe(svcPb, 1920U);
    pushWordLe(svcPb, 1080U);
    pushWordLe(svcPb, 0x00030000U); // DRAW
    pushWordLe(svcPb, 6U);
    pushWordLe(svcPb, 1U);
    pushWordLe(svcPb, 0x00040000U); // END_FRAME
    assert(mem.writeBytes(svcPbAddr, svcPb));

    const uint64_t gpuSvcProgAddr = 0x1000E000ULL;
    std::vector<uint8_t> gpuSvcProg;
    // X0 = 0x10002000 -> MOVZ X0, #0x2000; MOVK X0, #0x1000, LSL #16
    pushWordLe(gpuSvcProg, 0xD2840000U);
    pushWordLe(gpuSvcProg, 0xF2A20000U);
    // X1 = svcPb.size()
    pushWordLe(gpuSvcProg, 0xD2800001U | (static_cast<uint32_t>(svcPb.size()) << 5));
    // SVC #0x05 (SVC_SUBMIT_GPU_PUSHBUFFER): 0xD4000001 | (0x05 << 5) = 0xD40000A1
    pushWordLe(gpuSvcProg, 0xD40000A1U);
    // SVC #0x18 (exit)
    pushWordLe(gpuSvcProg, 0xD4000301U);
    assert(mem.writeBytes(gpuSvcProgAddr, gpuSvcProg));

    cpu.reset(gpuSvcProgAddr, 0x1000F000ULL);
    EmulatorLoopResult gpuSvcRes = emuLoop.run(cpu, mem, 16ULL, 1ULL);
    assert(gpuSvcRes.stopReason == EmulatorStopReason::ExitedByGuest);
    assert(cpu.getX(0) == 0ULL);
    assert(cpu.getX(1) >= 1ULL);


    // 11. Conditional branch B.cond with NZCV flags (SUBS + B.EQ)
    const uint64_t condProgAddr = 0x1000E400ULL;
    std::vector<uint8_t> condProg;
    // MOVZ X0, #10
    pushWordLe(condProg, 0xD2800140U);
    // SUBS X0, X0, #10 -> result=0, sets Z=1 (0xF1002800: sf=1,op=1,S=1,10001,imm12=10,Rn=0,Rd=0)
    pushWordLe(condProg, 0xF1002800U);
    // B.EQ +8 bytes (imm19 = +2): 0x54000000 | (2 << 5) | 0x0 = 0x54000040
    pushWordLe(condProg, 0x54000040U);
    // MOVZ X1, #99 (skipped if B.EQ taken)
    pushWordLe(condProg, 0xD2800C61U);
    // MOVZ X1, #77 (target of B.EQ)
    pushWordLe(condProg, 0xD28009A1U);
    // SVC #0x18 (exit)
    pushWordLe(condProg, 0xD4000301U);
    assert(mem.writeBytes(condProgAddr, condProg));

    cpu.reset(condProgAddr, 0x1000F000ULL);
    EmulatorLoopResult condRes = emuLoop.run(cpu, mem, 16ULL, 1ULL);
    assert(condRes.stopReason == EmulatorStopReason::ExitedByGuest);
    assert(cpu.getX(1) == 77ULL);


    // 11. Conditional select family chooses the correct operand and transform.
    {
        const uint64_t selectAddr = 0x1000E400ULL;
        std::vector<uint8_t> selectCode;
        pushWordLe(selectCode, 0xD28000A0U); // MOVZ X0, #5
        pushWordLe(selectCode, 0xD28000E1U); // MOVZ X1, #7
        auto encodeSelect = [](uint32_t base, uint32_t rd) {
            return base | (1U << 16) | rd;
        };
        pushWordLe(selectCode, encodeSelect(0x9A800000U, 2U)); // CSEL X2, X0, X1, EQ
        pushWordLe(selectCode, encodeSelect(0x9A800400U, 3U)); // CSINC X3, X0, X1, EQ
        pushWordLe(selectCode, encodeSelect(0xDA800000U, 4U)); // CSINV X4, X0, X1, EQ
        pushWordLe(selectCode, encodeSelect(0xDA800400U, 5U)); // CSNEG X5, X0, X1, EQ
        pushWordLe(selectCode, encodeSelect(0x9A800000U, 6U)); // CSEL X6, X0, X1, EQ
        pushWordLe(selectCode, encodeSelect(0x9A800400U, 7U)); // CSINC X7, X0, X1, EQ
        pushWordLe(selectCode, encodeSelect(0xDA800000U, 8U)); // CSINV X8, X0, X1, EQ
        pushWordLe(selectCode, encodeSelect(0xDA800400U, 9U)); // CSNEG X9, X0, X1, EQ
        pushWordLe(selectCode, 0xD4000301U); // SVC exit
        assert(mem.writeBytes(selectAddr, selectCode));
        cpu.reset(selectAddr, 0x1000F000ULL);
        cpu.nzcv().z = true;
        // First four instructions take the true path; then switch EQ off before the false-path cases.
        EmulatorLoopResult selectTrue = emuLoop.run(cpu, mem, 6ULL, 1ULL);
        assert(selectTrue.stopReason == EmulatorStopReason::BudgetExhausted);
        assert(cpu.getX(2) == 5ULL);
        assert(cpu.getX(3) == 5ULL);
        assert(cpu.getX(4) == 5ULL);
        assert(cpu.getX(5) == 5ULL);
        cpu.nzcv().z = false;
        EmulatorLoopResult selectFalse = emuLoop.run(cpu, mem, 8ULL, 1ULL);
        assert(selectFalse.stopReason == EmulatorStopReason::ExitedByGuest);
        assert(cpu.getX(6) == 7ULL);
        assert(cpu.getX(7) == 8ULL);
        assert(cpu.getX(8) == ~7ULL);
        assert(cpu.getX(9) == static_cast<uint64_t>(-7LL));
    }

    // 11b. 32-bit STP/LDP offset addressing stores and zero-extends both words.
    {
        const uint64_t pair32Addr = 0x1000E4C0ULL;
        std::vector<uint8_t> pair32Code;
        pushWordLe(pair32Code, 0xD2980002U); // MOVZ X2, #0xC000
        pushWordLe(pair32Code, 0xF2A20002U); // MOVK X2, #0x1000, LSL #16
        pushWordLe(pair32Code, 0xD2824680U); // MOVZ X0, #0x1234
        pushWordLe(pair32Code, 0xD28068A1U); // MOVZ X1, #0x345
        pushWordLe(pair32Code, 0x29010440U); // STP W0, W1, [X2, #8]
        pushWordLe(pair32Code, 0xD2800000U); // clear X0
        pushWordLe(pair32Code, 0xD2800001U); // clear X1
        pushWordLe(pair32Code, 0x29411043U); // LDP W3, W4, [X2, #8]
        pushWordLe(pair32Code, 0xD4000301U); // SVC exit
        assert(mem.writeBytes(pair32Addr, pair32Code));
        cpu.reset(pair32Addr, 0x1000F000ULL);
        EmulatorLoopResult pair32Res = emuLoop.run(cpu, mem, 24ULL, 1ULL);
        assert(pair32Res.stopReason == EmulatorStopReason::ExitedByGuest);
        assert(cpu.getX(3) == 0x1234ULL);
        assert(cpu.getX(4) == 0x345ULL);
    }

    // 11a. STP pre-index and LDP post-index preserve register pairs and restore SP.
    {
        const uint64_t pairAddr = 0x1000E480ULL;
        std::vector<uint8_t> pairCode;
        pushWordLe(pairCode, 0xA9BF7BFD); // STP X29, X30, [SP, #-16]!
        pushWordLe(pairCode, 0xD280001D); // MOVZ X29, #0
        pushWordLe(pairCode, 0xA8C17BFD); // LDP X29, X30, [SP], #16
        pushWordLe(pairCode, 0xD4000301); // SVC exit
        assert(mem.writeBytes(pairAddr, pairCode));
        cpu.reset(pairAddr, 0x1000F000ULL);
        cpu.setSp(0x1000F000ULL);
        cpu.setX(29, 0x1122334455667788ULL);
        cpu.setX(30, 0x8877665544332211ULL);
        EmulatorLoopResult pairRes = emuLoop.run(cpu, mem, 16ULL, 1ULL);
        assert(pairRes.stopReason == EmulatorStopReason::ExitedByGuest);
        assert(cpu.getX(29) == 0x1122334455667788ULL);
        assert(cpu.getX(30) == 0x8877665544332211ULL);
        assert(cpu.getSp() == 0x1000F000ULL);
    }

    // 11b. CBZ and TBNZ branch execution.
    {
        const uint64_t branchAddr = 0x1000E500ULL;
        std::vector<uint8_t> branchCode;
        pushWordLe(branchCode, 0xD2800000U); // MOVZ X0, #0
        pushWordLe(branchCode, 0xB4000040U); // CBZ X0, +8
        pushWordLe(branchCode, 0xD2800C61U); // skipped: MOVZ X1, #99
        pushWordLe(branchCode, 0xD28009A1U); // target: MOVZ X1, #77
        pushWordLe(branchCode, 0xD2800102U); // MOVZ X2, #8
        pushWordLe(branchCode, 0x37180040U); // TBNZ X0? bit3 is zero, not taken
        pushWordLe(branchCode, 0xD2800003U); // MOVZ X3, #0
        pushWordLe(branchCode, 0xD4000301U); // SVC exit
        assert(mem.writeBytes(branchAddr, branchCode));
        cpu.reset(branchAddr, 0x1000F000ULL);
        EmulatorLoopResult branchRes = emuLoop.run(cpu, mem, 24ULL, 1ULL);
        assert(branchRes.stopReason == EmulatorStopReason::ExitedByGuest);
        assert(cpu.getX(1) == 77ULL);
        assert(cpu.getX(2) == 8ULL);
    }

    // 11c. TBNZ takes the branch when the selected bit is set.
    {
        const uint64_t branchAddr = 0x1000E580ULL;
        std::vector<uint8_t> branchCode;
        pushWordLe(branchCode, 0xD2800100U); // MOVZ X0, #8
        pushWordLe(branchCode, 0x37180040U); // TBNZ X0, #3, +8
        pushWordLe(branchCode, 0xD2800C61U); // skipped: MOVZ X1, #99
        pushWordLe(branchCode, 0xD28009A1U); // target: MOVZ X1, #77
        pushWordLe(branchCode, 0xD4000301U); // SVC exit
        assert(mem.writeBytes(branchAddr, branchCode));
        cpu.reset(branchAddr, 0x1000F000ULL);
        EmulatorLoopResult branchRes = emuLoop.run(cpu, mem, 16ULL, 1ULL);
        assert(branchRes.stopReason == EmulatorStopReason::ExitedByGuest);
        assert(cpu.getX(1) == 77ULL);
    }

    // 12. SVC_VFS_READ_FILE (0x06) & SVC_MAP_NSO_FROM_VFS (0x07)
    std::vector<uint8_t> nso(0x78U, 0U);
    nso[0]='N'; nso[1]='S'; nso[2]='O'; nso[3]='0';
    auto setNso32=[&](size_t p,uint32_t v){for(size_t i=0;i<4;++i)nso[p+i]=uint8_t(v>>(i*8U));};
    setNso32(0x10,0x6CU); setNso32(0x14,0x100U); setNso32(0x18,4U);
    setNso32(0x20,0x70U); setNso32(0x24,0x200U); setNso32(0x28,4U);
    setNso32(0x30,0x74U); setNso32(0x34,0x300U); setNso32(0x38,4U);
    setNso32(0x60,4U); setNso32(0x64,4U); setNso32(0x68,4U);
    nso[0x6C]=0x1FU; nso[0x6D]=0x20U; nso[0x6E]=0x03U; nso[0x6F]=0xD5U;
    nso[0x70]=0x55U; nso[0x71]=0x66U; nso[0x72]=0x77U; nso[0x73]=0x88U;
    nso[0x74]=0x99U; nso[0x75]=0xAAU; nso[0x76]=0xBBU; nso[0x77]=0xCCU;

    const char nsoPath[] = "exefs/main.nso";
    const uint64_t nsoPathAddr = 0x10009400ULL;
    const uint64_t nsoDstBase = 0x10006000ULL;
    std::vector<uint8_t> nsoPathBytes(nsoPath, nsoPath + sizeof(nsoPath));
    assert(mem.writeBytes(nsoPathAddr, nsoPathBytes));
    assert(vfs.addFile("exefs/main.nso", nso));

    const uint64_t vfsSvcProgAddr = 0x1000E800ULL;
    std::vector<uint8_t> vfsSvcProg;
    // X0 = 0x10009400
    pushWordLe(vfsSvcProg, 0xD2800000U | (0x9400U << 5));
    pushWordLe(vfsSvcProg, 0xF2A20000U);
    // X1 = sizeof(nsoPath)
    pushWordLe(vfsSvcProg, 0xD2800001U | (static_cast<uint32_t>(sizeof(nsoPath)) << 5));
    // X2 = 0x10006000
    pushWordLe(vfsSvcProg, 0xD2800002U | (0x6000U << 5));
    pushWordLe(vfsSvcProg, 0xF2A20002U);
    // SVC #0x07 (SVC_MAP_NSO_FROM_VFS): 0xD4000001 | (0x07 << 5) = 0xD40000E1
    pushWordLe(vfsSvcProg, 0xD40000E1U);
    // SVC #0x18 (exit)
    pushWordLe(vfsSvcProg, 0xD4000301U);
    assert(mem.writeBytes(vfsSvcProgAddr, vfsSvcProg));

    cpu.reset(vfsSvcProgAddr, 0x1000F000ULL);
    EmulatorLoopResult vfsSvcRes = emuLoop.run(cpu, mem, 16ULL, 1ULL);
    assert(vfsSvcRes.stopReason == EmulatorStopReason::ExitedByGuest);
    assert(cpu.getX(0) == 0ULL);
    uint8_t mappedCheck[4]{};
    assert(mem.readBytes(nsoDstBase + 0x100U, mappedCheck, sizeof(mappedCheck)) == sizeof(mappedCheck));
    assert(mappedCheck[0] == 0x1FU && mappedCheck[3] == 0xD5U);


    // 13. Logical & shift instructions (AND, ORR, EOR, LSLV, LSRV)
    const uint64_t logicProgAddr = 0x1000EC00ULL;
    std::vector<uint8_t> logicProg;
    // X0 = 0x0F, X1 = 0x33
    pushWordLe(logicProg, 0xD28001E0U); // MOVZ X0, #0x0F
    pushWordLe(logicProg, 0xD2800661U); // MOVZ X1, #0x33
    // ORR X2, X0, X1 -> 0xAA010002 (0x0F | 0x33 = 0x3F)
    pushWordLe(logicProg, 0xAA010002U);
    // AND X3, X2, X1 -> 0x8A010043 (0x3F & 0x33 = 0x33)
    pushWordLe(logicProg, 0x8A010043U);
    // EOR X4, X3, X0 -> 0xCA000064 (0x33 ^ 0x0F = 0x3C)
    pushWordLe(logicProg, 0xCA000064U);
    // X5 = 2 (shift amount)
    pushWordLe(logicProg, 0xD2800045U); // MOVZ X5, #2
    // LSL X6, X4, X5 -> 0x9AC52086 (0x3C << 2 = 0xF0)
    pushWordLe(logicProg, 0x9AC52086U);
    // LSR X7, X6, X5 -> 0x9AC524C7 (0xF0 >> 2 = 0x3C)
    pushWordLe(logicProg, 0x9AC524C7U);
    // SVC #0x18 (exit)
    pushWordLe(logicProg, 0xD4000301U);
    assert(mem.writeBytes(logicProgAddr, logicProg));

    cpu.reset(logicProgAddr, 0x1000F000ULL);
    EmulatorLoopResult logicRes = emuLoop.run(cpu, mem, 16ULL, 1ULL);
    assert(logicRes.stopReason == EmulatorStopReason::ExitedByGuest);
    assert(cpu.getX(2) == 0x3FULL);
    assert(cpu.getX(3) == 0x33ULL);
    assert(cpu.getX(4) == 0x3CULL);
    assert(cpu.getX(6) == 0xF0ULL);
    assert(cpu.getX(7) == 0x3CULL);


    // 14. GPU pushbuffer commands: BIND_TEXTURE, SET_BLEND_STATE, SET_SCISSOR
    const uint64_t extPbAddr = 0x10002800ULL;
    std::vector<uint8_t> extPb;
    // BIND_TEXTURE: slot=2, w=512, h=512, addr=0x10005000
    pushWordLe(extPb, 0x00070000U);
    pushWordLe(extPb, 2U);
    pushWordLe(extPb, 512U);
    pushWordLe(extPb, 512U);
    pushWordLe(extPb, 0x10005000U);
    pushWordLe(extPb, 0U);
    // SET_BLEND_STATE: enabled=1, src=6, dst=7
    pushWordLe(extPb, 0x00080000U);
    pushWordLe(extPb, 1U);
    pushWordLe(extPb, 6U);
    pushWordLe(extPb, 7U);
    // SET_SCISSOR: x=10, y=20, w=640, h=480
    pushWordLe(extPb, 0x00090000U);
    pushWordLe(extPb, 10U);
    pushWordLe(extPb, 20U);
    pushWordLe(extPb, 640U);
    pushWordLe(extPb, 480U);
    assert(mem.writeBytes(extPbAddr, extPb));
    assert(processGpuPushbuffer(mem, extPbAddr, extPb.size(), gpu));
    assert(gpu.hasTexture(2U));
    assert(gpu.getTexture(2U).width == 512 && gpu.getTexture(2U).address == 0x10005000ULL);
    assert(gpu.blendState().enabled && gpu.blendState().srcFactor == 6U && gpu.blendState().dstFactor == 7U);
    assert(gpu.scissorRect().x == 10 && gpu.scissorRect().width == 640);


    // 15. CMP (SUBS Rd=31), TST (ANDS Rd=31), UBFX, and SBFX
    const uint64_t bitsProgAddr = 0x1000EE00ULL;
    std::vector<uint8_t> bitsProg;
    // X0 = 0x00000000000000F0ULL -> MOVZ X0, #0xF0
    pushWordLe(bitsProg, 0xD2801E00U);
    // CMP X0, #0xF0 -> SUBS XZR, X0, #0xF0: 0xF1000000 | (0xF0 << 10) | (0 << 5) | 31 = 0xF103C01F
    pushWordLe(bitsProg, 0xF103C01FU);
    // B.EQ +8 (imm19 = +2): 0x54000040 -> skips next insn if Z==1
    pushWordLe(bitsProg, 0x54000040U);
    pushWordLe(bitsProg, 0xD2800001U); // MOVZ X1, #0 (skipped)
    pushWordLe(bitsProg, 0xD2800021U); // MOVZ X1, #1 (taken)

    // TST X0, X1 -> ANDS XZR, X0, X1: 0xEA01001F (0xF0 & 0x01 == 0 -> Z=1)
    pushWordLe(bitsProg, 0xEA01001FU);
    // B.EQ +8 (imm19 = +2): 0x54000040
    pushWordLe(bitsProg, 0x54000040U);
    pushWordLe(bitsProg, 0xD2800002U); // MOVZ X2, #0 (skipped)
    pushWordLe(bitsProg, 0xD2800022U); // MOVZ X2, #1 (taken)

    // UBFX X3, X0, #4, #4 -> UBFM X3, X0, #4, #7: 0xD3400000 | (4 << 16) | (7 << 10) | (0 << 5) | 3 = 0xD3441C03
    // Extracts bits [7:4] of 0xF0 = 0xF (15)
    pushWordLe(bitsProg, 0xD3441C03U);

    // X4 = 0x80 (128, bit 7 = 1) -> MOVZ X4, #0x80
    pushWordLe(bitsProg, 0xD2801004U);
    // SBFX X5, X4, #7, #1 -> SBFM X5, X4, #7, #7: 0x93400000 | (7 << 16) | (7 << 10) | (4 << 5) | 5 = 0x93471C85
    // Sign-extends 1-bit set at bit 7 -> 0xFFFFFFFFFFFFFFFFULL
    pushWordLe(bitsProg, 0x93471C85U);

    // SVC #0x18 (exit)
    pushWordLe(bitsProg, 0xD4000301U);
    assert(mem.writeBytes(bitsProgAddr, bitsProg));

    cpu.reset(bitsProgAddr, 0x1000F000ULL);
    EmulatorLoopResult bitsRes = emuLoop.run(cpu, mem, 32ULL, 1ULL);
    assert(bitsRes.stopReason == EmulatorStopReason::ExitedByGuest);
    assert(cpu.getX(1) == 1ULL);
    assert(cpu.getX(2) == 1ULL);
    assert(cpu.getX(3) == 0xFULL);
    assert(cpu.getX(5) == ~0ULL);


    // 16. Extended ServiceManager + SVC_ADVANCE_FRAMES (0x08) + SVC_VFS_EXISTS (0x09)
    assert(services.hasService("fsp-srv"));
    assert(services.getPort("fsp-srv") != 0U);

    const char romFilePath[] = "romfs/main.bin";
    const uint64_t romPathAddr = 0x10009500ULL;
    assert(mem.writeBytes(romPathAddr, std::vector<uint8_t>(romFilePath, romFilePath + sizeof(romFilePath))));

    const uint64_t hleExtProgAddr = 0x1000EE80ULL;
    std::vector<uint8_t> hleExtProg;
    // X0 = 0x10009500, X1 = sizeof(romFilePath)
    pushWordLe(hleExtProg, 0xD2800000U | (0x9500U << 5));
    pushWordLe(hleExtProg, 0xF2A20000U);
    pushWordLe(hleExtProg, 0xD2800001U | (static_cast<uint32_t>(sizeof(romFilePath)) << 5));
    // SVC #0x09 (SVC_VFS_EXISTS): 0xD4000001 | (0x09 << 5) = 0xD4000121
    pushWordLe(hleExtProg, 0xD4000121U);
    // X0 = 30 (frames), X1 = 60 (fps)
    pushWordLe(hleExtProg, 0xD28003C0U); // MOVZ X0, #30
    pushWordLe(hleExtProg, 0xD2800781U); // MOVZ X1, #60
    // SVC #0x08 (SVC_ADVANCE_FRAMES): 0xD4000001 | (0x08 << 5) = 0xD4000101
    pushWordLe(hleExtProg, 0xD4000101U);
    // SVC #0x18 (exit)
    pushWordLe(hleExtProg, 0xD4000301U);
    assert(mem.writeBytes(hleExtProgAddr, hleExtProg));

    cpu.reset(hleExtProgAddr, 0x1000F000ULL);
    EmulatorLoopResult hleExtRes = emuLoop.run(cpu, mem, 16ULL, 1ULL);
    assert(hleExtRes.stopReason == EmulatorStopReason::ExitedByGuest);
    assert(cpu.getX(0) == 0ULL);
    assert(cpu.getX(1) >= 9600000ULL);


    // 17. Indirect register branches: BLR X8 -> ADD X0, X0, #15 -> RET (X30)
    const uint64_t fnAddr = 0x1000EF40ULL;
    const uint64_t callerAddr = 0x1000EF00ULL;

    std::vector<uint8_t> fnCode;
    // ADD X0, X0, #15 -> 0x91003C00
    pushWordLe(fnCode, 0x91003C00U);
    // RET (X30) -> 0xD65F03C0
    pushWordLe(fnCode, 0xD65F03C0U);
    assert(mem.writeBytes(fnAddr, fnCode));

    std::vector<uint8_t> callerCode;
    // X0 = 10 -> MOVZ X0, #10
    pushWordLe(callerCode, 0xD2800140U);
    // X8 = 0x1000EF40 -> MOVZ X8, #0xEF40; MOVK X8, #0x1000, LSL #16
    pushWordLe(callerCode, 0xD2800008U | (0xEF40U << 5));
    pushWordLe(callerCode, 0xF2A20008U);
    // BLR X8 -> 0xD63F0100 (Rn=8 -> bits 9:5 = 01000 = 0x0100)
    pushWordLe(callerCode, 0xD63F0100U);
    // After RET, X0 should be 25; SVC #0x18 (exit)
    pushWordLe(callerCode, 0xD4000301U);
    assert(mem.writeBytes(callerAddr, callerCode));

    cpu.reset(callerAddr, 0x1000F000ULL);
    Aarch64RunResult indirectCall = runner.run(cpu, mem, 6ULL);
    assert(indirectCall.stopReason == Aarch64StopReason::StepBudgetReached);
    assert(cpu.getPc() == callerAddr + 16ULL);
    assert(cpu.getX(8) == fnAddr);
    assert(cpu.getX(0) == 25ULL);
    EmulatorLoopResult indRes = emuLoop.run(cpu, mem, 4ULL, 1ULL);
    assert(indRes.stopReason == EmulatorStopReason::ExitedByGuest);


    // 18. Register-to-register 64-bit arithmetic (ADD, SUB, ADDS, SUBS)
    const uint64_t regArithAddr = 0x1000EF80ULL;
    std::vector<uint8_t> regArithProg;
    // X0 = 20, X1 = 8
    pushWordLe(regArithProg, 0xD2800280U); // MOVZ X0, #20
    pushWordLe(regArithProg, 0xD2800101U); // MOVZ X1, #8
    // ADD X2, X0, X1 -> 0x8B010002 (20 + 8 = 28)
    pushWordLe(regArithProg, 0x8B010002U);
    // SUB X3, X2, X1 -> 0xCB010043 (28 - 8 = 20)
    pushWordLe(regArithProg, 0xCB010043U);
    // SUBS X4, X3, X0 -> 0xEB000064 (20 - 20 = 0, sets Z=1)
    pushWordLe(regArithProg, 0xEB000064U);
    // B.EQ +8 (imm19 = +2): 0x54000040
    pushWordLe(regArithProg, 0x54000040U);
    pushWordLe(regArithProg, 0xD2800005U); // MOVZ X5, #0 (skipped)
    pushWordLe(regArithProg, 0xD2800025U); // MOVZ X5, #1 (taken)
    // ADDS X6, X5, X1 -> 0xAB0100A6 (1 + 8 = 9)
    pushWordLe(regArithProg, 0xAB0100A6U);
    // SVC #0x18 (exit)
    pushWordLe(regArithProg, 0xD4000301U);
    assert(mem.writeBytes(regArithAddr, regArithProg));

    cpu.reset(regArithAddr, 0x1000F000ULL);
    EmulatorLoopResult regArithRes = emuLoop.run(cpu, mem, 16ULL, 1ULL);
    assert(regArithRes.stopReason == EmulatorStopReason::ExitedByGuest);
    assert(cpu.getX(2) == 28ULL);
    assert(cpu.getX(3) == 20ULL);
    assert(cpu.getX(4) == 0ULL);
    assert(cpu.getX(5) == 1ULL);
    assert(cpu.getX(6) == 9ULL);


    // 19. Combined CPU + HLE + GPU diagnostics summary
    std::string diagSummary = EmulatorDiagnostics::buildSummary(&cpu, &services, &timer, &gpu);
    assert(!diagSummary.empty());
    assert(diagSummary.find("CPU[") != std::string::npos);
    assert(diagSummary.find("HLE(") != std::string::npos);
    assert(diagSummary.find("GPU[") != std::string::npos);


    // 21. 32-bit W-register arithmetic and logic (ADDW, SUBW, ANDW, ORRW)
    const uint64_t w32ProgAddr = 0x1000F200ULL;
    std::vector<uint8_t> w32Prog;
    // X0 = 0x12, X1 = 0x0A
    pushWordLe(w32Prog, 0xD2800240U); // MOVZ X0, #0x12 (18)
    pushWordLe(w32Prog, 0xD2800141U); // MOVZ X1, #0x0A (10)
    // ADD W2, W0, W1 -> sf=0,op=0,S=0,01011,shift=00,0,Rm=1,imm6=0,Rn=0,Rd=2 = 0x0B010002 (28)
    pushWordLe(w32Prog, 0x0B010002U);
    // SUB W3, W2, W1 -> sf=0,op=1,S=0,01011,shift=00,0,Rm=1,imm6=0,Rn=2,Rd=3 = 0x4B010043 (18)
    pushWordLe(w32Prog, 0x4B010043U);
    // ORR W4, W0, W1 -> sf=0,opc=01,01010,shift=00,N=0,Rm=1,imm6=0,Rn=0,Rd=4 = 0x2A010004 (0x12 | 0x0A = 0x1A = 26)
    pushWordLe(w32Prog, 0x2A010004U);
    // AND W5, W4, W1 -> sf=0,opc=00,01010,shift=00,N=0,Rm=1,imm6=0,Rn=4,Rd=5 = 0x0A010085 (0x1A & 0x0A = 0x0A = 10)
    pushWordLe(w32Prog, 0x0A010085U);
    // SVC #0x18 (exit)
    pushWordLe(w32Prog, 0xD4000301U);
    assert(mem.writeBytes(w32ProgAddr, w32Prog));

    cpu.reset(w32ProgAddr, 0x1000F800ULL);
    EmulatorLoopResult w32Res = emuLoop.run(cpu, mem, 16ULL, 1ULL);
    assert(w32Res.stopReason == EmulatorStopReason::ExitedByGuest);
    assert(cpu.getX(2) == 28ULL);
    assert(cpu.getX(3) == 18ULL);
    assert(cpu.getX(4) == 0x1AULL);
    assert(cpu.getX(5) == 0x0AULL);


    // 22. PC-relative addressing (ADR and ADRP)
    const uint64_t adrProgAddr = 0x1000F300ULL;
    std::vector<uint8_t> adrProg;
    // ADR X0, #12 (imm21 = 12 -> immlo = 0, immhi = 3): 0x10000000 | (3 << 5) | 0 = 0x10000060
    pushWordLe(adrProg, 0x10000060U);
    // ADRP X1, #1 page (imm21 = 1 -> immlo = 1, immhi = 0): 0x80000000 | (1 << 29) | 0x10000000 | 1 = 0xB0000001
    pushWordLe(adrProg, 0xB0000001U);
    // SVC #0x18 (exit)
    pushWordLe(adrProg, 0xD4000301U);
    assert(mem.writeBytes(adrProgAddr, adrProg));

    cpu.reset(adrProgAddr, 0x1000F800ULL);
    Aarch64RunResult adrRun = runner.run(cpu, mem, 2ULL);
    assert(adrRun.stopReason == Aarch64StopReason::StepBudgetReached);
    assert(cpu.getX(0) == adrProgAddr + 12ULL);
    assert(cpu.getX(1) == ((adrProgAddr & ~0xFFFULL) + 0x1000ULL));
    EmulatorLoopResult adrRes = emuLoop.run(cpu, mem, 4ULL, 1ULL);
    assert(adrRes.stopReason == EmulatorStopReason::ExitedByGuest);

    // 23. PartitionFS/PFS0 parser: bounded metadata and file range.
    {
        std::vector<uint8_t> pfs;
        auto put32=[&](uint32_t v){ for(int i=0;i<4;i++) pfs.push_back(static_cast<uint8_t>(v>>(i*8))); };
        auto put64=[&](uint64_t v){ for(int i=0;i<8;i++) pfs.push_back(static_cast<uint8_t>(v>>(i*8))); };
        pfs.insert(pfs.end(),{'P','F','S','0'});
        put32(1); put32(5); put32(0);
        put64(0); put64(4); put32(0); put32(0);
        pfs.insert(pfs.end(),{'m','a','i','n',0});
        pfs.insert(pfs.end(),{'T','E','S','T'});
        std::string raw(reinterpret_cast<const char*>(pfs.data()),pfs.size());
        std::istringstream pfsStream(raw,std::ios::binary);
        PartitionFsInfo pfsInfo;
        assert(readPartitionFs(pfsStream,0,pfs.size(),pfsInfo));
        assert(pfsInfo.valid && pfsInfo.entryCount==1);
        assert(pfsInfo.entries[0].name=="main");
        assert(pfsInfo.entries[0].offset==pfs.size()-4);
        assert(pfsInfo.entries[0].size==4);

        // Truncated declared region must be rejected.
        std::istringstream shortStream(raw,std::ios::binary);
        PartitionFsInfo shortInfo;
        assert(!readPartitionFs(shortStream,0,pfs.size()-2,shortInfo));
    }

    // 24. RomFS plaintext metadata header and root-directory bounds.
    {
        std::vector<uint8_t> image(0x88,0);
        auto set64=[&](size_t at,uint64_t v){for(int i=0;i<8;i++)image[at+i]=static_cast<uint8_t>(v>>(i*8));};
        auto set32=[&](size_t at,uint32_t v){for(int i=0;i<4;i++)image[at+i]=static_cast<uint8_t>(v>>(i*8));};
        set64(0x00,0x88);      // header size / plaintext layer length
        set64(0x18,0x50);      // directory metadata offset
        set64(0x20,0x18);      // directory metadata size
        set64(0x38,0x68);      // file metadata offset
        set64(0x40,0x20);      // file metadata size
        set64(0x48,0x88);      // file data offset
        set32(0x50+0x00,0xFFFFFFFFU); // root parent
        set32(0x50+0x04,0xFFFFFFFFU); // root sibling
        set32(0x50+0x08,0xFFFFFFFFU); // no child directory
        set32(0x50+0x0C,0xFFFFFFFFU); // no child file
        set32(0x50+0x10,0xFFFFFFFFU); // hash sibling
        set32(0x50+0x14,0);           // root name length
        std::string raw(reinterpret_cast<const char*>(image.data()),image.size());
        std::istringstream romfsStream(raw,std::ios::binary);
        RomFsInfo romfsInfo;
        assert(readRomFs(romfsStream,0,image.size(),romfsInfo));
        assert(romfsInfo.valid && romfsInfo.files.empty());
        assert(romfsInfo.fileDataOffset==0x88);
        std::istringstream truncatedRomFs(raw,std::ios::binary);
        RomFsInfo truncatedInfo;
        assert(!readRomFs(truncatedRomFs,0,image.size()-1,truncatedInfo));
    }

    // 25. NCA program-file classification from readable ExeFS/PFS0 indexes.
    assert(classifyNcaProgramFile("main") == NcaProgramFileKind::MainExecutable);
    assert(classifyNcaProgramFile("main.npdm") == NcaProgramFileKind::ProcessMetadata);
    assert(classifyNcaProgramFile("subsdk0.nso") == NcaProgramFileKind::NsoModule);
    assert(classifyNcaProgramFile("control.nacp") == NcaProgramFileKind::None);
    assert(classifyNcaProgramFile("random.bin") == NcaProgramFileKind::None);

    // 26. NSO segment mapping, truncation and overlap validation.
    {
        std::vector<uint8_t> nso(0x78, 0);
        auto set32 = [&](size_t at, uint32_t value) {
            for (int i = 0; i < 4; ++i)
                nso[at + i] = static_cast<uint8_t>(value >> (i * 8));
        };
        nso[0] = 'N'; nso[1] = 'S'; nso[2] = 'O'; nso[3] = '0';
        set32(0x10, 0x6C); set32(0x14, 0x100); set32(0x18, 4);
        set32(0x20, 0x70); set32(0x24, 0x200); set32(0x28, 4);
        set32(0x30, 0x74); set32(0x34, 0x300); set32(0x38, 4);
        set32(0x60, 4); set32(0x64, 4); set32(0x68, 4);
        nso[0x6C] = 0x11; nso[0x6D] = 0x22; nso[0x6E] = 0x33; nso[0x6F] = 0x44;
        nso[0x70] = 0x55; nso[0x71] = 0x66; nso[0x72] = 0x77; nso[0x73] = 0x88;
        nso[0x74] = 0x99; nso[0x75] = 0xAA; nso[0x76] = 0xBB; nso[0x77] = 0xCC;

        Memory occupiedNso(0x1000); occupiedNso.mapRegion(0x100,4,"occupied",false);
        assert(!NsoLoader::mapIntoMemory(nso,0,occupiedNso));
        assert(occupiedNso.regions().size()==1);
        Memory nsoMemory(0x1000);
        NsoHeaderInfo nsoHeader;
        assert(NsoLoader::parseHeader(nso, nsoHeader));
        assert(NsoLoader::mapIntoMemory(nso, 0, nsoMemory, &nsoHeader));
        uint8_t mapped[4]{};
        assert(nsoMemory.readBytes(0x100, mapped, sizeof(mapped)) == sizeof(mapped));
        assert(mapped[0] == 0x11 && mapped[3] == 0x44);
        assert(nsoMemory.readBytes(0x200, mapped, sizeof(mapped)) == sizeof(mapped));
        assert(mapped[0] == 0x55 && mapped[3] == 0x88);
        assert(nsoMemory.readBytes(0x300, mapped, sizeof(mapped)) == sizeof(mapped));
        assert(mapped[0] == 0x99 && mapped[3] == 0xCC);
        assert(nsoMemory.regions().size() == 3);
        assert(nsoMemory.regions()[0].executable);

        std::vector<uint8_t> truncated(nso.begin(), nso.begin() + 0x68);
        assert(!NsoLoader::parseHeader(truncated, nsoHeader));

        std::vector<uint8_t> overlapping = nso;
        set32(0x24, 0x102); // RO overlaps the text segment.
        overlapping[0x24] = nso[0x24]; overlapping[0x25] = nso[0x25];
        overlapping[0x26] = nso[0x26]; overlapping[0x27] = nso[0x27];
        Memory rejectedMemory(0x1000);
        assert(!NsoLoader::mapIntoMemory(overlapping, 0, rejectedMemory));
        assert(rejectedMemory.regions().empty());
    }

    // 27. Standalone NRO validation and mapping.
    {
      std::vector<uint8_t> b(0x90,0);b[0x10]='N';b[0x11]='R';b[0x12]='O';b[0x13]='0';
      auto w=[&](size_t p,uint32_t v){for(int i=0;i<4;i++)b[p+i]=uint8_t(v>>(8*i));};
      w(0x18,0x90);w(0x20,0x50);w(0x24,4);w(0x28,0x60);w(0x2c,4);w(0x30,0x70);w(0x34,4);w(0x38,8);
      b[0x50]=1;b[0x51]=2;b[0x52]=3;b[0x53]=4;b[0x60]=5;b[0x70]=9;
      Memory occupied(0x1000); occupied.mapRegion(0x50,4,"occupied",false);
      NroHeaderInfo occupiedHeader; assert(!NroLoader::mapIntoMemory(b,0,occupied,&occupiedHeader));
      assert(occupied.regions().size()==1);
      Memory m(0x1000);NroHeaderInfo h;assert(NroLoader::parseHeader(b,h));assert(NroLoader::mapIntoMemory(b,0,m,&h));
      uint8_t out[4]{};assert(m.readBytes(0x50,out,4)==4&&out[0]==1&&out[3]==4);
      assert(m.readBytes(0x60,out,4)==4&&out[0]==5);assert(m.readBytes(0x70,out,4)==4&&out[0]==9);
      uint8_t z[8];assert(m.readBytes(0x74,z,8)==8);for(auto v:z)assert(v==0);
      assert(m.regions().size()==4&&m.regions()[0].executable);
      b[0x24]=0xff;b[0x25]=0xff;b[0x26]=0xff;b[0x27]=0x7f;assert(!NroLoader::parseHeader(b,h));
    }

    // 27b. End-to-end homebrew smoke test: map a synthetic NRO and execute its entry point.
    {
        std::vector<uint8_t> homebrew(0x58, 0U);
        homebrew[0x10] = 'N'; homebrew[0x11] = 'R';
        homebrew[0x12] = 'O'; homebrew[0x13] = '0';
        auto setNro32 = [&](size_t offset, uint32_t value) {
            for (size_t i = 0; i < 4; ++i)
                homebrew[offset + i] = static_cast<uint8_t>(value >> (i * 8U));
        };
        setNro32(0x18, 0x58U); // image size
        setNro32(0x20, 0x50U); // text offset
        setNro32(0x24, 8U);    // text size
        setNro32(0x28, 0x58U); // empty RO segment
        setNro32(0x2C, 0U);
        setNro32(0x30, 0x58U); // empty data segment
        setNro32(0x34, 0U);
        setNro32(0x38, 0U);    // no BSS
        const uint32_t movzX0_42 = 0xD2800540U;
        const uint32_t exitThreadSvc = 0xD4000301U;
        for (size_t i = 0; i < 4; ++i) {
            homebrew[0x50 + i] = static_cast<uint8_t>(movzX0_42 >> (i * 8U));
            homebrew[0x54 + i] = static_cast<uint8_t>(exitThreadSvc >> (i * 8U));
        }

        Memory homebrewMemory(0x10000U);
        constexpr uint64_t loadBase = 0x1000U;
        NroHeaderInfo homebrewInfo;
        assert(NroLoader::mapIntoMemory(homebrew, loadBase, homebrewMemory, &homebrewInfo));
        assert(homebrewInfo.textOffset == 0x50U);
        CpuContext homebrewCpu;
        homebrewCpu.reset(loadBase + homebrewInfo.textOffset, 0xF000U);
        SvcDispatcher homebrewSvc(services, hid, homebrewMemory, &timer, &queue, &gpu, &vfs);
        EmulatorLoop homebrewLoop(runner, homebrewSvc, &timer);
        Aarch64RunResult homebrewEntry = runner.run(homebrewCpu, homebrewMemory, 1ULL);
        assert(homebrewEntry.stopReason == Aarch64StopReason::StepBudgetReached);
        assert(homebrewCpu.getX(0) == 42ULL);
        EmulatorLoopResult homebrewResult = homebrewLoop.run(homebrewCpu, homebrewMemory, 4ULL);
        assert(homebrewResult.stopReason == EmulatorStopReason::ExitedByGuest);
        assert(homebrewResult.svcCount == 1ULL);
        assert(homebrewResult.lastSvcImm == SVC_EXIT_THREAD);
    }

    // 27c. Apply the standard AArch64 RELA relative relocation through MOD0.
    {
        std::vector<uint8_t> nro(0x140U, 0U);
        nro[0x10]='N'; nro[0x11]='R'; nro[0x12]='O'; nro[0x13]='0';
        auto put32=[&](size_t p,uint32_t v){for(size_t i=0;i<4;++i)nro[p+i]=uint8_t(v>>(i*8U));};
        auto put64=[&](size_t p,uint64_t v){for(size_t i=0;i<8;++i)nro[p+i]=uint8_t(v>>(i*8U));};
        put32(0x18,0x140U); put32(0x20,0x80U); put32(0x24,0x40U);
        put32(0x28,0xC0U); put32(0x2C,0x40U); put32(0x30,0x100U);
        put32(0x34,0x40U); put32(0x38,0U);
        put32(0x04,0xC0U); // NroStart::mod_offset
        put32(0xC0,0x30444F4DU); // MOD0
        put32(0xC4,0x20U);       // dynamic table is MOD0 + 0x20
        put64(0xE0,7U); put64(0xE8,0x118U); // DT_RELA
        put64(0xF0,8U); put64(0xF8,24U);    // DT_RELASZ
        put64(0x100,0U); put64(0x108,0U);  // DT_NULL
        put64(0x118,0x138U); put64(0x120,1027U); put64(0x128,0x88U);
        Memory relocated(0x4000U);
        constexpr uint64_t relocatedBase=0x1000U;
        assert(NroLoader::mapIntoMemory(nro,relocatedBase,relocated));
        uint8_t bytes[8]{};
        assert(relocated.readBytes(relocatedBase+0x138U,bytes,sizeof(bytes))==sizeof(bytes));
        uint64_t relocatedValue=0;
        for(size_t i=0;i<8;++i) relocatedValue|=uint64_t(bytes[i])<<(i*8U);
        assert(relocatedValue==relocatedBase+0x88U);
    }

    // 27d. Decode RELR direct and bitmap entries from MOD0 dynamic metadata.
    {
        std::vector<uint8_t> nro(0x140U, 0U);
        nro[0x10]='N'; nro[0x11]='R'; nro[0x12]='O'; nro[0x13]='0';
        auto put32=[&](size_t p,uint32_t v){for(size_t i=0;i<4;++i)nro[p+i]=uint8_t(v>>(i*8U));};
        auto put64=[&](size_t p,uint64_t v){for(size_t i=0;i<8;++i)nro[p+i]=uint8_t(v>>(i*8U));};
        put32(0x18,0x140U); put32(0x20,0x80U); put32(0x24,0x40U);
        put32(0x28,0xC0U); put32(0x2C,0x40U); put32(0x30,0x100U);
        put32(0x34,0x40U); put32(0x38,0U); put32(0x04,0xC0U);
        put32(0xC0,0x30444F4DU); put32(0xC4,0x20U);
        put64(0xE0,36U); put64(0xE8,0x110U); // DT_RELR
        put64(0xF0,35U); put64(0xF8,16U);    // DT_RELRSZ
        put64(0x100,0U); put64(0x108,0U);  // DT_NULL
        put64(0x110,0x120U); // direct relocation at image offset 0x120
        put64(0x118,11U);    // bitmap relocates the next and third 8-byte words
        put64(0x120,0x88U); put64(0x128,0x98U); put64(0x130,0xA8U); put64(0x138,0xB8U);
        Memory relrMemory(0x4000U);
        constexpr uint64_t relrBase=0x1000U;
        assert(NroLoader::mapIntoMemory(nro,relrBase,relrMemory));
        for (const auto& expected : std::vector<std::pair<uint64_t,uint64_t>>{
                 {0x120U,0x1088U},{0x128U,0x1098U},{0x138U,0x10B8U}}) {
            uint8_t bytes[8]{};
            assert(relrMemory.readBytes(relrBase+expected.first,bytes,sizeof(bytes))==sizeof(bytes));
            uint64_t value=0;
            for(size_t i=0;i<8;++i)value|=uint64_t(bytes[i])<<(i*8U);
            assert(value==expected.second);
        }
    }

    // 28. 16-bit STRH/LDRH unsigned-immediate round trip.
    {
        const uint64_t halfAddr = 0x1000F400ULL;
        std::vector<uint8_t> halfProg;
        pushWordLe(halfProg, 0xD2900000U); // MOVZ X0, #0x8000
        pushWordLe(halfProg, 0xF2A20000U); // MOVK X0, #0x1000, LSL #16
        pushWordLe(halfProg, 0xD299B1A1U); // MOVZ X1, #0xCD8D
        pushWordLe(halfProg, 0x79000401U); // STRH W1, [X0, #2]
        pushWordLe(halfProg, 0x79400402U); // LDRH W2, [X0, #2]
        pushWordLe(halfProg, 0xD4000301U); // SVC exit
        assert(mem.writeBytes(halfAddr, halfProg));
        cpu.reset(halfAddr, 0x1000F800ULL);
        EmulatorLoopResult halfRes = emuLoop.run(cpu, mem, 16ULL, 1ULL);
        assert(halfRes.stopReason == EmulatorStopReason::ExitedByGuest);
        assert(cpu.getX(2) == 0xCD8DULL);
        uint8_t halfBytes[2]{};
        assert(mem.readBytes(0x10008002ULL, halfBytes, sizeof(halfBytes)) == sizeof(halfBytes));
        assert(halfBytes[0] == 0x8D && halfBytes[1] == 0xCD);
    }


    // 29. AArch64 W/X bitfield operations (UBFM/SBFM).
    {
        const uint64_t bitfieldPc = 0x100F0000ULL;
        std::vector<uint8_t> program;
        pushWordLe(program, 0x93401C23U); // SBFM X3, X1, #0, #7
        pushWordLe(program, 0x53083C22U); // UBFM W2, W1, #8, #15
        pushWordLe(program, 0xD4000301U); // SVC exit
        assert(mem.writeBytes(bitfieldPc, program));
        cpu.reset(bitfieldPc, 0x100FF000ULL);
        cpu.setX(1, 0x12345678ULL);
        // First instruction uses the low byte; the chosen value has sign bit clear.
        EmulatorLoopResult bitfieldRes = emuLoop.run(cpu, mem, 16ULL, 1ULL);
        assert(bitfieldRes.stopReason == EmulatorStopReason::ExitedByGuest);
        assert(cpu.getX(3) == 0x78ULL);
        assert(cpu.getX(2) == 0x56ULL);

        program.clear();
        pushWordLe(program, 0x93401C23U); // SBFM X3, X1, #0, #7
        pushWordLe(program, 0xD4000301U);
        assert(mem.writeBytes(bitfieldPc, program));
        cpu.reset(bitfieldPc, 0x100FF000ULL);
        cpu.setX(1, 0x80ULL);
        EmulatorLoopResult signRes = emuLoop.run(cpu, mem, 8ULL, 1ULL);
        assert(signRes.stopReason == EmulatorStopReason::ExitedByGuest);
        assert(cpu.getX(3) == 0xFFFFFFFFFFFFFF80ULL);
    }

    // 30. Variable LSLV/LSRV/ASRV/RORV operations in the 64-bit register class.
    {
        const uint64_t shiftPc = 0x100F1000ULL;
        std::vector<uint8_t> program;
        pushWordLe(program, 0x9AC22023U); // LSLV X3, X1, X2
        pushWordLe(program, 0x9AC22424U); // LSRV X4, X1, X2
        pushWordLe(program, 0x9AC22825U); // ASRV X5, X1, X2
        pushWordLe(program, 0x9AC22C26U); // RORV X6, X1, X2
        pushWordLe(program, 0xD4000301U); // SVC exit
        assert(mem.writeBytes(shiftPc, program));
        cpu.reset(shiftPc, 0x100FF000ULL);
        cpu.setX(1, 0x8000000000000001ULL);
        cpu.setX(2, 1ULL);
        EmulatorLoopResult shiftRes = emuLoop.run(cpu, mem, 16ULL, 1ULL);
        assert(shiftRes.stopReason == EmulatorStopReason::ExitedByGuest);
        assert(cpu.getX(3) == 0x0000000000000002ULL);
        assert(cpu.getX(4) == 0x4000000000000000ULL);
        assert(cpu.getX(5) == 0xC000000000000000ULL);
        assert(cpu.getX(6) == 0xC000000000000000ULL);
    }


    // 31. Sign-extending AArch64 LDRSB/LDRSH/LDRSW variants.
    {
        const uint64_t dataAddr = 0x100F5000ULL;
        const uint8_t dataBytes[8] = {0x80, 0x7F, 0x00, 0x80, 0x00, 0x00, 0x00, 0x80};
        assert(mem.writeBytes(dataAddr, dataBytes, sizeof(dataBytes)) == sizeof(dataBytes));
        const uint64_t loadPc = 0x100F2000ULL;
        std::vector<uint8_t> program;
        pushWordLe(program, 0x39800003U); // LDRSB X3, [X0]
        pushWordLe(program, 0x79800024U); // LDRSH X4, [X1]
        pushWordLe(program, 0xB9800045U); // LDRSW X5, [X2]
        pushWordLe(program, 0xD4000301U); // SVC exit
        assert(mem.writeBytes(loadPc, program));
        cpu.reset(loadPc, 0x100FF000ULL);
        cpu.setX(0, dataAddr);
        cpu.setX(1, dataAddr + 2U);
        cpu.setX(2, dataAddr + 4U);
        EmulatorLoopResult signedLoadRes = emuLoop.run(cpu, mem, 16ULL, 1ULL);
        assert(signedLoadRes.stopReason == EmulatorStopReason::ExitedByGuest);
        assert(cpu.getX(3) == 0xFFFFFFFFFFFFFF80ULL);
        assert(cpu.getX(4) == 0xFFFFFFFFFFFF8000ULL);
        assert(cpu.getX(5) == 0xFFFFFFFF80000000ULL);
    }


    // 32. W-register MOVZ/MOVK/MOVN zero-extension and lane replacement.
    {
        const uint64_t movePc = 0x100F3000ULL;
        std::vector<uint8_t> program;
        pushWordLe(program, 0x52824682U); // MOVZ W2, #0x1234
        pushWordLe(program, 0x72B579A2U); // MOVK W2, #0xABCD, LSL #16
        pushWordLe(program, 0x12A24681U); // MOVN W1, #0x1234, LSL #16
        pushWordLe(program, 0xD4000301U); // SVC exit
        assert(mem.writeBytes(movePc, program));
        cpu.reset(movePc, 0x100FF000ULL);
        EmulatorLoopResult moveRes = emuLoop.run(cpu, mem, 16ULL, 1ULL);
        assert(moveRes.stopReason == EmulatorStopReason::ExitedByGuest);
        assert(cpu.getX(2) == 0xABCD1234ULL);
        assert(cpu.getX(1) == 0xEDCBFFFFULL);
    }


    // 33. LDURSB negative offset and STUR/LDUR 64-bit round trip.
    {
        const uint64_t dataAddr = 0x100F6000ULL;
        const uint8_t initial = 0x80U;
        assert(mem.writeBytes(dataAddr, &initial, 1U) == 1U);
        const uint64_t loadPc = 0x100F4000ULL;
        std::vector<uint8_t> program;
        pushWordLe(program, 0x389FF003U); // LDURSB X3, [X0, #-1]
        pushWordLe(program, 0xF8008004U); // STUR X4, [X0, #8]
        pushWordLe(program, 0xF8408005U); // LDUR X5, [X0, #8]
        pushWordLe(program, 0xD4000301U); // SVC exit
        assert(mem.writeBytes(loadPc, program));
        cpu.reset(loadPc, 0x100FF000ULL);
        cpu.setX(0, dataAddr + 1U);
        cpu.setX(4, 0x1122334455667788ULL);
        EmulatorLoopResult unscaledRes = emuLoop.run(cpu, mem, 16ULL, 1ULL);
        assert(unscaledRes.stopReason == EmulatorStopReason::ExitedByGuest);
        assert(cpu.getX(3) == 0xFFFFFFFFFFFFFF80ULL);
        assert(cpu.getX(5) == 0x1122334455667788ULL);
    }


    // 34. AArch64 MADD/MSUB and UDIV/SDIV arithmetic.
    {
        const uint64_t mathPc = 0x100F7000ULL;
        std::vector<uint8_t> program;
        pushWordLe(program, 0x9B021023U); // MADD X3, X1, X2, X4
        pushWordLe(program, 0x9B029025U); // MSUB X5, X1, X2, X4
        pushWordLe(program, 0x9AC20866U); // UDIV X6, X3, X2
        pushWordLe(program, 0x9AC20CA7U); // SDIV X7, X5, X2
        pushWordLe(program, 0xD4000301U); // SVC exit
        assert(mem.writeBytes(mathPc, program));
        cpu.reset(mathPc, 0x100FF000ULL);
        cpu.setX(1, 3ULL);
        cpu.setX(2, 4ULL);
        cpu.setX(4, 5ULL);
        EmulatorLoopResult mathRes = emuLoop.run(cpu, mem, 16ULL, 1ULL);
        assert(mathRes.stopReason == EmulatorStopReason::ExitedByGuest);
        assert(cpu.getX(3) == 17ULL);
        assert(cpu.getX(5) == 0xFFFFFFFFFFFFFFF9ULL);
        assert(cpu.getX(6) == 4ULL);
        assert(cpu.getX(7) == 0xFFFFFFFFFFFFFFFFULL);
    }


    // 35. AArch64 logical-immediate masks for X and W registers.
    {
        const uint64_t logicalImmPc = 0x100F8000ULL;
        std::vector<uint8_t> program;
        pushWordLe(program, 0x92401C22U); // AND X2, X1, #0xFF
        pushWordLe(program, 0x12000C24U); // AND W4, W1, #0xF
        pushWordLe(program, 0xD4000301U); // SVC exit
        assert(mem.writeBytes(logicalImmPc, program));
        cpu.reset(logicalImmPc, 0x100FF000ULL);
        cpu.setX(1, 0x123456789ABCDEF8ULL);
        EmulatorLoopResult logicalImmRes = emuLoop.run(cpu, mem, 16ULL, 1ULL);
        assert(logicalImmRes.stopReason == EmulatorStopReason::ExitedByGuest);
        assert(cpu.getX(2) == 0xF8ULL);
        assert(cpu.getX(4) == 0x8ULL);
    }

    // 36. Scheduler starts empty, respects priority, waits and termination.
    {
        HleScheduler scheduler;
        assert(scheduler.threadCount() == 0U);
        const uint32_t low = scheduler.spawnThread("low", 0x1000U, 40);
        const uint32_t high = scheduler.spawnThread("high", 0x2000U, 10);
        const uint32_t peer = scheduler.spawnThread("peer", 0x3000U, 10);
        assert(low != 0U && high != 0U && peer != 0U);
        assert(scheduler.findThread(low)->state == ThreadState::Created);
        assert(!scheduler.startThread(999U));
        assert(scheduler.startThread(low));
        assert(scheduler.startThread(high));
        assert(scheduler.startThread(peer));
        assert(!scheduler.startThread(high));
        assert(scheduler.spawnThread("", 0x4000U, 1) == 0U);
        scheduler.tick();
        assert(scheduler.activeThreadId() == high);
        assert(scheduler.findThread(high)->slicesRan == 1U);
        assert(scheduler.setWaiting(high, true));
        scheduler.tick();
        assert(scheduler.activeThreadId() == peer);
        assert(scheduler.terminateThread(peer));
        scheduler.tick();
        assert(scheduler.activeThreadId() == low);
        assert(scheduler.findThread(peer)->state == ThreadState::Terminated);
        assert(!scheduler.setWaiting(peer, false));
    }

    // The guest GPU queue is bounded and rejects malformed pushbuffers.\n    {\n        GpuCmdQueue boundedQueue;\n        assert(!boundedQueue.submit(0U, 4U));\n        assert(!boundedQueue.submit(0x1000U, 0U));\n        assert(!boundedQueue.submit(0x1000U, 3U));\n        assert(!boundedQueue.submit(0x1000U, GpuCmdQueue::kMaxPushbufferBytes + 4U));\n        for (size_t i = 0; i < GpuCmdQueue::kMaxPending; ++i)\n            assert(boundedQueue.submit(0x1000U + i * 4U, 4U));\n        assert(boundedQueue.pendingCount() == GpuCmdQueue::kMaxPending);\n        assert(!boundedQueue.submit(0x2000U, 4U));\n        GpuSubmission first{};\n        assert(boundedQueue.pop(first));\n        assert(first.fenceId == 1U && first.addr == 0x1000U);\n        assert(boundedQueue.submit(0x3000U, 4U));\n    }\n\n    std::cout << "volt_nx_test OK | " << timer.summary() << "\n";

    // 12. Byte loads/stores must work at the final valid byte of guest memory.
    {
        Memory edgeMemory(32U);
        assert(edgeMemory.mapRegion(31U, 1U, "last_guest_byte", false));
        const uint32_t code[] = {
            0xD28003E1U, // MOVZ X1, #31 (last valid byte)
            0x52801560U, // MOVZ W0, #0xAB
            0x39000020U, // STRB W0, [X1]
            0x39400022U, // LDRB W2, [X1]
            0xD65F03C0U  // RET
        };
        for (size_t i = 0; i < sizeof(code) / sizeof(code[0]); ++i)
            edgeMemory.write32(i * 4U, code[i]);
        Cpu edgeCpu;
        edgeCpu.x[30] = 0xFFFFFFFCULL;
        Aarch64ExecStats edgeStats = runAarch64Basic(edgeCpu, edgeMemory, 0U, 8U);
        uint8_t lastByte = 0U;
        assert(edgeStats.stoppedOnRet);
        assert(edgeCpu.x[2] == 0xABU);
        assert(edgeMemory.readBytes(31U, &lastByte, 1U) == 1U);
        assert(lastByte == 0xABU);
    }

    return 0;
}
