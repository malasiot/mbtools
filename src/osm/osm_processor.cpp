#include "map_file.hpp"
#include "shp_reader.hpp"
#include "geojson_reader.hpp"
#include <filesystem>
#include <cstdint>

namespace fs = std::filesystem;

using namespace std ;
using action_map_t = std::vector<const RuleAction * > ;
   

bool MapFile::addOSMLayerPoint(SQLite::Connection &con, const std::string &id, double lat, double lon, const LayerConfig &layer)
{
    unsigned char *blob;
    int blob_size;

    if ( layer.geometry != "points" ) return false ;

    string geoCmd = "Transform(?,3857)" ;
    SQLite::Command cmd(con, insertFeatureSQL(layer.name, geoCmd)) ;

    gaiaGeomCollPtr geo_pt = gaiaAllocGeomColl();

    geo_pt->Srid = 4326;

    gaiaAddPointToGeomColl (geo_pt, lat, lon);

    gaiaToSpatiaLiteBlobWkb (geo_pt, &blob, &blob_size);

    gaiaFreeGeomColl (geo_pt);

    cmd.bind(1, blob, blob_size) ;
    cmd.bind(2, id) ;
    cmd.exec() ;
    cmd.clear() ;
    free(blob);

    return true ;
}

bool MapFile::addOSMLayerLine(SQLite::Connection &con, const std::string &id, const std::vector<LatLon> &line, const LayerConfig &layer) {
    unsigned char *blob;
    int blob_size;

    if ( layer.geometry != "lines" ) return false ;

    string geoCmd = "CompressGeometry(Transform(?,3857))" ;
    SQLite::Command cmd(con, insertFeatureSQL(layer.name, geoCmd)) ;

    gaiaGeomCollPtr geo_line = gaiaAllocGeomColl();
    geo_line->Srid = 4326;

    gaiaLinestringPtr ls = gaiaAddLinestringToGeomColl (geo_line, line.size());

    for(int j=0 ; j<line.size() ; j++)  {
        const auto &c = line[j] ;
        gaiaSetPoint (ls->Coords, j, c.lon_, c.lat_);
    }

    gaiaToSpatiaLiteBlobWkb (geo_line, &blob, &blob_size);

    gaiaFreeGeomColl (geo_line);

    cmd.bind(1, blob, blob_size) ;
    cmd.bind(2, id) ;

    cmd.exec() ;

    ::free(blob) ;


   return true ;
}

bool MapFile::addOSMLayerPolygon(SQLite::Connection &con, const std::string &id, const std::vector<ring_t> &polygon, const LayerConfig &layer) {
    unsigned char *blob;
    int blob_size;

    if ( layer.geometry != "polygons" ) return false ;

   string geoCmd = "CompressGeometry(Transform(ST_BuildArea(?),3857))" ;
   SQLite::Command cmd(con, insertFeatureSQL(layer.name,  geoCmd)) ;

    gaiaGeomCollPtr geo_poly = gaiaAllocGeomColl();
    geo_poly->Srid = 4326;

    for(int j=0 ; j<polygon.size() ; j++)
    {
        auto ring = polygon[j] ;
        gaiaLinestringPtr gpoly = gaiaAddLinestringToGeomColl(geo_poly,ring.size());

        for(int k=0 ; k<ring.size() ; k++)
        {
            const auto &node = ring[k] ;
            
            gaiaSetPoint (gpoly->Coords, k, node.lon_, node.lat_);
        }
    }

    gaiaToSpatiaLiteBlobWkb (geo_poly, &blob, &blob_size);

    gaiaFreeGeomColl (geo_poly);

    cmd.bind(1, blob, blob_size) ;
    cmd.bind(2, id) ;

    cmd.exec() ;

    ::free(blob) ;

   return true ;
}

bool MapFile::addOSMLayerPolygonCentroid(SQLite::Connection &con, const std::string &id, 
        const std::vector<ring_t> &polygon, const LayerConfig &layer) {
    unsigned char *blob;
    int blob_size;

    if (layer.geometry != "points") return false;

    gaiaGeomCollPtr geo_poly = gaiaAllocGeomColl();
    geo_poly->Srid = 4326;

    for (const auto &ring : polygon )  {
        gaiaLinestringPtr line = gaiaAddLinestringToGeomColl(geo_poly, static_cast<int>(ring.size()));

        for (size_t i = 0; i < ring.size(); ++i)
        {
            const LatLon &node = ring[i];
            gaiaSetPoint(line->Coords, static_cast<int>(i), node.lon_, node.lat_);
        }
    }

    gaiaToSpatiaLiteBlobWkb(geo_poly, &blob, &blob_size);
    gaiaFreeGeomColl(geo_poly);

    const string geoCmd = "Transform(ST_PointOnSurface(ST_BuildArea(?)),3857)";
    SQLite::Command cmd(con, insertFeatureSQL(layer.name, geoCmd));
    cmd.bind(1, blob, blob_size);
    cmd.bind(2, id);
    cmd.exec();
    ::free(blob);

    return true;
}


