/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <elf.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#ifndef DF_1_PIE
#define DF_1_PIE 0x08000000
#endif

static inline int elf_range(uint64_t offset, uint64_t length, uint64_t size) {
    return offset <= size && length <= size - offset;
}
static inline Elf64_Phdr elf_program(const uint8_t *elf, const Elf64_Ehdr *h, unsigned i) {
    Elf64_Phdr p;
    memcpy(&p, elf + h->e_phoff + i * sizeof p, sizeof p);
    return p;
}
static inline Elf64_Shdr elf_section(const uint8_t *elf, const Elf64_Ehdr *h, unsigned i) {
    Elf64_Shdr s;
    memcpy(&s, elf + h->e_shoff + i * sizeof s, sizeof s);
    return s;
}
static inline int elf_loaded_range(const uint8_t *elf, const Elf64_Ehdr *h,
                                   uint64_t offset, uint64_t length) {
    for (unsigned i = 0; i < h->e_phnum; ++i) {
        Elf64_Phdr p = elf_program(elf, h, i);
        if (p.p_type == PT_LOAD && offset >= p.p_vaddr &&
            elf_range(offset - p.p_vaddr, length, p.p_memsz)) return 1;
    }
    return 0;
}
/* Validate every local read and mirror write before any target operation.
 * Extended ELF numbering and non-native table strides are unsupported. */
static inline int elf_image_valid(const uint8_t *elf, size_t size, size_t page) {
    Elf64_Ehdr h;
    if (!elf || size < sizeof h || !page || (page & (page - 1))) return 0;
    memcpy(&h, elf, sizeof h);
    if (memcmp(h.e_ident, ELFMAG, SELFMAG) || h.e_ident[EI_CLASS] != ELFCLASS64 ||
        h.e_ident[EI_DATA] != ELFDATA2LSB || h.e_ident[EI_VERSION] != EV_CURRENT ||
        h.e_version != EV_CURRENT || h.e_ehsize != sizeof h ||
        h.e_type != ET_DYN || h.e_machine != EM_X86_64 || !h.e_phnum ||
        h.e_phnum == PN_XNUM || h.e_phentsize != sizeof(Elf64_Phdr) ||
        h.e_phoff % 8 || h.e_shoff % 8 ||
        !elf_range(h.e_phoff, (uint64_t)h.e_phnum * sizeof(Elf64_Phdr), size) ||
        h.e_shnum >= SHN_LORESERVE ||
        (h.e_shnum && h.e_shentsize != sizeof(Elf64_Shdr)) ||
        (!h.e_shnum && h.e_shoff) ||
        !elf_range(h.e_shoff, (uint64_t)h.e_shnum * sizeof(Elf64_Shdr), size)) return 0;
    int entry = 0;
    for (unsigned i = 0; i < h.e_phnum; ++i) {
        Elf64_Phdr p = elf_program(elf, &h, i);
        if (p.p_type == PT_INTERP) return 0;
        if (p.p_type != PT_LOAD && p.p_type != PT_DYNAMIC) continue;
        if (!elf_range(p.p_offset, p.p_filesz, size)) return 0;
        if (p.p_type == PT_LOAD) {
            if (p.p_filesz > p.p_memsz ||
                !elf_range(p.p_vaddr, p.p_memsz, (uint64_t)PTRDIFF_MAX - (page - 1))) return 0;
            if ((p.p_flags & PF_X) && h.e_entry >= p.p_vaddr &&
                h.e_entry - p.p_vaddr < p.p_memsz) entry = 1;
        } else {
            int saw_null = 0;
            for (uint64_t j = 0; p.p_filesz - j >= sizeof(Elf64_Dyn); j += sizeof(Elf64_Dyn)) {
                Elf64_Dyn d;
                memcpy(&d, elf + p.p_offset + j, sizeof d);
                if (d.d_tag == DT_NULL) { saw_null = 1; break; }
                if (d.d_tag == DT_FLAGS_1 && (d.d_un.d_val & DF_1_PIE)) return 0;
            }
            if (!saw_null) return 0;
        }
    }
    if (!entry) return 0;
    for (unsigned i = 0; i < h.e_shnum; ++i) {
        Elf64_Shdr s = elf_section(elf, &h, i);
        if (s.sh_type != SHT_NOBITS && !elf_range(s.sh_offset, s.sh_size, size)) return 0;
        if (s.sh_type == SHT_DYNSYM || s.sh_type == SHT_SYMTAB) {
            if (s.sh_offset % 8 || s.sh_entsize != sizeof(Elf64_Sym) ||
                s.sh_size % sizeof(Elf64_Sym) || s.sh_link >= h.e_shnum) return 0;
            Elf64_Shdr strings = elf_section(elf, &h, s.sh_link);
            if (strings.sh_type != SHT_STRTAB ||
                !elf_range(strings.sh_offset, strings.sh_size, size)) return 0;
        }
        if (s.sh_type == SHT_REL) return 0; /* Only RELA is applied. */
        if (s.sh_type != SHT_RELA) continue;
        if (s.sh_offset % 8 || s.sh_entsize != sizeof(Elf64_Rela) ||
            s.sh_size % sizeof(Elf64_Rela)) return 0;
        for (uint64_t j = 0; j < s.sh_size; j += sizeof(Elf64_Rela)) {
            Elf64_Rela r;
            memcpy(&r, elf + s.sh_offset + j, sizeof r);
            uint32_t type = ELF64_R_TYPE(r.r_info);
            if (type == R_X86_64_NONE) continue;
            if (!elf_loaded_range(elf, &h, r.r_offset, sizeof(uint64_t))) return 0;
            if (type == R_X86_64_RELATIVE) continue;
            if (type != R_X86_64_64 && type != R_X86_64_GLOB_DAT) return 0;
            if (s.sh_link >= h.e_shnum) return 0;
            Elf64_Shdr syms = elf_section(elf, &h, s.sh_link);
            if ((syms.sh_type != SHT_DYNSYM && syms.sh_type != SHT_SYMTAB) ||
                syms.sh_offset % 8 || syms.sh_entsize != sizeof(Elf64_Sym) ||
                syms.sh_size % sizeof(Elf64_Sym) ||
                !elf_range(syms.sh_offset, syms.sh_size, size) ||
                ELF64_R_SYM(r.r_info) >= syms.sh_size / sizeof(Elf64_Sym) ||
                syms.sh_link >= h.e_shnum) return 0;
            Elf64_Shdr strings = elf_section(elf, &h, syms.sh_link);
            if (strings.sh_type != SHT_STRTAB || !elf_range(strings.sh_offset, strings.sh_size, size)) return 0;
            Elf64_Sym sym;
            memcpy(&sym, elf + syms.sh_offset + ELF64_R_SYM(r.r_info) * sizeof sym, sizeof sym);
            if (sym.st_name >= strings.sh_size ||
                !memchr(elf + strings.sh_offset + sym.st_name, 0, strings.sh_size - sym.st_name)) return 0;
            if (sym.st_shndx != SHN_UNDEF && sym.st_shndx != SHN_ABS &&
                (sym.st_shndx >= h.e_shnum || !elf_loaded_range(elf, &h, sym.st_value, 0))) return 0;
        }
    }
    return 1;
}
static inline size_t elf_protection_size(uint64_t address, uint64_t size, size_t page) {
    return (size_t)(((address % page) + size + page - 1) & ~(uint64_t)(page - 1));
}
