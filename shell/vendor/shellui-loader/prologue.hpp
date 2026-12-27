/* Native prologue decoder adapted from Common FPS for PS5.
 * Copyright (C) 2026 porhe911, khalifa007 and erickdavestech.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace home_bridge {
constexpr std::size_t kAbsoluteJumpSize=14, kAtomicPatchSize=16;
// Without relocation details the caller can only copy position-independent bytes.
struct Relocation {
    enum Kind { copy, jump, conditional } kind = copy;
    std::int32_t relative = 0;
    std::uint8_t condition = 0, rip = 0; // offset of disp32, zero if absent
};
inline std::size_t decode_relocatable_instruction(
    const std::uint8_t* code,
    std::size_t available, Relocation* move = nullptr) noexcept {

    if (!code || available == 0)
        return 0;
    if (available > 15) available = 15;
    if (move) *move = {};

    std::size_t cursor = 0;
    bool rex_w = false;
    bool operand16 = false;

    while (cursor < available) {
        const std::uint8_t byte = code[cursor];
        if (byte == 0x66) {
            operand16 = true;
            ++cursor;
            continue;
        }
        if (byte == 0x67) {

            return 0;
        }
        if (byte == 0xf0 || byte == 0xf2 || byte == 0xf3 ||
            byte == 0x2e || byte == 0x36 || byte == 0x3e ||
            byte == 0x26 || byte == 0x64 || byte == 0x65) {
            ++cursor;
            continue;
        }
        if (byte >= 0x40 && byte <= 0x4f) {
            rex_w = (byte & 0x08U) != 0;
            ++cursor;
            continue;
        }
        break;
    }

    if (cursor >= available)
        return 0;

    const std::uint8_t opcode = code[cursor++];

    if ((opcode >= 0x50 && opcode <= 0x5f) || opcode == 0x90)
        return cursor;

    if (opcode == 0x68) {
        const std::size_t immediate = operand16 && !rex_w ? 2U : 4U;
        return cursor + immediate <= available
            ? cursor + immediate
            : 0;
    }
    if (opcode == 0x6a)
        return cursor + 1U <= available ? cursor + 1U : 0;

    if (opcode >= 0xb8 && opcode <= 0xbf) {
        const std::size_t immediate = rex_w ? 8U : (operand16 ? 2U : 4U);
        return cursor + immediate <= available
            ? cursor + immediate
            : 0;
    }

    const bool short_cc = opcode >= 0x70 && opcode <= 0x7f;
    const bool near_cc = opcode == 0x0f && cursor < available &&
        code[cursor] >= 0x80 && code[cursor] <= 0x8f;
    // Calls stay refused: a return address in a trampoline is one Mono cannot unwind.
    if (opcode == 0xe9 || opcode == 0xeb || short_cc || near_cc) {
        if (!move || cursor != 1) return 0; // no prefixed branches
        if (short_cc || near_cc) {
            move->kind = Relocation::conditional;
            move->condition = (near_cc ? code[cursor++] : opcode) & 15;
        } else {
            move->kind = Relocation::jump;
        }
        const bool narrow = short_cc || opcode == 0xeb;
        const std::size_t width = narrow ? 1 : 4;
        if (cursor + width > available) return 0;
        if (narrow) move->relative = static_cast<std::int8_t>(code[cursor]);
        else std::memcpy(&move->relative, code + cursor, 4);
        return cursor + width;
    }
    if ((opcode >= 0xe0 && opcode <= 0xe3) || opcode == 0xe8)
        return 0;

    std::size_t immediate = 0;
    bool has_modrm = false;

    switch (opcode) {
    case 0x01: case 0x03: case 0x09: case 0x0b:
    case 0x21: case 0x23: case 0x29: case 0x2b:
    case 0x31: case 0x33: case 0x39: case 0x3b:
    case 0x63: case 0x85: case 0x87: case 0x89:
    case 0x8b: case 0x8d:
        has_modrm = true;
        break;
    case 0x80: case 0x82: case 0x83: case 0xc6:
        has_modrm = true;
        immediate = 1;
        break;
    case 0x81: case 0xc7:
        has_modrm = true;
        immediate = operand16 && !rex_w ? 2U : 4U;
        break;
    case 0x0f: {
        if (cursor >= available)
            return 0;
        const std::uint8_t second = code[cursor++];
        // 10, 11, 28, 29, 57: SSE moves and xorps/xorpd, with any prefix
        if (second == 0x10 || second == 0x11 ||
            second == 0x28 || second == 0x29 || second == 0x57 ||
            second == 0x1e || second == 0x1f ||
            second == 0xb6 || second == 0xb7 ||
            second == 0xbe || second == 0xbf) {
            has_modrm = true;
            break;
        }
        return 0;
    }
    default:
        return 0;
    }

    if (!has_modrm || cursor >= available)
        return 0;

    const std::uint8_t modrm = code[cursor++];
    const std::uint8_t mod = static_cast<std::uint8_t>(modrm >> 6);
    const std::uint8_t rm = static_cast<std::uint8_t>(modrm & 7U);

    if (mod != 3 && rm == 4) {
        if (cursor >= available)
            return 0;
        const std::uint8_t sib = code[cursor++];
        const std::uint8_t base = static_cast<std::uint8_t>(sib & 7U);
        if (mod == 0 && base == 5) {
            if (cursor + 4U > available)
                return 0;
            cursor += 4U;
        }
    } else if (mod == 0 && rm == 5) {
        if (!move || cursor + 4 > available) return 0;
        move->rip = static_cast<std::uint8_t>(cursor);
        cursor += 4;
    }

    if (mod == 1) {
        if (cursor + 1U > available)
            return 0;
        cursor += 1U;
    } else if (mod == 2) {
        if (cursor + 4U > available)
            return 0;
        cursor += 4U;
    }

    if (cursor + immediate > available)
        return 0;
    return cursor + immediate;
}

std::size_t native_patch_length(
    const std::uint8_t* code) noexcept {

    std::size_t length = 0;
    while (length < kAbsoluteJumpSize) {
        const std::size_t decoded = decode_relocatable_instruction(
            code + length,
            kAtomicPatchSize - length);
        if (decoded == 0)
            return 0;
        length += decoded;
    }

    return length <= kAtomicPatchSize ? length : 0;
}

/* Local addition: recognise a whole detour another overlay left at a function
 * entry. code holds kAtomicPatchSize bytes copied from address at. Returns the
 * detour's length (5, 12, 13 or 14) and its absolute destination, or 0. */
