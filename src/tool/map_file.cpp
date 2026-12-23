#include "map_file.hpp"

#include <spatialite.h>
#include <fstream>
#include <set>
#include <utility>

#include "mb_tile_writer.hpp"
#include "pm_tile_writer.hpp"


#include "shp_reader.hpp"
#include "geojson_reader.hpp"
#include <filesystem>
#include <cstdint>

namespace fs = std::filesystem;

using namespace std ;

using namespace std;

class SpatialLiteSingleton
{
    public:

    static SpatialLiteSingleton instance_;

    static SpatialLiteSingleton& instance() {
            return instance_;
    }

private:

    SpatialLiteSingleton () {
        spatialite_init(false);
    }

    ~SpatialLiteSingleton () {
        spatialite_cleanup();
    }

    SpatialLiteSingleton( SpatialLiteSingleton const & );

    void operator = ( SpatialLiteSingleton const & );


};

SpatialLiteSingleton SpatialLiteSingleton::instance_ ;


MapFile::MapFile():  db_(0), geom_column_name_("geom") {}

MapFile::~MapFile() {
    delete db_ ;
}

bool MapFile::create(const std::string &name) {

    if ( std::filesystem::exists(name) )
        std::filesystem::remove(name);

    db_ = new SQLite::Database(name) ;

    SQLite::Session session(db_) ;
    SQLite::Connection &con = session.handle() ;

    try {
        con.exec("PRAGMA synchronous=NORMAL") ;
        con.exec("PRAGMA journal_mode=WAL") ;
        con.exec("SELECT InitSpatialMetadata(1);") ;
        con.exec("PRAGMA encoding=\"UTF-8\"") ;

        return true ;
    }
    catch ( SQLite::Exception & )
    {

        return false ;
    }

}

bool MapFile::hasLayer(const std::string &layerName) const
{
    SQLite::Session session(db_) ;
    SQLite::Connection &con = session.handle() ;

    try {
        string sql = "SELECT count(*) FROM sqlite_master WHERE sqlite_master.type='table' AND sqlite_master.name=?;" ;

        SQLite::Query q(con, sql) ;

        q.bind(layerName) ;

        SQLite::QueryResult res = q.exec() ;

        return ( res && res.get<int>(0) ) ;
    }
    catch ( SQLite::Exception & )
    {
        return false ;
    }

}

bool MapFile::createLayerTable(const std::string &layerName, const string &layerType, const string &layerSrid)
{
    SQLite::Session session(db_) ;
    SQLite::Connection &con = session.handle() ;

    try {
        bool has_layer = hasLayer(layerName) ;
        if ( has_layer ) return false ;

        string sql ;

        sql = "CREATE TABLE ";
        sql +=  layerName + "(osm_id TEXT NOT NULL)" ;

        SQLite::Command(con, sql).exec() ;

        // Add geometry column

        sql = "SELECT AddGeometryColumn( '"  ;
        sql += layerName ;
        sql += "', '" + geom_column_name_ +"', " + layerSrid + "," ;

        if ( layerType == "points" )
            sql += "'POINT', 2);" ;
        else if ( layerType == "lines" )
            sql +="'LINESTRING', 2);" ;
        else if ( layerType == "polygons" )
            sql += "'POLYGON', 2);" ;

        SQLite::Command(con, sql).exec() ;

        // create spatial index

        con.exec("SELECT CreateSpatialIndex('%q', '%q');", layerName.c_str(), geom_column_name_.c_str()) ;

        return true ;
    }
    catch ( SQLite::Exception &e)
    {
        cerr << e.what() << endl ;
        return false ;
    }
}


string MapFile::insertFeatureSQL(const string &layerName, const string &geomCmd )
{
    string sql ;

    sql = "INSERT INTO " ;
    sql += layerName ;
    sql += "(" + geom_column_name_ ;
    sql += ",osm_id" ;

    sql += ") VALUES (" + geomCmd + ",?)";
    return sql ;
}


static string makeBBoxQuery(const std::string &tableName, const std::string &geomColumn,
                            const BBox &bbox, double tol)
{
    stringstream sql ;

    sql.precision(16) ;

    sql << "SELECT osm_id," ;

    if ( tol != 0.0 ) {
        sql << "SimplifyPreserveTopology(ST_ForceLHR(ST_Intersection(" << geomColumn << ",BuildMBR(" ;
    }
    else
        sql << "ST_ForceLHR(ST_Intersection(" << geomColumn << ",BuildMBR(" ;

    sql << bbox.minx_ << ',' << bbox.miny_ << ',' << bbox.maxx_ << ',' << bbox.maxy_ << "," << bbox.srid_ ;
    sql << ")))" ;


    if ( tol != 0 )
        sql << ", " << tol << ")" ;

    sql << " AS _geom_ FROM " << tableName << " AS __table__";

    sql << " WHERE " ;

    sql << "__table__.ROWID IN ( SELECT ROWID FROM SpatialIndex WHERE f_table_name='" << tableName << "' AND search_frame = BuildMBR(" ;
    sql << bbox.minx_ << ',' << bbox.miny_ << ',' << bbox.maxx_ << ',' << bbox.maxy_ << "," << bbox.srid_ << ")) AND _geom_ NOT NULL" ;

    return sql.str() ;
}


