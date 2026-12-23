#pragma once
#include "geom_helpers.hpp"
#include "variant.hpp"
#include "parser/expression.hpp"

#include <string>
#include <vector>
#include <map>
#include <utility>
#include <optional>
#include <memory>

#include "dictionary.hpp"

// ==========================================
// 1. Filter expression
// ==========================================

enum class OsmObjectType {
    Node,
    Way,
    Polygon,
    Relation,
    Area
};

struct FilterNode {
    ExpressionPtr expression;
    bool evaluate(const EvalContext &context) const;
};



// ==========================================
// 2. Output Tag, Action, Rule, Layer & Settings
// ==========================================

struct OutputTagRule {
    std::string key;
    ExpressionPtr expression;
};

struct RuleAction {
    int min_zoom = 0;
    int max_zoom = 14;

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
        double default_simplification = 0.0;
        std::map<int, double> simplification_by_zoom;

        double simplificationAtZoom(int zoom) const;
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
};
