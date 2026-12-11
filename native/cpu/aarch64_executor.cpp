#include "aarch64_executor.h"
#include "aarch64_decoder.h"
#include "cpu.h"
#include "memory.h"
#include "svc.h"

namespace {
uint64_t readGprZero(const Cpu& cpu, uint8_t reg) {
    return (reg >= 31) ? 0ULL : cpu.x[reg];
}

void writeGprZero(Cpu& cpu, uint8_t reg, uint64_t val) {
    if (reg < 31) {
        cpu.x[reg] = val;
    }
}

uint64_t readRegOrSp(const Cpu& cpu, uint8_t reg) {
    return (reg == 31) ? cpu.sp : cpu.x[reg];
}

void writeRegOrSp(Cpu& cpu, uint8_t reg, uint64_t val) {
    if (reg == 31) {
        cpu.sp = val;
    } else if (reg < 31) {
        cpu.x[reg] = val;
    }
}

uint32_t swap32(uint32_t v) {
    return ((v & 0x000000FFU) << 24) |
           ((v & 0x0000FF00U) << 8)  |
           ((v & 0x00FF0000U) >> 8)  |
           ((v & 0xFF000000U) >> 24);
}

uint64_t swap64(uint64_t v) {
    return (static_cast<uint64_t>(swap32(static_cast<uint32_t>(v & 0xFFFFFFFFULL))) << 32) |
           static_cast<uint64_t>(swap32(static_cast<uint32_t>((v >> 32) & 0xFFFFFFFFULL)));
}

uint64_t revHalfwords(uint64_t v, bool is64Bit) {
    uint64_t mask = is64Bit ? ~0ULL : 0xFFFFFFFFULL;
    uint64_t x = v & mask;
    uint64_t res = 0ULL;
    size_t count = is64Bit ? 4U : 2U;
    for (size_t i = 0; i < count; ++i) {
        uint64_t hw = (x >> (i * 16U)) & 0xFFFFULL;
        uint64_t sw = ((hw & 0xFFULL) << 8) | ((hw >> 8) & 0xFFULL);
        res |= (sw << (i * 16U));
    }
    return res & mask;
}

void setAddSubFlags(Cpu& cpu, uint64_t a, uint64_t b, uint64_t result,
                    bool isSub, bool is64Bit) {
    const uint32_t bits = is64Bit ? 64U : 32U;
    const uint64_t mask = is64Bit ? UINT64_MAX : 0xFFFFFFFFULL;
    const uint64_t sign = 1ULL << (bits - 1U);
    a &= mask;
    b &= mask;
    result &= mask;
    cpu.flagN = (result & sign) != 0;
    cpu.flagZ = result == 0;
    if (isSub) {
        cpu.flagC = a >= b;
        cpu.flagV = (((a ^ b) & (a ^ result) & sign) != 0);
    } else {
        if (is64Bit) {
            cpu.flagC = (static_cast<unsigned __int128>(a) +
                         static_cast<unsigned __int128>(b)) > UINT64_MAX;
        } else {
            cpu.flagC = (a + b) > 0xFFFFFFFFULL;
        }
        cpu.flagV = (((~(a ^ b)) & (a ^ result) & sign) != 0);
    }
}

bool evalCond(const Cpu& cpu, uint8_t cond) {
    switch (cond & 0xFU) {
        case 0x0: return cpu.flagZ;                         // EQ
        case 0x1: return !cpu.flagZ;                        // NE
        case 0x2: return cpu.flagC;                         // CS/HS
        case 0x3: return !cpu.flagC;                        // CC/LO
        case 0x4: return cpu.flagN;                         // MI
        case 0x5: return !cpu.flagN;                        // PL
        case 0x6: return cpu.flagV;                         // VS
        case 0x7: return !cpu.flagV;                        // VC
        case 0x8: return cpu.flagC && !cpu.flagZ;            // HI
        case 0x9: return !cpu.flagC || cpu.flagZ;            // LS
        case 0xA: return cpu.flagN == cpu.flagV;             // GE
        case 0xB: return cpu.flagN != cpu.flagV;             // LT
        case 0xC: return !cpu.flagZ && cpu.flagN == cpu.flagV;// GT
        case 0xD: return cpu.flagZ || cpu.flagN != cpu.flagV;// LE
        case 0xE: return true;                              // AL
        default: return true;                               // NV (reserved alias)
    }
}

bool readMemory(const Memory& mem, uint64_t addr, void* dst, size_t size) {
    return mem.isMapped(addr, size) && mem.readBytes(addr, static_cast<uint8_t*>(dst), size) == size;
}

bool writeMemory(Memory& mem, uint64_t addr, const void* src, size_t size) {
    return mem.isMapped(addr, size) &&
           mem.writeBytes(addr, static_cast<const uint8_t*>(src), size) == size;
}

bool readMem8(const Memory& mem, uint64_t addr, uint8_t& value) {
    return readMemory(mem, addr, &value, sizeof(value));
}

bool writeMem8(Memory& mem, uint64_t addr, uint8_t value) {
    return writeMemory(mem, addr, &value, sizeof(value));
}

bool readMem16(const Memory& mem, uint64_t addr, uint16_t& value) {
    return readMemory(mem, addr, &value, sizeof(value));
}

bool writeMem16(Memory& mem, uint64_t addr, uint16_t value) {
    return writeMemory(mem, addr, &value, sizeof(value));
}

bool readMem32(const Memory& mem, uint64_t addr, uint32_t& value) {
    return readMemory(mem, addr, &value, sizeof(value));
}

bool writeMem32(Memory& mem, uint64_t addr, uint32_t value) {
    return writeMemory(mem, addr, &value, sizeof(value));
}

bool readMem64(const Memory& mem, uint64_t addr, uint64_t& value) {
    return readMemory(mem, addr, &value, sizeof(value));
}

bool writeMem64(Memory& mem, uint64_t addr, uint64_t value) {
    return writeMemory(mem, addr, &value, sizeof(value));
}
} // namespace