bool MapFile::queryTags(const string &osm_id, const feature_map_t &feature_map,
                        const MapConfig &cfg, int zoom, Dictionary &tags) const
{
    const auto range = feature_map.equal_range(osm_id);

    std::map<std::string, Variant> output_tags ;

    for (auto it = range.first; it != range.second; ++it) {
    
        for (const LayerRule *rule : it->second.matched_rules) {
            if (!rule) continue;
            cfg.extractOutputTags(it->second.tags, rule->action, zoom, output_tags);
        
        }
    }

    for (const auto &[key, value] : output_tags) {
        tags[key] = value.toString();  
    }

    if ( tags.empty() ) return false ;

    return true ;
}

bool MapFile::generateMBTiles(const string &tileSet, const MapConfig &cfg, const layer_map_t &layer_map) const
{
    MBTileWriter writer(tileSet);
    if (std::filesystem::is_directory(tileSet)) {
       return writer.writeTilesFolder(*this, layer_map, cfg);
    } else {     
        return writer.writeTilesDB(*this, layer_map, cfg);
    }
}

bool MapFile::generatePMTiles(const string &tileSet, const MapConfig &cfg,
                              const layer_map_t &layer_map) const
{
    PMTilesWriter writer(tileSet);
    return writer.writeTiles(*this, layer_map, cfg);
}


bool MapFile::queryTile(const MapConfig &cfg, const layer_map_t &layer_map, VectorTileWriter &tile) const
{
    SQLite::Session session(db_) ;
    SQLite::Connection &con = session.handle() ;

    BBox box = tile.box(16);
    bool has_data = false ;

    for ( const LayerConfig &layer: cfg.layers ) {

        if ( !hasLayer( layer.name) ) continue ;

        auto it = layer_map.find(layer.name) ;
        if ( it == layer_map.end() ) continue ;

        const feature_map_t &feature_map = it->second ;
        const double simplification_pixels =
            cfg.settings.simplificationAtZoom(static_cast<int>(tile.z()));
        const double tolerance =
            simplification_pixels * tms::resolution(tile.z());
        string sql = makeBBoxQuery(layer.name, geom_column_name_, box, tolerance) ;


         try {

            SQLite::Query q(con, sql) ;

            SQLite::QueryResult res = q.exec() ;

            if ( !res ) continue ;

            tile.beginLayer(layer.name) ;
            has_data = true ;

            while ( res )
            {
                int buf_size ;
                const char *data = res.getBlob("_geom_", buf_size) ;

                gaiaGeomCollPtr geom = gaiaFromSpatiaLiteBlobWkb ((const unsigned char *)data, buf_size);
                string osm_id = res.get<string>("osm_id") ;

                Dictionary attr ;
                if (queryTags(osm_id, feature_map, cfg, tile.z(), attr)) {
                    tile.encodeFeatures(geom, attr);
                }
                gaiaFreeGeomColl(geom);

                res.next() ;
            }

            tile.endLayer() ;
        }
        catch ( SQLite::Exception &e )
        {
            cout << e.what() << endl ;
            return false ;
        }
    }


    #if 0

    bool has_data = false ;

    for ( const LayerConfig &layer: cfg.layers ) {

        if ( !hasLayer( layer.name) ) continue ;

        bool zoom_matches = false ;
        double stol = 0 ;

        for( auto iv: layer.zr_.intervals_) {
            if ( ( iv.min_zoom_ == -1 && tile.z() <= iv.max_zoom_ ) ||
                 ( iv.max_zoom_ == -1 && tile.z() >= iv.min_zoom_ ) ||
                 ( tile.z() >= iv.min_zoom_ && tile.z() <= iv.max_zoom_ ) ) {
                zoom_matches = true ;
                stol = iv.simplify_threshold_ ;
            }
        }

        if ( !zoom_matches ) continue ; // layer zoom range does not match


        string sql = makeBBoxQuery(layer.name_, geom_column_name_,  box, stol) ;

        try {

            SQLite::Query q(con, sql) ;

            SQLite::QueryResult res = q.exec() ;

            if ( !res ) continue ;

            tile.beginLayer(layer.name_) ;
            has_data = true ;

            while ( res )
            {
                int buf_size ;
                const char *data = res.getBlob("_geom_", buf_size) ;

                gaiaGeomCollPtr geom = gaiaFromSpatiaLiteBlobWkb ((const unsigned char *)data, buf_size);
                string tags = res.get<string>("tags") ;

                Dictionary attr ;

                deserializeTags(tags, attr) ;
                tile.encodeFeatures(geom, attr) ;

                res.next() ;
            }

            tile.endLayer() ;
        }
        catch ( SQLite::Exception &e )
        {
            cout << e.what() << endl ;
            return false ;
        }


    }

    #endif

    return has_data ;
}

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
