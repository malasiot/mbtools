#include "geojson_reader.hpp"

#include "variant.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace {

const Variant &requireMember(const Variant &object, const std::string &name)
{
    if (!object.isObject() || !object.has(name)) {
        throw std::runtime_error("GeoJSON object is missing '" + name + "'");
    }
    return object[name];
}

std::string requireString(const Variant &value, const std::string &name)
{
    if (!value.isString()) {
        throw std::runtime_error("GeoJSON '" + name + "' must be a string");
    }
    return value.as<std::string>();
}

std::string valueAsString(const Variant &value)
{
    if (value.isString()) return value.as<std::string>();
    if (value.isBoolean()) return value.as<bool>() ? "true" : "false";
    if (value.isNumber()) {
        std::ostringstream stream;
        stream << std::setprecision(15) << value.as<double>();
        return stream.str();
    }
    if (value.isArray() || value.isObject()) return value.toJSON();
    return {};
}

LatLon parsePosition(const Variant &coordinates)
{
    if (!coordinates.isArray() || coordinates.length() < 2 ||
        !coordinates[0].isNumber() || !coordinates[1].isNumber()) {
        throw std::runtime_error("GeoJSON position must contain numeric longitude and latitude");
    }

    const double lon = coordinates[0].as<double>();
    const double lat = coordinates[1].as<double>();
    if (!std::isfinite(lon) || !std::isfinite(lat)) {
        throw std::runtime_error("GeoJSON coordinates must be finite");
    }
    return LatLon(lat, lon);
}

ring_t parseLineCoordinates(const Variant &coordinates, size_t minimum_positions)
{
    if (!coordinates.isArray() || coordinates.length() < minimum_positions) {
        throw std::runtime_error("GeoJSON line has too few positions");
    }

    ring_t line;
    line.reserve(coordinates.length());
    for (const auto &position : coordinates) {
        line.emplace_back(parsePosition(position));
    }
    return line;
}

std::vector<ring_t> parsePolygonCoordinates(const Variant &coordinates)
{
    if (!coordinates.isArray() || coordinates.length() == 0) {
        throw std::runtime_error("GeoJSON polygon must contain at least one ring");
    }

    std::vector<ring_t> rings;
    rings.reserve(coordinates.length());
    for (const auto &ring : coordinates) {
        rings.emplace_back(parseLineCoordinates(ring, 4));
    }
    return rings;
}

std::string partId(const std::string &id, size_t part)
{
    return id + "/" + std::to_string(part);
}

void parseGeometry(const Variant &geometry, const std::string &id,
                   const Dictionary &attributes, FeatureCollection &features)
{
    if (geometry.isNull() || geometry.isUndefined()) return;
    if (!geometry.isObject()) {
        throw std::runtime_error("GeoJSON geometry must be an object or null");
    }

    const std::string type = requireString(requireMember(geometry, "type"), "geometry type");
    if (type == "GeometryCollection") {
        const auto &geometries = requireMember(geometry, "geometries");
        if (!geometries.isArray()) {
            throw std::runtime_error("GeoJSON geometries must be an array");
        }
        for (size_t i = 0; i < geometries.length(); ++i) {
            parseGeometry(geometries[static_cast<uint>(i)], partId(id, i), attributes, features);
        }
        return;
    }

    const auto &coordinates = requireMember(geometry, "coordinates");
    if (type == "Point") {
        const LatLon point = parsePosition(coordinates);
        features.points_.emplace_back(id, point.lat_, point.lon_, attributes);
    } else if (type == "MultiPoint") {
        if (!coordinates.isArray()) {
            throw std::runtime_error("GeoJSON MultiPoint coordinates must be an array");
        }
        for (size_t i = 0; i < coordinates.length(); ++i) {
            const LatLon point = parsePosition(coordinates[static_cast<uint>(i)]);
            features.points_.emplace_back(partId(id, i), point.lat_, point.lon_, attributes);
        }
    } else if (type == "LineString") {
        LineStringFeature line(id, attributes);
        line.coords_ = parseLineCoordinates(coordinates, 2);
        features.lines_.emplace_back(std::move(line));
    } else if (type == "MultiLineString") {
        if (!coordinates.isArray()) {
            throw std::runtime_error("GeoJSON MultiLineString coordinates must be an array");
        }
        MultiLineStringFeature lines(id, attributes);
        for (const auto &line : coordinates) {
            lines.coords_.emplace_back(parseLineCoordinates(line, 2));
        }
        features.multi_lines_.emplace_back(std::move(lines));
    } else if (type == "Polygon") {
        PolygonFeature polygon(id, attributes);
        polygon.rings_ = parsePolygonCoordinates(coordinates);
        features.polygons_.emplace_back(std::move(polygon));
    } else if (type == "MultiPolygon") {
        if (!coordinates.isArray()) {
            throw std::runtime_error("GeoJSON MultiPolygon coordinates must be an array");
        }
        for (size_t i = 0; i < coordinates.length(); ++i) {
            PolygonFeature polygon(partId(id, i), attributes);
            polygon.rings_ = parsePolygonCoordinates(coordinates[static_cast<uint>(i)]);
            features.polygons_.emplace_back(std::move(polygon));
        }
    } else {
        throw std::runtime_error("unsupported GeoJSON geometry type: " + type);
    }
}

