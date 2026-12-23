#include <fstream>

#include "map_config.hpp"
#include "map_file.hpp"
#include "mb_tile_writer.hpp"

#include <cstdint>
#include <filesystem>
#include <random>

using namespace std ;

namespace
{
std::filesystem::path temporaryDatabasePath()
{
    std::random_device random_device;
    std::mt19937_64 random_engine(random_device());
    std::uniform_int_distribution<std::uint64_t> distribution;
    const auto temp_dir = std::filesystem::temp_directory_path();

    std::filesystem::path temp_file;
    do {
        temp_file = temp_dir / ("osm2mbtiles-" + std::to_string(distribution(random_engine)) + ".sqlite");
    } while (std::filesystem::exists(temp_file));

    return temp_file;
}
}

void printUsageAndExit()
{
    cerr << "Usage: osm2mbtiles --config <config_file> --out <tileset> <file_name>+" << endl ;
    exit(1) ;
}

int main(int argc, char *argv[])
{
    string mapFile, configFile, tileSet ;
    vector<string> osmFiles ;

    for( int i=1 ; i<argc ; i++ )
    {
        string arg = argv[i] ;

        if ( arg == "--config" ) {
            if ( i + 1 >= argc ) printUsageAndExit() ;
            configFile = argv[++i] ;
        }
        else if ( arg == "--out" ) {
            if ( i + 1 >= argc ) printUsageAndExit() ;
            tileSet = argv[++i] ;
        }

        else
            osmFiles.push_back(argv[i]) ;
    }

    if ( configFile.empty() || tileSet.empty() || osmFiles.empty() )
        printUsageAndExit() ;

    MapConfig config;
    
    try {
        config = MapConfig::loadFromFile(configFile);
    } catch (const std::runtime_error &e) {
        cerr << "Failed to load MapConfig from file: " << configFile << ". Error: " << e.what() << endl;
        return 1;
    }
 
    if (!config.settings.bbox.has_value()) {
        cerr << "Configuration is missing required 'settings.bbox'." << endl;
        return 1;
    }

    if (config.layers.empty()) {
        cerr << "Configuration must define at least one layer." << endl;
        return 1;
    }

    mapFile = temporaryDatabasePath().string() ;

    cout << mapFile << endl ;
    MapFile gfile ;

    if ( !gfile.create(mapFile) ) {
        cerr << "can't open map file: " << mapFile << endl ;
        exit(1) ;
    }

    layer_map_t layer_map ;
    if (!gfile.processOsmFiles(osmFiles, config, layer_map)) {
        return 1;
    }
    //gfile.generateMBTiles(tileSet, config, layer_map) ;
    if (!gfile.generatePMTiles(tileSet, config, layer_map)) {
        return 1;
    }


//    std::filesystem::remove(mapFile) ;

    return 0;

}