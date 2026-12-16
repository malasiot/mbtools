#pragma once

#include <yaml-cpp/yaml.h>
#include "geom_helpers.hpp"

#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <regex>
#include <utility>

// Represents the OSM tags of a single Node, Way, or Relation
using OsmTags = std::unordered_map<std::string, std::string>;

// ==========================================
// 1. Filter AST (Abstract Syntax Tree)
// ==========================================

enum class FilterOp {
    Equals,
    NotEquals,
    In,
    NotIn,
    Exists,
    Regex
};

enum class OsmObjectType {
    Node,
    Way,
    Relation,
    Area
};

struct OsmTypeCondition {
    std::unordered_set<OsmObjectType> allowed_types;
    bool negate = false; // Supports `osm_type_not_in` if needed

    bool evaluate(OsmObjectType obj_type) const;
};


struct TagCondition {
    std::string key;
    std::regex key_regex;
    bool is_key_regex = false;

    FilterOp op = FilterOp::Exists;
    std::string single_val;
    std::unordered_set<std::string> list_vals;
    bool bool_val = false;
    std::regex regex_val;

    bool matchValue(const std::string& val) const;
    bool evaluate(const OsmTags& tags) const;
};

enum class LogicOp { All, Any, None };

struct FilterNode {
    std::variant<TagCondition, OsmTypeCondition, std::pair<LogicOp, std::vector<FilterNode>>> node;

     bool evaluate(const OsmTags& tags, OsmObjectType obj_type) const;
};

// ==========================================
// 2. Output Tag, Action, Rule, Layer & Settings
// ==========================================

struct OutputTagRule {
    std::string key;        // Exact key ("highway") or prefix wildcard ("name:*")
    std::string rename;     // Optional target key name (ignored if wildcard)
    int min_zoom = 0;
    int max_zoom = 14;
    bool is_wildcard = false;
    std::string prefix;
};

struct RuleAction {
    int min_zoom = 14;      // Auto-derived from min of output_tags (or overridden)
    int max_zoom = 0;       // Auto-derived from max of output_tags (or overridden)
    std::string geometry_transform;
    std::vector<OutputTagRule> output_tags;
};

struct LayerRule {
    std::string id;
    FilterNode filter;
    RuleAction action;
};

struct LayerConfig {
    std::string name;
    std::unordered_set<std::string> geometry_types; // "Point", "LineString", "Polygon"
    std::vector<LayerRule> rules;
};

struct GlobalSettings {
    int min_zoom = 0;
    int max_zoom = 14;
    std::string tile_format = "mvt";
    int buffer = 64;
    std::string name;
    std::string description;
    std::string attribution;
    std::optional<BBox> bbox;
};

// ==========================================
// 3. Main MapConfig Class
// ==========================================

class OsmMapConfig {
public:
    GlobalSettings settings;
    std::vector<LayerConfig> layers;

    static OsmMapConfig loadFromFile(const std::string& filepath);

    // Extracts and renames only the OSM tags valid for the given zoom level
    OsmTags extractOutputTags(const OsmTags& osm_tags, const RuleAction& action, int zoom) const;

private:
    static LayerConfig parseLayer(const YAML::Node& node, const GlobalSettings& defaults);
    static LayerRule parseRule(const YAML::Node& node, const GlobalSettings& defaults);
    static FilterNode parseFilterNode(const YAML::Node& node);
    static RuleAction parseAction(const YAML::Node& node, const GlobalSettings& defaults);
};