bool MapFile::processOsmFiles(const vector<string> &osmFiles, const MapConfig &cfg, layer_map_t &layer_map)
{
    // read files from memory and write to spatialite database
    std::uint64_t next_feature_id = 1;

     for(int i=0 ; i<osmFiles.size() ; i++ ) {

        auto filePath = fs::path(osmFiles[i]) ;
        std::string fileExt = filePath.extension() ;

        FeatureCollection features ;

        if ( fileExt == ".pbf" || fileExt == ".osm" ) {
            OSM::Document doc ;

            cout << "Reading file: " << osmFiles[i] << endl ;

            if ( !doc.read(osmFiles[i]) ) {
                cerr << "Error reading from " << osmFiles[i] << endl ;
                return false ;
            }

            features = doc.createFeatureCollection() ;
        } else if ( fileExt == ".shp" ) {
            if ( !readSHPFeatures(osmFiles[i], features) ) {
                  cerr << "Error reading from " << osmFiles[i] << endl ;
                return false ;
            }
        } else if (fileExt == ".geojson" || fileExt == ".json") {
            cout << "Reading file: " << osmFiles[i] << endl;
            try {
                features = readGeoJSONFeatures(osmFiles[i]);
            } catch (const std::exception &error) {
                cerr << "Error reading from " << osmFiles[i] << ": " << error.what() << endl;
                return false;
            }
        }

        features.assignUniqueFeatureIds(next_feature_id);
        
        SQLite::Database &db = handle() ;

        for ( const auto &layer: cfg.layers ) {
  
            createLayerTable(layer.name, layer.geometry, "3857") ;

            SQLite::Session session(&db) ;
            SQLite::Connection &con = session.handle() ;
        
            SQLite::Transaction trans(con) ;

            feature_map_t &feature_map = layer_map[layer.name] ;

            if ( layer.geometry == "lines" ) {
                for( const auto &ls: features.lines_ ) {
                    const auto matched_rules = layer.match(ls.attrs_, OsmObjectType::Way);

                    if ( matched_rules.empty() ) continue ;

                    feature_map.emplace(ls.id_, FeatureData(matched_rules, ls.attrs_)) ;

                    addOSMLayerLine(con, ls.id_, ls.coords_, layer) ;
                }

                for( const auto &mls: features.multi_lines_ ) {
                    const auto matched_rules = layer.match(mls.attrs_, OsmObjectType::Way);

                    if ( matched_rules.empty() ) continue ;

                    feature_map.emplace(mls.id_, FeatureData(matched_rules, mls.attrs_)) ;

                    for ( const auto &ls: mls.coords_ )
                        addOSMLayerLine(con, mls.id_, ls, layer) ;
                }
            } else if ( layer.geometry == "points" ) {
                for( const auto &p: features.points_ ) {

                    const auto matched_rules = layer.match(p.attrs_, OsmObjectType::Node);

                    if ( matched_rules.empty() ) continue ;

                    feature_map.emplace(p.id_, FeatureData(matched_rules, p.attrs_));

                    addOSMLayerPoint(con, p.id_, p.coords_.lat_, p.coords_.lon_, layer) ;
                }

                // multipolgons centroids

                for( const auto &poly: features.polygons_ ) {
                    const auto matched_rules = layer.match(poly.attrs_, OsmObjectType::Polygon);

                    if ( matched_rules.empty() ) continue ;

                    feature_map.emplace(poly.id_, FeatureData(matched_rules, poly.attrs_));

                    addOSMLayerPolygonCentroid(con, poly.id_, poly.rings_, layer) ;
                }
            } else if ( layer.geometry == "polygons" ) {
                for ( const auto &poly: features.polygons_ ) {
                    const auto matched_rules = layer.match(poly.attrs_, OsmObjectType::Polygon);

                    if ( matched_rules.empty() ) continue ;

                    feature_map.emplace(poly.id_, FeatureData(matched_rules, poly.attrs_));

                    addOSMLayerPolygon(con, poly.id_, poly.rings_, layer) ;
                }
            }

            trans.commit() ;
        }

        
    }
                    
    return true ;

}
