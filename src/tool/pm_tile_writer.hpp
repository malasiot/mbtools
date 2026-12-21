#ifndef __PMTILE_WRITER_H__
#define __PMTILE_WRITER_H__

#include "map_file.hpp"
#include <filesystem>
#include <string>

class PMTilesWriter {
public:
    explicit PMTilesWriter(const std::string &fileName);

    bool writeTiles(const MapFile &map, const layer_map_t &layer_map,
                    const MapConfig &cfg);

private:
    std::filesystem::path tileset_;
};

#endif
