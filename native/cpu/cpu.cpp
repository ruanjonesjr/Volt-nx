#include "cpu.h"
#include "logger.h"
#include "memory.h"
#include "svc.h"
#include <iomanip>
#include <iostream>

void Cpu::reset() {
    pc = 0;
    sp = 0x00800000;
    x.fill(0);
    lastSvcImm = 0;
    lastSvcArg = 0;
    svcCount = 0;
    flagZ = false;
    flagN = false;
    flagC = false;
    flagV = false;
    hlt = false;
    instructionsExecuted = 0;
}

void Cpu::initGuestEnvironment(uint64_t entryPc, uint64_t stackTop, uint64_t tlsAddr) {
    reset();
    pc = entryPc;
    sp = (stackTop != 0ULL) ? (stackTop & ~0xFULL) : 0x00800000ULL;
    x[28] = tlsAddr;
    x[30] = 0ULL;
}

bool Cpu::step(Memory& mem) {
    if (hlt) return false;

    uint32_t inst = mem.read32(pc);
    uint8_t op = (inst >> 24) & 0xFF;
    uint8_t reg = (inst >> 16) & 0xFF;
    uint16_t imm = inst & 0xFFFF;
    int16_t simm = static_cast<int16_t>(imm);
    uint8_t srcReg = imm & 0x1F;

    pc += 4;
    instructionsExecuted++;

    switch (op) {
        case 0x00:
            break;
        case 0x01:
            if (reg < 31) x[reg] = imm;
            break;
        case 0x02:
            if (reg < 31) x[reg] += imm;
            break;
        case 0x03:
            if (reg < 31) x[reg] -= imm;
            break;
        case 0x04:
            if (reg < 31) x[reg] <<= (imm & 0x3F);
            break;
        case 0x05:
            if (reg < 31) x[reg] &= imm;
            break;
        case 0x06:
            if (reg < 31) x[reg] |= imm;
            break;
        case 0x07:
            if (reg < 31) x[reg] ^= imm;
            break;
        case 0x08:
            if (reg < 31) mem.write32(x[0] + imm, static_cast<uint32_t>(x[reg]));
            break;
        case 0x09:
            if (reg < 31) x[reg] = mem.read32(x[0] + imm);
            break;
        case 0x0A:
            if (reg < 31) {
                uint64_t diff = x[reg] - static_cast<uint64_t>(imm);
                flagZ = (diff == 0);
                flagN = ((diff >> 63) & 1ULL) != 0;
            }
            break;
        case 0x0B:
            pc = static_cast<uint64_t>(static_cast<int64_t>(pc) + static_cast<int64_t>(simm));
            break;
        case 0x0C:
            if (flagZ) {
                pc = static_cast<uint64_t>(static_cast<int64_t>(pc) + static_cast<int64_t>(simm));
            }
            break;
        case 0x0D:
            if (!flagZ) {
                pc = static_cast<uint64_t>(static_cast<int64_t>(pc) + static_cast<int64_t>(simm));
            }
            break;
        case 0x0E:
            if (reg < 31 && srcReg < 31) x[reg] = x[srcReg];
            break;
        case 0x0F:
            if (reg < 31 && srcReg < 31) x[reg] += x[srcReg];
            break;
        case 0x10:
            if (reg < 31 && srcReg < 31) x[reg] -= x[srcReg];
            break;
        case 0x11:
            if (reg < 31 && srcReg < 31) x[reg] &= x[srcReg];
            break;
        case 0x12:
            if (reg < 31 && srcReg < 31) x[reg] |= x[srcReg];
            break;
        case 0x13:
            if (reg < 31 && srcReg < 31) x[reg] ^= x[srcReg];
            break;
        case 0x14:
            if (reg < 31) x[reg] >>= (imm & 0x3F);
            break;
        case 0x15:
            if (reg < 31 && srcReg < 31) x[reg] >>= (x[srcReg] & 0x3F);
            break;
        case 0x16:
            if (reg < 31) x[reg] = static_cast<uint64_t>(imm) << 16;
            break;
        case 0x17:
            pc = x[30];
            break;
        case 0x18:
            x[30] = pc;
            pc = static_cast<uint64_t>(static_cast<int64_t>(pc) + static_cast<int64_t>(simm));
            break;
        case 0xFE:
            hlt = true;
            return false;
        case 0xFF:
            lastSvcImm = imm;
            lastSvcArg = x[1];
            svcCount++;
            x[0] = handleSvc(imm, x[1]);
            break;
        default:
            logWarn("CPU", "Instrucao desconhecida ignorada");
            break;
    }
    return true;
}

size_t Cpu::run(Memory& mem, uint64_t entryPoint, size_t maxSteps) {
    pc = entryPoint;
    hlt = false;
    size_t steps = 0;
    while (steps < maxSteps && step(mem)) {
        steps++;
    }
    return steps;
}

void Cpu::dumpRegisters() const {
    std::cout << "  [CPU Dump] PC=0x" << std::hex << pc << " SP=0x" << sp
              << " LR=0x" << x[30]
              << " N=" << flagN << " Z=" << flagZ << " C=" << flagC << " V=" << flagV
              << " SVCs=" << std::dec << svcCount
              << " HLT=" << hlt << " Insts=" << instructionsExecuted << "\n";
    for (int i = 0; i < 8; ++i) {
        std::cout << "    X" << i << "=0x" << std::hex << std::setw(16) << std::setfill('0') << x[i];
        if (i % 2 == 1) std::cout << "\n";
        else std::cout << "   ";
    }
    std::cout << std::dec;
}
