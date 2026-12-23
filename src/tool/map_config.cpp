#include "map_config.hpp"

#include <stdexcept>
#include <algorithm>
#include <iterator>
#include <map>
#include <utility>
#include <fstream>
#include <charconv>
#include <cmath>

#include "parser/functions.hpp"
#include "util/config.hpp"
#include "parser/parser.hpp"

namespace {

std::string trim(const std::string &value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

void populateTagIdentifiers(EvalContext &context) {
    for (const auto &[key, value] : context.tags_) {
        context.identifiers_[key] = Variant(value);
    }
}

std::optional<size_t> findAssignmentSeparator(const std::string &source) {
    char quote = '\0';
    bool escaped = false;
    for (size_t i = 0; i < source.size(); ++i) {
        const char current = source[i];
        if (quote != '\0') {
            if (escaped) {
                escaped = false;
            } else if (current == '\\') {
                escaped = true;
            } else if (current == quote) {
                quote = '\0';
            }
            continue;
        }
        if (current == '\'' || current == '"') {
            quote = current;
        } else if (current == '=') {
            const char previous = i == 0 ? '\0' : source[i - 1];
            const char next = i + 1 == source.size() ? '\0' : source[i + 1];
            if (previous != '=' && previous != '!' && previous != '<' &&
                previous != '>' && next != '=') {
                return i;
            }
        }
    }
    return std::nullopt;
}

std::string osmObjectTypeName(OsmObjectType type) {
    switch (type) {
    case OsmObjectType::Node:
        return "node";
    case OsmObjectType::Way:
        return "way";
    case OsmObjectType::Polygon:
        return "polygon";
    case OsmObjectType::Relation:
        return "relation";
    case OsmObjectType::Area:
        return "area";
    }
    throw std::runtime_error("Invalid OSM object type");
}

} // namespace

bool FilterNode::evaluate(const EvalContext &context) const {
    return expression->eval(context).toBoolean();
}

double MapConfig::GlobalSettings::simplificationAtZoom(int zoom) const {
    const auto next = simplification_by_zoom.upper_bound(zoom);
    if (next == simplification_by_zoom.begin()) {
        return default_simplification;
    }
    return std::prev(next)->second;
}

std::vector<const LayerRule*> LayerConfig::match(const Dictionary &tags, OsmObjectType obj_type) const
{
    EvalContext context;
    context.tags_ = tags;
    populateTagIdentifiers(context);
    context.identifiers_["osm_type"] = Variant(osmObjectTypeName(obj_type));
    expression_functions::populate(context);

    std::vector<const LayerRule*> matched_rules;
    for (const auto &rule : rules)  {
        if (rule.filter.evaluate(context))  {
            matched_rules.push_back(&rule);
        }
    }
    return matched_rules;
}

// ==========================================
// MapConfig Parsing & Tag Extraction
// ==========================================

MapConfig MapConfig::loadFromFile(const std::string &filepath) {

    std::ifstream file(filepath);
    if (!file.is_open()) {
        throw std::runtime_error("Failed to open JSON file: " + filepath);
    }

    Variant root;
    try{
        root = Variant::fromConfigFile(filepath);
    }
    catch (const std::runtime_error &e) {
        throw std::runtime_error("Failed to parse MapConfig from file: " + filepath + ". Error: " + e.what());
    }

    MapConfig config;

    std::cout << "Loaded MapConfig from: " << filepath << std::endl;

    config.settings.min_zoom = root.get<int>("min_zoom", 0);
    config.settings.max_zoom = root.get<int>("max_zoom", 18);
    config.settings.tile_format = root.get<std::string>("tile_format", "mvt");
    config.settings.buffer = root.get<int>("buffer", 0);
    config.settings.name = root.get<std::string>("name", "");
    config.settings.description = root.get<std::string>("description", "");
    config.settings.attribution = root.get<std::string>("attribution", "");

    if (root.has("simplification")) {
        const Variant &simplification = root["simplification"];
        if (!simplification.isObject()) {
            throw std::runtime_error("'simplification' must be an object.");
        }

        for (const std::string &key : simplification.keys()) {
            const Variant &value = simplification.at(key);
            if (!value.isNumber() || !std::isfinite(value.toFloat()) ||
                value.toFloat() < 0.0) {
                throw std::runtime_error(
                    "'simplification." + key +
                    "' must be a finite, non-negative number of pixels.");
            }

            if (key == "default") {
                config.settings.default_simplification = value.toFloat();
                continue;
            }

            int zoom = 0;
            if (key.size() < 2 || key[0] != 'z') {
                throw std::runtime_error(
                    "Invalid simplification zoom key '" + key +
                    "'; expected 'default' or 'z0' through 'z31'.");
            }
            const char *begin = key.data() + 1;
            const char *end = key.data() + key.size();
            const auto [parsed_end, error] = std::from_chars(begin, end, zoom);
            if (error != std::errc{} || parsed_end != end ||
                zoom < 0 || zoom > 31) {
                throw std::runtime_error(
                    "Invalid simplification zoom key '" + key +
                    "'; expected 'default' or 'z0' through 'z31'.");
            }
            config.settings.simplification_by_zoom[zoom] = value.toFloat();
        }
    }
    
    if ( root.has("languages") && root["languages"].isArray() ) {
        for( const auto &lang : root["languages"]) {
            config.settings.languages.push_back(lang.as<std::string>());
        }
    }

    if ( root.has("bbox") ) {
        const auto bbox = root["bbox"];
        if (!bbox.isArray() || bbox.length() != 4) {
            throw std::runtime_error("'settings.bbox' must be [min_lon, min_lat, max_lon, max_lat].");
        }
        const double min_lon = bbox[0].as<double>();
        const double min_lat = bbox[1].as<double>();
        const double max_lon = bbox[2].as<double>();
        const double max_lat = bbox[3].as<double>();

        config.settings.bbox = BBox{};

        tms::latlonToMeters(min_lat, min_lon, config.settings.bbox.value().minx_, config.settings.bbox.value().miny_);
        tms::latlonToMeters(max_lat, max_lon, config.settings.bbox.value().maxx_, config.settings.bbox.value().maxy_);
        config.settings.bbox.value().srid_ = 3857;
    }

    if ( root.has("layers") ) {
        const auto layers_node = root["layers"];
        if ( !layers_node.isArray() ) {
            throw std::runtime_error("'layers' must be an array.");
        }
        for (size_t i = 0; i < layers_node.length(); ++i) {
            config.layers.push_back(parseLayer(layers_node[i], config.settings));
        }
    }

    return config;
}

LayerConfig MapConfig::parseLayer(const Variant &node, const GlobalSettings &defaults)
{
    if (!node.has("name"))   {
        throw std::runtime_error("Layer definition missing required 'name' field.");
    }

    LayerConfig layer;
    layer.name = node["name"].as<std::string>();

    layer.geometry = node.get<std::string>("geometry", "");

    if ( node.has("rules") ) {
        const auto rules_node = node["rules"];
        if ( !rules_node.isArray() ) {
            throw std::runtime_error("'rules' must be an array in layer: " + layer.name);
        }
        for (size_t i = 0; i < rules_node.length(); ++i) {
            layer.rules.push_back(parseRule(rules_node[i], defaults));
        }
    }
    

    return layer;
}

LayerRule MapConfig::parseRule(const Variant &node, const GlobalSettings &defaults) {

    LayerRule rule;

    rule.id = node.get<std::string>("id", "");

    if ( !node.has("filter") ) {
        throw std::runtime_error("Rule missing 'filter' expression: " + rule.id);
    }
    rule.filter = parseFilterNode(node["filter"]);

    if ( !node.has("action") ) {
        throw std::runtime_error("Rule missing 'action' block: " + rule.id);
    }
    rule.action = parseAction(node["action"], defaults);
    
    return rule;
}

FilterNode MapConfig::parseFilterNode(const Variant &node) {
    if (!node.isString()) {
        throw std::runtime_error("'filter' must be an expression string.");
    }

    try {
        return FilterNode{Parser(node.toString()).parse()};
    } catch (const ParseException &error) {
        throw std::runtime_error("Invalid filter expression: " + error.what());
    }
}

RuleAction MapConfig::parseAction(const Variant &node, const GlobalSettings &defaults)
{
    RuleAction action;

    action.min_zoom = defaults.min_zoom;
    action.max_zoom = defaults.max_zoom;


    if ( node.has("tags") ) {
        const auto &out_tags = node["tags"];
        if (!out_tags.isArray()) {
            throw std::runtime_error("'tags' must be an array.");
        }

        for (const auto &item : out_tags) {
            OutputTagRule tag_rule;

            if (!item.isString()) {
                throw std::runtime_error(
                    "Each 'tags' entry must be a tag key or assignment expression.");
            }

            const std::string specification = item.toString();
            if (const auto separator = findAssignmentSeparator(specification)) {
                tag_rule.key = trim(specification.substr(0, *separator));
                const std::string expression =
                    trim(specification.substr(*separator + 1));
                if (tag_rule.key.empty()) {
                    throw std::runtime_error(
                        "Assignment in 'tags' must specify an output key.");
                }
                if (expression.empty()) {
                    throw std::runtime_error(
                        "Assignment in 'tags' must specify an expression for key '" +
                        tag_rule.key + "'.");
                }
                try {
                    tag_rule.expression = Parser(expression).parse();
                } catch (const ParseException &error) {
                    throw std::runtime_error(
                        "Invalid expression for output tag '" + tag_rule.key +
                        "': " + error.what());
                }
            } else {
                tag_rule.key = trim(specification);
                if (tag_rule.key.empty()) {
                    throw std::runtime_error("'tags' entries cannot be empty.");
                }
            }

            action.output_tags.push_back(std::move(tag_rule));
        }
    }
    
    // Fallback if output_tags was empty
    if (action.output_tags.empty())
    {
        action.min_zoom = defaults.min_zoom;
        action.max_zoom = defaults.max_zoom;
    }

    // Explicit action-level overrides
    if ( node.has("min_zoom") )
        action.min_zoom = node["min_zoom"].as<int>();
    if ( node.has("max_zoom") )
        action.max_zoom = node["max_zoom"].as<int>();
    
    return action;
}

static void makeNameTag(const Dictionary &osm_tags, const std::vector<std::string> &languages, std::map<std::string, Variant> &result) {
    // Check for the default 'name' tag
    if (osm_tags.contains("name")) {
        result["name"] = osm_tags.get("name");
    }

    // Iterate through the provided languages and check for localized name tags
    for (const auto &lang : languages) {
        std::string localized_key = "name:" + lang;
        if (osm_tags.contains(localized_key)) {
            result[localized_key] = osm_tags.get(localized_key);
        }
    }

    if (osm_tags.contains("int_name")) {
        result["name_int"] = osm_tags.get("int_name");
    }

}

void MapConfig::extractOutputTags(const Dictionary &osm_tags, const RuleAction &action, int zoom, std::map<std::string, Variant> &result) const
{
    if (zoom < action.min_zoom || zoom > action.max_zoom) return;

    EvalContext context;
    bool context_initialized = false;
    for (const auto &tag_rule : action.output_tags) {
        if (tag_rule.expression) {
            if (!context_initialized) {
                context.tags_ = osm_tags;
                populateTagIdentifiers(context);
                context.identifiers_["zoom"] = Variant(zoom);
                expression_functions::populate(context);
                context_initialized = true;
            }
            result[tag_rule.key] = tag_rule.expression->eval(context);
        } else if (tag_rule.key == "name") {
            makeNameTag(osm_tags, settings.languages, result);
        } else {
            if (osm_tags.contains(tag_rule.key)) {
                result[tag_rule.key] = osm_tags.get(tag_rule.key);
            }
        }
    }
}
