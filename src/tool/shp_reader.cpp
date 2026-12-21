#include "shp_reader.hpp"
#include <filesystem>
#include <sstream>
#include <shapefil.h>
#include <iomanip>
#include <cctype>

#include "dictionary.hpp"
#include <iconv.h>
#include <iostream>

using namespace std ;
namespace fs = std::filesystem ;

struct DBField {
    DBFFieldType type_ ;
    int width_, precision_ ;
    char name_[12] ;
};

static bool equalsIgnoreCase(const std::string &left, const std::string &right) {
    if (left.size() != right.size()) return false;

    for (size_t i = 0; i < left.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(left[i])) !=
            std::tolower(static_cast<unsigned char>(right[i]))) {
            return false;
        }
    }

    return true;
}

static std::string trimDbfValue(const char *value) {
    if (!value) return {};

    std::string result(value);
    const auto first = result.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};

    const auto last = result.find_last_not_of(" \t\r\n");
    return result.substr(first, last - first + 1);
}

string to_utf8( const string &src, const string &enc )
{
    std::vector<char> in_buf(src.begin(), src.end());
    char* src_ptr = &in_buf[0];
    size_t src_size = src.size();

    const size_t buf_size_ = 1024 ;
    const bool ignore_error_ = true ;

    std::vector<char> buf(buf_size_);
    std::string dst;

    iconv_t cd = iconv_open( "UTF-8", enc.c_str() );

    if ( cd != (iconv_t)-1 ) {

        while ( 0 < src_size ) {

            char* dst_ptr = &buf[0];
            size_t dst_size = buf.size();
            size_t res = ::iconv(cd, &src_ptr, &src_size, &dst_ptr, &dst_size);

            if (res == (size_t)-1) {
                if (errno == E2BIG)  ;
                else if ( ignore_error_ ) {
                    // skip character
                    ++src_ptr;
                    --src_size;
                } else {
                    break ;
                }
            }
            dst.append(&buf[0], buf.size() - dst_size);
        }

        iconv_close( cd );
    }

    return  dst ;
}

static void parse_record(DBFHandle db_handle, int index, const vector<DBField> &fields, Dictionary &dict, const string &enc) {
    for( uint i=0 ;i<fields.size() ; i++ ) {
        const DBField &f = fields[i] ;

        stringstream fstr ;
        if ( f.type_ == FTDouble ) {
            double val = DBFReadDoubleAttribute(db_handle, index, i) ;
            fstr << std::setiosflags(ios::fixed) << val ;
        }
        else if ( f.type_ == FTInteger ) {
            fstr << trimDbfValue(DBFReadStringAttribute(db_handle, index, i));
        }
        else if ( f.type_ == FTString ) {
            const char *p = DBFReadStringAttribute(db_handle, index, i) ;
            fstr << to_utf8(p, enc) ;
        }

        string sval = fstr.str() ;

        if ( !sval.empty() )
            dict[f.name_] = sval ;
    }
}

bool readSHPFeatures(const std::string &fpath, FeatureCollection &features, const char *char_enc) {

    fs::path fp(fpath) ;
    fs::path dir = fs::canonical(fp.parent_path().empty() ? fs::current_path() : fp.parent_path()) ;
    string file_name_prefix = fp.stem().string() ;

    // open database file

    DBFHandle db_handle = DBFOpen( ( dir / (file_name_prefix + ".dbf") ).native().c_str(), "rb" );

    if ( !db_handle ) return false ;

    uint n_fields = DBFGetFieldCount(db_handle) ;

    vector<DBField> field_info ;

    for( uint i = 0 ; i<n_fields ; i++ ) {
        DBField fr ;

        fr.type_ = DBFGetFieldInfo( db_handle, i, fr.name_, &fr.width_, &fr.precision_);
        fr.name_[sizeof(fr.name_) - 1] = '\0';
        field_info.push_back(std::move(fr)) ;
    }

    SHPHandle shp_handle = SHPOpen( ( dir / file_name_prefix ).native().c_str(), "rb");
    if ( !shp_handle ) {
        DBFClose(db_handle);
        return false;
    }

    int shp_entities, shp_geomtype ;
    SHPGetInfo( shp_handle, &shp_entities, &shp_geomtype, 0, 0) ;

    string out_geomtype ;

    switch ( shp_geomtype )
    {
    case SHPT_POINT:
    case SHPT_MULTIPOINT:
        out_geomtype = "points" ;
        break ;
    case SHPT_ARC:
        out_geomtype = "lines" ;
        break ;
    case SHPT_POLYGON:
        out_geomtype = "polygons" ;
        break ;
    default:    {
        cerr << fpath << ": unsupported geometry type (" << shp_geomtype << ")" << endl ;
        SHPClose(shp_handle);
        DBFClose(db_handle);
        return false ;
    }
    }

    
    for( uint i=0 ; i<shp_entities ; i++ ) {
        SHPObject *obj = SHPReadObject( shp_handle, i );
        if ( !obj ) {
            SHPClose(shp_handle);
            DBFClose(db_handle);
            return false;
        }

        Dictionary attrs ;
        parse_record(db_handle, i, field_info, attrs, char_enc) ;

        std::string id;
        std::string layer = file_name_prefix;
        for (size_t field_index = 0; field_index < field_info.size(); ++field_index) {
            const auto &field = field_info[field_index];
            if (equalsIgnoreCase(field.name_, "fid") &&
                !DBFIsAttributeNULL(db_handle, i, static_cast<int>(field_index))) {
                id = trimDbfValue(DBFReadStringAttribute(
                    db_handle, i, static_cast<int>(field_index)));
            }
            if (equalsIgnoreCase(field.name_, "layer")) {
                const std::string field_layer = attrs.get(field.name_);
                if (!field_layer.empty()) layer = field_layer;
            }
        }
        if (id.empty()) id = std::to_string(obj->nShapeId);
        attrs["layer"] = layer;

        if ( shp_geomtype == SHPT_POINT ) {
            features.points_.emplace_back(id, obj->padfY[0], obj->padfX[0], attrs);
        } else if ( shp_geomtype == SHPT_ARC ) {
           
            LineStringFeature ls(id, attrs) ;
            
            for (uint j=0 ; j<obj->nVertices ; j++) {
                double x = obj->padfX[j] ;
                double y = obj->padfY[j] ;
                ls.coords_.emplace_back(y, x) ;
            }
            features.lines_.emplace_back(std::move(ls));
        }
        else if ( shp_geomtype == SHPT_POLYGON ) {
            PolygonFeature poly(id, attrs) ;
            
            double *vx = obj->padfX, *vy = obj->padfY ;
        
            for( int r = 0 ; r<obj->nParts ; r++ ) {
                ring_t ring ;
                uint count, last ;
                if ( r+1 < obj->nParts ) last = obj->panPartStart[r+1] ;
                else last = obj->nVertices ;

                count = last - obj->panPartStart[r] ;

                for (uint j=0 ; j<count ; j++) {
                    ring.emplace_back(*vy++, *vx++) ;
                }

                poly.rings_.emplace_back(std::move(ring));
            }
            features.polygons_.emplace_back(std::move(poly));
        }


        SHPDestroyObject(obj) ;

    }

    SHPClose(shp_handle);
    DBFClose(db_handle);
    return true ;
}