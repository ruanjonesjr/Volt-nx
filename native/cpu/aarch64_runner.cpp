#include "aarch64_runner.h"
#include "cpu_context.h"
#include "memory.h"
#include <vector>
#include <limits>

namespace {
int64_t signExtend64(uint64_t val, unsigned bits) {
    if (bits == 0 || bits >= 64) return static_cast<int64_t>(val);
    uint64_t signBit = 1ULL << (bits - 1);
    if ((val & signBit) != 0ULL) {
        val |= (~0ULL << bits);
    }
    return static_cast<int64_t>(val);
}

bool evaluateCondition(uint32_t cond, const NzcvFlags& f) {
    switch (cond & 0xFU) {
        case 0x0U: return f.z;                       // EQ (Z == 1)
        case 0x1U: return !f.z;                      // NE (Z == 0)
        case 0x2U: return f.c;                       // CS / HS (C == 1)
        case 0x3U: return !f.c;                      // CC / LO (C == 0)
        case 0x4U: return f.n;                       // MI (N == 1)
        case 0x5U: return !f.n;                      // PL (N == 0)
        case 0x6U: return f.v;                       // VS (V == 1)
        case 0x7U: return !f.v;                      // VC (V == 0)
        case 0x8U: return f.c && !f.z;               // HI (C == 1 && Z == 0)
        case 0x9U: return !(f.c && !f.z);            // LS (!(C == 1 && Z == 0))
        case 0xAU: return f.n == f.v;                // GE (N == V)
        case 0xBU: return f.n != f.v;                // LT (N != V)
        case 0xCU: return !f.z && (f.n == f.v);      // GT (Z == 0 && N == V)
        case 0xDU: return !(!f.z && (f.n == f.v));   // LE (!(Z == 0 && N == V))
        case 0xEU: return true;                      // AL
        case 0xFU: return true;                      // NV (treated as always in AArch64)
        default:   return false;
    }
}

uint64_t applyShift64(uint64_t val, uint32_t shiftType, unsigned amount) {
    amount &= 63U;
    if (amount == 0U) return val;
    switch (shiftType & 0x3U) {
        case 0x0U: return val << amount; // LSL
        case 0x1U: return val >> amount; // LSR
        case 0x2U: {                     // ASR
            int64_t sval = static_cast<int64_t>(val);
            return static_cast<uint64_t>(sval >> amount);
        }
        case 0x3U: return (val >> amount) | (val << ((64U - amount) & 63U)); // ROR
        default:   return val;
    }
}

uint32_t applyShift32(uint32_t val, uint32_t shiftType, unsigned amount) {
    amount &= 31U;
    if (amount == 0U) return val;
    switch (shiftType & 0x3U) {
        case 0x0U: return val << amount; // LSL
        case 0x1U: return val >> amount; // LSR
        case 0x2U: {                     // ASR
            int32_t sval = static_cast<int32_t>(val);
            return static_cast<uint32_t>(sval >> amount);
        }
        case 0x3U: return (val >> amount) | (val << ((32U - amount) & 31U)); // ROR
        default:   return val;
    }
}

uint64_t extractUnsignedBitfield64(uint64_t src, unsigned immr, unsigned imms) {
    immr &= 63U;
    imms &= 63U;
    if (imms >= immr) {
        unsigned width = imms - immr + 1U;
        uint64_t mask = (width == 64U) ? ~0ULL : ((1ULL << width) - 1ULL);
        return (src >> immr) & mask;
    }
    uint64_t rotated = (immr == 0U) ? src : ((src >> immr) | (src << ((64U - immr) & 63U)));
    unsigned width = imms + 1U;
    uint64_t mask = (width == 64U) ? ~0ULL : ((1ULL << width) - 1ULL);
    return rotated & mask;
}

uint64_t extractSignedBitfield64(uint64_t src, unsigned immr, unsigned imms) {
    uint64_t uval = extractUnsignedBitfield64(src, immr, imms);
    if (imms >= immr) {
        unsigned width = imms - immr + 1U;
        return static_cast<uint64_t>(signExtend64(uval, width));
    }
    unsigned width = imms + 1U;
    return static_cast<uint64_t>(signExtend64(uval, width));
}

uint32_t readU32Le(const std::vector<uint8_t>& buf) {
    uint32_t out = 0U;
    for (size_t i = 0; i < 4 && i < buf.size(); ++i) {
        out |= (static_cast<uint32_t>(buf[i]) << (i * 8));
    }
    return out;
}

std::vector<uint8_t> writeU32Le(uint32_t val) {
    std::vector<uint8_t> out(4, 0U);
    for (size_t i = 0; i < 4; ++i) {
        out[i] = static_cast<uint8_t>((val >> (i * 8)) & 0xFFU);
    }
    return out;
}

uint64_t readU64Le(const std::vector<uint8_t>& buf) {
    uint64_t out = 0ULL;
    for (size_t i = 0; i < 8 && i < buf.size(); ++i) {
        out |= (static_cast<uint64_t>(buf[i]) << (i * 8));
    }
    return out;
}

std::vector<uint8_t> writeU64Le(uint64_t val) {
    std::vector<uint8_t> out(8, 0U);
    for (size_t i = 0; i < 8; ++i) {
        out[i] = static_cast<uint8_t>((val >> (i * 8)) & 0xFFU);
    }
    return out;
}

void updateAddFlags64(NzcvFlags& flags, uint64_t lhs, uint64_t rhs, uint64_t result) {
    flags.n = ((result >> 63) & 1ULL) != 0ULL;
    flags.z = (result == 0ULL);
    flags.c = (result < lhs);
    flags.v = (((~(lhs ^ rhs)) & (lhs ^ result)) >> 63) & 1ULL;
}

void updateSubFlags64(NzcvFlags& flags, uint64_t lhs, uint64_t rhs, uint64_t result) {
    flags.n = ((result >> 63) & 1ULL) != 0ULL;
    flags.z = (result == 0ULL);
    flags.c = (lhs >= rhs);
    flags.v = ((((lhs ^ rhs)) & (lhs ^ result)) >> 63) & 1ULL;
}

void updateAddFlags32(NzcvFlags& flags, uint32_t lhs, uint32_t rhs, uint32_t result) {
    flags.n = ((result >> 31) & 1U) != 0U;
    flags.z = (result == 0U);
    flags.c = (result < lhs);
    flags.v = (((~(lhs ^ rhs)) & (lhs ^ result)) >> 31) & 1U;
}

void updateSubFlags32(NzcvFlags& flags, uint32_t lhs, uint32_t rhs, uint32_t result) {
    flags.n = ((result >> 31) & 1U) != 0U;
    flags.z = (result == 0U);
    flags.c = (lhs >= rhs);
    flags.v = ((((lhs ^ rhs)) & (lhs ^ result)) >> 31) & 1U;
}

void updateLogicFlags64(NzcvFlags& flags, uint64_t result) {
    flags.n = ((result >> 63) & 1ULL) != 0ULL;
    flags.z = (result == 0ULL);
    flags.c = false;
    flags.v = false;
}

void updateLogicFlags32(NzcvFlags& flags, uint32_t result) {
    flags.n = ((result >> 31) & 1U) != 0U;
    flags.z = (result == 0U);
    flags.c = false;
    flags.v = false;
}
} // namespace

