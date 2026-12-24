#include "pmtiles_directory.hpp"

namespace pmtiles_detail {
namespace {

void appendVarint(std::vector<uint8_t> &output, uint64_t value)
{
    while (value >= 0x80) {
        output.push_back(static_cast<uint8_t>(value) | 0x80);
        value >>= 7;
    }
    output.push_back(static_cast<uint8_t>(value));
}

} // namespace

std::vector<uint8_t> serializeDirectory(
    const std::vector<DirectoryEntry> &entries)
{
    std::vector<uint8_t> result;
    appendVarint(result, entries.size());

    uint64_t previous_tile_id = 0;
    for (const auto &entry : entries) {
        appendVarint(result, entry.tile_id - previous_tile_id);
        previous_tile_id = entry.tile_id;
    }
    for (const auto &entry : entries) {
        appendVarint(result, 1);
    }
    for (const auto &entry : entries) {
        appendVarint(result, entry.length);
    }

    uint64_t next_byte = 0;
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto &entry = entries[i];
        const bool contiguous = i > 0 && entry.offset == next_byte;
        appendVarint(result, contiguous ? 0 : entry.offset + 1);
        next_byte = entry.offset + entry.length;
    }

    return result;
}

} // namespace pmtiles_detail