void parseFeature(const Variant &feature, const std::string &layer_name,
                  size_t feature_index, FeatureCollection &features)
{
    if (!feature.isObject() ||
        requireString(requireMember(feature, "type"), "feature type") != "Feature") {
        throw std::runtime_error("GeoJSON features array must contain Feature objects");
    }

    std::string id = std::to_string(feature_index);
    if (feature.has("id")) {
        const auto &feature_id = feature["id"];
        if (feature_id.isString() || feature_id.isNumber()) {
            const std::string parsed_id = valueAsString(feature_id);
            if (!parsed_id.empty()) id = parsed_id;
        } else if (!feature_id.isNull() && !feature_id.isUndefined()) {
            throw std::runtime_error("GeoJSON feature id must be a string or number");
        }
    }

    Dictionary attributes;
    if (feature.has("properties")) {
        const auto &properties = feature["properties"];
        if (!properties.isNull() && !properties.isUndefined()) {
            if (!properties.isObject()) {
                throw std::runtime_error("GeoJSON feature properties must be an object or null");
            }
            for (auto it = properties.begin(); it != properties.end(); ++it) {
                const std::string value = valueAsString(it.value());
                if (!value.empty()) attributes[it.key()] = value;
            }
        }
    }
    if (attributes.get("layer").empty()) {
        attributes["layer"] = layer_name;
    }

    parseGeometry(requireMember(feature, "geometry"), id, attributes, features);
}

}

FeatureCollection parseGeoJSON(std::istream &stream, const std::string &source_layer)
{
    const Variant root = Variant::fromJSON(stream);
    if (!root.isObject()) {
        throw std::runtime_error("GeoJSON root must be an object");
    }
    if (requireString(requireMember(root, "type"), "type") != "FeatureCollection") {
        throw std::runtime_error("expected a GeoJSON FeatureCollection");
    }

    std::string layer_name = source_layer;
    if (root.has("name")) {
        const auto &name = root["name"];
        if (name.isString() && !name.as<std::string>().empty()) {
            layer_name = name.as<std::string>();
        } else if (!name.isNull() && !name.isUndefined()) {
            throw std::runtime_error("GeoJSON FeatureCollection 'name' must be a string");
        }
    }

    const auto &source_features = requireMember(root, "features");
    if (!source_features.isArray()) {
        throw std::runtime_error("GeoJSON FeatureCollection 'features' must be an array");
    }

    FeatureCollection features;
    for (size_t i = 0; i < source_features.length(); ++i) {
        parseFeature(source_features[static_cast<uint>(i)], layer_name, i, features);
    }
    return features;
}

FeatureCollection readGeoJSONFeatures(const std::string &file_path)
{
    std::ifstream stream(file_path);
    if (!stream) {
        throw std::runtime_error("cannot open GeoJSON file: " + file_path);
    }

    try {
        return parseGeoJSON(stream, std::filesystem::path(file_path).stem().string());
    } catch (const std::runtime_error &error) {
        throw std::runtime_error(file_path + ": " + error.what());
    }
}
