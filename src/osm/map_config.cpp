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


Variant _tag(const std::vector<Variant> &args, const Dictionary& osm_tags, int) {
    if (args.empty()) {
        return Variant(); // Return undefined if no arguments are provided
    }
    const std::string& key = args[0].as<std::string>();
    if (osm_tags.contains(key)) {
        return osm_tags.get(key);
    }
    return Variant(); // Return undefined if the tag doesn't exist
}

Variant _substr(const std::vector<Variant> &args, const Dictionary& osm_tags, int) {
    if (args.size() < 2) {
        throw std::runtime_error("substr function expects at least 2 arguments.");
    }

    const std::string& str = args[0].as<std::string>();
    int start = args[1].as<int>();
    size_t length = (args.size() >= 3) ? args[2].as<int>() : std::string::npos;

    if (start < 0 || start >= static_cast<int>(str.size())) {
        return Variant(); // Return undefined if start is out of bounds
    }

    return str.substr(start, length);
}

using function_type = std::function<Variant(const std::vector<Variant>&, const Dictionary&, int)>;
   
class FunctionRegistry {

    public:
        
    static std::map<std::string, function_type> functions_;

    void registerFunction(const std::string& name, function_type func) {
        functions_[name] = func;
    }

    Variant evaluateFunction(const std::string& name, const std::vector<Variant>& args, const Dictionary& osm_tags, int zoom) {
        auto it = functions_.find(name);
        if (it != functions_.end()) {
            return it->second(args, osm_tags, zoom);
        }
        throw std::runtime_error("Unknown function: " + name);
    }

    static FunctionRegistry& getInstance() {
        static FunctionRegistry instance;
        return instance;
    }

    static Variant evaluate(const std::string& name, const std::vector<Variant>& args, const Dictionary& osm_tags, int zoom);

    FunctionRegistry() {
        // Register built-in functions here
        registerFunction("concat", [](const std::vector<Variant>& args, const Dictionary&, int) -> Variant {
            std::string result;
            for (const auto& arg : args) {
                result += arg.as<std::string>();
            }
            return result;
        });

        registerFunction("upper", [](const std::vector<Variant>& args, const Dictionary&, int) -> Variant {
            if (args.size() != 1) {
                throw std::runtime_error("upper function expects exactly one argument.");
            }
            std::string str = args[0].as<std::string>();
            std::transform(str.begin(), str.end(), str.begin(), ::toupper);
            return str;
        });

        registerFunction("lower", [](const std::vector<Variant>& args, const Dictionary&, int) -> Variant {
            if (args.size() != 1) {
                throw std::runtime_error("lower function expects exactly one argument.");
            }
            std::string str = args[0].as<std::string>();
            std::transform(str.begin(), str.end(), str.begin(), ::tolower);
            return str;
        });

        // Add more functions as needed

        registerFunction("tag", _tag);
        registerFunction("substr", _substr);
    }
};

std::map<std::string, function_type> FunctionRegistry::functions_;

Variant FunctionRegistry::evaluate(const std::string& name, const std::vector<Variant>& args, const Dictionary& osm_tags, int zoom) {
    return getInstance().evaluateFunction(name, args, osm_tags, zoom);
}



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

std::vector<const LayerRule*> LayerConfig::match(const Dictionary &tags, OsmObjectType obj_type) const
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
    config.settings.attribution = root.get<std::string>("attribution", "");
    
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

void MapConfig::parseValueExpression(const Variant &node, ValueExpression& expr)
{
    if (!node.isArray() || node.length() < 2) {
        throw std::runtime_error("Value expression must be an array with at least one operator and one operand.");
    }

    expr.op = node[0].as<std::string>();

    for (size_t i = 1; i < node.length(); ++i) {
        const auto &operand_node = node[i];
        if (operand_node.isScalar()) {
            expr.args.push_back(operand_node.as<std::string>());
        } else if (operand_node.isArray()) {
            ValueExpression nested_expr;
            parseValueExpression(operand_node, nested_expr);
            expr.args.push_back(std::move(nested_expr));
        } else {
            throw std::runtime_error("Operands in value expression must be either strings or nested expressions.");
        }
    }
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
                // Full object syntax: - { key: "highway", value: "literal" or expression }
                
                if (!item.has("key")) {
                    throw std::runtime_error("output_tags object entry must specify 'key'.");
                }
                tag_rule.key = item["key"].as<std::string>();
               
                tag_rule.min_zoom = item.get("min_zoom", defaults.min_zoom);
                tag_rule.max_zoom = item.get("max_zoom", defaults.max_zoom);

                if ( item.has("value") ) {
                    if ( item["value"].isArray()  ) {
                        // Parse as expression
                        ValueExpression expr;
                        parseValueExpression(item["value"], expr);
                        tag_rule.value = std::move(expr);
                    }
                  else if (item["value"].isScalar()) {
                        // Parse as literal string
                        tag_rule.value = item["value"].as<std::string>();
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

Variant MapConfig::evaluateValueExpression(const value_t &value_expr, const Dictionary &osm_tags, int zoom)
{

    static FunctionRegistry registry; // Assuming you have a global function registry for operations

    if (std::holds_alternative<Variant>(value_expr))
    {
        return std::get<Variant>(value_expr);
    }
    else if (std::holds_alternative<ValueExpression>(value_expr))
    {
        const auto &expr = std::get<ValueExpression>(value_expr);
        // Implement evaluation logic for the expression based on expr.op and expr.args
        // For now, we will just return a placeholder string indicating the operation.
        
        std::vector<Variant> evaluated_args;
        for (const auto &arg : expr.args) {
            Variant result ;
            if (std::holds_alternative<ValueExpression>(arg)) {
                result = evaluateValueExpression(arg, osm_tags, zoom); // Recursively evaluate nested expressions
            } else if (std::holds_alternative<Variant>(arg)) {
                result = std::get<Variant>(arg);
            }
            evaluated_args.push_back(result);
        }

        return registry.evaluate(expr.op, evaluated_args, osm_tags, zoom);
    }
    throw std::runtime_error("Invalid value expression type.");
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
    
    if (zoom < action.min_zoom || zoom > action.max_zoom)
    {
        return ;
    }

    for (const auto &tag_rule : action.output_tags)
    {
        if (zoom < tag_rule.min_zoom || zoom > tag_rule.max_zoom) {
            continue;
        }

        if ( tag_rule.key == "name"  ) {
            makeNameTag(osm_tags, settings.languages, result);
        } else {

           if (!tag_rule.value.has_value()) {
                if (osm_tags.contains(tag_rule.key))
                    result[tag_rule.key] = osm_tags.get(tag_rule.key);
            } else {
                result[tag_rule.key] = evaluateValueExpression(tag_rule.value.value(), osm_tags, zoom);
            }
        }

    }
}
