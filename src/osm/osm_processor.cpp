#include "map_file.hpp"

using namespace std ;
using action_map_t = std::vector<const RuleAction * > ;
    
static bool processTagActions(const LayerRule *r, const Dictionary &node_tags, std::unordered_map<std::string, std::string> &tags)
{
    const RuleAction &action = r->action ;

    bool cont = false ;

    if ( action.output_tags.empty() && action.geometry_transform.empty() ) return false ;

    for( const auto &tag_actions: action.output_tags ) {
       
       if ( tag_actions.is_wildcard ) {
           for( const auto &tag: node_tags ) {
                if ( tag.first.compare(0, tag_actions.prefix.size(), tag_actions.prefix) == 0 ) {
                   tags[tag.first] = tag.second ;
                }
           }
       }
       else {
           if ( node_tags.contains(tag_actions.key) ) {
               const std::string &target_key = tag_actions.rename.empty() ? tag_actions.key : tag_actions.rename ;
               tags[target_key] = node_tags.get(tag_actions.key) ;
           }
       }
    }
    return cont ;
}


bool MapFile::addOSMLayerPoint(SQLite::Connection &con, const OSM::Node &node, const LayerConfig &layer)
{
    unsigned char *blob;
    int blob_size;

    if ( layer.geometry != "points" ) return false ;

    string geoCmd = "Transform(?,3857)" ;
    SQLite::Command cmd(con, insertFeatureSQL(layer.name, geoCmd)) ;

    gaiaGeomCollPtr geo_pt = gaiaAllocGeomColl();

    geo_pt->Srid = 4326;

    gaiaAddPointToGeomColl (geo_pt, node.lon_, node.lat_);

    gaiaToSpatiaLiteBlobWkb (geo_pt, &blob, &blob_size);

    gaiaFreeGeomColl (geo_pt);

    cmd.bind(1, blob, blob_size) ;
    cmd.bind(2, node.id_) ;
    cmd.exec() ;
    cmd.clear() ;
    free(blob);

    return true ;
}

bool MapFile::addOSMLayerLine(SQLite::Connection &con, const OSM::Document &doc, const std::string &osm_id, const OSM::Way &way, const LayerConfig &layer) {
    unsigned char *blob;
    int blob_size;

    if ( layer.geometry != "lines" ) return false ;

    string geoCmd = "CompressGeometry(Transform(?,3857))" ;
    SQLite::Command cmd(con, insertFeatureSQL(layer.name, geoCmd)) ;

    gaiaGeomCollPtr geo_line = gaiaAllocGeomColl();
    geo_line->Srid = 4326;

    gaiaLinestringPtr ls = gaiaAddLinestringToGeomColl (geo_line, way.nodes_.size());

    for(int j=0 ; j<way.nodes_.size() ; j++)  {
        const OSM::Node &node = doc.nodes_[way.nodes_[j]] ;

        gaiaSetPoint (ls->Coords, j, node.lon_, node.lat_);
    }

    gaiaToSpatiaLiteBlobWkb (geo_line, &blob, &blob_size);

    gaiaFreeGeomColl (geo_line);

    cmd.bind(1, blob, blob_size) ;
    cmd.bind(2, osm_id) ;

    cmd.exec() ;

    ::free(blob) ;


   return true ;
}

bool MapFile::addOSMLayerPolygon(SQLite::Connection &con, const OSM::Document &doc, const std::string &osm_id, const OSM::Polygon &polygon, const LayerConfig &layer) {
    unsigned char *blob;
    int blob_size;

    if ( layer.geometry != "polygons" ) return false ;

   string geoCmd = "CompressGeometry(Transform(ST_BuildArea(?),3857))" ;
   SQLite::Command cmd(con, insertFeatureSQL(layer.name,  geoCmd)) ;

    gaiaGeomCollPtr geo_poly = gaiaAllocGeomColl();
    geo_poly->Srid = 4326;

    for(int j=0 ; j<polygon.rings_.size() ; j++)
    {
        auto ring = polygon.rings_[j] ;
        gaiaLinestringPtr gpoly = gaiaAddLinestringToGeomColl(geo_poly,ring.nodes_.size());

        for(int k=0 ; k<ring.nodes_.size() ; k++)
        {
            auto node = doc.nodes_[ring.nodes_[k]] ;

            gaiaSetPoint (gpoly->Coords, k, node.lon_, node.lat_);
        }
    }

    gaiaToSpatiaLiteBlobWkb (geo_poly, &blob, &blob_size);

    gaiaFreeGeomColl (geo_poly);

    cmd.bind(1, blob, blob_size) ;
    cmd.bind(2, osm_id) ;

    cmd.exec() ;

    ::free(blob) ;


   return true ;
}

