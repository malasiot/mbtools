#pragma once

#include <cstdint>
#include <vector>

namespace pmtiles_detail {

struct DirectoryEntry {
    uint64_t tile_id;
    uint64_t offset;
    uint32_t length;
};

std::vector<uint8_t> serializeDirectory(
    const std::vector<DirectoryEntry> &entries);

} // namespace pmtiles_detail
