#include "gpu_maxwell_spirv.hpp"

#include <cstring>

namespace {

// SPIR-V 1.3 constants
constexpr uint32_t kSpirvMagic     = 0x07230203u;
constexpr uint32_t kSpirvVersion13 = 0x00010300u;

constexpr uint16_t kOpCapability      = 17;
constexpr uint16_t kOpMemoryModel     = 14;
constexpr uint16_t kOpEntryPoint      = 15;
constexpr uint16_t kOpExecutionMode   = 16;
constexpr uint16_t kOpTypeVoid        = 19;
constexpr uint16_t kOpTypeFunction    = 33;
constexpr uint16_t kOpFunction        = 54;
constexpr uint16_t kOpLabel           = 248;
constexpr uint16_t kOpReturn          = 253;
constexpr uint16_t kOpFunctionEnd     = 56;
constexpr uint16_t kOpNop             = 0;

constexpr uint32_t kCapShader         = 1;
constexpr uint32_t kAddrLogical       = 0;
constexpr uint32_t kMemModelGlsl450   = 1;
constexpr uint32_t kExecVertex        = 0;
constexpr uint32_t kExecFragment      = 4;
constexpr uint32_t kExecCompute       = 5;
constexpr uint32_t kOriginUpperLeft   = 7;

uint64_t read_u64_le(const uint8_t* p) {
    uint64_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

class SpirvBuilder {
public:
    SpirvBuilder() {
        words_.resize(5, 0); // Header filled in finalize()
    }

    uint32_t alloc_id() { return next_id_++; }

    void emit(uint16_t opcode, const std::vector<uint32_t>& operands) {
        uint32_t word_count = static_cast<uint32_t>(operands.size() + 1);
        words_.push_back((word_count << 16) | opcode);
        words_.insert(words_.end(), operands.begin(), operands.end());
    }

    void emit_entry_point(uint32_t exec_model, uint32_t fn_id, const char* name) {
        std::vector<uint32_t> ops = {exec_model, fn_id};
        size_t len = std::strlen(name) + 1;
        size_t word_len = (len + 3) / 4;
        for (size_t i = 0; i < word_len; ++i) {
            uint32_t w = 0;
            for (size_t b = 0; b < 4; ++b) {
                size_t idx = i * 4 + b;
                if (idx < len) {
                    w |= static_cast<uint32_t>(static_cast<uint8_t>(name[idx])) << (b * 8);
                }
            }
            ops.push_back(w);
        }
        emit(kOpEntryPoint, ops);
    }

    std::vector<uint32_t> finalize() {
        words_[0] = kSpirvMagic;
        words_[1] = kSpirvVersion13;
        words_[2] = 0;          // Generator ID
        words_[3] = next_id_;   // Bound
        words_[4] = 0;          // Schema
        return words_;
    }

private:
    uint32_t next_id_ = 1;
    std::vector<uint32_t> words_;
};

} // namespace

MaxwellTranslateResult translate_maxwell_to_spirv(const uint8_t* bytecode,
                                                  size_t size,
                                                  ShaderStage stage) {
    MaxwellTranslateResult res;
    if (!bytecode || size < 8) {
        res.error = "Maxwell bytecode buffer too small";
        return res;
    }

    SpirvBuilder b;
    b.emit(kOpCapability, {kCapShader});
    b.emit(kOpMemoryModel, {kAddrLogical, kMemModelGlsl450});

    uint32_t void_ty = b.alloc_id();
    uint32_t fn_ty   = b.alloc_id();
    uint32_t main_id = b.alloc_id();
    uint32_t entry_lbl = b.alloc_id();

    uint32_t exec_model = kExecVertex;
    if (stage == ShaderStage::Fragment) exec_model = kExecFragment;
    if (stage == ShaderStage::Compute)  exec_model = kExecCompute;

    b.emit_entry_point(exec_model, main_id, "main");
    if (stage == ShaderStage::Fragment) {
        b.emit(kOpExecutionMode, {main_id, kOriginUpperLeft});
    }

    b.emit(kOpTypeVoid, {void_ty});
    b.emit(kOpTypeFunction, {fn_ty, void_ty});
    b.emit(kOpFunction, {void_ty, main_id, 0, fn_ty});
    b.emit(kOpLabel, {entry_lbl});

    // Decode 64-bit Maxwell SASS packets.
    // On Maxwell (SM 5.0), every 32-byte block starts with an 8-byte scheduling word
    // followed by three 8-byte instructions.
    for (size_t off = 0; off + 8 <= size; off += 8) {
        if ((off % 32) == 0) {
            continue; // Scheduling control word
        }
        uint64_t insn = read_u64_le(bytecode + off);
        uint16_t top = static_cast<uint16_t>((insn >> 52) & 0x0FFFu);
        ++res.instructions_decoded;

        if (top == 0x50B) {
            // NOP
            b.emit(kOpNop, {});
        } else if (top == 0xE30) {
            // EXIT
            b.emit(kOpReturn, {});
            b.emit(kOpFunctionEnd, {});
            res.spirv_words = b.finalize();
            res.ok = true;
            return res;
        } else {
            // Unlowered opcode placeholder (extend with FADD/FMUL/FFMA/LD/ST lowering)
            ++res.instructions_stubbed;
        }
    }

    b.emit(kOpReturn, {});
    b.emit(kOpFunctionEnd, {});
    res.spirv_words = b.finalize();
    res.ok = true;
    return res;
}
