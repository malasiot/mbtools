# osm2mbtiles

The application converts an OpenStreetMap file to MBTiles format
(https://www.mapbox.com/help/an-open-platform/#mbtiles). Its `--config` argument
accepts a YAML file parsed with yaml-cpp. The file defines map settings, layers,
tag filters, and output-tag actions.
# Map Tile Generator Configuration Schema

The configuration file is written in **YAML** and defines global tile generation parameters alongside an ordered list of vector tile layers and feature-matching rules.

---

## 1. Root Structure

```yaml
settings:
  # Global defaults and tile parameters
layers:
  # List of vector tile layer definitions
```

---

## 2. `settings` (Optional)

Defines global defaults inherited by layers and rules when omitted.

| Field | Type | Default | Description |
| :--- | :--- | :--- | :--- |
| `min_zoom` | `integer` | `0` | Global minimum zoom level for tile generation and tag inheritance. |
| `max_zoom` | `integer` | `14` | Global maximum zoom level for tile generation and tag inheritance. |
| `tile_format` | `string` | `"mvt"` | Output tile format identifier (e.g., `"mvt"`). |
| `buffer` | `integer` | `64` | Tile edge buffer size in pixels to prevent geometry/label clipping across tile boundaries. |
| `simplification` | `object` | `{ default: 0 }` | Geometry simplification tolerance in pixels. `zN` values apply from zoom N up to the next configured zoom key; `default` applies below the first `zN`. |

```yaml
simplification: { default: 3.0, z6: 1.0, z13: 0.5 }
```

---

## 3. `layers` (Required)

A sequence of layer objects. Each object maps to a named layer inside the generated vector tile.

| Field | Type | Required | Description |
| :--- | :--- | :--- | :--- |
| `name` | `string` | **Yes** | Name of the layer in the output vector tile (e.g., `"transportation"`, `"poi"`). |
| `geometry_types` | `list<string>` | No | Whitelist of OSM geometry primitives processed by this layer. Valid values: `"Point"`, `"LineString"`, `"Polygon"`. |
| `rules` | `list<Rule>` | No | Ordered list of filter-and-action rules evaluated against candidate OSM features. |

---

## 4. `rules`

Each entry inside a layer's `rules` list pairs a filter expression with an output `action`.

| Field | Type | Required | Description |
| :--- | :--- | :--- | :--- |
| `id` | `string` | No | Human-readable identifier for debugging and error reporting. |
| `filter` | `string` | **Yes** | Boolean expression evaluated against an OSM feature's tags and type. |
| `action` | `Action` | **Yes** | Defines geometry transformations and which tags to emit at each zoom level. |

---

## 5. `filter` expressions

Filters use the expression parser's boolean and comparison operators. The `in` operator checks whether a value matches any expression in a bracketed list. A tag key such as `highway` resolves to that tag's value, `~highway` tests whether it exists, and `osm_type` is one of `node`, `way`, `polygon`, `relation`, or `area`. The legacy `@key` and `@(expression)` tag syntax remains supported.

The expression functions include `num(value)` to cast a value to a number. Filters also provide `matches(value, regex)` and `has_matching_key(regex)`; regular expressions use full-string matching.

```yaml
filter: "highway in ['motorway', 'trunk']"
filter: "~bridge && bridge != 'no'"
filter: "osm_type == 'way' && has_matching_key('^seamark:.*')"
```

---

## 6. `action`

Defines how a matched OSM feature is transformed and which tags are written to the tile across zoom levels.

| Field | Type | Default | Description |
| :--- | :--- | :--- | :--- |
| `geometry_transform` | `string` | `""` | Optional geometry conversion applied before clipping (e.g., `"centroid"` to turn polygons into label points). |
| `min_zoom` | `integer` | `settings.min_zoom` | Minimum zoom for emitting the geometry and tags. |
| `max_zoom` | `integer` | `settings.max_zoom` | Maximum zoom for emitting the geometry and tags. |
| `tags` | `list<string>` | `[]` | Tag keys to copy or assignment expressions that compute output tag values. |

### `action.tags` Entries

Each item is either a source tag key to copy or an assignment of the form `key = expression`.

Expressions use the same syntax as filters: identifiers read source tags, `~key` tests for presence, and registered functions such as `upper()` and `concat()` may be used.

```yaml
tags:
  - "name"
  - "class = highway"
  - "road_label = ~name ? upper(name) + ' road' : 'unnamed'"
```

---

## 7. Complete Annotated Example

```yaml
settings:
  min_zoom: 0
  max_zoom: 14
  tile_format: "mvt"
  buffer: 64

layers:
  - name: "transportation"
    geometry_types: ["LineString"]
    rules:
      - id: "major_roads"
        filter: "(highway == 'motorway' || highway == 'trunk' || highway == 'primary') && (!~access || (access != 'private' && access != 'no'))"
        action:
          min_zoom: 4
          max_zoom: 14
          tags:
            - "class = highway"
            - "ref"
            - "name"
            - "oneway"

  - name: "poi"
    geometry_types: ["Point", "Polygon"]
    rules:
      - id: "parks_and_seamarks"
        filter: "leisure == 'park' || has_matching_key('^seamark:.*')"
        action:
          geometry_transform: "centroid"
          min_zoom: 10
          tags:
            - "name"
```

Run the converter with one YAML config:

```sh
osm2mbtiles --config map.yaml --out tiles.mbtiles input.osm.pbf
```

Input files can be OSM XML/PBF, ESRI Shapefiles, or GeoJSON FeatureCollections.
Pass multiple input files as additional arguments.

