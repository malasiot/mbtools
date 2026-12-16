#include "map_config.hpp"
#include <stdexcept>
#include <algorithm>
#include <utility>

// ==========================================
// TagCondition & FilterNode Evaluation
// ==========================================

static void parseScalarOrSequence(const YAML::Node& val_node, TagCondition& cond, const std::string& op_name) {
    if (val_node.IsScalar()) {
        cond.single_val = val_node.as<std::string>();
    } else if (val_node.IsSequence()) {
        if (val_node.size() == 1) {
            cond.single_val = val_node[0].as<std::string>();
        } else {
            for (const auto& item : val_node) {
                cond.list_vals.insert(item.as<std::string>());
            }
        }
    } else {
        throw std::runtime_error("Operator '" + op_name + "' must be a string or a list of strings.");
    }
}

bool TagCondition::matchValue(const std::string& val) const {
    switch (op) {
        case FilterOp::Exists:    return true;
        case FilterOp::Equals:    return val == single_val;
        case FilterOp::NotEquals: return val != single_val;
        case FilterOp::In:        return list_vals.count(val) > 0;
        case FilterOp::NotIn:     return list_vals.count(val) == 0;
        case FilterOp::Regex:     return std::regex_match(val, regex_val);
    }
    return false;
}


bool TagCondition::evaluate(const OsmTags& tags) const {
    // Case 1: Regex key pattern (e.g., "^seamark:.*")
    if (is_key_regex) {
        bool any_key_matched = false;
        for (const auto& [k, v] : tags) {
            if (std::regex_match(k, key_regex)) {
                any_key_matched = true;
                if (op == FilterOp::Exists) return bool_val;
                if (matchValue(v)) return true;
            }
        }
        if (op == FilterOp::Exists && !bool_val) return !any_key_matched;
        return false;
    }

    // Case 2: Exact key lookup (O(1) path)
    auto it = tags.find(key);
    bool key_exists = (it != tags.end());

    if (op == FilterOp::Exists) {
        return key_exists == bool_val;
    }
    if (op == FilterOp::NotEquals || op == FilterOp::NotIn) {
        return !key_exists || matchValue(it->second);
    }
    return key_exists && matchValue(it->second);
}

bool FilterNode::evaluate(const OsmTags& tags, OsmObjectType obj_type) const {
    if (std::holds_alternative<TagCondition>(node)) {
        return std::get<TagCondition>(node).evaluate(tags);
    }
    if (std::holds_alternative<OsmTypeCondition>(node)) {
        return std::get<OsmTypeCondition>(node).evaluate(obj_type);
    }

    const auto& [logic_op, children] = std::get<std::pair<LogicOp, std::vector<FilterNode>>>(node);

    if (logic_op == LogicOp::All) {
        return std::all_of(children.begin(), children.end(), [&](const auto& c) { return c.evaluate(tags, obj_type); });
    } else if (logic_op == LogicOp::Any) {
        return std::any_of(children.begin(), children.end(), [&](const auto& c) { return c.evaluate(tags, obj_type); });
    } else { // LogicOp::None
        return std::none_of(children.begin(), children.end(), [&](const auto& c) { return c.evaluate(tags, obj_type); });
    }
}

// ==========================================
// MapConfig Parsing & Tag Extraction
// ==========================================

