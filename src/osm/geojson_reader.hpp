#pragma once

#include "feature_collection.hpp"

#include <istream>
#include <string>

FeatureCollection parseGeoJSON(std::istream &stream, const std::string &source_layer);
FeatureCollection readGeoJSONFeatures(const std::string &file_path);
