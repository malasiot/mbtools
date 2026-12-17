#ifndef __MAP_FILE_H__
#define __MAP_FILE_H__

#include "database.hpp"
#include "dictionary.hpp"
#include "osm_document.hpp"
#include "map/config.hpp"
#include "map_config.hpp"
#include "vector_tile_writer.hpp"

#include <map>

// The map file is a spatialite database. It is used as temporary storage for OSM data structured per layer and filtered using the configuration file.

using std::string ;
using std::vector ;
using std::map ;


using feature_match_t = std::vector<const LayerRule *> ;
struct FeatureData {
    feature_match_t matched_rules;
    Dictionary tags;

    FeatureData() = default;
    FeatureData(const feature_match_t &rules, const Dictionary &source_tags)
        : matched_rules(rules), tags(source_tags) {}
};

using feature_map_t = std::multimap<std::string, FeatureData> ;
using layer_map_t = std::map<std::string, feature_map_t>  ;

class MapFile {
public:
    MapFile() ;
    ~MapFile() ;

    // Create a new database deleting any old file if it exists.

    bool create(const string &filePath) ;

    // Get handle to database

    SQLite::Database &handle() const { return *db_ ; }

    bool hasLayer(const std::string &layerName) const;

    bool createLayerTable(const string &layerName, const string &layerType,
                          const string &layerSrid);

    std::string insertFeatureSQL(const std::string &layerName,
                                 const std::string &geomCmd = "?") ;

    bool processOsmFiles(const vector<string> &files, const MapConfig &cfg, layer_map_t &layer_map) ;
    bool processShpFile(const string &file_name, const string &table_name, int srid, const string &char_enc) ;

    bool generateMBTiles(const string &tileSet, const MapConfig &cfg,
                         const layer_map_t &layer_map) const;
    bool generatePMTiles(const string &tileSet, const MapConfig &cfg,
                         const layer_map_t &layer_map) const;

    bool queryTile(const MapConfig &cfg, const layer_map_t &layer_map, VectorTileWriter &tile) const ;

private:

bool addOSMLayerPoint(SQLite::Connection &con, const OSM::Node &node, const LayerConfig &layer) ;
bool addOSMLayerLine(SQLite::Connection &con, const OSM::Document &doc, const std::string &osm_id, const OSM::Way &way, const LayerConfig &layer);
bool addOSMLayerPolygon(SQLite::Connection &con, const OSM::Document &doc, const std::string &osm_id, const OSM::Polygon &polygon, const LayerConfig &layer);
bool addOSMLayerPolygonCentroid(SQLite::Connection &con, const OSM::Document &doc, const std::string &osm_id, const OSM::Polygon &polygon, const LayerConfig &layer);

/*
    bool addOSMLayerPoints(OSM::Document &doc, const OSM::Filter::LayerDefinition *layer,
                           const vector<NodeRuleMap > &node_idxs) ;

    bool addOSMLayerLines(OSM::Document &doc, const OSM::Filter::LayerDefinition *layer,
                          const vector<NodeRuleMap> &way_idxs,
                          vector<OSM::Way> &chunk_list,
                          const vector<NodeRuleMap > &rule_map) ;

    bool addOSMLayerPolygons(const OSM::Document &doc, const OSM::Filter::LayerDefinition *layer,
                             vector<OSM::Polygon> &polygons, const vector<NodeRuleMap > &poly_idxs) ;
*/
    static string serializeTags(const Dictionary &tags) ;
    static void deserializeTags(const std::string &src, Dictionary &tags) ;
    bool queryTags(const std::string &osm_id, const feature_map_t &feature_map,
                   const MapConfig &cfg, int zoom, Dictionary &tags) const;


    SQLite::Database *db_ ;

public:

    std::string geom_column_name_ ;

};





#endif
