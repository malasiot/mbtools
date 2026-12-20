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

Each entry inside a layer's `rules` list pairs a boolean tag `filter` with an output `action`.

| Field | Type | Required | Description |
| :--- | :--- | :--- | :--- |
| `id` | `string` | No | Human-readable identifier for debugging and error reporting. |
| `filter` | `FilterNode` | **Yes** | Recursive boolean expression tree evaluated against an OSM feature's tags. |
| `action` | `Action` | **Yes** | Defines geometry transformations and which tags to emit at each zoom level. |

---

## 5. `filter` (Boolean AST)

A `FilterNode` is either a **Logical Group** (for nesting) or a **Leaf Condition** (matching a tag key and value).

### A. Logical Group Operators

A logical group node contains exactly one of the following keys mapped to a list of child `FilterNode` objects:

| Operator | Behavior |
| :--- | :--- |
| `all` | Logical **AND**. Evaluates to `true` only if **every** child node matches. |
| `any` | Logical **OR**. Evaluates to `true` if **at least one** child node matches. |
| `none` | Logical **NOR / NOT**. Evaluates to `true` only if **no** child nodes match. |

### B. Leaf Condition Nodes

A leaf node specifies a target key (via `key` or `match_key`) and exactly one value comparison operator.

#### Key Matchers (Choose One)

| Field | Type | Description |
| :--- | :--- | :--- |
| `osm_type` | `string` or `list<string>` | one of "way", "node", "relation", "area" |
| `key` | `string` | Exact OSM tag key match (fast $O(1)$ hash lookup). |
| `match_key` | `string` | Regular expression matched against all tag keys on the feature (e.g., `"^seamark:.*"`). |

#### Value Comparison Operators (Choose One)

| Operator | Value Type | Behavior |
| :--- | :--- | :--- |
| `equals` | `string` | `true` if key exists and its value equals the string. |
| `not_equals` | `string` | `true` if key is missing **or** its value does not equal the string. |
| `in` | `list<string>` | `true` if key exists and its value is in the list. |
| `not_in` | `list<string>` | `true` if key is missing **or** its value is not in the list. |
| `exists` | `boolean` | `true` if key presence matches the boolean (`true` = key must exist, `false` = key must not exist). |
| `regex` | `string` | `true` if key exists and its value matches the regular expression. |

---

## 6. `action`

Defines how a matched OSM feature is transformed and which tags are written to the tile across zoom levels.

| Field | Type | Default | Description |
| :--- | :--- | :--- | :--- |
| `geometry_transform` | `string` | `""` | Optional geometry conversion applied before clipping (e.g., `"centroid"` to turn polygons into label points). |
| `min_zoom` | `integer` | *Auto* | Explicit minimum zoom override for emitting the geometry. If omitted, automatically derived from the lowest `min_zoom` in `output_tags`. |
| `max_zoom` | `integer` | *Auto* | Explicit maximum zoom override for emitting the geometry. If omitted, automatically derived from the highest `max_zoom` in `output_tags`. |
| `output_tags` | `list<TagSpec>` | `[]` | List of OSM tags to extract and attach as MVT feature properties. |

### `output_tags` Entry Formats

Each item in `output_tags` can be written in **shorthand** or **object** form:

1. **String Shorthand:** `- "name"`
   * Copies the tag as-is using `settings.min_zoom` through `settings.max_zoom`.
   * Supports trailing prefix wildcards (`*`), e.g., `- "name:*"` or `- "addr:*"`.

2. **Object Form:**

| Field | Type | Required | Default | Description |
| :--- | :--- | :--- | :--- | :--- |
| `key` | `string` | **Yes** | — | OSM tag key to copy, or a prefix wildcard ending in `*` (e.g., `"name:*"`). |
| `rename` | `string` | No | `""` | Renames the key in the output MVT feature (ignored if `key` uses a `*` wildcard). |
| `min_zoom` | `integer` | No | `settings.min_zoom` | First zoom level at which this tag is included. |
| `max_zoom` | `integer` | No | `settings.max_zoom` | Last zoom level at which this tag is included. |

Tag values may contain ExprTk expressions wrapped in `@{...}`. The expression must produce a string; numeric-only expressions and `switch` statements as the result are not supported. Use string-valued ternaries for branching. `tag('key')` returns the source tag as a string, `num('key')` reads a numeric source tag for calculations and conditions, and `has('key')` tests whether a source tag exists. A missing `tag()` or `num()` lookup is an error unless the expression checks it with `has()`.

```yaml
tags:
  - key: "road_label"
    value: "@{has('name') ? tag('name') + ' road' : 'unnamed'}"
  - key: "height_class"
    value: "@{has('height') ? (num('height') > 10 ? 'tall' : 'short') : 'unknown'}"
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
        filter:
          all:
            - key: "highway"
              in: ["motorway", "trunk", "primary"]
            - none:
                - key: "access"
                  in: ["private", "no"]
        action:
          # Geometry automatically active from z4 (lowest tag) to z14 (highest tag)
          output_tags:
            - key: "highway"
              rename: "class"
              min_zoom: 4
              max_zoom: 14
            - key: "ref"
              min_zoom: 8
            - key: "name"
              min_zoom: 11
            - key: "name:*"      # Retains all multilingual name tags from z11+
              min_zoom: 11
            - "oneway"           # Shorthand: active from global min_zoom (0) to max_zoom (14)

  - name: "poi"
    geometry_types: ["Point", "Polygon"]
    rules:
      - id: "parks_and_seamarks"
        filter:
          any:
            - key: "leisure"
              equals: "park"
            - key_regex: "^seamark:.*"
              exists: true
        action:
          geometry_transform: "centroid"
          output_tags:
            - key: "name"
              min_zoom: 12
            - key: "seamark:*"
              min_zoom: 10
```

Run the converter with one YAML config:

```sh
osm2mbtiles --config map.yaml --out tiles.mbtiles input.osm.pbf
```

Input files can be OSM XML/PBF, ESRI Shapefiles, or GeoJSON FeatureCollections.
Pass multiple input files as additional arguments.

