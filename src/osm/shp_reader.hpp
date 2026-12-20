#pragma once

#include "feature_collection.hpp"

bool readSHPFeatures(const std::string &fpath, FeatureCollection &features, const char *enc = "utf8");