bool MapFile::addOSMLayerPolygonCentroid(SQLite::Connection &con, const OSM::Document &doc, const std::string &osm_id, const OSM::Polygon &polygon, const LayerConfig &layer) {
    unsigned char *blob;
    int blob_size;

    if (layer.geometry != "points") return false;

    gaiaGeomCollPtr geo_poly = gaiaAllocGeomColl();
    geo_poly->Srid = 4326;

    for (const auto &ring : polygon.rings_)
    {
        gaiaLinestringPtr line = gaiaAddLinestringToGeomColl(geo_poly, static_cast<int>(ring.nodes_.size()));

        for (size_t i = 0; i < ring.nodes_.size(); ++i)
        {
            const OSM::Node &node = doc.nodes_[ring.nodes_[i]];
            gaiaSetPoint(line->Coords, static_cast<int>(i), node.lon_, node.lat_);
        }
    }

    gaiaToSpatiaLiteBlobWkb(geo_poly, &blob, &blob_size);
    gaiaFreeGeomColl(geo_poly);

    const string geoCmd = "Transform(ST_PointOnSurface(ST_BuildArea(?)),3857)";
    SQLite::Command cmd(con, insertFeatureSQL(layer.name, geoCmd));
    cmd.bind(1, blob, blob_size);
    cmd.bind(2, osm_id);
    cmd.exec();
    ::free(blob);

    return true;
}