Aarch64RunResult Aarch64Runner::stepOnce(CpuContext& cpu, Memory& mem) {
    Aarch64RunResult res{};
    std::vector<uint8_t> raw(4U, 0U);
    if (mem.readBytes(cpu.getPc(), raw.data(), 4U) < 4U) {
        res.stopReason = Aarch64StopReason::MemoryFault;
        return res;
    }

    uint32_t insn = static_cast<uint32_t>(raw[0]) |
                    (static_cast<uint32_t>(raw[1]) << 8) |
                    (static_cast<uint32_t>(raw[2]) << 16) |
                    (static_cast<uint32_t>(raw[3]) << 24);
    res.lastInstruction = insn;

    // NOP: 0xD503201F
    if (insn == 0xD503201FU) {
        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // ADR / ADRP (PC-relative addressing):
    // op (bit 31) | immlo (bits 30:29) | 10000 (bits 28:24) | immhi (bits 23:5) | Rd (bits 4:0)
    // Mask: 0x1F000000U, Match: 0x10000000U (covers ADR op=0 and ADRP op=1)
    if ((insn & 0x1F000000U) == 0x10000000U) {
        bool isPage = ((insn >> 31) & 1U) != 0U;
        uint64_t immlo = static_cast<uint64_t>((insn >> 29) & 0x3U);
        uint64_t immhi = static_cast<uint64_t>((insn >> 5) & 0x7FFFFU);
        uint64_t imm21 = (immhi << 2) | immlo;
        int64_t signedImm = signExtend64(imm21, 21);
        size_t rd = static_cast<size_t>(insn & 0x1FU);

        uint64_t result = 0ULL;
        if (isPage) {
            uint64_t basePage = cpu.getPc() & ~0xFFFULL;
            int64_t pageOffset = signedImm << 12;
            result = static_cast<uint64_t>(static_cast<int64_t>(basePage) + pageOffset);
        } else {
            result = static_cast<uint64_t>(static_cast<int64_t>(cpu.getPc()) + signedImm);
        }

        cpu.setX(rd, result);
        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // BR / BLR / RET (unconditional branch, register)
    if ((insn & 0xFFFFFC1FU) == 0xD61F0000U ||
        (insn & 0xFFFFFC1FU) == 0xD63F0000U ||
        (insn & 0xFFFFFC1FU) == 0xD65F0000U) {
        uint32_t opc = (insn >> 21) & 0xFU;
        size_t rn = static_cast<size_t>((insn >> 5) & 0x1FU);
        uint64_t target = cpu.getX(rn);

        if (opc == 0x1U) { // BLR
            cpu.setX(30, cpu.getPc() + 4ULL);
        }

        cpu.recordInstruction();
        cpu.setPc(target);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // Conditional select family: CSEL, CSINC, CSINV and CSNEG (W/X forms).
    if ((insn & 0x1FE00800U) == 0x1A800000U) {
        const bool is64 = ((insn >> 31) & 1U) != 0U;
        const bool invert = ((insn >> 30) & 1U) != 0U;
        const bool increment = ((insn >> 10) & 1U) != 0U;
        const size_t rm = static_cast<size_t>((insn >> 16) & 0x1FU);
        const size_t rn = static_cast<size_t>((insn >> 5) & 0x1FU);
        const size_t rd = static_cast<size_t>(insn & 0x1FU);
        const uint32_t cond = (insn >> 12) & 0xFU;
        const uint64_t lhs = rn == 31U ? 0ULL : cpu.getX(rn);
        uint64_t rhs = rm == 31U ? 0ULL : cpu.getX(rm);
        uint64_t result = lhs;

        if (!evaluateCondition(cond, cpu.nzcv())) {
            if (!is64) rhs &= 0xFFFFFFFFULL;
            if (invert) rhs = ~rhs;
            if (increment) rhs += 1ULL;
            result = rhs;
        }

        if (!is64) result &= 0xFFFFFFFFULL;
        cpu.setX(rd, result);
        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // LDP / STP (32-bit and 64-bit integer pairs): offset, pre-index and post-index.
    if ((insn & 0x3A000000U) == 0x28000000U &&
        ((insn >> 26) & 1U) == 0U &&
        (((insn >> 30) & 0x3U) == 0x0U || ((insn >> 30) & 0x3U) == 0x2U)) {
        const bool is64 = ((insn >> 30) & 0x3U) == 0x2U;
        const unsigned elementBytes = is64 ? 8U : 4U;
        const bool isLoad = ((insn >> 22) & 1U) != 0U;
        const unsigned addressingMode = (insn >> 23) & 0x3U;
        if (addressingMode == 0U) {
            res.stopReason = Aarch64StopReason::InvalidInstruction;
            return res;
        }

        const uint64_t imm7 = (insn >> 15) & 0x7FU;
        const int64_t byteOffset = signExtend64(imm7, 7U) * static_cast<int64_t>(elementBytes);
        const size_t rt = static_cast<size_t>(insn & 0x1FU);
        const size_t rt2 = static_cast<size_t>((insn >> 10) & 0x1FU);
        const size_t rn = static_cast<size_t>((insn >> 5) & 0x1FU);
        const uint64_t base = rn == 31U ? cpu.getSp() : cpu.getX(rn);
        const uint64_t address = addressingMode == 3U
            ? static_cast<uint64_t>(static_cast<int64_t>(base) + byteOffset)
            : base + (addressingMode == 2U ? static_cast<uint64_t>(byteOffset) : 0ULL);

        if (isLoad) {
            uint8_t pair[16]{};
            const size_t pairBytes = static_cast<size_t>(elementBytes) * 2U;
            if (mem.readBytes(address, pair, pairBytes) != pairBytes) {
                res.stopReason = Aarch64StopReason::MemoryFault;
                return res;
            }
            uint64_t first = 0ULL;
            uint64_t second = 0ULL;
            for (unsigned i = 0; i < elementBytes; ++i) {
                first |= static_cast<uint64_t>(pair[i]) << (i * 8U);
                second |= static_cast<uint64_t>(pair[i + elementBytes]) << (i * 8U);
            }
            cpu.setX(rt, is64 ? first : static_cast<uint32_t>(first));
            cpu.setX(rt2, is64 ? second : static_cast<uint32_t>(second));
        } else {
            const uint64_t first = rt == 31U ? 0ULL : cpu.getX(rt);
            const uint64_t second = rt2 == 31U ? 0ULL : cpu.getX(rt2);
            uint8_t pair[16]{};
            const size_t pairBytes = static_cast<size_t>(elementBytes) * 2U;
            for (unsigned i = 0; i < elementBytes; ++i) {
                pair[i] = static_cast<uint8_t>(first >> (i * 8U));
                pair[i + elementBytes] = static_cast<uint8_t>(second >> (i * 8U));
            }
            if (mem.writeBytes(address, pair, pairBytes) != pairBytes) {
                res.stopReason = Aarch64StopReason::MemoryFault;
                return res;
            }
        }

        if (addressingMode == 1U || addressingMode == 3U) {
            const uint64_t updatedBase = static_cast<uint64_t>(static_cast<int64_t>(base) + byteOffset);
            if (rn == 31U) cpu.setSp(updatedBase);
            else cpu.setX(rn, updatedBase);
        }
        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // CBZ / CBNZ: compare Wt/Xt with zero and branch on the result.
    if ((insn & 0x7E000000U) == 0x34000000U) {
        const bool is64 = ((insn >> 31) & 1U) != 0U;
        const bool nonzero = ((insn >> 24) & 1U) != 0U;
        const uint64_t imm19 = (insn >> 5) & 0x7FFFFU;
        const int64_t offset = signExtend64(imm19 << 2, 21);
        const size_t rt = static_cast<size_t>(insn & 0x1FU);
        const uint64_t value = rt == 31U ? 0ULL : cpu.getX(rt);
        const bool isZero = is64 ? value == 0ULL : (static_cast<uint32_t>(value) == 0U);
        const bool take = nonzero ? !isZero : isZero;
        const uint64_t nextPc = static_cast<uint64_t>(static_cast<int64_t>(cpu.getPc()) + offset);
        cpu.recordInstruction();
        cpu.setPc(take ? nextPc : cpu.getPc() + 4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // TBZ / TBNZ: test a selected bit in Wt/Xt and branch.
    if ((insn & 0x7E000000U) == 0x36000000U) {
        const unsigned bitIndex = (((insn >> 31) & 1U) << 5) | ((insn >> 19) & 0x1FU);
        const bool nonzero = ((insn >> 24) & 1U) != 0U;
        const uint64_t imm14 = (insn >> 5) & 0x3FFFU;
        const int64_t offset = signExtend64(imm14 << 2, 16);
        const size_t rt = static_cast<size_t>(insn & 0x1FU);
        const uint64_t value = rt == 31U ? 0ULL : cpu.getX(rt);
        const bool bitSet = bitIndex < 64U && ((value >> bitIndex) & 1ULL) != 0ULL;
        const bool take = nonzero ? bitSet : !bitSet;
        const uint64_t nextPc = static_cast<uint64_t>(static_cast<int64_t>(cpu.getPc()) + offset);
        cpu.recordInstruction();
        cpu.setPc(take ? nextPc : cpu.getPc() + 4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // B.cond: 01010100 (bits 31:24) | imm19 (bits 23:5) | 0 (bit 4) | cond (bits 3:0)
    if ((insn & 0xFF000010U) == 0x54000000U) {
        uint32_t cond = insn & 0xFU;
        uint64_t imm19 = static_cast<uint64_t>((insn >> 5) & 0x7FFFFU);
        int64_t offset = signExtend64(imm19 << 2, 21);
        cpu.recordInstruction();
        if (evaluateCondition(cond, cpu.nzcv())) {
            cpu.setPc(static_cast<uint64_t>(static_cast<int64_t>(cpu.getPc()) + offset));
        } else {
            cpu.advancePc(4ULL);
        }
        res.stepsExecuted = 1ULL;
        return res;
    }

    // SVC #imm16: 1101 0100 000 <imm16:16> 000 01
    if ((insn & 0xFFE0001FU) == 0xD4000001U) {
        uint16_t imm16 = static_cast<uint16_t>((insn >> 5) & 0xFFFFU);
        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        res.lastSvcImm = imm16;
        res.stopReason = Aarch64StopReason::SvcCall;
        return res;
    }

    // B / BL: op (bit 31) | 00101 | imm26 (bits 25:0)
    if ((insn & 0x7C000000U) == 0x14000000U) {
        bool isLink = ((insn >> 31) & 1U) != 0U;
        uint64_t imm26 = static_cast<uint64_t>(insn & 0x03FFFFFFU);
        int64_t offset = signExtend64(imm26 << 2, 28);
        if (isLink) {
            cpu.setX(30, cpu.getPc() + 4ULL);
        }
        cpu.recordInstruction();
        cpu.setPc(static_cast<uint64_t>(static_cast<int64_t>(cpu.getPc()) + offset));
        res.stepsExecuted = 1ULL;
        return res;
    }

    // MOVN / MOVZ / MOVK (move wide immediate), W and X register forms.
    if ((insn & 0x1F800000U) == 0x12800000U) {
        const bool is64 = ((insn >> 31) & 1U) != 0U;
        const uint32_t opc = (insn >> 29) & 0x3U;
        const unsigned shift = ((insn >> 21) & 0x3U) * 16U;
        const uint64_t imm16 = static_cast<uint64_t>((insn >> 5) & 0xFFFFU);
        const size_t rd = static_cast<size_t>(insn & 0x1FU);
        if (!is64 && shift >= 32U) {
            res.stopReason = Aarch64StopReason::InvalidInstruction;
            return res;
        }
        uint64_t value = 0ULL;
        if (opc == 0x2U) { // MOVZ
            value = imm16 << shift;
        } else if (opc == 0x0U) { // MOVN
            value = ~(imm16 << shift);
        } else if (opc == 0x3U) { // MOVK
            const uint64_t widthMask = is64 ? UINT64_MAX : 0xFFFFFFFFULL;
            const uint64_t laneMask = 0xFFFFULL << shift;
            value = (cpu.getX(rd) & (widthMask & ~laneMask)) | (imm16 << shift);
        } else {
            res.stopReason = Aarch64StopReason::InvalidInstruction;
            return res;
        }
        if (!is64) value &= 0xFFFFFFFFULL;
        cpu.setX(rd, value);
        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // ADD / ADDS / SUB / SUBS (shifted register) 32-bit (sf=0) & 64-bit (sf=1)
    if ((insn & 0x1F200000U) == 0x0B000000U) {
        bool is64 = ((insn >> 31) & 1U) != 0U;
        bool isSub = ((insn >> 30) & 1U) != 0U;
        bool setFlags = ((insn >> 29) & 1U) != 0U;
        uint32_t shiftType = (insn >> 22) & 0x3U;
        if (shiftType == 0x3U) {
            res.stopReason = Aarch64StopReason::InvalidInstruction;
            return res;
        }
        unsigned imm6 = static_cast<unsigned>((insn >> 10) & 0x3FU);
        size_t rm = static_cast<size_t>((insn >> 16) & 0x1FU);
        size_t rn = static_cast<size_t>((insn >> 5) & 0x1FU);
        size_t rd = static_cast<size_t>(insn & 0x1FU);

        if (is64) {
            uint64_t lhs = (rn == 31U) ? 0ULL : cpu.getX(rn);
            uint64_t rhsRaw = (rm == 31U) ? 0ULL : cpu.getX(rm);
            uint64_t rhs = applyShift64(rhsRaw, shiftType, imm6);
            uint64_t out = isSub ? (lhs - rhs) : (lhs + rhs);

            if (setFlags) {
                if (isSub) {
                    updateSubFlags64(cpu.nzcv(), lhs, rhs, out);
                } else {
                    updateAddFlags64(cpu.nzcv(), lhs, rhs, out);
                }
            }
            if (!(setFlags && rd == 31U)) {
                cpu.setX(rd, out);
            }
        } else {
            uint32_t lhs = (rn == 31U) ? 0U : static_cast<uint32_t>(cpu.getX(rn) & 0xFFFFFFFFULL);
            uint32_t rhsRaw = (rm == 31U) ? 0U : static_cast<uint32_t>(cpu.getX(rm) & 0xFFFFFFFFULL);
            uint32_t rhs = applyShift32(rhsRaw, shiftType, imm6 & 31U);
            uint32_t out = isSub ? (lhs - rhs) : (lhs + rhs);

            if (setFlags) {
                if (isSub) {
                    updateSubFlags32(cpu.nzcv(), lhs, rhs, out);
                } else {
                    updateAddFlags32(cpu.nzcv(), lhs, rhs, out);
                }
            }
            if (!(setFlags && rd == 31U)) {
                cpu.setX(rd, static_cast<uint64_t>(out));
            }
        }

        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // ADD / ADDS (CMN when Rd=31,S=1) / SUB / SUBS (CMP when Rd=31,S=1) imediato 12-bit (32-bit & 64-bit)
    if ((insn & 0x1F000000U) == 0x11000000U) {
        bool is64 = ((insn >> 31) & 1U) != 0U;
        bool isSub = ((insn >> 30) & 1U) != 0U;
        bool setFlags = ((insn >> 29) & 1U) != 0U;
        unsigned shift = (((insn >> 22) & 0x1U) != 0U) ? 12U : 0U;
        uint64_t imm = static_cast<uint64_t>((insn >> 10) & 0xFFFU) << shift;
        size_t rn = static_cast<size_t>((insn >> 5) & 0x1FU);
        size_t rd = static_cast<size_t>(insn & 0x1FU);

        if (is64) {
            uint64_t lhs = (rn == 31U) ? cpu.getSp() : cpu.getX(rn);
            uint64_t out = isSub ? (lhs - imm) : (lhs + imm);

            if (setFlags) {
                if (isSub) {
                    updateSubFlags64(cpu.nzcv(), lhs, imm, out);
                } else {
                    updateAddFlags64(cpu.nzcv(), lhs, imm, out);
                }
            }

            if (!(setFlags && rd == 31U)) {
                if (rd == 31U) {
                    cpu.setSp(out);
                } else {
                    cpu.setX(rd, out);
                }
            }
        } else {
            uint32_t lhs = (rn == 31U) ? static_cast<uint32_t>(cpu.getSp() & 0xFFFFFFFFULL)
                                       : static_cast<uint32_t>(cpu.getX(rn) & 0xFFFFFFFFULL);
            uint32_t imm32 = static_cast<uint32_t>(imm & 0xFFFFFFFFULL);
            uint32_t out = isSub ? (lhs - imm32) : (lhs + imm32);

            if (setFlags) {
                if (isSub) {
                    updateSubFlags32(cpu.nzcv(), lhs, imm32, out);
                } else {
                    updateAddFlags32(cpu.nzcv(), lhs, imm32, out);
                }
            }

            if (!(setFlags && rd == 31U)) {
                if (rd == 31U) {
                    cpu.setSp((cpu.getSp() & ~0xFFFFFFFFULL) | static_cast<uint64_t>(out));
                } else {
                    cpu.setX(rd, static_cast<uint64_t>(out));
                }
            }
        }

        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // SBFM / UBFM (W/X forms): covers common SBFX/UBFX and bitfield masks.
    if ((insn & 0x7FC00000U) == 0x13000000U ||
        (insn & 0x7FC00000U) == 0x53000000U ||
        (insn & 0x7FC00000U) == 0x13400000U ||
        (insn & 0x7FC00000U) == 0x53400000U) {
        const bool is64 = ((insn >> 31) & 1U) != 0U;
        const bool isUnsigned = ((insn >> 30) & 1U) != 0U;
        const unsigned width = is64 ? 64U : 32U;
        const unsigned immMask = width - 1U;
        const unsigned immr = static_cast<unsigned>((insn >> 16) & immMask);
        const unsigned imms = static_cast<unsigned>((insn >> 10) & immMask);
        const size_t rn = static_cast<size_t>((insn >> 5) & 0x1FU);
        const size_t rd = static_cast<size_t>(insn & 0x1FU);
        const uint64_t source = rn == 31U ? 0ULL : cpu.getX(rn);
        uint64_t result = 0ULL;
        if (is64) {
            result = isUnsigned ? extractUnsignedBitfield64(source, immr, imms)
                                 : extractSignedBitfield64(source, immr, imms);
        } else {
            const uint32_t value = static_cast<uint32_t>(source);
            uint32_t rotated = immr == 0U ? value
                : static_cast<uint32_t>((value >> immr) | (value << (32U - immr)));
            const unsigned fieldWidth = imms >= immr ? (imms - immr + 1U) : (imms + 1U);
            const uint32_t mask = fieldWidth == 32U ? 0xFFFFFFFFU : ((1U << fieldWidth) - 1U);
            const uint32_t field = rotated & mask;
            if (isUnsigned) result = field;
            else {
                const unsigned signBit = fieldWidth - 1U;
                const uint32_t extended = (field & (1U << signBit)) != 0U
                    ? (field | ~mask) : field;
                result = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(extended)));
            }
        }
        cpu.setX(rd, result);
        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // MADD/MSUB (32/64-bit multiply-accumulate and multiply-subtract).
    if ((insn & 0x7FE00000U) == 0x1B000000U) {
        const bool is64 = ((insn >> 31) & 1U) != 0U;
        const bool subtract = ((insn >> 15) & 1U) != 0U;
        const size_t rm = static_cast<size_t>((insn >> 16) & 0x1FU);
        const size_t ra = static_cast<size_t>((insn >> 10) & 0x1FU);
        const size_t rn = static_cast<size_t>((insn >> 5) & 0x1FU);
        const size_t rd = static_cast<size_t>(insn & 0x1FU);
        if (is64) {
            const uint64_t product = (rn == 31U ? 0ULL : cpu.getX(rn)) *
                                     (rm == 31U ? 0ULL : cpu.getX(rm));
            const uint64_t addend = ra == 31U ? 0ULL : cpu.getX(ra);
            cpu.setX(rd, subtract ? addend - product : addend + product);
        } else {
            const uint32_t product = static_cast<uint32_t>(rn == 31U ? 0ULL : cpu.getX(rn)) *
                                     static_cast<uint32_t>(rm == 31U ? 0ULL : cpu.getX(rm));
            const uint32_t addend = static_cast<uint32_t>(ra == 31U ? 0ULL : cpu.getX(ra));
            cpu.setX(rd, static_cast<uint32_t>(subtract ? addend - product : addend + product));
        }
        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // Variable shifts/rotate (LSLV, LSRV, ASRV, RORV), 32-bit and 64-bit.
    if ((insn & 0x5FE00000U) == 0x1AC00000U) {
        const bool is64 = ((insn >> 31) & 1U) != 0U;
        const uint32_t opcode = (insn >> 10) & 0x3FU;
        const size_t rm = static_cast<size_t>((insn >> 16) & 0x1FU);
        const size_t rn = static_cast<size_t>((insn >> 5) & 0x1FU);
        const size_t rd = static_cast<size_t>(insn & 0x1FU);
        const uint64_t lhs = rn == 31U ? 0ULL : cpu.getX(rn);
        const uint64_t rhs = rm == 31U ? 0ULL : cpu.getX(rm);
        uint64_t result = 0ULL;
        if (opcode == 0x02U || opcode == 0x03U) { // UDIV / SDIV
            if (is64) {
                if (rhs == 0ULL) result = 0ULL;
                else if (opcode == 0x02U) result = lhs / rhs;
                else {
                    const int64_t dividend = static_cast<int64_t>(lhs);
                    const int64_t divisor = static_cast<int64_t>(rhs);
                    result = (dividend == std::numeric_limits<int64_t>::min() && divisor == -1)
                        ? lhs : static_cast<uint64_t>(dividend / divisor);
                }
            } else {
                const uint32_t dividend = static_cast<uint32_t>(lhs);
                const uint32_t divisor = static_cast<uint32_t>(rhs);
                uint32_t quotient = 0U;
                if (divisor != 0U) {
                    if (opcode == 0x02U) quotient = dividend / divisor;
                    else {
                        const int32_t signedDividend = static_cast<int32_t>(dividend);
                        const int32_t signedDivisor = static_cast<int32_t>(divisor);
                        quotient = (signedDividend == std::numeric_limits<int32_t>::min() && signedDivisor == -1)
                            ? dividend : static_cast<uint32_t>(signedDividend / signedDivisor);
                    }
                }
                result = quotient;
            }
        } else if (opcode >= 0x08U && opcode <= 0x0BU) {
            if (is64) {
                const unsigned amount = static_cast<unsigned>(rhs & 63ULL);
                switch (opcode) {
                    case 0x08U: result = lhs << amount; break;
                    case 0x09U: result = lhs >> amount; break;
                    case 0x0AU: result = static_cast<uint64_t>(static_cast<int64_t>(lhs) >> amount); break;
                    case 0x0BU: result = applyShift64(lhs, 3U, amount); break;
                }
            } else {
                const uint32_t value = static_cast<uint32_t>(lhs);
                const unsigned amount = static_cast<unsigned>(rhs & 31ULL);
                uint32_t shifted = 0U;
                switch (opcode) {
                    case 0x08U: shifted = value << amount; break;
                    case 0x09U: shifted = value >> amount; break;
                    case 0x0AU: shifted = static_cast<uint32_t>(static_cast<int32_t>(value) >> amount); break;
                    case 0x0BU: shifted = applyShift32(value, 3U, amount); break;
                }
                result = shifted;
            }
        } else {
            res.stopReason = Aarch64StopReason::InvalidInstruction;
            return res;
        }
        cpu.setX(rd, result);
        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // Logical (shifted register) 32-bit (sf=0) & 64-bit (sf=1): AND (opc=0), ORR (opc=1), EOR (opc=2), ANDS/TST (opc=3)
    if ((insn & 0x1F200000U) == 0x0A000000U) {
        bool is64 = ((insn >> 31) & 1U) != 0U;
        uint32_t opc = (insn >> 29) & 0x3U;
        uint32_t shiftType = (insn >> 22) & 0x3U;
        unsigned imm6 = static_cast<unsigned>((insn >> 10) & 0x3FU);
        size_t rm = static_cast<size_t>((insn >> 16) & 0x1FU);
        size_t rn = static_cast<size_t>((insn >> 5) & 0x1FU);
        size_t rd = static_cast<size_t>(insn & 0x1FU);

        if (is64) {
            uint64_t lhs = (rn == 31U) ? 0ULL : cpu.getX(rn);
            uint64_t rhsRaw = (rm == 31U) ? 0ULL : cpu.getX(rm);
            uint64_t rhs = applyShift64(rhsRaw, shiftType, imm6);

            uint64_t out = 0ULL;
            if (opc == 0x0U) {
                out = lhs & rhs; // AND
            } else if (opc == 0x1U) {
                out = lhs | rhs; // ORR
            } else if (opc == 0x2U) {
                out = lhs ^ rhs; // EOR
            } else {
                out = lhs & rhs; // ANDS / TST
                updateLogicFlags64(cpu.nzcv(), out);
            }

            if (!(opc == 0x3U && rd == 31U)) {
                cpu.setX(rd, out);
            }
        } else {
            uint32_t lhs = (rn == 31U) ? 0U : static_cast<uint32_t>(cpu.getX(rn) & 0xFFFFFFFFULL);
            uint32_t rhsRaw = (rm == 31U) ? 0U : static_cast<uint32_t>(cpu.getX(rm) & 0xFFFFFFFFULL);
            uint32_t rhs = applyShift32(rhsRaw, shiftType, imm6 & 31U);

            uint32_t out = 0U;
            if (opc == 0x0U) {
                out = lhs & rhs; // ANDW
            } else if (opc == 0x1U) {
                out = lhs | rhs; // ORRW
            } else if (opc == 0x2U) {
                out = lhs ^ rhs; // EORW
            } else {
                out = lhs & rhs; // ANDSW / TSTW
                updateLogicFlags32(cpu.nzcv(), out);
            }

            if (!(opc == 0x3U && rd == 31U)) {
                cpu.setX(rd, static_cast<uint64_t>(out));
            }
        }

        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // Load/store register (unscaled immediate, signed imm9, offset mode).
    // Covers LDUR/STUR and the sign-extending LDURSB/LDURSH/LDURSW forms.
    {
        const uint32_t key = insn & 0xFFE00C00U;
        const unsigned sizeCode = (insn >> 30) & 0x3U;
        const unsigned opc = (insn >> 22) & 0x3U;
        unsigned accessBytes = 0U;
        bool isLoad = false;
        bool signExtend = false;
        unsigned destinationBits = 64U;
        const uint32_t baseKey = sizeCode == 0U ? 0x38000000U
            : sizeCode == 1U ? 0x78000000U
            : sizeCode == 2U ? 0xB8000000U : 0xF8000000U;
        if (key == baseKey || key == (baseKey | 0x00400000U) ||
            (sizeCode < 3U && (key == (baseKey | 0x00800000U) ||
                               key == (baseKey | 0x00C00000U)))) {
            accessBytes = 1U << sizeCode;
            if (opc == 0U) {
                if (key != baseKey) accessBytes = 0U;
                else isLoad = false;
            } else if (opc == 1U) {
                if (key != (baseKey | 0x00400000U)) accessBytes = 0U;
                else isLoad = true;
            } else if (sizeCode < 3U) {
                const uint32_t signedXKey = baseKey | 0x00800000U;
                const uint32_t signedWKey = baseKey | 0x00C00000U;
                if (key != signedXKey && key != signedWKey) accessBytes = 0U;
                else {
                    isLoad = true;
                    signExtend = true;
                    destinationBits = key == signedXKey ? 64U : 32U;
                }
            } else accessBytes = 0U;
        }
        if (accessBytes != 0U) {
            const size_t rn = static_cast<size_t>((insn >> 5) & 0x1FU);
            const size_t rt = static_cast<size_t>(insn & 0x1FU);
            const uint64_t base = rn == 31U ? cpu.getSp() : cpu.getX(rn);
            const int64_t offset = signExtend64((insn >> 12) & 0x1FFU, 9U);
            uint64_t address = base;
            if (offset >= 0) {
                const uint64_t amount = static_cast<uint64_t>(offset);
                if (base > UINT64_MAX - amount) { res.stopReason = Aarch64StopReason::MemoryFault; return res; }
                address = base + amount;
            } else {
                const uint64_t amount = static_cast<uint64_t>(-offset);
                if (base < amount) { res.stopReason = Aarch64StopReason::MemoryFault; return res; }
                address = base - amount;
            }
            uint8_t bytes[8]{};
            if (isLoad) {
                if (mem.readBytes(address, bytes, accessBytes) != accessBytes) {
                    res.stopReason = Aarch64StopReason::MemoryFault;
                    return res;
                }
                uint64_t value = 0ULL;
                for (unsigned i = 0; i < accessBytes; ++i)
                    value |= static_cast<uint64_t>(bytes[i]) << (i * 8U);
                if (signExtend) value = static_cast<uint64_t>(signExtend64(value, accessBytes * 8U));
                if (destinationBits == 32U) value &= 0xFFFFFFFFULL;
                cpu.setX(rt, value);
            } else {
                const uint64_t value = rt == 31U ? 0ULL : cpu.getX(rt);
                for (unsigned i = 0; i < accessBytes; ++i)
                    bytes[i] = static_cast<uint8_t>(value >> (i * 8U));
                if (mem.writeBytes(address, bytes, accessBytes) != accessBytes) {
                    res.stopReason = Aarch64StopReason::MemoryFault;
                    return res;
                }
            }
            cpu.recordInstruction();
            cpu.advancePc(4ULL);
            res.stepsExecuted = 1ULL;
            return res;
        }
    }

    // Signed byte/halfword/word loads with unsigned-immediate addressing.
    // LDRSB/LDRSH support both Wt and Xt destinations; LDRSW targets Xt.
    {
        const uint32_t op = insn & 0xFFC00000U;
        unsigned accessBytes = 0U;
        unsigned destinationBits = 0U;
        if (op == 0x39800000U) { accessBytes = 1U; destinationBits = 64U; } // LDRSB Xt
        else if (op == 0x39C00000U) { accessBytes = 1U; destinationBits = 32U; } // LDRSB Wt
        else if (op == 0x79800000U) { accessBytes = 2U; destinationBits = 64U; } // LDRSH Xt
        else if (op == 0x79C00000U) { accessBytes = 2U; destinationBits = 32U; } // LDRSH Wt
        else if (op == 0xB9800000U) { accessBytes = 4U; destinationBits = 64U; } // LDRSW Xt

        if (accessBytes != 0U) {
            const uint64_t imm12 = (insn >> 10) & 0xFFFU;
            const uint64_t address = (static_cast<size_t>((insn >> 5) & 0x1FU) == 31U
                ? cpu.getSp() : cpu.getX((insn >> 5) & 0x1FU)) + imm12 * accessBytes;
            uint8_t bytes[4]{};
            if (mem.readBytes(address, bytes, accessBytes) != accessBytes) {
                res.stopReason = Aarch64StopReason::MemoryFault;
                return res;
            }
            uint64_t raw = 0ULL;
            for (unsigned i = 0; i < accessBytes; ++i)
                raw |= static_cast<uint64_t>(bytes[i]) << (i * 8U);
            const unsigned signWidth = accessBytes * 8U;
            uint64_t value = static_cast<uint64_t>(signExtend64(raw, signWidth));
            if (destinationBits == 32U) value &= 0xFFFFFFFFULL;
            cpu.setX(insn & 0x1FU, value);
            cpu.recordInstruction();
            cpu.advancePc(4ULL);
            res.stepsExecuted = 1ULL;
            return res;
        }
    }

    // STRB / LDRB (8-bit unsigned immediate)
    if ((insn & 0xFFC00000U) == 0x39000000U || (insn & 0xFFC00000U) == 0x39400000U) {
        bool isLoad = ((insn >> 22) & 0x1U) != 0U;
        uint64_t offset = static_cast<uint64_t>((insn >> 10) & 0xFFFU);
        size_t rn = static_cast<size_t>((insn >> 5) & 0x1FU);
        size_t rt = static_cast<size_t>(insn & 0x1FU);
        uint64_t base = (rn == 31U) ? cpu.getSp() : cpu.getX(rn);
        uint64_t addr = base + offset;

        if (isLoad) {
            std::vector<uint8_t> loaded(1U, 0U);
            if (mem.readBytes(addr, loaded.data(), 1U) < 1U) {
                res.stopReason = Aarch64StopReason::MemoryFault;
                return res;
            }
            cpu.setX(rt, static_cast<uint64_t>(loaded[0]));
        } else {
            uint8_t b = (rt == 31U) ? 0U : static_cast<uint8_t>(cpu.getX(rt) & 0xFFULL);
            if (mem.writeBytes(addr, &b, 1U) < 1U) {
                res.stopReason = Aarch64StopReason::MemoryFault;
                return res;
            }
        }

        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // STRH / LDRH (16-bit unsigned immediate).
    if ((insn & 0xFFC00000U) == 0x79000000U ||
        (insn & 0xFFC00000U) == 0x79400000U) {
        const bool isLoad = ((insn >> 22) & 1U) != 0U;
        const uint64_t offset = static_cast<uint64_t>((insn >> 10) & 0xFFFU) * 2ULL;
        const size_t rn = static_cast<size_t>((insn >> 5) & 0x1FU);
        const size_t rt = static_cast<size_t>(insn & 0x1FU);
        const uint64_t base = rn == 31U ? cpu.getSp() : cpu.getX(rn);
        const uint64_t address = base + offset;
        if (isLoad) {
            uint8_t bytes[2]{};
            if (mem.readBytes(address, bytes, sizeof(bytes)) != sizeof(bytes)) {
                res.stopReason = Aarch64StopReason::MemoryFault;
                return res;
            }
            cpu.setX(rt, static_cast<uint64_t>(bytes[0]) |
                         (static_cast<uint64_t>(bytes[1]) << 8U));
        } else {
            const uint64_t value = rt == 31U ? 0ULL : cpu.getX(rt);
            const uint8_t bytes[2] = {
                static_cast<uint8_t>(value & 0xFFU),
                static_cast<uint8_t>((value >> 8U) & 0xFFU)
            };
            if (mem.writeBytes(address, bytes, sizeof(bytes)) != sizeof(bytes)) {
                res.stopReason = Aarch64StopReason::MemoryFault;
                return res;
            }
        }
        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // STRW / LDRW (32-bit unsigned immediate)
    if ((insn & 0xFFC00000U) == 0xB9000000U || (insn & 0xFFC00000U) == 0xB9400000U) {
        bool isLoad = ((insn >> 22) & 0x1U) != 0U;
        uint64_t offset = static_cast<uint64_t>((insn >> 10) & 0xFFFU) * 4ULL;
        size_t rn = static_cast<size_t>((insn >> 5) & 0x1FU);
        size_t rt = static_cast<size_t>(insn & 0x1FU);
        uint64_t base = (rn == 31U) ? cpu.getSp() : cpu.getX(rn);
        uint64_t addr = base + offset;

        if (isLoad) {
            std::vector<uint8_t> loaded(4U, 0U);
            if (mem.readBytes(addr, loaded.data(), 4U) < 4U) {
                res.stopReason = Aarch64StopReason::MemoryFault;
                return res;
            }
            cpu.setX(rt, static_cast<uint64_t>(readU32Le(loaded)));
        } else {
            uint32_t w = (rt == 31U) ? 0U : static_cast<uint32_t>(cpu.getX(rt) & 0xFFFFFFFFULL);
            std::vector<uint8_t> outBytes = writeU32Le(w);
            if (mem.writeBytes(addr, outBytes.data(), outBytes.size()) < outBytes.size()) {
                res.stopReason = Aarch64StopReason::MemoryFault;
                return res;
            }
        }

        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // LDR / STR (64-bit unsigned immediate)
    if ((insn & 0xFFC00000U) == 0xF9000000U || (insn & 0xFFC00000U) == 0xF9400000U) {
        bool isLoad = ((insn >> 22) & 0x1U) != 0U;
        uint64_t imm12 = static_cast<uint64_t>((insn >> 10) & 0xFFFU);
        uint64_t offset = imm12 * 8ULL;
        size_t rn = static_cast<size_t>((insn >> 5) & 0x1FU);
        size_t rt = static_cast<size_t>(insn & 0x1FU);
        uint64_t base = (rn == 31U) ? cpu.getSp() : cpu.getX(rn);
        uint64_t addr = base + offset;

        if (isLoad) {
            std::vector<uint8_t> loaded(8U, 0U);
            if (mem.readBytes(addr, loaded.data(), 8U) < 8U) {
                res.stopReason = Aarch64StopReason::MemoryFault;
                return res;
            }
            cpu.setX(rt, readU64Le(loaded));
        } else {
            uint64_t storeVal = (rt == 31U) ? 0ULL : cpu.getX(rt);
            std::vector<uint8_t> outBytes = writeU64Le(storeVal);
            if (mem.writeBytes(addr, outBytes.data(), outBytes.size()) < outBytes.size()) {
                res.stopReason = Aarch64StopReason::MemoryFault;
                return res;
            }
        }

        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    res.stopReason = Aarch64StopReason::InvalidInstruction;
    return res;
}

Aarch64RunResult Aarch64Runner::run(CpuContext& cpu, Memory& mem, uint64_t maxSteps) {
    Aarch64RunResult total{};
    for (uint64_t i = 0; i < maxSteps; ++i) {
        Aarch64RunResult step = stepOnce(cpu, mem);
        total.stepsExecuted += step.stepsExecuted;
        total.lastInstruction = step.lastInstruction;
        total.lastSvcImm = step.lastSvcImm;
        total.stopReason = step.stopReason;

        if (step.stopReason != Aarch64StopReason::None) {
            return total;
        }
    }
    total.stopReason = Aarch64StopReason::StepBudgetReached;
    return total;
}

    if ((insn & 0x5FE00000U) == 0x1AC00000U) {
        const bool is64 = ((insn >> 31) & 1U) != 0U;
        const uint32_t opcode = (insn >> 10) & 0x3FU;
        if (opcode < 0x08U || opcode > 0x0BU) { res.stopReason = Aarch64StopReason::InvalidInstruction; return res; }
        const size_t rm = static_cast<size_t>((insn >> 16) & 0x1FU);
        const size_t rn = static_cast<size_t>((insn >> 5) & 0x1FU);
        const size_t rd = static_cast<size_t>(insn & 0x1FU);
        const uint64_t lhs = rn == 31U ? 0ULL : cpu.getX(rn);
        const uint64_t rhs = rm == 31U ? 0ULL : cpu.getX(rm);
        uint64_t result = 0ULL;
        if (is64) {
            const unsigned amount = static_cast<unsigned>(rhs & 63ULL);
            switch (opcode) {
                case 0x08U: result = lhs << amount; break;
                case 0x09U: result = lhs >> amount; break;
                case 0x0AU: result = static_cast<uint64_t>(static_cast<int64_t>(lhs) >> amount); break;
                case 0x0BU: result = applyShift64(lhs, 3U, amount); break;
                default: res.stopReason = Aarch64StopReason::InvalidInstruction; return res;
            }
        } else {
            const uint32_t value = static_cast<uint32_t>(lhs);
            const unsigned amount = static_cast<unsigned>(rhs & 31ULL);
            uint32_t shifted = 0U;
            switch (opcode) {
                case 0x08U: shifted = value << amount; break;
                case 0x09U: shifted = value >> amount; break;
                case 0x0AU: shifted = static_cast<uint32_t>(static_cast<int32_t>(value) >> amount); break;
                case 0x0BU: shifted = applyShift32(value, 3U, amount); break;
                default: res.stopReason = Aarch64StopReason::InvalidInstruction; return res;
            }
            result = shifted;
        }
        cpu.setX(rd, result);
        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // Logical (shifted register) 32-bit (sf=0) & 64-bit (sf=1): AND (opc=0), ORR (opc=1), EOR (opc=2), ANDS/TST (opc=3)
    if ((insn & 0x1F200000U) == 0x0A000000U) {
        bool is64 = ((insn >> 31) & 1U) != 0U;
        uint32_t opc = (insn >> 29) & 0x3U;
        uint32_t shiftType = (insn >> 22) & 0x3U;
        unsigned imm6 = static_cast<unsigned>((insn >> 10) & 0x3FU);
        size_t rm = static_cast<size_t>((insn >> 16) & 0x1FU);
        size_t rn = static_cast<size_t>((insn >> 5) & 0x1FU);
        size_t rd = static_cast<size_t>(insn & 0x1FU);

        if (is64) {
            uint64_t lhs = (rn == 31U) ? 0ULL : cpu.getX(rn);
            uint64_t rhsRaw = (rm == 31U) ? 0ULL : cpu.getX(rm);
            uint64_t rhs = applyShift64(rhsRaw, shiftType, imm6);

            uint64_t out = 0ULL;
            if (opc == 0x0U) {
                out = lhs & rhs; // AND
            } else if (opc == 0x1U) {
                out = lhs | rhs; // ORR
            } else if (opc == 0x2U) {
                out = lhs ^ rhs; // EOR
            } else {
                out = lhs & rhs; // ANDS / TST
                updateLogicFlags64(cpu.nzcv(), out);
            }

            if (!(opc == 0x3U && rd == 31U)) {
                cpu.setX(rd, out);
            }
        } else {
            uint32_t lhs = (rn == 31U) ? 0U : static_cast<uint32_t>(cpu.getX(rn) & 0xFFFFFFFFULL);
            uint32_t rhsRaw = (rm == 31U) ? 0U : static_cast<uint32_t>(cpu.getX(rm) & 0xFFFFFFFFULL);
            uint32_t rhs = applyShift32(rhsRaw, shiftType, imm6 & 31U);

            uint32_t out = 0U;
            if (opc == 0x0U) {
                out = lhs & rhs; // ANDW
            } else if (opc == 0x1U) {
                out = lhs | rhs; // ORRW
            } else if (opc == 0x2U) {
                out = lhs ^ rhs; // EORW
            } else {
                out = lhs & rhs; // ANDSW / TSTW
                updateLogicFlags32(cpu.nzcv(), out);
            }

            if (!(opc == 0x3U && rd == 31U)) {
                cpu.setX(rd, static_cast<uint64_t>(out));
            }
        }

        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // Load/store register (unscaled immediate, signed imm9, offset mode).
    // Covers LDUR/STUR and the sign-extending LDURSB/LDURSH/LDURSW forms.
    {
        const uint32_t key = insn & 0xFFE00C00U;
        const unsigned sizeCode = (insn >> 30) & 0x3U;
        const unsigned opc = (insn >> 22) & 0x3U;
        unsigned accessBytes = 0U;
        bool isLoad = false;
        bool signExtend = false;
        unsigned destinationBits = 64U;
        const uint32_t baseKey = sizeCode == 0U ? 0x38000000U
            : sizeCode == 1U ? 0x78000000U
            : sizeCode == 2U ? 0xB8000000U : 0xF8000000U;
        if (key == baseKey || key == (baseKey | 0x00400000U) ||
            (sizeCode < 3U && (key == (baseKey | 0x00800000U) ||
                               key == (baseKey | 0x00C00000U)))) {
            accessBytes = 1U << sizeCode;
            if (opc == 0U) {
                if (key != baseKey) accessBytes = 0U;
                else isLoad = false;
            } else if (opc == 1U) {
                if (key != (baseKey | 0x00400000U)) accessBytes = 0U;
                else isLoad = true;
            } else if (sizeCode < 3U) {
                const uint32_t signedXKey = baseKey | 0x00800000U;
                const uint32_t signedWKey = baseKey | 0x00C00000U;
                if (key != signedXKey && key != signedWKey) accessBytes = 0U;
                else {
                    isLoad = true;
                    signExtend = true;
                    destinationBits = key == signedXKey ? 64U : 32U;
                }
            } else accessBytes = 0U;
        }
        if (accessBytes != 0U) {
            const size_t rn = static_cast<size_t>((insn >> 5) & 0x1FU);
            const size_t rt = static_cast<size_t>(insn & 0x1FU);
            const uint64_t base = rn == 31U ? cpu.getSp() : cpu.getX(rn);
            const int64_t offset = signExtend64((insn >> 12) & 0x1FFU, 9U);
            uint64_t address = base;
            if (offset >= 0) {
                const uint64_t amount = static_cast<uint64_t>(offset);
                if (base > UINT64_MAX - amount) { res.stopReason = Aarch64StopReason::MemoryFault; return res; }
                address = base + amount;
            } else {
                const uint64_t amount = static_cast<uint64_t>(-offset);
                if (base < amount) { res.stopReason = Aarch64StopReason::MemoryFault; return res; }
                address = base - amount;
            }
            uint8_t bytes[8]{};
            if (isLoad) {
                if (mem.readBytes(address, bytes, accessBytes) != accessBytes) {
                    res.stopReason = Aarch64StopReason::MemoryFault;
                    return res;
                }
                uint64_t value = 0ULL;
                for (unsigned i = 0; i < accessBytes; ++i)
                    value |= static_cast<uint64_t>(bytes[i]) << (i * 8U);
                if (signExtend) value = static_cast<uint64_t>(signExtend64(value, accessBytes * 8U));
                if (destinationBits == 32U) value &= 0xFFFFFFFFULL;
                cpu.setX(rt, value);
            } else {
                const uint64_t value = rt == 31U ? 0ULL : cpu.getX(rt);
                for (unsigned i = 0; i < accessBytes; ++i)
                    bytes[i] = static_cast<uint8_t>(value >> (i * 8U));
                if (mem.writeBytes(address, bytes, accessBytes) != accessBytes) {
                    res.stopReason = Aarch64StopReason::MemoryFault;
                    return res;
                }
            }
            cpu.recordInstruction();
            cpu.advancePc(4ULL);
            res.stepsExecuted = 1ULL;
            return res;
        }
    }

    // Signed byte/halfword/word loads with unsigned-immediate addressing.
    // LDRSB/LDRSH support both Wt and Xt destinations; LDRSW targets Xt.
    {
        const uint32_t op = insn & 0xFFC00000U;
        unsigned accessBytes = 0U;
        unsigned destinationBits = 0U;
        if (op == 0x39800000U) { accessBytes = 1U; destinationBits = 64U; } // LDRSB Xt
        else if (op == 0x39C00000U) { accessBytes = 1U; destinationBits = 32U; } // LDRSB Wt
        else if (op == 0x79800000U) { accessBytes = 2U; destinationBits = 64U; } // LDRSH Xt
        else if (op == 0x79C00000U) { accessBytes = 2U; destinationBits = 32U; } // LDRSH Wt
        else if (op == 0xB9800000U) { accessBytes = 4U; destinationBits = 64U; } // LDRSW Xt

        if (accessBytes != 0U) {
            const uint64_t imm12 = (insn >> 10) & 0xFFFU;
            const uint64_t address = (static_cast<size_t>((insn >> 5) & 0x1FU) == 31U
                ? cpu.getSp() : cpu.getX((insn >> 5) & 0x1FU)) + imm12 * accessBytes;
            uint8_t bytes[4]{};
            if (mem.readBytes(address, bytes, accessBytes) != accessBytes) {
                res.stopReason = Aarch64StopReason::MemoryFault;
                return res;
            }
            uint64_t raw = 0ULL;
            for (unsigned i = 0; i < accessBytes; ++i)
                raw |= static_cast<uint64_t>(bytes[i]) << (i * 8U);
            const unsigned signWidth = accessBytes * 8U;
            uint64_t value = static_cast<uint64_t>(signExtend64(raw, signWidth));
            if (destinationBits == 32U) value &= 0xFFFFFFFFULL;
            cpu.setX(insn & 0x1FU, value);
            cpu.recordInstruction();
            cpu.advancePc(4ULL);
            res.stepsExecuted = 1ULL;
            return res;
        }
    }

    // STRB / LDRB (8-bit unsigned immediate)
    if ((insn & 0xFFC00000U) == 0x39000000U || (insn & 0xFFC00000U) == 0x39400000U) {
        bool isLoad = ((insn >> 22) & 0x1U) != 0U;
        uint64_t offset = static_cast<uint64_t>((insn >> 10) & 0xFFFU);
        size_t rn = static_cast<size_t>((insn >> 5) & 0x1FU);
        size_t rt = static_cast<size_t>(insn & 0x1FU);
        uint64_t base = (rn == 31U) ? cpu.getSp() : cpu.getX(rn);
        uint64_t addr = base + offset;

        if (isLoad) {
            std::vector<uint8_t> loaded(1U, 0U);
            if (mem.readBytes(addr, loaded.data(), 1U) < 1U) {
                res.stopReason = Aarch64StopReason::MemoryFault;
                return res;
            }
            cpu.setX(rt, static_cast<uint64_t>(loaded[0]));
        } else {
            uint8_t b = (rt == 31U) ? 0U : static_cast<uint8_t>(cpu.getX(rt) & 0xFFULL);
            if (mem.writeBytes(addr, &b, 1U) < 1U) {
                res.stopReason = Aarch64StopReason::MemoryFault;
                return res;
            }
        }

        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // STRH / LDRH (16-bit unsigned immediate).
    if ((insn & 0xFFC00000U) == 0x79000000U ||
        (insn & 0xFFC00000U) == 0x79400000U) {
        const bool isLoad = ((insn >> 22) & 1U) != 0U;
        const uint64_t offset = static_cast<uint64_t>((insn >> 10) & 0xFFFU) * 2ULL;
        const size_t rn = static_cast<size_t>((insn >> 5) & 0x1FU);
        const size_t rt = static_cast<size_t>(insn & 0x1FU);
        const uint64_t base = rn == 31U ? cpu.getSp() : cpu.getX(rn);
        const uint64_t address = base + offset;
        if (isLoad) {
            uint8_t bytes[2]{};
            if (mem.readBytes(address, bytes, sizeof(bytes)) != sizeof(bytes)) {
                res.stopReason = Aarch64StopReason::MemoryFault;
                return res;
            }
            cpu.setX(rt, static_cast<uint64_t>(bytes[0]) |
                         (static_cast<uint64_t>(bytes[1]) << 8U));
        } else {
            const uint64_t value = rt == 31U ? 0ULL : cpu.getX(rt);
            const uint8_t bytes[2] = {
                static_cast<uint8_t>(value & 0xFFU),
                static_cast<uint8_t>((value >> 8U) & 0xFFU)
            };
            if (mem.writeBytes(address, bytes, sizeof(bytes)) != sizeof(bytes)) {
                res.stopReason = Aarch64StopReason::MemoryFault;
                return res;
            }
        }
        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // STRW / LDRW (32-bit unsigned immediate)
    if ((insn & 0xFFC00000U) == 0xB9000000U || (insn & 0xFFC00000U) == 0xB9400000U) {
        bool isLoad = ((insn >> 22) & 0x1U) != 0U;
        uint64_t offset = static_cast<uint64_t>((insn >> 10) & 0xFFFU) * 4ULL;
        size_t rn = static_cast<size_t>((insn >> 5) & 0x1FU);
        size_t rt = static_cast<size_t>(insn & 0x1FU);
        uint64_t base = (rn == 31U) ? cpu.getSp() : cpu.getX(rn);
        uint64_t addr = base + offset;

        if (isLoad) {
            std::vector<uint8_t> loaded(4U, 0U);
            if (mem.readBytes(addr, loaded.data(), 4U) < 4U) {
                res.stopReason = Aarch64StopReason::MemoryFault;
                return res;
            }
            cpu.setX(rt, static_cast<uint64_t>(readU32Le(loaded)));
        } else {
            uint32_t w = (rt == 31U) ? 0U : static_cast<uint32_t>(cpu.getX(rt) & 0xFFFFFFFFULL);
            std::vector<uint8_t> outBytes = writeU32Le(w);
            if (mem.writeBytes(addr, outBytes.data(), outBytes.size()) < outBytes.size()) {
                res.stopReason = Aarch64StopReason::MemoryFault;
                return res;
            }
        }

        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    // LDR / STR (64-bit unsigned immediate)
    if ((insn & 0xFFC00000U) == 0xF9000000U || (insn & 0xFFC00000U) == 0xF9400000U) {
        bool isLoad = ((insn >> 22) & 0x1U) != 0U;
        uint64_t imm12 = static_cast<uint64_t>((insn >> 10) & 0xFFFU);
        uint64_t offset = imm12 * 8ULL;
        size_t rn = static_cast<size_t>((insn >> 5) & 0x1FU);
        size_t rt = static_cast<size_t>(insn & 0x1FU);
        uint64_t base = (rn == 31U) ? cpu.getSp() : cpu.getX(rn);
        uint64_t addr = base + offset;

        if (isLoad) {
            std::vector<uint8_t> loaded(8U, 0U);
            if (mem.readBytes(addr, loaded.data(), 8U) < 8U) {
                res.stopReason = Aarch64StopReason::MemoryFault;
                return res;
            }
            cpu.setX(rt, readU64Le(loaded));
        } else {
            uint64_t storeVal = (rt == 31U) ? 0ULL : cpu.getX(rt);
            std::vector<uint8_t> outBytes = writeU64Le(storeVal);
            if (mem.writeBytes(addr, outBytes.data(), outBytes.size()) < outBytes.size()) {
                res.stopReason = Aarch64StopReason::MemoryFault;
                return res;
            }
        }

        cpu.recordInstruction();
        cpu.advancePc(4ULL);
        res.stepsExecuted = 1ULL;
        return res;
    }

    res.stopReason = Aarch64StopReason::InvalidInstruction;
    return res;
}

Aarch64RunResult Aarch64Runner::run(CpuContext& cpu, Memory& mem, uint64_t maxSteps) {
    Aarch64RunResult total{};
    for (uint64_t i = 0; i < maxSteps; ++i) {
        Aarch64RunResult step = stepOnce(cpu, mem);
        total.stepsExecuted += step.stepsExecuted;
        total.lastInstruction = step.lastInstruction;
        total.lastSvcImm = step.lastSvcImm;
        total.stopReason = step.stopReason;

        if (step.stopReason != Aarch64StopReason::None) {
            return total;
        }
    }
    total.stopReason = Aarch64StopReason::StepBudgetReached;
    return total;
}
