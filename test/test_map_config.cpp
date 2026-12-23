#include "map_config.hpp"
#include "parser/parser.hpp"

#include <algorithm>
#include <string>
#include <utility>

namespace tms {

void latlonToMeters(double lat, double lon, double &mx, double &my) {
    mx = lon;
    my = lat;
}

} // namespace tms

int main() {
    const MapConfig config = MapConfig::loadFromFile(TEST_CONFIG_PATH);
    if (config.settings.simplificationAtZoom(5) != 3.0 ||
        config.settings.simplificationAtZoom(7) != 3.0 ||
        config.settings.simplificationAtZoom(8) != 2.0 ||
        config.settings.simplificationAtZoom(10) != 2.0 ||
        config.settings.simplificationAtZoom(11) != 1.0 ||
        config.settings.simplificationAtZoom(12) != 1.0 ||
        config.settings.simplificationAtZoom(13) != 0.5) {
        return 1;
    }

    const auto layer = std::find_if(
        config.layers.begin(), config.layers.end(),
        [](const LayerConfig &candidate) {
            return candidate.name == "transportation";
        });
    if (layer == config.layers.end()) return 1;

    Dictionary tags;
    tags.add("highway", "motorway");
    const auto matches = layer->match(tags, OsmObjectType::Way);
    const auto motorway_rule = std::find_if(
        matches.begin(), matches.end(),
        [](const LayerRule *rule) { return rule->id == "motorway"; });
    if (motorway_rule == matches.end()) return 1;

    std::map<std::string, Variant> output_tags;
    config.extractOutputTags(tags, (*motorway_rule)->action, 6, output_tags);
    if (output_tags["class"].toString() != "motorway") return 1;

    tags.add("bridge", "yes");
    const auto bridge_matches = layer->match(tags, OsmObjectType::Way);
    const bool found_bridge = std::any_of(
        bridge_matches.begin(), bridge_matches.end(),
        [](const LayerRule *rule) { return rule->id == "bridge"; });
    if (!found_bridge) return 1;

    tags["highway"] = "path";
    const auto path_matches = layer->match(tags, OsmObjectType::Way);
    const auto path_rule = std::find_if(
        path_matches.begin(), path_matches.end(),
        [](const LayerRule *rule) { return rule->id == "path"; });
    if (path_rule == path_matches.end()) return 1;
    output_tags.clear();
    config.extractOutputTags(tags, (*path_rule)->action, 13, output_tags);
    if (output_tags["subclass"].toString() != "path") return 1;

    tags.add("name", "Street");
    LayerConfig expression_layer;
    LayerRule expression_rule;
    expression_rule.filter.expression = Parser(
        "osm_type == 'way' && has_matching_key('^name$') && "
        "matches(name, '^St.*$')").parse();
    expression_layer.rules.push_back(std::move(expression_rule));
    if (expression_layer.match(tags, OsmObjectType::Way).size() != 1 ||
        !expression_layer.match(tags, OsmObjectType::Node).empty()) {
        return 1;
    }

    RuleAction function_action;
    function_action.output_tags.push_back(
        {"uppercase", Parser("upper(name)").parse()});
    function_action.output_tags.push_back(
        {"combined", Parser("concat(upper(name), lower('X'))").parse()});
    function_action.output_tags.push_back(
        {"prefix", Parser("substr(name, 0, 3)").parse()});
    function_action.output_tags.push_back(
        {"zoom_value", Parser("zoom").parse()});
    function_action.output_tags.push_back(
        {"numeric_value", Parser("num('12.5')").parse()});
    output_tags.clear();
    config.extractOutputTags(tags, function_action, 6, output_tags);
    if (output_tags["uppercase"].toString() != "STREET" ||
        output_tags["combined"].toString() != "STREETx" ||
        output_tags["prefix"].toString() != "Str" ||
        output_tags["zoom_value"].toSignedInteger() != 6 ||
        output_tags["numeric_value"].toFloat() != 12.5) {
        return 1;
    }

    return 0;
}
