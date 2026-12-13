#include <algorithm>
#include <stdexcept>
#include <optional>
#include <iostream>
#include <iterator>
#include <utility>
#include <fstream>
#include <cstdint>
#include <cstddef>
#include <sstream>
#include <string>
#include <vector>

using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;

using Elf32_Word = u32;
using Elf32_Addr = u32;
using Elf32_Off = u32;

namespace elf {
    namespace offsets {
        constexpr u32 phoff_OFFSET = 0x1C;
        constexpr u32 phentsize_OFFSET = 0x2A;
        constexpr u32 phnum_OFFSET = 0x2C;
        constexpr u32 entry_OFFSET = 0x18;
        constexpr u32 e_machine_OFFSET = 0x12;
        constexpr u32 EI_CLASS_OFFSET = 0x04;
        constexpr u32 EI_DATA_OFFSET = 0x05;
    }

    namespace program_header {
        constexpr u32 PT_LOAD = 1;
        constexpr u32 PT_DYNAMIC = 2;
    }

    namespace dynamic_tags {
        constexpr u32 DT_TEXTREL = 22;
        constexpr u32 DT_DEBUG = 21;
        constexpr u32 DT_NULL = 0;
        constexpr u32 DT_RELCOUNT = 0x6FFFFFFA;
        constexpr u32 DT_REL = 17;
        constexpr u32 DT_RELSZ = 18;
    }

    namespace relocations_types {
        constexpr u32 R_ARM_RELATIVE = 23;
        constexpr u32 R_ARM_NONE = 0;
    }

    namespace consts {
        constexpr u32 ELF_MAGIC = 0x464C457F;
        constexpr u32 EHDR_SIZE = 52;
        constexpr u8 ELFDATA2LSB = 1;
        constexpr u16 EM_ARM = 40;
        constexpr u8 ELFCLASS32 = 1;
        constexpr size_t REL_ENTRY_SIZE = 8;
        constexpr size_t DYN_ENTRY_SIZE = 8;
        constexpr u32 e_entry_SIZE = 12;
    }

    struct Elf32_Phdr {
        Elf32_Word p_type = 0;
        Elf32_Off p_offset = 0;
        Elf32_Addr p_vaddr = 0;
        [[maybe_unused]] Elf32_Addr p_paddr = 0;
        Elf32_Word p_filesz = 0;
        [[maybe_unused]] Elf32_Word p_memsz = 0;
        [[maybe_unused]] Elf32_Word p_flags = 0;
        [[maybe_unused]] Elf32_Word p_align = 0;
    };

    struct DynamicInfo {
        u32 relsz = 0;
        u32 rel = 0;
        size_t relcount = 0;
        size_t textrel = 0;
    };
}

std::string hex(u32 value) {
    std::ostringstream oss;
    oss << "0x" << std::uppercase << std::hex << value;
    return oss.str();
}

class Elf {
    elf::DynamicInfo _dynamic;
    std::vector<elf::Elf32_Phdr> phdrs_;
    std::vector<u8> data_;
    u32 e_entry = 0;
public:
    explicit Elf(std::vector<u8> data) : data_(std::move(data)) { parse(); }

    const std::vector<u8>& data() const { return data_; }

    void patch() {
        const auto decrement = patchRelocationTable();
        patchEntry();
        patchDynamicInfo(decrement);
    }
private:
    void parse() {
        need(0, elf::consts::EHDR_SIZE);

        if (read32(0) != elf::consts::ELF_MAGIC)
            throw std::runtime_error("Not an ELF file");

        if (data_[elf::offsets::EI_CLASS_OFFSET] != elf::consts::ELFCLASS32 ||
            data_[elf::offsets::EI_DATA_OFFSET] != elf::consts::ELFDATA2LSB ||
            read16(elf::offsets::e_machine_OFFSET) != elf::consts::EM_ARM)
            throw std::runtime_error("Only 32-bit little-endian ARM ELF files are supported");

        const auto phoff = read32(elf::offsets::phoff_OFFSET);
        const auto phentsize = read16(elf::offsets::phentsize_OFFSET);
        const auto phnum = read16(elf::offsets::phnum_OFFSET);

        e_entry = read32(elf::offsets::entry_OFFSET);
        for (size_t i = 0; i < phnum; ++i) {
            const auto base = phoff + i * phentsize;
            const elf::Elf32_Phdr header {
                read32(base + offsetof(elf::Elf32_Phdr, p_type)),
                read32(base + offsetof(elf::Elf32_Phdr, p_offset)),
                read32(base + offsetof(elf::Elf32_Phdr, p_vaddr)),
                read32(base + offsetof(elf::Elf32_Phdr, p_paddr)),
                read32(base + offsetof(elf::Elf32_Phdr, p_filesz)),
                read32(base + offsetof(elf::Elf32_Phdr, p_memsz)),
                read32(base + offsetof(elf::Elf32_Phdr, p_flags)),
                read32(base + offsetof(elf::Elf32_Phdr, p_align))
            };

            if (header.p_type == elf::program_header::PT_LOAD) {
                phdrs_.push_back(header);
            } else if (header.p_type == elf::program_header::PT_DYNAMIC) {
                for (size_t offset = 0; offset + elf::consts::DYN_ENTRY_SIZE <= header.p_filesz; offset += elf::consts::DYN_ENTRY_SIZE) {
                    const auto entryOffset = header.p_offset + offset;
                    const auto tag = read32(entryOffset);
                    const auto value = read32(entryOffset + 4);

                    if (tag == elf::dynamic_tags::DT_NULL)
                        break;

                    switch (tag) {
                        case elf::dynamic_tags::DT_REL:
                            _dynamic.rel = value;
                            break;
                        case elf::dynamic_tags::DT_RELSZ:
                            _dynamic.relsz = value;
                            break;
                        case elf::dynamic_tags::DT_RELCOUNT:
                            _dynamic.relcount = entryOffset;
                            break;
                        case elf::dynamic_tags::DT_TEXTREL:
                            _dynamic.textrel = entryOffset;
                            break;
                        default:
                            break;
                    }
                }

                if (_dynamic.textrel == 0) {
                    throw std::runtime_error("DT_TEXTREL not found, are you sure you're patching the right version?");
                }
            }
        }
    }

