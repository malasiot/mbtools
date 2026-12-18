#pragma once

#include <yaml-cpp/yaml.h>
#include "geom_helpers.hpp"
#include "variant.hpp"

#include <string>
#include <vector>
#include <unordered_set>
#include <variant>
#include <regex>
#include <utility>
#include <optional>
#include <memory>

#include "dictionary.hpp"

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
    Polygon,
    Relation,
    Area
};

struct OsmTypeCondition {
    std::unordered_set<OsmObjectType> allowed_types;
    bool negate = false; // Supports `osm_type_not_in` if needed

    bool evaluate(OsmObjectType obj_type) const;
};


struct TagCondition {
    std::variant<std::string, std::regex> key;

    FilterOp op = FilterOp::Exists;
    std::variant<bool, std::string, std::unordered_set<std::string>, std::regex> value = false;

    bool matchValue(const std::string& val) const;
    bool evaluate(const Dictionary& tags) const;
};

enum class LogicOp { All, Any, None };

struct LogicCondition {
    LogicOp op;
    std::vector<struct FilterNode> children;
};

struct FilterNode {
    std::variant<TagCondition, OsmTypeCondition, LogicCondition> node;

     bool evaluate(const Dictionary& tags, OsmObjectType obj_type) const;
};



// ==========================================
// 2. Output Tag, Action, Rule, Layer & Settings
// ==========================================

using value_t = std::variant<Variant, struct ValueExpression> ;

struct ValueExpression {
    std::string op; 
    std::vector<value_t> args;
};

struct OutputTagRule {
    std::string key;      
    std::optional<value_t> value;  

    int min_zoom = 0;
    int max_zoom = 14;
};

struct RuleAction {
    int min_zoom = 14;      // Auto-derived from min of output_tags (or overridden)
    int max_zoom = 0;       // Auto-derived from max of output_tags (or overridden)

    std::vector<OutputTagRule> output_tags;
};

struct LayerRule {
    std::string id;
    FilterNode filter;
    RuleAction action;
};

struct LayerConfig {
    std::string name;
    std::string geometry; // "Point", "LineString", "Polygon"
    std::vector<LayerRule> rules;

    std::vector<const LayerRule*> match(const Dictionary& tags, OsmObjectType obj_type) const;

    std::pair<int, int> getZoomRange() const {
        int min_zoom = 100;
        int max_zoom = 0;
        for (const auto& rule : rules) {
            min_zoom = std::min(min_zoom, rule.action.min_zoom);
            max_zoom = std::max(max_zoom, rule.action.max_zoom);
        }
         
        return {min_zoom, max_zoom};
    }

};



// ==========================================
// 3. Main MapConfig Class
// ==========================================

class MapConfig {
public:

    struct GlobalSettings {
        int min_zoom = 0;
        int max_zoom = 14;
        std::string tile_format = "mvt";
        int buffer = 64;
        std::string name;
        std::string description;
        std::string attribution;
        std::optional<BBox> bbox;
        std::vector<std::string> languages; // For name tag generation
    };

    GlobalSettings settings;
    std::vector<LayerConfig> layers;

    static MapConfig loadFromFile(const std::string& filepath);
    

    // Extracts and renames only the OSM tags valid for the given zoom level
    void extractOutputTags(const Dictionary& osm_tags, const RuleAction& action, int zoom, std::map<std::string, Variant> &) const;

private:
    static LayerConfig parseLayer(const Variant& node, const GlobalSettings& defaults);
    static LayerRule parseRule(const Variant& node, const GlobalSettings& defaults);
    static FilterNode parseFilterNode(const Variant& node);
    static RuleAction parseAction(const Variant& node, const GlobalSettings& defaults);
    static Variant evaluateValueExpression(const value_t &value_expr, const Dictionary &osm_tags, int zoom);
    static void parseValueExpression(const Variant& node, ValueExpression& expr);
};