Aarch64ExecStats runAarch64Basic(Cpu& cpu, Memory& mem, uint64_t entryPc, size_t maxSteps) {
    Aarch64ExecStats stats;
    cpu.pc = entryPc;

    for (size_t i = 0; i < maxSteps; ++i) {
        if (!mem.inBounds(cpu.pc, 4)) {
            stats.hitUnknown = true;
            break;
        }

        auto memoryFault = [&](uint64_t address) {
            stats.memoryFault = true;
            stats.faultAddress = address;
            return stats;
        };
        uint32_t raw = mem.read32(cpu.pc);
        DecodedAarch64 inst = decodeAarch64(raw, cpu.pc);
        uint64_t nextPc = cpu.pc + 4;
        cpu.instructionsExecuted++;
        stats.stepsExecuted++;

        switch (inst.kind) {
            case Aarch64InstKind::Nop:
                cpu.pc = nextPc;
                break;

            case Aarch64InstKind::ReverseBytes: {
                uint64_t src = readGprZero(cpu, inst.rn);
                uint64_t res = 0ULL;
                if (inst.revMode == 0U) {
                    res = revHalfwords(src, inst.is64Bit);
                } else if (inst.revMode == 1U) {
                    uint32_t w = static_cast<uint32_t>(src & 0xFFFFFFFFULL);
                    res = static_cast<uint64_t>(swap32(w));
                } else {
                    res = inst.is64Bit ? swap64(src) : static_cast<uint64_t>(swap32(static_cast<uint32_t>(src)));
                }
                writeGprZero(cpu, inst.rd, res);
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::AdrpImm:
                writeRegOrSp(cpu, inst.rd, inst.imm);
                cpu.pc = nextPc;
                break;

            case Aarch64InstKind::MoveNeg:
            case Aarch64InstKind::MoveWide:
                writeRegOrSp(cpu, inst.rd, inst.imm);
                cpu.pc = nextPc;
                break;

            case Aarch64InstKind::MoveKeep: {
                uint64_t cur = readRegOrSp(cpu, inst.rd);
                uint32_t shiftBits = static_cast<uint32_t>(inst.shiftHw) * 16U;
                uint64_t mask = ~(0xFFFFULL << shiftBits);
                uint64_t updated = (cur & mask) | ((inst.imm & 0xFFFFULL) << shiftBits);
                if (((raw >> 31) & 1U) == 0U) {
                    updated &= 0xFFFFFFFFULL;
                }
                writeRegOrSp(cpu, inst.rd, updated);
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::CondSelect: {
                uint64_t a = readGprZero(cpu, inst.rn);
                uint64_t b = readGprZero(cpu, inst.rm);
                uint64_t res = evalCond(cpu, inst.cond) ? a : b;
                if (!inst.is64Bit) {
                    res &= 0xFFFFFFFFULL;
                }
                writeGprZero(cpu, inst.rd, res);
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::TestReg: {
                uint64_t a = readGprZero(cpu, inst.rn);
                uint64_t b = readGprZero(cpu, inst.rm) << (inst.imm & 63U);
                if (!inst.is64Bit) {
                    a &= 0xFFFFFFFFULL;
                    b &= 0xFFFFFFFFULL;
                }
                uint64_t res = a & b;
                if (!inst.is64Bit) {
                    res &= 0xFFFFFFFFULL;
                }
                cpu.flagN = inst.is64Bit ? (((res >> 63) & 1ULL) != 0ULL)
                                        : (((res >> 31) & 1ULL) != 0ULL);
                cpu.flagZ = (res == 0ULL);
                cpu.flagC = false;
                cpu.flagV = false;
                writeGprZero(cpu, inst.rd, res);
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::LogicalReg: {
                uint64_t a = readGprZero(cpu, inst.rn);
                uint64_t b = readGprZero(cpu, inst.rm) << (inst.imm & 63U);
                if (!inst.is64Bit) {
                    a &= 0xFFFFFFFFULL;
                    b &= 0xFFFFFFFFULL;
                }
                uint64_t res = 0;
                if (inst.logicalOp == Aarch64LogicalOp::And) {
                    res = a & b;
                } else if (inst.logicalOp == Aarch64LogicalOp::Orr) {
                    res = a | b;
                } else {
                    res = a ^ b;
                }
                if (!inst.is64Bit) {
                    res &= 0xFFFFFFFFULL;
                }
                writeGprZero(cpu, inst.rd, res);
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::AddSubImm: {
                const bool isSub = ((raw >> 30) & 1U) != 0U;
                const bool setFlags = ((raw >> 29) & 1U) != 0U;
                const uint64_t mask = inst.is64Bit ? UINT64_MAX : 0xFFFFFFFFULL;
                const uint64_t a = readRegOrSp(cpu, inst.rn) & mask;
                const uint64_t b = inst.imm & mask;
                const uint64_t result = (isSub ? (a - b) : (a + b)) & mask;
                if (inst.rd != 31U || !setFlags) writeRegOrSp(cpu, inst.rd, result);
                if (setFlags) setAddSubFlags(cpu, a, b, result, isSub, inst.is64Bit);
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::AddSubReg: {
                uint64_t a = readGprZero(cpu, inst.rn);
                uint64_t b = readGprZero(cpu, inst.rm) << (inst.imm & 63U);
                if (!inst.is64Bit) {
                    a &= 0xFFFFFFFFULL;
                    b &= 0xFFFFFFFFULL;
                }
                const uint64_t mask = inst.is64Bit ? UINT64_MAX : 0xFFFFFFFFULL;
                a &= mask;
                b &= mask;
                const uint64_t res = (inst.isSub ? (a - b) : (a + b)) & mask;
                writeGprZero(cpu, inst.rd, res);
                if (((raw >> 29) & 1U) != 0U)
                    setAddSubFlags(cpu, a, b, res, inst.isSub, inst.is64Bit);
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::CompareReg: {
                uint64_t a = readGprZero(cpu, inst.rn);
                uint64_t b = readGprZero(cpu, inst.rm) << (inst.imm & 63U);
                if (!inst.is64Bit) {
                    a &= 0xFFFFFFFFULL;
                    b &= 0xFFFFFFFFULL;
                }
                const uint64_t mask = inst.is64Bit ? UINT64_MAX : 0xFFFFFFFFULL;
                a &= mask;
                b &= mask;
                const uint64_t res = (inst.isSub ? (a - b) : (a + b)) & mask;
                setAddSubFlags(cpu, a, b, res, inst.isSub, inst.is64Bit);
                writeGprZero(cpu, inst.rd, res);
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::CompareImm: {
                const uint64_t mask = inst.is64Bit ? UINT64_MAX : 0xFFFFFFFFULL;
                const uint64_t base = readRegOrSp(cpu, inst.rn) & mask;
                const uint64_t immediate = inst.imm & mask;
                const uint64_t diff = (base - immediate) & mask;
                setAddSubFlags(cpu, base, immediate, diff, true, inst.is64Bit);
                writeGprZero(cpu, inst.rd, diff);
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::ShiftReg: {
                uint64_t src = readGprZero(cpu, inst.rn);
                uint32_t maskShift = inst.is64Bit ? 63U : 31U;
                uint32_t sh = static_cast<uint32_t>(readGprZero(cpu, inst.rm)) & maskShift;
                uint64_t res = 0ULL;
                if (inst.shiftType == Aarch64ShiftType::Lsl) {
                    res = src << sh;
                } else if (inst.shiftType == Aarch64ShiftType::Lsr) {
                    res = inst.is64Bit ? (src >> sh) : ((src & 0xFFFFFFFFULL) >> sh);
                } else {
                    if (inst.is64Bit) {
                        res = static_cast<uint64_t>(static_cast<int64_t>(src) >> sh);
                    } else {
                        int32_t s32 = static_cast<int32_t>(src & 0xFFFFFFFFULL);
                        res = static_cast<uint64_t>(static_cast<int64_t>(s32 >> sh));
                    }
                }
                if (!inst.is64Bit) {
                    res &= 0xFFFFFFFFULL;
                }
                writeGprZero(cpu, inst.rd, res);
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::ShiftArithImm: {
                uint64_t src = readGprZero(cpu, inst.rn);
                uint32_t shift = static_cast<uint32_t>(inst.imm & 63U);
                uint64_t res = 0ULL;
                if (inst.is64Bit) {
                    int64_t s64 = static_cast<int64_t>(src);
                    res = static_cast<uint64_t>(s64 >> shift);
                } else {
                    int32_t s32 = static_cast<int32_t>(src & 0xFFFFFFFFULL);
                    res = static_cast<uint64_t>(static_cast<int64_t>(s32 >> (shift & 31U)));
                }
                writeGprZero(cpu, inst.rd, res);
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::BitfieldExtractUnsigned: {
                uint64_t src = readGprZero(cpu, inst.rn);
                uint32_t lsb = static_cast<uint32_t>(inst.imm & 63U);
                uint32_t w = (inst.widthBits == 0U) ? 1U : static_cast<uint32_t>(inst.widthBits);
                uint64_t mask = (w >= 64U) ? ~0ULL : ((1ULL << w) - 1ULL);
                uint64_t res = (src >> lsb) & mask;
                if (!inst.is64Bit) {
                    res &= 0xFFFFFFFFULL;
                }
                writeGprZero(cpu, inst.rd, res);
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::BitfieldInsert: {
                uint64_t dst = readGprZero(cpu, inst.rd);
                uint64_t src = readGprZero(cpu, inst.rn);
                uint32_t lsb = static_cast<uint32_t>(inst.imm & 63U);
                uint32_t w = (inst.widthBits == 0U) ? 1U : static_cast<uint32_t>(inst.widthBits);
                uint64_t fieldMask = (w >= 64U) ? ~0ULL : ((1ULL << w) - 1ULL);
                uint64_t shiftedField = (src & fieldMask) << lsb;
                uint64_t clearMask = ~(fieldMask << lsb);
                uint64_t res = (dst & clearMask) | shiftedField;
                if (!inst.is64Bit) {
                    res &= 0xFFFFFFFFULL;
                }
                writeGprZero(cpu, inst.rd, res);
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::ShiftImm: {
                uint64_t src = readRegOrSp(cpu, inst.rn);
                uint32_t imms = (raw >> 10) & 0x3F;
                bool is64 = ((raw >> 31) & 1) != 0;
                uint32_t width = is64 ? 64U : 32U;
                uint64_t res = 0;
                if (imms == width - 1) {
                    res = src >> (inst.imm & 63U);
                } else {
                    res = src << (inst.imm & 63U);
                }
                if (!is64) {
                    res &= 0xFFFFFFFFULL;
                }
                writeRegOrSp(cpu, inst.rd, res);
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::BranchImm: {
                int64_t disp = static_cast<int64_t>(inst.imm);
                cpu.pc = static_cast<uint64_t>(static_cast<int64_t>(cpu.pc) + disp);
                break;
            }

            case Aarch64InstKind::BranchReg: {
                uint64_t target = readGprZero(cpu, inst.rn);
                if (inst.isCall) {
                    cpu.x[30] = nextPc;
                }
                cpu.pc = target;
                break;
            }

            case Aarch64InstKind::CallImm: {
                int64_t disp = static_cast<int64_t>(inst.imm);
                cpu.x[30] = nextPc;
                cpu.pc = static_cast<uint64_t>(static_cast<int64_t>(cpu.pc) + disp);
                break;
            }

            case Aarch64InstKind::BranchCond: {
                if (evalCond(cpu, inst.cond)) {
                    int64_t disp = static_cast<int64_t>(inst.imm);
                    cpu.pc = static_cast<uint64_t>(static_cast<int64_t>(cpu.pc) + disp);
                } else {
                    cpu.pc = nextPc;
                }
                break;
            }

            case Aarch64InstKind::CompareAndBranch: {
                uint64_t val = readRegOrSp(cpu, inst.rd);
                if (!inst.is64Bit) {
                    val &= 0xFFFFFFFFULL;
                }
                bool condMet = inst.isNonZero ? (val != 0ULL) : (val == 0ULL);
                if (condMet) {
                    int64_t disp = static_cast<int64_t>(inst.imm);
                    cpu.pc = static_cast<uint64_t>(static_cast<int64_t>(cpu.pc) + disp);
                } else {
                    cpu.pc = nextPc;
                }
                break;
            }

            case Aarch64InstKind::Ret:
                cpu.pc = cpu.x[30];
                stats.stoppedOnRet = true;
                return stats;

            case Aarch64InstKind::Svc:
                cpu.lastSvcImm = inst.imm;
                cpu.lastSvcArg = cpu.x[1];
                cpu.svcCount++;
                stats.svcsHit++;
                cpu.x[0] = handleSvc(static_cast<uint16_t>(inst.imm), cpu.x[1]);
                cpu.pc = nextPc;
                break;

            case Aarch64InstKind::LoadSignedByte8: {
                const uint64_t base = readRegOrSp(cpu, inst.rn);
                if (base > UINT64_MAX - inst.imm) return memoryFault(base);
                const uint64_t addr = base + inst.imm;
                uint8_t rawValue = 0;
                if (!readMem8(mem, addr, rawValue)) return memoryFault(addr);
                const int8_t value = static_cast<int8_t>(rawValue);
                writeGprZero(cpu, inst.rd, static_cast<uint64_t>(static_cast<int64_t>(value)));
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::LoadSignedHalf16: {
                const uint64_t base = readRegOrSp(cpu, inst.rn);
                if (base > UINT64_MAX - inst.imm) return memoryFault(base);
                const uint64_t addr = base + inst.imm;
                uint16_t rawValue = 0;
                if (!readMem16(mem, addr, rawValue)) return memoryFault(addr);
                const int16_t value = static_cast<int16_t>(rawValue);
                writeGprZero(cpu, inst.rd, static_cast<uint64_t>(static_cast<int64_t>(value)));
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::LoadStoreByte8: {
                const uint64_t base = readRegOrSp(cpu, inst.rn);
                if (base > UINT64_MAX - inst.imm) return memoryFault(base);
                const uint64_t addr = base + inst.imm;
                if (inst.isLoad) {
                    uint8_t value = 0;
                    if (!readMem8(mem, addr, value)) return memoryFault(addr);
                    writeGprZero(cpu, inst.rd, value);
                } else {
                    const uint8_t value = static_cast<uint8_t>(readGprZero(cpu, inst.rd));
                    if (!writeMem8(mem, addr, value)) return memoryFault(addr);
                }
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::LoadStoreHalf16: {
                const uint64_t base = readRegOrSp(cpu, inst.rn);
                if (base > UINT64_MAX - inst.imm) return memoryFault(base);
                const uint64_t addr = base + inst.imm;
                if (inst.isLoad) {
                    uint16_t value = 0;
                    if (!readMem16(mem, addr, value)) return memoryFault(addr);
                    writeGprZero(cpu, inst.rd, value);
                } else {
                    const uint16_t value = static_cast<uint16_t>(readGprZero(cpu, inst.rd));
                    if (!writeMem16(mem, addr, value)) return memoryFault(addr);
                }
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::LoadSignedWord32: {
                const uint64_t base = readRegOrSp(cpu, inst.rn);
                if (base > UINT64_MAX - inst.imm) return memoryFault(base);
                const uint64_t addr = base + inst.imm;
                uint32_t rawValue = 0;
                if (!readMem32(mem, addr, rawValue)) return memoryFault(addr);
                const int32_t value = static_cast<int32_t>(rawValue);
                writeGprZero(cpu, inst.rd, static_cast<uint64_t>(static_cast<int64_t>(value)));
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::LoadStoreImm32: {
                const uint64_t base = readRegOrSp(cpu, inst.rn);
                if (base > UINT64_MAX - inst.imm) return memoryFault(base);
                const uint64_t addr = base + inst.imm;
                if (inst.isLoad) {
                    uint32_t value = 0;
                    if (!readMem32(mem, addr, value)) return memoryFault(addr);
                    writeGprZero(cpu, inst.rd, value);
                } else {
                    const uint32_t value = static_cast<uint32_t>(readGprZero(cpu, inst.rd));
                    if (!writeMem32(mem, addr, value)) return memoryFault(addr);
                }
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::LoadStoreImm64: {
                const uint64_t base = readRegOrSp(cpu, inst.rn);
                if (base > UINT64_MAX - inst.imm) return memoryFault(base);
                const uint64_t addr = base + inst.imm;
                const bool isLoad = ((raw >> 22) & 1U) != 0U;
                if (isLoad) {
                    uint64_t value = 0;
                    if (!readMem64(mem, addr, value)) return memoryFault(addr);
                    writeRegOrSp(cpu, inst.rd, value);
                } else if (!writeMem64(mem, addr, readRegOrSp(cpu, inst.rd))) {
                    return memoryFault(addr);
                }
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::LoadStorePair64: {
                const uint64_t base = readRegOrSp(cpu, inst.rn);
                const int64_t disp = static_cast<int64_t>(inst.imm);
                const uint64_t addr1 = static_cast<uint64_t>(static_cast<int64_t>(base) + disp);
                if (addr1 > UINT64_MAX - 8ULL) return memoryFault(addr1);
                const uint64_t addr2 = addr1 + 8ULL;
                const uint8_t idxMode = static_cast<uint8_t>((raw >> 23) & 0x3U);
                // Validate the complete pair before changing either register or memory.
                if (inst.isLoad) {
                    uint64_t first = 0, second = 0;
                    if (!readMem64(mem, addr1, first)) return memoryFault(addr1);
                    if (!readMem64(mem, addr2, second)) return memoryFault(addr2);
                    writeRegOrSp(cpu, inst.rd, first);
                    writeRegOrSp(cpu, inst.rt2, second);
                } else {
                    if (!mem.isMapped(addr1, 16U)) return memoryFault(addr1);
                    const uint64_t first = readRegOrSp(cpu, inst.rd);
                    const uint64_t second = readRegOrSp(cpu, inst.rt2);
                    if (!writeMem64(mem, addr1, first) || !writeMem64(mem, addr2, second))
                        return memoryFault(addr1);
                }
                if (idxMode == 0x3U || idxMode == 0x1U)
                    writeRegOrSp(cpu, inst.rn, static_cast<uint64_t>(static_cast<int64_t>(base) + disp));
                cpu.pc = nextPc;
                break;
            }

            case Aarch64InstKind::Unknown:
            default:
                stats.hitUnknown = true;
                return stats;
        }
    }

    return stats;
}
