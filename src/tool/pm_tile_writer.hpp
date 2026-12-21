#ifndef __PMTILE_WRITER_H__
#define __PMTILE_WRITER_H__

#include "map_file.hpp"
#include <boost/filesystem.hpp>

class PMTilesWriter {
public:
    explicit PMTilesWriter(const std::string &fileName);

    bool writeTiles(const MapFile &map, const layer_map_t &layer_map,
                    const MapConfig &cfg);

private:
    boost::filesystem::path tileset_;
};

#endif
