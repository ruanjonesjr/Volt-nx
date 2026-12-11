#include "aarch64_decoder.h"
#include <sstream>

DecodedAarch64 decodeAarch64(uint32_t raw, uint64_t pc) {
    DecodedAarch64 out;
    out.raw = raw;

    if (raw == 0xD503201F) {
        out.kind = Aarch64InstKind::Nop;
        out.mnemonic = "nop";
        return out;
    }

    if (raw == 0xD65F03C0) {
        out.kind = Aarch64InstKind::Ret;
        out.rn = 30;
        out.mnemonic = "ret";
        return out;
    }

    // REV16 (opc=00 -> 0x5AC00400), REV32 (opc=01 -> 0x5AC00800), REV64 (sf=1, opc=10 -> 0xDAC00C00)
    if ((raw & 0x7FFFFC00) == 0x5AC00400 ||
        (raw & 0x7FFFFC00) == 0x5AC00800 ||
        (raw & 0xFFFFFC00) == 0xDAC00C00) {
        out.kind = Aarch64InstKind::ReverseBytes;
        out.is64Bit = ((raw >> 31) & 1U) != 0U;
        out.rd = raw & 0x1FU;
        out.rn = (raw >> 5) & 0x1FU;
        uint8_t opc = static_cast<uint8_t>((raw >> 10) & 0x3U);
        out.revMode = opc;
        const char p = out.is64Bit ? 'x' : 'w';
        const char* name = (opc == 0U) ? "rev16" : ((opc == 1U) ? "rev32" : "rev");
        std::ostringstream oss;
        oss << name << " " << p << static_cast<int>(out.rd) << ", " << p << static_cast<int>(out.rn);
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0xFFFFFC1F) == 0xD61F0000 || (raw & 0xFFFFFC1F) == 0xD63F0000) {
        out.kind = Aarch64InstKind::BranchReg;
        out.rn = static_cast<uint8_t>((raw >> 5) & 0x1FU);
        out.isCall = ((raw & 0xFFFFFC1F) == 0xD63F0000);
        std::ostringstream oss;
        oss << (out.isCall ? "blr x" : "br x") << static_cast<int>(out.rn);
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0x7FE07C00) == 0x1AC02000) {
        out.kind = Aarch64InstKind::ShiftReg;
        out.is64Bit = ((raw >> 31) & 1U) != 0U;
        out.rd = raw & 0x1FU;
        out.rn = (raw >> 5) & 0x1FU;
        out.rm = (raw >> 16) & 0x1FU;
        uint8_t op2 = static_cast<uint8_t>((raw >> 10) & 0x3U);
        const char* sName = "lsl";
        if (op2 == 0U) {
            out.shiftType = Aarch64ShiftType::Lsl;
            sName = "lsl";
        } else if (op2 == 1U) {
            out.shiftType = Aarch64ShiftType::Lsr;
            sName = "lsr";
        } else {
            out.shiftType = Aarch64ShiftType::Asr;
            sName = "asr";
        }
        const char p = out.is64Bit ? 'x' : 'w';
        std::ostringstream oss;
        oss << sName << " " << p << static_cast<int>(out.rd)
            << ", " << p << static_cast<int>(out.rn)
            << ", " << p << static_cast<int>(out.rm);
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0x7FE00C00) == 0x1A800000) {
        out.kind = Aarch64InstKind::CondSelect;
        out.is64Bit = ((raw >> 31) & 1U) != 0U;
        out.rd = raw & 0x1FU;
        out.rn = (raw >> 5) & 0x1FU;
        out.rm = (raw >> 16) & 0x1FU;
        out.cond = static_cast<uint8_t>((raw >> 12) & 0xFU);
        const char p = out.is64Bit ? 'x' : 'w';
        std::ostringstream oss;
        oss << "csel " << p << static_cast<int>(out.rd)
            << ", " << p << static_cast<int>(out.rn)
            << ", " << p << static_cast<int>(out.rm)
            << ", cond#0x" << std::hex << static_cast<int>(out.cond);
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0xFFE0001F) == 0xD4000001) {
        out.kind = Aarch64InstKind::Svc;
        out.imm = (raw >> 5) & 0xFFFF;
        std::ostringstream oss;
        oss << "svc #0x" << std::hex << out.imm;
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0xFC000000) == 0x14000000) {
        out.kind = Aarch64InstKind::BranchImm;
        int32_t imm26 = static_cast<int32_t>(raw & 0x03FFFFFF);
        if (imm26 & 0x02000000) imm26 |= ~0x03FFFFFF;
        out.imm = static_cast<uint64_t>(static_cast<int64_t>(imm26) << 2);
        std::ostringstream oss;
        oss << "b #0x" << std::hex << out.imm;
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0xFC000000) == 0x94000000) {
        out.kind = Aarch64InstKind::CallImm;
        int32_t imm26 = static_cast<int32_t>(raw & 0x03FFFFFF);
        if (imm26 & 0x02000000) imm26 |= ~0x03FFFFFF;
        out.imm = static_cast<uint64_t>(static_cast<int64_t>(imm26) << 2);
        std::ostringstream oss;
        oss << "bl #0x" << std::hex << out.imm;
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0xFF000010) == 0x54000000) {
        out.kind = Aarch64InstKind::BranchCond;
        uint8_t cond = raw & 0xF;
        out.cond = cond;
        int32_t imm19 = static_cast<int32_t>((raw >> 5) & 0x7FFFF);
        if (imm19 & 0x40000) imm19 |= ~0x7FFFF;
        out.imm = static_cast<uint64_t>(static_cast<int64_t>(imm19) << 2);
        const char* condNames[16] = {
            "eq", "ne", "cs", "cc", "mi", "pl", "vs", "vc",
            "hi", "ls", "ge", "lt", "gt", "le", "al", "nv"
        };
        std::ostringstream oss;
        oss << "b." << condNames[cond] << " #0x" << std::hex << out.imm;
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0x7E000000) == 0x34000000) {
        out.kind = Aarch64InstKind::CompareAndBranch;
        out.is64Bit = ((raw >> 31) & 1U) != 0U;
        out.isNonZero = ((raw >> 24) & 1U) != 0U;
        out.rd = raw & 0x1FU;
        int64_t imm19 = static_cast<int64_t>((raw >> 5) & 0x7FFFFULL);
        if (imm19 & (1LL << 18)) {
            imm19 |= ~((1LL << 19) - 1);
        }
        out.imm = static_cast<uint64_t>(imm19 << 2);
        std::ostringstream oss;
        oss << (out.isNonZero ? "cbnz " : "cbz ")
            << (out.is64Bit ? "x" : "w") << static_cast<int>(out.rd)
            << ", #0x" << std::hex << out.imm;
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0x7F200000) == 0x6A000000) {
        out.kind = Aarch64InstKind::TestReg;
        out.is64Bit = ((raw >> 31) & 1U) != 0U;
        out.rd = raw & 0x1FU;
        out.rn = (raw >> 5) & 0x1FU;
        out.rm = (raw >> 16) & 0x1FU;
        out.imm = (raw >> 10) & 0x3FU;
        const char p = out.is64Bit ? 'x' : 'w';
        std::ostringstream oss;
        oss << (out.rd == 31U ? "tst " : "ands ")
            << (out.rd == 31U ? "" : (std::string(1, p) + std::to_string(out.rd) + ", "))
            << p << static_cast<int>(out.rn) << ", " << p << static_cast<int>(out.rm);
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0x7F200000) == 0x2A000000) {
        uint8_t opc = static_cast<uint8_t>((raw >> 29) & 0x3U);
        bool neg = ((raw >> 21) & 1U) != 0U;
        if (!neg && (opc == 0U || opc == 1U || opc == 2U)) {
            out.kind = Aarch64InstKind::LogicalReg;
            out.is64Bit = ((raw >> 31) & 1U) != 0U;
            out.rd = raw & 0x1FU;
            out.rn = (raw >> 5) & 0x1FU;
            out.rm = (raw >> 16) & 0x1FU;
            out.imm = (raw >> 10) & 0x3FU;
            const char* opName = "and";
            if (opc == 0U) {
                out.logicalOp = Aarch64LogicalOp::And;
                opName = "and";
            } else if (opc == 1U) {
                out.logicalOp = Aarch64LogicalOp::Orr;
                opName = "orr";
            } else {
                out.logicalOp = Aarch64LogicalOp::Eor;
                opName = "eor";
            }
            const char p = out.is64Bit ? 'x' : 'w';
            std::ostringstream oss;
            oss << opName << " " << p << static_cast<int>(out.rd)
                << ", " << p << static_cast<int>(out.rn)
                << ", " << p << static_cast<int>(out.rm);
            if (out.imm != 0) {
                oss << ", lsl #" << std::dec << out.imm;
            }
            out.mnemonic = oss.str();
            return out;
        }
    }

    if ((raw & 0x7F200000) == 0x2B000000) {
        out.kind = Aarch64InstKind::CompareReg;
        out.is64Bit = ((raw >> 31) & 1U) != 0U;
        out.isSub = ((raw >> 30) & 1U) != 0U;
        out.rd = raw & 0x1FU;
        out.rn = (raw >> 5) & 0x1FU;
        out.rm = (raw >> 16) & 0x1FU;
        out.imm = (raw >> 10) & 0x3FU;
        const char p = out.is64Bit ? 'x' : 'w';
        std::ostringstream oss;
        if (out.rd == 31U) {
            oss << (out.isSub ? "cmp " : "cmn ")
                << p << static_cast<int>(out.rn) << ", " << p << static_cast<int>(out.rm);
        } else {
            oss << (out.isSub ? "subs " : "adds ")
                << p << static_cast<int>(out.rd) << ", "
                << p << static_cast<int>(out.rn) << ", "
                << p << static_cast<int>(out.rm);
        }
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0x1F200000) == 0x0B000000) {
        out.kind = Aarch64InstKind::AddSubReg;
        out.is64Bit = ((raw >> 31) & 1U) != 0U;
        out.isSub = ((raw >> 30) & 1U) != 0U;
        out.rd = raw & 0x1FU;
        out.rn = (raw >> 5) & 0x1FU;
        out.rm = (raw >> 16) & 0x1FU;
        out.imm = (raw >> 10) & 0x3FU;
        const char p = out.is64Bit ? 'x' : 'w';
        std::ostringstream oss;
        oss << (out.isSub ? "sub " : "add ")
            << p << static_cast<int>(out.rd) << ", "
            << p << static_cast<int>(out.rn) << ", "
            << p << static_cast<int>(out.rm);
        if (out.imm != 0) {
            oss << ", lsl #" << std::dec << out.imm;
        }
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0x7EC00000) == 0x28000000 && (((raw >> 31) & 1U) == 1U)) {
        out.kind = Aarch64InstKind::LoadStorePair64;
        out.isLoad = ((raw >> 22) & 1U) != 0U;
        out.rd = raw & 0x1FU;
        out.rn = (raw >> 5) & 0x1FU;
        out.rt2 = (raw >> 10) & 0x1FU;
        int64_t imm7 = static_cast<int64_t>((raw >> 15) & 0x7FULL);
        if (imm7 & (1LL << 6)) {
            imm7 |= ~((1LL << 7) - 1);
        }
        int64_t offsetBytes = imm7 * 8LL;
        out.imm = static_cast<uint64_t>(offsetBytes);
        std::ostringstream oss;
        oss << (out.isLoad ? "ldp x" : "stp x")
            << static_cast<int>(out.rd) << ", x" << static_cast<int>(out.rt2)
            << ", [x" << static_cast<int>(out.rn) << ", #" << offsetBytes << "]";
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0x9F000000) == 0x90000000) {
        out.kind = Aarch64InstKind::AdrpImm;
        out.rd = raw & 0x1F;
        uint64_t immlo = (raw >> 29) & 0x3ULL;
        uint64_t immhi = (raw >> 5) & 0x7FFFFULL;
        int64_t imm21 = static_cast<int64_t>((immhi << 2) | immlo);
        if (imm21 & (1LL << 20)) {
            imm21 |= ~((1LL << 21) - 1);
        }
        uint64_t pageBase = pc & ~0xFFFULL;
        out.imm = static_cast<uint64_t>(static_cast<int64_t>(pageBase) + (imm21 << 12));
        std::ostringstream oss;
        oss << "adrp x" << static_cast<int>(out.rd) << ", #0x" << std::hex << out.imm;
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0x7F800000) == 0x12800000) {
        out.kind = Aarch64InstKind::MoveNeg;
        out.is64Bit = ((raw >> 31) & 1U) != 0U;
        out.rd = raw & 0x1F;
        uint64_t imm16 = (raw >> 5) & 0xFFFFULL;
        uint8_t hw = static_cast<uint8_t>((raw >> 21) & 0x3U);
        out.shiftHw = hw;
        uint64_t val = ~(imm16 << (hw * 16U));
        if (!out.is64Bit) {
            val &= 0xFFFFFFFFULL;
        }
        out.imm = val;
        std::ostringstream oss;
        oss << "movn " << (out.is64Bit ? "x" : "w") << static_cast<int>(out.rd)
            << ", #0x" << std::hex << out.imm;
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0x7F800000) == 0x52800000) {
        out.kind = Aarch64InstKind::MoveWide;
        out.is64Bit = ((raw >> 31) & 1U) != 0U;
        out.rd = raw & 0x1F;
        uint64_t imm16 = (raw >> 5) & 0xFFFFULL;
        uint8_t hw = static_cast<uint8_t>((raw >> 21) & 0x3U);
        out.shiftHw = hw;
        out.imm = imm16 << (hw * 16U);
        std::ostringstream oss;
        oss << "movz x" << static_cast<int>(out.rd) << ", #0x" << std::hex << out.imm;
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0x7F800000) == 0x72800000) {
        out.kind = Aarch64InstKind::MoveKeep;
        out.rd = raw & 0x1F;
        uint64_t imm16 = (raw >> 5) & 0xFFFFULL;
        uint8_t hw = static_cast<uint8_t>((raw >> 21) & 0x3U);
        out.shiftHw = hw;
        out.imm = imm16;
        std::ostringstream oss;
        oss << "movk x" << static_cast<int>(out.rd) << ", #0x" << std::hex << imm16
            << ", lsl #" << std::dec << (hw * 16U);
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0x7F000000) == 0x71000000) {
        out.kind = Aarch64InstKind::CompareImm;
        out.is64Bit = ((raw >> 31) & 1U) != 0U;
        out.rd = raw & 0x1F;
        out.rn = (raw >> 5) & 0x1F;
        out.imm = (raw >> 10) & 0xFFF;
        if (((raw >> 22) & 1U) != 0U) out.imm <<= 12U;
        std::ostringstream oss;
        if (out.rd == 31) {
            oss << "cmp " << (out.is64Bit ? "x" : "w") << static_cast<int>(out.rn)
                << ", #0x" << std::hex << out.imm;
        } else {
            oss << "subs " << (out.is64Bit ? "x" : "w") << static_cast<int>(out.rd)
                << ", " << (out.is64Bit ? "x" : "w") << static_cast<int>(out.rn)
                << ", #0x" << std::hex << out.imm;
        }
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0x7F800000) == 0x33000000) {
        out.is64Bit = ((raw >> 31) & 1U) != 0U;
        out.rd = raw & 0x1FU;
        out.rn = (raw >> 5) & 0x1FU;
        uint32_t immr = (raw >> 16) & 0x3FU;
        uint32_t imms = (raw >> 10) & 0x3FU;
        uint32_t width = out.is64Bit ? 64U : 32U;
        out.kind = Aarch64InstKind::BitfieldInsert;
        out.imm = (width - immr) % width;
        out.widthBits = static_cast<uint8_t>((imms + 1U) < width ? (imms + 1U) : 1U);
        std::ostringstream oss;
        oss << "bfi x" << static_cast<int>(out.rd) << ", x" << static_cast<int>(out.rn)
            << ", #" << out.imm << ", #" << static_cast<int>(out.widthBits);
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0x7F800000) == 0x13000000) {
        out.kind = Aarch64InstKind::ShiftArithImm;
        out.is64Bit = ((raw >> 31) & 1U) != 0U;
        out.rd = raw & 0x1FU;
        out.rn = (raw >> 5) & 0x1FU;
        out.imm = (raw >> 16) & 0x3FU;
        std::ostringstream oss;
        oss << "asr " << (out.is64Bit ? "x" : "w") << static_cast<int>(out.rd)
            << ", " << (out.is64Bit ? "x" : "w") << static_cast<int>(out.rn)
            << ", #" << std::dec << out.imm;
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0x7F800000) == 0x53000000) {
        out.is64Bit = ((raw >> 31) & 1) != 0;
        out.rd = raw & 0x1F;
        out.rn = (raw >> 5) & 0x1F;
        uint32_t immr = (raw >> 16) & 0x3F;
        uint32_t imms = (raw >> 10) & 0x3F;
        uint32_t width = out.is64Bit ? 64U : 32U;
        std::ostringstream oss;
        if (imms == width - 1) {
            out.kind = Aarch64InstKind::ShiftImm;
            out.imm = immr;
            oss << "lsr x" << static_cast<int>(out.rd) << ", x" << static_cast<int>(out.rn)
                << ", #" << out.imm;
        } else if (imms >= immr) {
            out.kind = Aarch64InstKind::BitfieldExtractUnsigned;
            out.imm = immr;
            out.widthBits = static_cast<uint8_t>((imms - immr) + 1U);
            oss << "ubfx x" << static_cast<int>(out.rd) << ", x" << static_cast<int>(out.rn)
                << ", #" << out.imm << ", #" << static_cast<int>(out.widthBits);
        } else {
            out.kind = Aarch64InstKind::ShiftImm;
            out.imm = (width - immr) % width;
            oss << "lsl x" << static_cast<int>(out.rd) << ", x" << static_cast<int>(out.rn)
                << ", #" << out.imm;
        }
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0x7F000000) == 0x11000000) {
        out.kind = Aarch64InstKind::AddSubImm;
        bool isSub = ((raw >> 30) & 1) != 0;
        out.is64Bit = ((raw >> 31) & 1U) != 0U;
        out.isSub = isSub;
        out.rd = raw & 0x1F;
        out.rn = (raw >> 5) & 0x1F;
        out.imm = (raw >> 10) & 0xFFF;
        if (((raw >> 22) & 1U) != 0U) out.imm <<= 12U;
        std::ostringstream oss;
        oss << (isSub ? "sub" : "add") << (out.is64Bit ? " x" : " w")
            << static_cast<int>(out.rd) << ", " << (out.is64Bit ? "x" : "w")
            << static_cast<int>(out.rn) << ", #0x" << std::hex << out.imm;
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0xFFC00000) == 0x39800000) {
        out.kind = Aarch64InstKind::LoadSignedByte8;
        out.is64Bit = true;
        out.isLoad = true;
        out.rd = raw & 0x1FU;
        out.rn = (raw >> 5) & 0x1FU;
        out.imm = ((raw >> 10) & 0xFFFULL);
        std::ostringstream oss;
        oss << "ldrsb x" << static_cast<int>(out.rd)
            << ", [x" << static_cast<int>(out.rn) << ", #0x" << std::hex << out.imm << "]";
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0xFFC00000) == 0x79800000) {
        out.kind = Aarch64InstKind::LoadSignedHalf16;
        out.is64Bit = true;
        out.isLoad = true;
        out.rd = raw & 0x1FU;
        out.rn = (raw >> 5) & 0x1FU;
        out.imm = ((raw >> 10) & 0xFFFULL) * 2ULL;
        std::ostringstream oss;
        oss << "ldrsh x" << static_cast<int>(out.rd)
            << ", [x" << static_cast<int>(out.rn) << ", #0x" << std::hex << out.imm << "]";
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0xFFC00000) == 0x39400000 || (raw & 0xFFC00000) == 0x39000000) {
        out.kind = Aarch64InstKind::LoadStoreByte8;
        out.is64Bit = false;
        out.isLoad = ((raw >> 22) & 1U) != 0U;
        out.rd = raw & 0x1FU;
        out.rn = (raw >> 5) & 0x1FU;
        out.imm = ((raw >> 10) & 0xFFFULL);
        std::ostringstream oss;
        oss << (out.isLoad ? "ldrb w" : "strb w") << static_cast<int>(out.rd)
            << ", [x" << static_cast<int>(out.rn) << ", #0x" << std::hex << out.imm << "]";
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0xFFC00000) == 0x79400000 || (raw & 0xFFC00000) == 0x79000000) {
        out.kind = Aarch64InstKind::LoadStoreHalf16;
        out.is64Bit = false;
        out.isLoad = ((raw >> 22) & 1U) != 0U;
        out.rd = raw & 0x1FU;
        out.rn = (raw >> 5) & 0x1FU;
        out.imm = ((raw >> 10) & 0xFFFULL) * 2ULL;
        std::ostringstream oss;
        oss << (out.isLoad ? "ldrh w" : "strh w") << static_cast<int>(out.rd)
            << ", [x" << static_cast<int>(out.rn) << ", #0x" << std::hex << out.imm << "]";
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0xFFC00000) == 0xB9800000) {
        out.kind = Aarch64InstKind::LoadSignedWord32;
        out.is64Bit = true;
        out.isLoad = true;
        out.rd = raw & 0x1FU;
        out.rn = (raw >> 5) & 0x1FU;
        out.imm = ((raw >> 10) & 0xFFFULL) * 4ULL;
        std::ostringstream oss;
        oss << "ldrsw x" << static_cast<int>(out.rd)
            << ", [x" << static_cast<int>(out.rn) << ", #0x" << std::hex << out.imm << "]";
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0xFFC00000) == 0xB9400000 || (raw & 0xFFC00000) == 0xB9000000) {
        out.kind = Aarch64InstKind::LoadStoreImm32;
        out.is64Bit = false;
        out.isLoad = ((raw >> 22) & 1U) != 0U;
        out.rd = raw & 0x1FU;
        out.rn = (raw >> 5) & 0x1FU;
        out.imm = ((raw >> 10) & 0xFFFULL) * 4ULL;
        std::ostringstream oss;
        oss << (out.isLoad ? "ldr w" : "str w") << static_cast<int>(out.rd)
            << ", [x" << static_cast<int>(out.rn) << ", #0x" << std::hex << out.imm << "]";
        out.mnemonic = oss.str();
        return out;
    }

    if ((raw & 0x3FC00000) == 0x39400000 || (raw & 0x3FC00000) == 0x39000000) {
        out.kind = Aarch64InstKind::LoadStoreImm64;
        out.is64Bit = true;
        out.isLoad = ((raw >> 22) & 1) != 0;
        out.rd = raw & 0x1F;
        out.rn = (raw >> 5) & 0x1F;
        out.imm = ((raw >> 10) & 0xFFF) * 8ULL;
        std::ostringstream oss;
        oss << (out.isLoad ? "ldr" : "str") << " x" << static_cast<int>(out.rd)
            << ", [x" << static_cast<int>(out.rn) << ", #0x" << std::hex << out.imm << "]";
        out.mnemonic = oss.str();
        return out;
    }

    std::ostringstream oss;
    oss << ".word 0x" << std::hex << raw;
    out.mnemonic = oss.str();
    return out;
}
