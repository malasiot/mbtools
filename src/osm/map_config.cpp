#include "map_config.hpp"

#include <stdexcept>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <locale>
#include <map>
#include <mutex>
#include <sstream>
#include <utility>
#include <fstream>

#include "util/config.hpp"
#include <exprtk/exprtk.hpp>

class CompiledTagValue {
private:
    static size_t findExpressionEnd(const std::string &value, size_t position)
    {
        size_t brace_depth = 1;
        char quote = '\0';

        for (; position < value.size(); ++position) {
            const char ch = value[position];
            if (quote != '\0') {
                if (ch == '\\') {
                    if (position + 1 < value.size())
                        ++position;
                } else if (ch == quote) {
                    quote = '\0';
                }
            } else if (ch == '\'' || ch == '"') {
                quote = ch;
            } else if (ch == '{') {
                ++brace_depth;
            } else if (ch == '}') {
                if (--brace_depth == 0)
                    return position;
            }
        }

        return std::string::npos;
    }

public:
    CompiledTagValue(const std::string &value, const std::string &output_key)
        : output_key_(output_key)
    {
        size_t position = 0;
        while (position < value.size()) {
            const size_t marker = value.find("@{", position);
            if (marker == std::string::npos) {
                if (position < value.size())
                    parts_.push_back({value.substr(position), nullptr});
                break;
            }

            const size_t expression_start = marker + 2;
            const size_t expression_end = findExpressionEnd(value, expression_start);
            if (expression_end == std::string::npos)
                throw std::runtime_error("Unclosed expression in computed tag '" + output_key_ + "'.");

            const std::string expression = value.substr(
                expression_start, expression_end - expression_start);
            if (expression.find_first_not_of(" \t\r\n") == std::string::npos)
                throw std::runtime_error("Empty expression in computed tag '" + output_key_ + "'.");
            parts_.push_back({
                value.substr(position, marker - position),
                std::make_unique<CompiledExpression>(expression, output_key_)
            });
            position = expression_end + 1;
        }
    }

    std::string evaluate(const Dictionary &tags) const
    {
        std::string result;
        for (const auto &part : parts_) {
            result += part.literal;
            if (part.expression)
                result += part.expression->evaluate(tags);
        }
        return result;
    }

private:
    class CompiledExpression {
    public:
        CompiledExpression(const std::string &source, const std::string &output_key)
            : output_key_(output_key)
        {
            const std::string translated = translateLookups(source);
            if (!symbol_table_.add_stringvar("exprtk_result", string_result_))
                throw std::runtime_error("Unable to register the ExprTk string result.");
            expression_.register_symbol_table(symbol_table_);

            exprtk::parser<double> parser;
            if (!parser.compile("exprtk_result := (" + translated + ")", expression_)) {
                throw std::runtime_error(
                    "Invalid string expression for computed tag '" + output_key_ + "': " +
                    parser.error());
            }
        }

        std::string evaluate(const Dictionary &tags) const
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (const auto &[key, lookup] : lookups_) {
                const bool present = tags.contains(key);
                if (!lookup.has_symbol.empty())
                    variables_.at(lookup.has_symbol) = present ? 1.0 : 0.0;

                if (!lookup.string_symbol.empty()) {
                    if (!present && lookup.has_symbol.empty()) {
                        throw std::runtime_error(
                            "Computed tag '" + output_key_ + "' references missing tag '" +
                            key + "'; guard it with has('" + key + "').");
                    }
                    string_variables_.at(lookup.string_symbol) =
                        present ? tags.get(key) : std::string();
                }

                if (lookup.number_symbol.empty())
                    continue;

                if (!present) {
                    if (lookup.has_symbol.empty())
                        throw std::runtime_error(
                            "Computed tag '" + output_key_ + "' references missing tag '" +
                            key + "'; guard it with has('" + key + "').");
                    variables_.at(lookup.number_symbol) = 0.0;
                    continue;
                }

                const std::string text = tags.get(key);
                std::istringstream input(text);
                input.imbue(std::locale::classic());
                double numeric_value;
                input >> numeric_value;
                if (!input) {
                    throw std::runtime_error(
                        "Computed tag '" + output_key_ + "' requires numeric tag '" +
                        key + "', got '" + text + "'.");
                }
                input >> std::ws;
                if (!input.eof() || !std::isfinite(numeric_value)) {
                    throw std::runtime_error(
                        "Computed tag '" + output_key_ + "' requires numeric tag '" +
                        key + "', got '" + text + "'.");
                }
                variables_.at(lookup.number_symbol) = numeric_value;
            }

            expression_.value();
            return string_result_;
        }

    private:
        struct TagLookup {
            std::string string_symbol;
            std::string number_symbol;
            std::string has_symbol;
        };