OsmMapConfig OsmMapConfig::loadFromFile(const std::string& filepath) {
    YAML::Node root = YAML::LoadFile(filepath);
    OsmMapConfig config;

    if (auto s = root["settings"]) {
        if (s["min_zoom"])    config.settings.min_zoom = s["min_zoom"].as<int>();
        if (s["max_zoom"])    config.settings.max_zoom = s["max_zoom"].as<int>();
        if (s["tile_format"]) config.settings.tile_format = s["tile_format"].as<std::string>();
        if (s["buffer"])      config.settings.buffer = s["buffer"].as<int>();
        if (s["name"])        config.settings.name = s["name"].as<std::string>();
        if (s["description"]) config.settings.description = s["description"].as<std::string>();
        if (s["attribution"]) config.settings.attribution = s["attribution"].as<std::string>();
        if (s["bbox"]) {
            const auto bbox = s["bbox"];
            if (!bbox.IsSequence() || bbox.size() != 4) {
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
    }

    if (auto layers_node = root["layers"]) {
        if (!layers_node.IsSequence()) {
            throw std::runtime_error("'layers' must be a sequence.");
        }
        for (const auto& l_node : layers_node) {
            config.layers.push_back(parseLayer(l_node, config.settings));
        }
    }

    return config;
}

static OsmObjectType parseOsmObjectType(const std::string& str) {
    if (str == "node")     return OsmObjectType::Node;
    if (str == "way")      return OsmObjectType::Way;
    if (str == "relation") return OsmObjectType::Relation;
    if (str == "area")     return OsmObjectType::Area;
    throw std::runtime_error("Invalid osm_type value: '" + str + "'. Expected node, way, relation, or area.");
}

bool OsmTypeCondition::evaluate(OsmObjectType obj_type) const {
    bool match = allowed_types.count(obj_type) > 0;
    return negate ? !match : match;
}

LayerConfig OsmMapConfig::parseLayer(const YAML::Node& node, const GlobalSettings& defaults) {
    if (!node["name"]) {
        throw std::runtime_error("Layer definition missing required 'name' field.");
    }

    LayerConfig layer;
    layer.name = node["name"].as<std::string>();

    if (auto geoms = node["geometry_types"]) {
        for (const auto& g : geoms) {
            layer.geometry_types.insert(g.as<std::string>());
        }
    }

    if (auto rules_node = node["rules"]) {
        for (const auto& r_node : rules_node) {
            layer.rules.push_back(parseRule(r_node, defaults));
        }
    }

    return layer;
}

LayerRule OsmMapConfig::parseRule(const YAML::Node& node, const GlobalSettings& defaults) {
    LayerRule rule;
    if (node["id"]) rule.id = node["id"].as<std::string>();

    if (!node["filter"]) {
        throw std::runtime_error("Rule missing 'filter' block: " + rule.id);
    }
    rule.filter = parseFilterNode(node["filter"]);

    if (!node["action"]) {
        throw std::runtime_error("Rule missing 'action' block: " + rule.id);
    }
    rule.action = parseAction(node["action"], defaults);

    return rule;
}

FilterNode OsmMapConfig::parseFilterNode(const YAML::Node& node) {
    // 1. Check for logical grouping keys: 'all', 'any', 'none'
    for (const auto& [logic_key, logic_enum] : {
        std::pair{"all", LogicOp::All},
        std::pair{"any", LogicOp::Any},
        std::pair{"none", LogicOp::None}
    }) {
        if (node[logic_key]) {
            std::vector<FilterNode> children;
            for (const auto& child_node : node[logic_key]) {
                children.push_back(parseFilterNode(child_node));
            }
            return FilterNode{ std::make_pair(logic_enum, std::move(children)) };
        }
    }

    // 2. Parse as a leaf TagCondition
    TagCondition cond;
    if (node["key"]) {
        cond.key = node["key"].as<std::string>();
        cond.is_key_regex = false;
    } else if (node["match_key"]) {
        cond.key_regex = std::regex(node["match_key"].as<std::string>());
        cond.is_key_regex = true;
    } else {
        throw std::runtime_error("Filter leaf node must contain 'key', 'match_key', or a logical operator.");
    }

    if (auto t_node = node["osm_type"]) {
    OsmTypeCondition cond;
    if (t_node.IsScalar()) {
        cond.allowed_types.insert(parseOsmObjectType(t_node.as<std::string>()));
    } else if (t_node.IsSequence()) {
        for (const auto& item : t_node) {
            cond.allowed_types.insert(parseOsmObjectType(item.as<std::string>()));
        }
    } else {
        throw std::runtime_error("'osm_type' must be a string or a list of strings.");
    }
    return FilterNode{ std::move(cond) };
}

    const std::string err_label = cond.is_key_regex ? "<key_regex>" : cond.key;

    if (node["equals"]) {
        cond.op = FilterOp::Equals;
        cond.single_val = node["equals"].as<std::string>();
    } else if (node["not_equals"]) {
        cond.op = FilterOp::NotEquals;
        cond.single_val = node["not_equals"].as<std::string>();
    } else if (node["in"]) {
        cond.op = FilterOp::In;
        for (const auto& item : node["in"]) {
            cond.list_vals.insert(item.as<std::string>());
        }
    } else if (node["not_in"]) {
        cond.op = FilterOp::NotIn;
        for (const auto& item : node["not_in"]) {
            cond.list_vals.insert(item.as<std::string>());
        }
    } else if (node["exists"]) {
        cond.op = FilterOp::Exists;
        cond.bool_val = node["exists"].as<bool>();
    } else if (node["regex"]) {
        cond.op = FilterOp::Regex;
        cond.regex_val = std::regex(node["regex"].as<std::string>());
    } else {
        throw std::runtime_error("Unknown or missing comparison operator for key: " + err_label);
    }

    return FilterNode{ std::move(cond) };
}

RuleAction OsmMapConfig::parseAction(const YAML::Node& node, const GlobalSettings& defaults) {
    RuleAction action;
    action.min_zoom = defaults.max_zoom; // Initialized high to compute std::min across tags
    action.max_zoom = defaults.min_zoom; // Initialized low to compute std::max across tags

    if (node["geometry_transform"]) {
        action.geometry_transform = node["geometry_transform"].as<std::string>();
    }

    if (auto out_tags = node["output_tags"]) {
        for (const auto& item : out_tags) {
            OutputTagRule tag_rule;
            tag_rule.min_zoom = defaults.min_zoom;
            tag_rule.max_zoom = defaults.max_zoom;

            if (item.IsScalar()) {
                // Shorthand syntax: - "highway"
                tag_rule.key = item.as<std::string>();
            } else if (item.IsMap()) {
                // Full object syntax: - { key: "highway", rename: "class", min_zoom: 4 }
                if (!item["key"]) {
                    throw std::runtime_error("output_tags object entry must specify 'key'.");
                }
                tag_rule.key = item["key"].as<std::string>();
                if (item["rename"])   tag_rule.rename = item["rename"].as<std::string>();
                if (item["min_zoom"]) tag_rule.min_zoom = item["min_zoom"].as<int>();
                if (item["max_zoom"]) tag_rule.max_zoom = item["max_zoom"].as<int>();
            } else {
                throw std::runtime_error("Invalid entry type in 'output_tags'.");
            }

            if (!tag_rule.key.empty() && tag_rule.key.back() == '*') {
                tag_rule.is_wildcard = true;
                tag_rule.prefix = tag_rule.key.substr(0, tag_rule.key.size() - 1);
            }

            action.min_zoom = std::min(action.min_zoom, tag_rule.min_zoom);
            action.max_zoom = std::max(action.max_zoom, tag_rule.max_zoom);

            action.output_tags.push_back(std::move(tag_rule));
        }
    }

    // Fallback if output_tags was empty
    if (action.output_tags.empty()) {
        action.min_zoom = defaults.min_zoom;
        action.max_zoom = defaults.max_zoom;
    }

    // Explicit action-level overrides
    if (node["min_zoom"]) action.min_zoom = node["min_zoom"].as<int>();
    if (node["max_zoom"]) action.max_zoom = node["max_zoom"].as<int>();

    return action;
}

OsmTags OsmMapConfig::extractOutputTags(const OsmTags& osm_tags, const RuleAction& action, int zoom) const {
    OsmTags result;

    if (zoom < action.min_zoom || zoom > action.max_zoom) {
        return result;
    }

    for (const auto& tag_rule : action.output_tags) {
        if (zoom < tag_rule.min_zoom || zoom > tag_rule.max_zoom) {
            continue;
        }

        if (tag_rule.is_wildcard) {
            for (const auto& [k, v] : osm_tags) {
                if (k.compare(0, tag_rule.prefix.size(), tag_rule.prefix) == 0) {
                    result[k] = v;
                }
            }
        } else {
            auto it = osm_tags.find(tag_rule.key);
            if (it != osm_tags.end()) {
                const std::string& target_key = tag_rule.rename.empty() ? tag_rule.key : tag_rule.rename;
                result[target_key] = it->second;
            }
        }
    }

    return result;
}
