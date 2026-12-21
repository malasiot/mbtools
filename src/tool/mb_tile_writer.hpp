#ifndef __MBTILE_WRITER_H__
#define __MBTILE_WRITER_H__

#include "map_file.hpp"
#include <filesystem>

class MBTileWriter {
public:
    MBTileWriter(const std::string &fileName) ;

    bool writeTilesDB(const MapFile &map, const layer_map_t &layer_map, const MapConfig &cfg ) ;
    bool writeTilesFolder(const MapFile &map, const layer_map_t &layer_map, const MapConfig &cfg) ;

    bool writeMetaData(const std::string &name, const std::string &val);

private:

    std::unique_ptr<SQLite::Database> db_ ;
    std::filesystem::path tileset_ ;
};




















#endif
