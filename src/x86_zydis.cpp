#include "recomp/x86.hpp"
#include <Zydis/Zydis.h>
#include <stdexcept>

namespace recomp::x86 {
Decoder make_zydis32_decoder() {
    ZydisDecoder decoder{};
    if (!ZYAN_SUCCESS(ZydisDecoderInit(&decoder, ZYDIS_MACHINE_MODE_LEGACY_32,
                                      ZYDIS_STACK_WIDTH_32)))
        throw std::runtime_error("Zydis initialization failed");
    return [decoder](const std::uint8_t* data, std::size_t size)
        -> std::optional<Decoded> {
        ZydisDecodedInstruction instruction{};
        ZydisDecodedOperand operands[ZYDIS_MAX_OPERAND_COUNT]{};
        if (!ZYAN_SUCCESS(ZydisDecoderDecodeFull(&decoder, data,
                                                         size, &instruction, operands)))
            return std::nullopt;
        const auto* name=ZydisMnemonicGetString(instruction.mnemonic);
        if (!name) return std::nullopt;
        Decoded d{instruction.length,name};
        switch(instruction.meta.category) {
            case ZYDIS_CATEGORY_CALL:d.flow=Flow::call;break;
            case ZYDIS_CATEGORY_COND_BR:d.flow=Flow::conditional;break;
            case ZYDIS_CATEGORY_UNCOND_BR:d.flow=Flow::jump;break;
            case ZYDIS_CATEGORY_RET:d.flow=Flow::ret;break;
            case ZYDIS_CATEGORY_INTERRUPT:
            case ZYDIS_CATEGORY_SYSCALL:
            case ZYDIS_CATEGORY_SYSRET:d.flow=Flow::stop;break;
            default:break;
        }
        if(instruction.mnemonic==ZYDIS_MNEMONIC_HLT || instruction.mnemonic==ZYDIS_MNEMONIC_UD2)
            d.flow=Flow::stop;
        if(instruction.operand_count_visible && operands[0].type==ZYDIS_OPERAND_TYPE_IMMEDIATE
           && operands[0].imm.is_relative) {
            d.displacement=static_cast<std::int32_t>(operands[0].imm.value.s);
            d.wrap16=instruction.operand_width==16;
        }
        return d;
    };
}
}