inline std::size_t decode_detour(
    const std::uint8_t* code,
    std::uintptr_t at,
    std::uintptr_t* destination) noexcept {

    if (!code || !destination)
        return 0;
    std::uint64_t absolute = 0;
    std::size_t length = 0;
    if (code[0] == 0x48 && code[1] == 0xb8 &&
        code[10] == 0xff && code[11] == 0xe0) {
        std::memcpy(&absolute, code + 2, sizeof absolute);
        length = 12;
    } else if (code[0] == 0x49 && code[1] == 0xbb &&
        code[10] == 0x41 && code[11] == 0xff && code[12] == 0xe3) {
        std::memcpy(&absolute, code + 2, sizeof absolute);
        length = 13;
    } else if (code[0] == 0xff && code[1] == 0x25 &&
        !code[2] && !code[3] && !code[4] && !code[5]) {
        std::memcpy(&absolute, code + 6, sizeof absolute);
        length = 14;
    } else if (code[0] == 0xe9) {
        std::int32_t relative = 0;
        std::memcpy(&relative, code + 1, sizeof relative);
        absolute = static_cast<std::uint64_t>(
            static_cast<std::int64_t>(at) + 5 + relative);
        length = 5;
    }
    // Only a user-space address can be a destination.
    if (!length || absolute < 0x10000 || absolute >= 0x800000000000ULL)
        return 0;
    *destination = static_cast<std::uintptr_t>(absolute);
    return length;
}

}