        static bool isIdentifierCharacter(char ch)
        {
            const auto value = static_cast<unsigned char>(ch);
            return std::isalnum(value) || ch == '_';
        }

        std::string addVariable()
        {
            const std::string name = "exprtk_num_var_" + std::to_string(variables_.size());
            auto inserted = variables_.emplace(name, 0.0).first;
            if (!symbol_table_.add_variable(name, inserted->second))
                throw std::runtime_error("Unable to register an ExprTk tag variable.");
            return name;
        }

        std::string addStringVariable()
        {
            const std::string name =
                "exprtk_string_var_" + std::to_string(string_variables_.size());
            auto inserted = string_variables_.emplace(name, std::string()).first;
            if (!symbol_table_.add_stringvar(name, inserted->second))
                throw std::runtime_error("Unable to register an ExprTk string tag.");
            return name;
        }

        bool parseLookup(const std::string &source, size_t start,
                         std::string &function, std::string &key,
                         size_t &end) const
        {
            if (start > 0 && isIdentifierCharacter(source[start - 1]))
                return false;

            size_t position = start;
            while (position < source.size() && isIdentifierCharacter(source[position]))
                ++position;
            function = source.substr(start, position - start);
            if (function != "tag" && function != "num" && function != "has")
                return false;
            if (position < source.size() && isIdentifierCharacter(source[position]))
                return false;

            while (position < source.size() &&
                   std::isspace(static_cast<unsigned char>(source[position])))
                ++position;
            if (position == source.size() || source[position++] != '(')
                return false;

            while (position < source.size() &&
                   std::isspace(static_cast<unsigned char>(source[position])))
                ++position;
            if (position == source.size() ||
                (source[position] != '\'' && source[position] != '"'))
                return false;
            const char quote = source[position++];

            bool closed_quote = false;
            while (position < source.size()) {
                const char ch = source[position++];
                if (ch == '\\' && position < source.size()) {
                    key.push_back(source[position++]);
                } else if (ch == quote) {
                    closed_quote = true;
                    break;
                } else {
                    key.push_back(ch);
                }
            }
            if (!closed_quote)
                return false;

            while (position < source.size() &&
                   std::isspace(static_cast<unsigned char>(source[position])))
                ++position;
            if (position == source.size() || source[position++] != ')')
                return false;

            end = position;
            return true;
        }

        std::string translateLookups(const std::string &source)
        {
            std::string result;
            for (size_t position = 0; position < source.size();) {
                std::string function, key;
                size_t end = position;
                if (!parseLookup(source, position, function, key, end)) {
                    result.push_back(source[position++]);
                    continue;
                }

                auto &lookup = lookups_[key];
                std::string &symbol = function == "tag" ? lookup.string_symbol :
                    (function == "num" ? lookup.number_symbol : lookup.has_symbol);
                if (symbol.empty())
                    symbol = function == "tag" ? addStringVariable() : addVariable();
                result += symbol;
                position = end;
            }
            return result;
        }

        std::string output_key_;
        std::map<std::string, TagLookup> lookups_;
        mutable std::map<std::string, double> variables_;
        mutable std::map<std::string, std::string> string_variables_;
        mutable std::string string_result_;
        exprtk::symbol_table<double> symbol_table_;
        mutable exprtk::expression<double> expression_;
        mutable std::mutex mutex_;
    };

    struct Part {
        std::string literal;
        std::unique_ptr<CompiledExpression> expression;
    };

    std::string output_key_;
    std::vector<Part> parts_;
};

// ==========================================
// TagCondition & FilterNode Evaluation
// ==========================================

static void parseScalarOrSequence(const YAML::Node &val_node, TagCondition &cond, const std::string &op_name)
{
    if (val_node.IsScalar())
    {
        cond.value = val_node.as<std::string>();
    }
    else if (val_node.IsSequence())
    {
        if (val_node.size() == 1)
        {
            cond.value = val_node[0].as<std::string>();
        }
        else
        {
            std::unordered_set<std::string> values;
            for (const auto &item : val_node)
            {
                values.insert(item.as<std::string>());
            }
            cond.value = std::move(values);
        }
    }
    else
    {
        throw std::runtime_error("Operator '" + op_name + "' must be a string or a list of strings.");
    }
}

bool TagCondition::matchValue(const std::string &val) const {
    switch (op)  {
    case FilterOp::Exists:
        return true;
    case FilterOp::Equals:
        return val == std::get<std::string>(value);
    case FilterOp::NotEquals:
        return val != std::get<std::string>(value);
    case FilterOp::In:
        return std::get<std::unordered_set<std::string>>(value).count(val) > 0;
    case FilterOp::NotIn:
        return std::get<std::unordered_set<std::string>>(value).count(val) == 0;
    case FilterOp::Regex:
        return std::regex_match(val, std::get<std::regex>(value));
    }
    return false;
}

