#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include "dictionary.hpp"
#include "geom_helpers.hpp"

struct FeatureBase {
    FeatureBase(const std::string &id, const Dictionary &attrs): attrs_(attrs), id_(id) {}

    Dictionary attrs_ ;
    std::string id_ ;
};

struct LatLon {
    LatLon(double lat, double lon): lat_(lat), lon_(lon) {}
    double lat_, lon_ ;
};

struct PointFeature: public FeatureBase {
    PointFeature(const std::string &id, double lat, double lon, const Dictionary &tags):
        FeatureBase(id, tags), coords_(lat, lon) {}

    LatLon coords_ ;
};
using ring_t = std::vector<LatLon> ;

struct LineStringFeature: public FeatureBase {
    LineStringFeature(const std::string &id, const Dictionary &tags):
        FeatureBase(id, tags) {}

    ring_t coords_ ;
};

struct MultiLineStringFeature: public FeatureBase {
    MultiLineStringFeature(const std::string &id, const Dictionary &tags):
        FeatureBase(id, tags) {}

    std::vector<ring_t> coords_ ;
};


struct PolygonFeature: public FeatureBase {
    PolygonFeature(const std::string &id, const Dictionary &tags):
        FeatureBase(id, tags) {}

    std::vector<ring_t> rings_ ;

};

class FeatureCollection {
public:
    std::vector<PolygonFeature> polygons_ ;
    std::vector<LineStringFeature> lines_ ;
    std::vector<PointFeature> points_ ;
    std::vector<MultiLineStringFeature> multi_lines_ ;

    void assignUniqueFeatureIds(std::uint64_t &next_id) {
        const auto assign_ids = [&next_id](auto &features) {
            for (auto &feature : features) {
                feature.id_ = std::to_string(next_id++);
            }
        };

        assign_ids(points_);
        assign_ids(lines_);
        assign_ids(polygons_);
        assign_ids(multi_lines_);
    }
};