    void need(size_t offset, size_t size) const {
        if (offset > data_.size() || size > data_.size() - offset) {
            throw std::runtime_error("Read past the end of the file");
        }
    }

    u16 read16(size_t offset) const {
        need(offset, sizeof(u16));
        return static_cast<u16>(data_[offset] | (data_[offset + 1] << 8));
    }

    u32 read32(size_t offset) const {
        need(offset, sizeof(u32));
        u32 ret = 0;

        for (size_t i = 0; i < sizeof(u32); ++i)
            ret |= static_cast<u32>(data_[offset + i]) << (8 * i);

        return ret;
    }

    void write32(size_t offset, u32 value) {
        need(offset, sizeof(value));
        for (size_t i = 0; i < sizeof(value); ++i) {
            data_[offset + i] = static_cast<u8>(value >> (8 * i));
        }
    }

    size_t toFileOffset(u32 address, u32 length) const {
        const auto end = static_cast<u64>(address) + length;
        for (const auto& header : phdrs_) {
            const u64 segmentStart = header.p_vaddr;
            const auto segmentEnd = segmentStart + header.p_filesz;

            if (address >= segmentStart && end <= segmentEnd) {
                return static_cast<u64>(header.p_offset) + (address - segmentStart);
            }
        }

        throw std::runtime_error("Address " + hex(address) + " is not file-backed");
    }

    void patchDynamicInfo(bool decrementRelcount) {
        if (decrementRelcount) {
            const auto relativeCount = read32(_dynamic.relcount + 4);
            write32(_dynamic.relcount + 4, relativeCount - 1);
        }

        write32(_dynamic.textrel, elf::dynamic_tags::DT_DEBUG);
    }

    void patchEntry() {
        const auto literalAddress = e_entry + elf::consts::e_entry_SIZE;
        const auto stub = toFileOffset(literalAddress - elf::consts::e_entry_SIZE, elf::consts::e_entry_SIZE + sizeof(u32));
        const auto literal = toFileOffset(literalAddress, sizeof(u32));
        if (literal != stub + elf::consts::e_entry_SIZE)
            throw std::runtime_error("Unexpected file layout for function");

        const auto first = read32(stub);
        const auto rd = (first >> 12) & 0xF;
        const auto expected = rd != 15
            && first == (0xE28F0004u | rd << 12)                       // add rD, pc, #4
            && read32(stub + 4) == (0xE5900000u | rd << 16 | rd << 12) // ldr rD, [rD]
            && (read32(stub + 8) >> 24) == 0xEA;                       // b <function>
        if (!expected)
            throw std::runtime_error("Unexpected e_entry function");

        const auto target = read32(literal);
        write32(stub, 0xE59F0004u | rd << 12);          // ldr rD, [pc, #4]
        write32(stub + 4, 0xE08F0000u | rd << 12 | rd); // add rD, pc, rD
        write32(literal, target - literalAddress);
    }

    bool patchRelocationTable() {
        const auto relOffset = toFileOffset(_dynamic.rel, _dynamic.relsz);
        const auto literalAddress = e_entry + 12;

        std::optional<size_t> index;
        for (size_t i = 0; i < _dynamic.relsz / elf::consts::REL_ENTRY_SIZE; ++i) {
            if (read32(relOffset + i * elf::consts::REL_ENTRY_SIZE) == literalAddress) {
                index = i;
                break;
            }
        }

        if (!index)
            throw std::runtime_error("Missing relocation for e_entry");

        const auto entryOffset = relOffset + (*index) * elf::consts::REL_ENTRY_SIZE;
        const auto type = read32(entryOffset + 4) & 0xFF;

        if (type != elf::relocations_types::R_ARM_RELATIVE)
            throw std::runtime_error("Relocation at " + hex(literalAddress) + " has unsupported type: " + hex(type));

        const auto relativeCount = read32(_dynamic.relcount + 4);

        auto deadEntry = entryOffset;
        if (*index < relativeCount) {
            const auto last = relOffset + (relativeCount - 1) * elf::consts::REL_ENTRY_SIZE;
            if (last != entryOffset)
                std::swap_ranges(
                    data_.begin() + entryOffset,
                    data_.begin() + entryOffset + elf::consts::REL_ENTRY_SIZE,
                    data_.begin() + last
                );

            deadEntry = last;
        }

        write32(deadEntry + 4, elf::relocations_types::R_ARM_NONE);
        return *index < relativeCount;
    }
};

int main(int argc, char** argv) {
    const std::string input = argc > 1 ? argv[1] : "libgame.so";
    const std::string output = argc > 2 ? argv[2] : input + ".patched";

    try {
        std::ifstream in(input, std::ios::binary);
        if (!in) throw std::runtime_error("Cannot open " + input + ", are you sure the path is correct?");

        Elf game({std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()});
        game.patch();

        std::ofstream out(output, std::ios::binary);
        if (!out) throw std::runtime_error("Couldn't create " + output);

        out.write(reinterpret_cast<const char*>(game.data().data()), static_cast<std::streamsize>(game.data().size()));
        out.close();
        if (!out) throw std::runtime_error("Failed to write " + output);
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << '\n';
        return 1;
    }

    std::cout << "Successfully patched text relocation, wrote: " << output << '\n';
    return 0;
}