bool TagCondition::evaluate(const Dictionary &tags) const
{
    // Case 1: Regex key pattern (e.g., "^seamark:.*")
    if (std::holds_alternative<std::regex>(key))
    {
        const auto &key_pattern = std::get<std::regex>(key);
        bool any_key_matched = false;
        for (const auto &[k, v] : tags)
        {
            if (std::regex_match(k, key_pattern))
            {
                any_key_matched = true;
                if (op == FilterOp::Exists)
                    return std::get<bool>(value);
                if (matchValue(v))
                    return true;
            }
        }
        if (op == FilterOp::Exists && !std::get<bool>(value))
            return !any_key_matched;
        return false;
    }

    // Case 2: Exact key lookup
    const auto &exact_key = std::get<std::string>(key);
    const bool key_exists = tags.contains(exact_key);

    if (op == FilterOp::Exists)
    {
        return key_exists == std::get<bool>(value);
    }
    if (op == FilterOp::NotEquals || op == FilterOp::NotIn)
    {
        return !key_exists || matchValue(tags.get(exact_key));
    }
    return key_exists && matchValue(tags.get(exact_key));
}

bool FilterNode::evaluate(const Dictionary &tags, OsmObjectType obj_type) const
{
    if (std::holds_alternative<TagCondition>(node))
    {
        return std::get<TagCondition>(node).evaluate(tags);
    }
    if (std::holds_alternative<OsmTypeCondition>(node))
    {
        return std::get<OsmTypeCondition>(node).evaluate(obj_type);
    }

    const auto &lcond = std::get<LogicCondition>(node);

    if (lcond.op == LogicOp::All)
    {
        return std::all_of(lcond.children.begin(), lcond.children.end(), [&](const auto &c)
                           { return c.evaluate(tags, obj_type); });
    }
    else if (lcond.op == LogicOp::Any)
    {
        return std::any_of(lcond.children.begin(), lcond.children.end(), [&](const auto &c)
                           { return c.evaluate(tags, obj_type); });
    }
    else
    { // LogicOp::None
        return std::none_of(lcond.children.begin(), lcond.children.end(), [&](const auto &c)
                            { return c.evaluate(tags, obj_type); });
    }
}

