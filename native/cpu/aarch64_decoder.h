#pragma once
#include <cstdint>
#include <string>

enum class Aarch64InstKind {
    Unknown,
    Nop,
    Ret,
    Svc,
    BranchImm,
    BranchReg,
    CallImm,
    BranchCond,
    CondSelect,
    CompareAndBranch,
    AddSubImm,
    AddSubReg,
    CompareImm,
    CompareReg,
    LogicalReg,
    TestReg,
    ShiftImm,
    ShiftArithImm,
    ShiftReg,
    BitfieldExtractUnsigned,
    BitfieldInsert,
    ReverseBytes,
    MoveWide,
    MoveNeg,
    MoveKeep,
    AdrpImm,
    LoadSignedByte8,
    LoadSignedHalf16,
    LoadSignedWord32,
    LoadStoreByte8,
    LoadStoreHalf16,
    LoadStoreImm32,
    LoadStoreImm64,
    LoadStorePair64
};

enum class Aarch64LogicalOp {
    And,
    Orr,
    Eor
};

enum class Aarch64ShiftType {
    Lsl,
    Lsr,
    Asr
};

struct DecodedAarch64 {
    uint32_t raw = 0;
    Aarch64InstKind kind = Aarch64InstKind::Unknown;
    Aarch64LogicalOp logicalOp = Aarch64LogicalOp::And;
    Aarch64ShiftType shiftType = Aarch64ShiftType::Lsl;
    uint64_t imm = 0;
    uint8_t rd = 31;
    uint8_t rt2 = 31;
    uint8_t rn = 31;
    uint8_t rm = 31;
    uint8_t cond = 0;
    uint8_t shiftHw = 0;
    uint8_t widthBits = 1;
    uint8_t revMode = 0;
    bool isNonZero = false;
    bool is64Bit = true;
    bool isLoad = false;
    bool isSub = false;
    bool isCall = false;
    std::string mnemonic;
};

DecodedAarch64 decodeAarch64(uint32_t raw, uint64_t pc = 0);
