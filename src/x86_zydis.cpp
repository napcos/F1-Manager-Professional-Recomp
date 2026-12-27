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
        if (!ZYAN_SUCCESS(ZydisDecoderDecodeInstruction(&decoder, nullptr, data,
                                                         size, &instruction)))
            return std::nullopt;
        const auto* name=ZydisMnemonicGetString(instruction.mnemonic);
        if (!name) return std::nullopt;
        return Decoded{instruction.length,name};
    };
}
}