std::vector<const LayerRule*> LayerConfig::matchNode(const Dictionary &tags, OsmObjectType obj_type) const
{
    std::vector<const LayerRule*> matched_rules;
    for (const auto &rule : rules)  {
        if (rule.filter.evaluate(tags, obj_type))  {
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

static OsmObjectType parseOsmObjectType(const std::string &str)
{
    if (str == "node")
        return OsmObjectType::Node;
    if (str == "way")
        return OsmObjectType::Way;
    if (str == "relation")
        return OsmObjectType::Relation;
    if (str == "area")
        return OsmObjectType::Area;
    throw std::runtime_error("Invalid osm_type value: '" + str + "'. Expected node, way, relation, or area.");
}

bool OsmTypeCondition::evaluate(OsmObjectType obj_type) const
{
    bool match = allowed_types.count(obj_type) > 0;
    return negate ? !match : match;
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
        throw std::runtime_error("Rule missing 'filter' block: " + rule.id);
    }
    rule.filter = parseFilterNode(node["filter"]);

    if ( !node.has("action") ) {
        throw std::runtime_error("Rule missing 'action' block: " + rule.id);
    }
    rule.action = parseAction(node["action"], defaults);
    
    return rule;
}

FilterNode MapConfig::parseFilterNode(const Variant &node)
{
    for ( const auto &[logic_key, logic_enum] : {
             std::pair{"all", LogicOp::All},
             std::pair{"any", LogicOp::Any},
             std::pair{"none", LogicOp::None}} ) {

        if ( node.has(logic_key)) {
            const auto &children_node = node[logic_key];

            if (!children_node.isArray()) {
                throw std::runtime_error("'" + std::string(logic_key) + "' must be an array of filter nodes.");
            }
            
            std::vector<FilterNode> children;
            for ( size_t i = 0; i < children_node.length(); ++i ) {
                children.push_back(parseFilterNode(children_node[i]));      
            }

            return FilterNode{LogicCondition{logic_enum, std::move(children)}};
        }
    }

     if ( node.has("type") ) {
        const auto &t_node = node["type"];
    
        OsmTypeCondition cond;
        
        if (t_node.isArray() ) {
            for (const auto &item : t_node) {
                cond.allowed_types.insert(parseOsmObjectType(item.as<std::string>()));
            }
        } else if (t_node.isScalar()) {
            cond.allowed_types.insert(parseOsmObjectType(t_node.as<std::string>()));
        } else {
            throw std::runtime_error("'osm_type' must be a string or a list of strings.");
        }
        
        return FilterNode{std::move(cond)};
    }

    TagCondition cond;

    if ( node.has("key") || node.has("match_key") ) {
        if ( node.has("key") ) {
            cond.key = node["key"].as<std::string>();
        
        }
        else if ( node.has("match_key") ) {
            cond.key = std::regex(node["match_key"].as<std::string>());
        }

        if ( node.has("equals") ) {
            cond.op = FilterOp::Equals;
            cond.value = node["equals"].as<std::string>();
            return FilterNode{std::move(cond)};
        }
        else if ( node.has("not_equals") ) {
            cond.op = FilterOp::NotEquals;
            cond.value = node["not_equals"].as<std::string>();
            return FilterNode{std::move(cond)};
        } else if ( node.has("in") && node["in"].isArray() ) {
            cond.op = FilterOp::In;
            std::unordered_set<std::string> values;
            for (const auto &item : node["in"])  {
                values.insert(item.as<std::string>());
            }
            cond.value = std::move(values);
        } else if ( node.has("not_in") && node["not_in"].isArray() ) {
            cond.op = FilterOp::NotIn;
            std::unordered_set<std::string> values;
            for (const auto &item : node["not_in"]) {
                values.insert(item.as<std::string>());
            }
            cond.value = std::move(values);
        } else if ( node.has("exists") ) {
            cond.op = FilterOp::Exists;
            cond.value = node["exists"].as<bool>();
            
        } else if ( node.has("matches") ) {
            cond.op = FilterOp::Regex;
            cond.value = std::regex(node["regex"].as<std::string>());
            return FilterNode{std::move(cond)};
        }  else  {
            throw std::runtime_error("Unknown or missing comparison operator for key: " + node.get("key", node.get("match_key", std::string())));
        }
    } else {
        throw std::runtime_error("Filter node must contain either 'key'/'match_key' or 'osm_type'.");
    }

   
    return FilterNode{std::move(cond)};

}

RuleAction MapConfig::parseAction(const Variant &node, const GlobalSettings &defaults)
{
    RuleAction action;

    action.min_zoom = defaults.max_zoom; // Initialized high to compute std::min across tags
    action.max_zoom = defaults.min_zoom; // Initialized low to compute std::max across tags


    if ( node.has("tags") ) {
        const auto &out_tags = node["tags"];
        if (!out_tags.isArray()) {
            throw std::runtime_error("'tags' must be an array.");
        }

        for (const auto &item : out_tags) {
            OutputTagRule tag_rule;
            tag_rule.min_zoom = defaults.min_zoom;
            tag_rule.max_zoom = defaults.max_zoom;

            if (item.isScalar()) {
                // Shorthand syntax: - "highway"
                tag_rule.key = item.as<std::string>();
            } else if (item.isObject()) {
                // Full object syntax: - { key: "highway", rename: "class", min_zoom: 4 }
                if (!item.has("key")) {
                    throw std::runtime_error("output_tags object entry must specify 'key'.");
                }
                tag_rule.key = item["key"].as<std::string>();
               
                tag_rule.min_zoom = item.get("min_zoom", defaults.min_zoom);
                tag_rule.max_zoom = item.get("max_zoom", defaults.max_zoom);

                if ( item.has("value") ) {
                    tag_rule.value = item["value"].as<std::string>();
                    if (tag_rule.value.find("@{") != std::string::npos) {
                        tag_rule.computed_value = std::make_shared<CompiledTagValue>(
                            tag_rule.value, tag_rule.key);
                    }
                }
            } else {
                throw std::runtime_error("Invalid entry type in 'output_tags'.");
            }

            action.min_zoom = std::min(action.min_zoom, tag_rule.min_zoom);
            action.max_zoom = std::max(action.max_zoom, tag_rule.max_zoom);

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

Dictionary MapConfig::extractOutputTags(const Dictionary &osm_tags, const RuleAction &action, int zoom) const
{
    Dictionary result;

    if (zoom < action.min_zoom || zoom > action.max_zoom)
    {
        return result;
    }

    for (const auto &tag_rule : action.output_tags)
    {
        if (zoom < tag_rule.min_zoom || zoom > tag_rule.max_zoom) {
            continue;
        }

        if (tag_rule.computed_value) {
            result[tag_rule.key] = tag_rule.computed_value->evaluate(osm_tags);
        } else if (tag_rule.value.empty()) {
            if (osm_tags.contains(tag_rule.key))
                result[tag_rule.key] = osm_tags.get(tag_rule.key);
        } else {
            result[tag_rule.key] = tag_rule.value;
        }

    }

    return result;
}