bool MapFile::processOsmFiles(const vector<string> &osmFiles, const MapConfig &cfg, layer_map_t &layer_map)
{
    // read files from memory and write to spatialite database
   
     for(int i=0 ; i<osmFiles.size() ; i++ ) {

        OSM::Document doc ;

        cout << "Reading file: " << osmFiles[i] << endl ;

        if ( !doc.read(osmFiles[i]) )
        {
            cerr << "Error reading from " << osmFiles[i] << endl ;
            continue ;
        }

        SQLite::Database &db = handle() ;

        for ( const auto &layer: cfg.layers ) {
  
            createLayerTable(layer.name, layer.geometry, "3857") ;

            SQLite::Session session(&db) ;
            SQLite::Connection &con = session.handle() ;
        
            SQLite::Transaction trans(con) ;

            feature_map_t &feature_map = layer_map[layer.name] ;

            if ( layer.geometry == "lines" ) {
                for(int k=0 ; k<doc.ways_.size() ; k++ )
                {
                    auto way = doc.ways_[k] ;

                     // deal with closed ways

                    if ( way.nodes_.front() == way.nodes_.back() )
                    {
                        if ( way.tags_.get("area") == "yes" ) continue ;
                        if ( !way.tags_.contains("highway") && !way.tags_.contains("barrier") && !way.tags_.contains("contour") ) continue ;
                    }

                    const auto matched_rules = layer.matchNode(way.tags_, OsmObjectType::Way);

                    if ( matched_rules.empty() ) continue ;

                  
                    feature_map.emplace(way.id_, FeatureData(matched_rules, way.tags_)) ;

                    addOSMLayerLine(con, doc, way.id_, way, layer) ;
                
                }

                 // relations of type route, merge ways into chunks

                vector<OSM::Way> chunk_list ;

                for(int k=0 ; k<doc.relations_.size() ; k++ )
                {
                    auto relation = doc.relations_[k] ;

                    if ( relation.tags_.get("type") != "route" ) continue ;

                    const auto matched_rules = layer.matchNode(relation.tags_, OsmObjectType::Relation);

                    if ( matched_rules.empty() ) continue ;

                    feature_map.emplace(relation.id_, FeatureData(matched_rules, relation.tags_));

                    vector<OSM::Way> chunks ;
                    if ( !OSM::Document::makeWaysFromRelation(doc, relation, chunks) ) continue ;

                    for(int c=0 ; c<chunks.size() ; c++)
                    {
                        addOSMLayerLine(con, doc, relation.id_, chunks[c], layer) ;
                    }
                }
            } else if ( layer.geometry == "points" ) {
                for(int k=0 ; k<doc.nodes_.size() ; k++ )
                {
                    auto node = doc.nodes_[k] ;

                    const auto matched_rules = layer.matchNode(node.tags_, OsmObjectType::Node);

                    if ( matched_rules.empty() ) continue ;

                    feature_map.emplace(node.id_, FeatureData(matched_rules, node.tags_));

                    addOSMLayerPoint(con, node, layer) ;
                }

                // multipolgons centroids

                for(int k=0 ; k<doc.relations_.size() ; k++ )
                {
                    auto relation = doc.relations_[k] ;

                    string rel_type = relation.tags_.get("type") ;
                    if (  rel_type != "multipolygon" && rel_type != "boundary" ) continue ;

                    const auto matched_rules = layer.matchNode(relation.tags_, OsmObjectType::Polygon);

                    if ( matched_rules.empty() ) continue ;

                    feature_map.emplace(relation.id_, FeatureData(matched_rules, relation.tags_));

                    OSM::Polygon polygon ;
                    if ( !OSM::Document::makePolygonsFromRelation(doc, relation, polygon) ) continue ;

                    addOSMLayerPolygonCentroid(con, doc, relation.id_, polygon, layer) ;
                }

                for(int k=0 ; k<doc.ways_.size() ; k++ )
                {
                    auto way = doc.ways_[k] ;

                    if ( way.nodes_.front() != way.nodes_.back() ) continue ;
                    if ( way.tags_.get("area") == "no" ) continue ;
                    if ( way.tags_.contains("highway") ) continue ;
                    if ( way.tags_.contains("barrier") ) continue ;

                    const auto matched_rules = layer.matchNode(way.tags_, OsmObjectType::Polygon);

                    if ( matched_rules.empty() ) continue ;

                    feature_map.emplace(way.id_, FeatureData(matched_rules, way.tags_));

                    OSM::Polygon poly ;

                    OSM::Ring ring ;
                    ring.nodes_.insert(ring.nodes_.end(), way.nodes_.begin(), way.nodes_.end()) ;
                    poly.rings_.push_back(ring) ;
                    poly.tags_ = way.tags_ ;
                  
                    addOSMLayerPolygonCentroid(con, doc, way.id_, poly, layer) ;
                }
            } else if ( layer.geometry == "polygons" ) {
                for(int k=0 ; k<doc.relations_.size() ; k++ )
                {
                    auto relation = doc.relations_[k] ;

                    string rel_type = relation.tags_.get("type") ;
                    if (  rel_type != "multipolygon" && rel_type != "boundary" ) continue ;

                    const auto matched_rules = layer.matchNode(relation.tags_, OsmObjectType::Polygon);

                    if ( matched_rules.empty() ) continue ;

                    feature_map.emplace(relation.id_, FeatureData(matched_rules, relation.tags_));

                    OSM::Polygon polygon ;
                    if ( !OSM::Document::makePolygonsFromRelation(doc, relation, polygon) ) continue ;

                    addOSMLayerPolygon(con, doc, relation.id_, polygon, layer) ;
                }

                for(int k=0 ; k<doc.ways_.size() ; k++ )
                {
                    auto way = doc.ways_[k] ;

                    if ( way.nodes_.front() != way.nodes_.back() ) continue ;
                    if ( way.tags_.get("area") == "no" ) continue ;
                    if ( way.tags_.contains("highway") ) continue ;
                    if ( way.tags_.contains("barrier") ) continue ;

                    const auto matched_rules = layer.matchNode(way.tags_, OsmObjectType::Polygon);

                    if ( matched_rules.empty() ) continue ;

                    feature_map.emplace(way.id_, FeatureData(matched_rules, way.tags_));

                    OSM::Polygon poly ;

                    OSM::Ring ring ;
                    ring.nodes_.insert(ring.nodes_.end(), way.nodes_.begin(), way.nodes_.end()) ;
                    poly.rings_.push_back(ring) ;
                    poly.tags_ = way.tags_ ;
                  
                    addOSMLayerPolygon(con, doc, way.id_, poly, layer) ;
                }
            }

            trans.commit() ;
        }

        
    }
                    
    return true ;

}
