#include "pm_tile_writer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <locale>
#include <memory>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr uint64_t header_size = 127;
constexpr uint8_t no_compression = 1;
constexpr uint8_t gzip_compression = 2;
constexpr uint8_t mvt_tile_type = 1;

struct DirectoryEntry {
    uint64_t tile_id;
    uint64_t offset;
    uint32_t length;
};

void appendVarint(std::vector<uint8_t> &output, uint64_t value)
{
    while (value >= 0x80) {
        output.push_back(static_cast<uint8_t>(value) | 0x80);
        value >>= 7;
    }
    output.push_back(static_cast<uint8_t>(value));
}

template<typename T>
void appendLittleEndian(std::vector<uint8_t> &output, T value)
{
    using unsigned_t = typename std::make_unsigned<T>::type;
    unsigned_t bits = static_cast<unsigned_t>(value);
    for (size_t i = 0; i < sizeof(T); ++i) {
        output.push_back(static_cast<uint8_t>(bits & 0xff));
        bits >>= 8;
    }
}

uint64_t hilbertIndex(uint32_t x, uint32_t y, uint32_t zoom)
{
    const uint64_t side = uint64_t{1} << zoom;
    uint64_t xx = x;
    uint64_t yy = y;
    uint64_t index = 0;

    for (uint64_t scale = side / 2; scale > 0; scale /= 2) {
        const uint64_t rx = (xx & scale) != 0;
        const uint64_t ry = (yy & scale) != 0;
        index += scale * scale * ((3 * rx) ^ ry);
        if (ry == 0) {
            if (rx != 0) {
                xx = side - 1 - xx;
                yy = side - 1 - yy;
            }
            std::swap(xx, yy);
        }
    }

    return index;
}

uint64_t zxyToTileId(uint32_t x, uint32_t y, uint32_t zoom)
{
    const uint64_t zoom_offset = ((uint64_t{1} << (2 * zoom)) - 1) / 3;
    return zoom_offset + hilbertIndex(x, y, zoom);
}

std::vector<uint8_t> serializeDirectory(const std::vector<DirectoryEntry> &entries)
{
    std::vector<uint8_t> result;
    appendVarint(result, entries.size());

    uint64_t previous_tile_id = 0;
    for (const auto &entry : entries) {
        appendVarint(result, entry.tile_id - previous_tile_id);
        previous_tile_id = entry.tile_id;
    }
    for (size_t i = 0; i < entries.size(); ++i)
        appendVarint(result, 1);
    for (const auto &entry : entries)
        appendVarint(result, entry.length);
    uint64_t previous_offset = 0;
    uint32_t previous_length = 0;
    for (const auto &entry : entries) {
        const bool contiguous = entry.offset == previous_offset + previous_length;
        appendVarint(result, contiguous ? 0 : entry.offset + 1);
        previous_offset = entry.offset;
        previous_length = entry.length;
    }

    return result;
}

std::string jsonString(const std::string &value)
{
    std::ostringstream result;
    result << '"';
    for (unsigned char ch : value) {
        switch (ch) {
        case '"': result << "\\\""; break;
        case '\\': result << "\\\\"; break;
        case '\b': result << "\\b"; break;
        case '\f': result << "\\f"; break;
        case '\n': result << "\\n"; break;
        case '\r': result << "\\r"; break;
        case '\t': result << "\\t"; break;
        default:
            if (ch < 0x20)
                result << "\\u00" << "0123456789abcdef"[ch >> 4]
                       << "0123456789abcdef"[ch & 0x0f];
            else
                result << static_cast<char>(ch);
        }
    }
    result << '"';
    return result.str();
}

struct GeographicBounds {
    double west;
    double south;
    double east;
    double north;
};

GeographicBounds toGeographicBounds(const BBox &bbox)
{
    GeographicBounds bounds{};
    tms::metersToLatLon(bbox.minx_, bbox.miny_, bounds.south, bounds.west);
    tms::metersToLatLon(bbox.maxx_, bbox.maxy_, bounds.north, bounds.east);

    constexpr double max_latitude = 85.0511287798066;
    bounds.west = std::clamp(bounds.west, -180.0, 180.0);
    bounds.east = std::clamp(bounds.east, -180.0, 180.0);
    bounds.south = std::clamp(bounds.south, -max_latitude, max_latitude);
    bounds.north = std::clamp(bounds.north, -max_latitude, max_latitude);
    return bounds;
}

std::string serializeMetadata(const MapConfig &cfg, const GeographicBounds &bounds)
{
    std::ostringstream metadata;
    metadata.imbue(std::locale::classic());
    metadata.precision(9);
    metadata << "{\"name\":" << jsonString(cfg.settings.name)
             << ",\"format\":\"pbf\",\"type\":\"baselayer\",\"version\":\"1.0\""
             << ",\"description\":" << jsonString(cfg.settings.description)
             << ",\"attribution\":" << jsonString(cfg.settings.attribution)
             << ",\"minzoom\":" << cfg.settings.min_zoom
             << ",\"maxzoom\":" << cfg.settings.max_zoom
             << ",\"bounds\":\"" << bounds.west << ',' << bounds.south << ','
             << bounds.east << ',' << bounds.north << "\",\"vector_layers\":[";

    for (size_t i = 0; i < cfg.layers.size(); ++i) {
        const auto &layer = cfg.layers[i];

        auto [min_zoom, max_zoom] = layer.getZoomRange();

        min_zoom = std::clamp(min_zoom, cfg.settings.min_zoom, cfg.settings.max_zoom);
        max_zoom = std::clamp(max_zoom, cfg.settings.min_zoom, cfg.settings.max_zoom);
        if (min_zoom > max_zoom)
               min_zoom = max_zoom;
        
        if (i != 0)
            metadata << ',';
        metadata << "{\"id\":" << jsonString(layer.name)
                 << ",\"minzoom\":" << min_zoom
                 << ",\"maxzoom\":" << max_zoom ;
        metadata << '}';
    }

    metadata << "]}";
    return metadata.str();
}

void appendHeader(std::vector<uint8_t> &header,
                  uint64_t root_dir_offset, uint64_t root_dir_bytes,
                  uint64_t metadata_offset, uint64_t metadata_bytes,
                  uint64_t tile_data_offset, uint64_t tile_data_bytes,
                  uint64_t tile_count, uint32_t min_zoom, uint32_t max_zoom,
                  const GeographicBounds &bounds)
{
    const double center_lon = (bounds.west + bounds.east) / 2;
    const double center_lat = (bounds.south + bounds.north) / 2;

    header.insert(header.end(), {'P', 'M', 'T', 'i', 'l', 'e', 's', 3});
    appendLittleEndian(header, root_dir_offset);
    appendLittleEndian(header, root_dir_bytes);
    appendLittleEndian(header, metadata_offset);
    appendLittleEndian(header, metadata_bytes);
    appendLittleEndian(header, tile_data_offset);
    appendLittleEndian(header, uint64_t{0}); // No leaf directories.
    appendLittleEndian(header, tile_data_offset);
    appendLittleEndian(header, tile_data_bytes);
    appendLittleEndian(header, tile_count); // Addressed tiles.
    appendLittleEndian(header, tile_count); // Tile entries.
    appendLittleEndian(header, tile_count); // Unique tile contents.
    header.push_back(0); // Tile data retains generation order rather than directory order.
    header.push_back(no_compression);
    header.push_back(gzip_compression);
    header.push_back(mvt_tile_type);
    header.push_back(static_cast<uint8_t>(min_zoom));
    header.push_back(static_cast<uint8_t>(max_zoom));
    appendLittleEndian(header, static_cast<int32_t>(std::llround(bounds.west * 1e7)));
    appendLittleEndian(header, static_cast<int32_t>(std::llround(bounds.south * 1e7)));
    appendLittleEndian(header, static_cast<int32_t>(std::llround(bounds.east * 1e7)));
    appendLittleEndian(header, static_cast<int32_t>(std::llround(bounds.north * 1e7)));
    header.push_back(static_cast<uint8_t>(max_zoom));
    appendLittleEndian(header, static_cast<int32_t>(std::llround(center_lon * 1e7)));
    appendLittleEndian(header, static_cast<int32_t>(std::llround(center_lat * 1e7)));
}

} // namespace

PMTilesWriter::PMTilesWriter(const std::string &fileName) : tileset_(fileName)
{
}

bool PMTilesWriter::writeTiles(const MapFile &map, const layer_map_t &layer_map,
                               const MapConfig &cfg)
{
    if (!cfg.settings.bbox) {
        std::cerr << "PMTiles output requires settings.bbox." << std::endl;
        return false;
    }
    if (cfg.settings.min_zoom < 0 || cfg.settings.max_zoom < cfg.settings.min_zoom ||
        cfg.settings.max_zoom > 31) {
        std::cerr << "PMTiles zoom range must be between 0 and 31." << std::endl;
        return false;
    }
    if (cfg.settings.bbox->minx_ > cfg.settings.bbox->maxx_ ||
        cfg.settings.bbox->miny_ > cfg.settings.bbox->maxy_) {
        std::cerr << "PMTiles output requires a valid settings.bbox." << std::endl;
        return false;
    }

    std::unique_ptr<FILE, decltype(&std::fclose)> tile_file(std::tmpfile(), &std::fclose);
    if (!tile_file) {
        std::cerr << "Unable to create temporary tile data file." << std::endl;
        return false;
    }

    std::vector<DirectoryEntry> entries;
    uint64_t tile_data_bytes = 0;
    const auto &bbox = *cfg.settings.bbox;

    for (uint32_t zoom = static_cast<uint32_t>(cfg.settings.min_zoom);
         zoom <= static_cast<uint32_t>(cfg.settings.max_zoom); ++zoom) {
        uint32_t x0, y0, x1, y1;
        tms::metersToTile(bbox.minx_, bbox.miny_, zoom, x0, y0);
        tms::metersToTile(bbox.maxx_, bbox.maxy_, zoom, x1, y1);

        for (uint32_t x = x0; x <= x1; ++x) {
            for (uint32_t y = y0; y <= y1; ++y) {
                VectorTileWriter tile(x, y, zoom);
                if (!map.queryTile(cfg, layer_map, tile))
                    continue;

                std::cout << zoom << '/' << x << '/' << y << std::endl ;

                const std::string data = tile.toString();
                if (data.size() > std::numeric_limits<uint32_t>::max() ||
                    std::fwrite(data.data(), 1, data.size(), tile_file.get()) != data.size()) {
                    std::cerr << "Unable to write PMTiles tile data." << std::endl;
                    return false;
                }

                const uint32_t xyz_y = static_cast<uint32_t>(
                    (uint64_t{1} << zoom) - 1 - y);
                entries.push_back({zxyToTileId(x, xyz_y, zoom), tile_data_bytes,
                                   static_cast<uint32_t>(data.size())});
                tile_data_bytes += data.size();
            }
        }
    }

    std::sort(entries.begin(), entries.end(),
              [](const DirectoryEntry &a, const DirectoryEntry &b) {
                  return a.tile_id < b.tile_id;
              });

    const std::vector<uint8_t> directory = serializeDirectory(entries);
    const GeographicBounds geographic_bounds = toGeographicBounds(bbox);
    const std::string metadata = serializeMetadata(cfg, geographic_bounds);
    const uint64_t metadata_offset = header_size + directory.size();
    const uint64_t tile_data_offset = metadata_offset + metadata.size();

    std::vector<uint8_t> header;
    header.reserve(header_size);
    appendHeader(header, header_size, directory.size(), metadata_offset,
                 metadata.size(), tile_data_offset, tile_data_bytes,
                 entries.size(), static_cast<uint32_t>(cfg.settings.min_zoom),
                 static_cast<uint32_t>(cfg.settings.max_zoom), geographic_bounds);
    if (header.size() != header_size) {
        std::cerr << "Internal error while building PMTiles header." << std::endl;
        return false;
    }

    fs::path temporary_path;
    try {
        const fs::path parent = tileset_.parent_path();
        if (!parent.empty() && (!fs::exists(parent) || !fs::is_directory(parent))) {
            std::cerr << "PMTiles output directory does not exist: " << parent << std::endl;
            return false;
        }

        std::random_device random_device;
        std::mt19937_64 random_engine(random_device());
        std::uniform_int_distribution<uint64_t> distribution;
        do {
            temporary_path = parent /
                (tileset_.filename().string() + "." +
                 std::to_string(distribution(random_engine)) + ".tmp");
        } while (fs::exists(temporary_path));
    } catch (const fs::filesystem_error &error) {
        std::cerr << error.what() << std::endl;
        return false;
    }

    bool written = false;
    try {
        std::ofstream output(temporary_path.string(), std::ios::binary | std::ios::trunc);
        if (!output) {
            std::cerr << "Unable to open PMTiles output: " << temporary_path << std::endl;
        } else {
            output.write(reinterpret_cast<const char *>(header.data()), header.size());
            output.write(reinterpret_cast<const char *>(directory.data()), directory.size());
            output.write(metadata.data(), metadata.size());

            if (std::fflush(tile_file.get()) != 0 || std::fseek(tile_file.get(), 0, SEEK_SET) != 0) {
                std::cerr << "Unable to rewind temporary tile data." << std::endl;
            } else {
                std::array<char, 64 * 1024> buffer{};
                size_t bytes_read;
                while ((bytes_read = std::fread(buffer.data(), 1, buffer.size(), tile_file.get())) > 0)
                    output.write(buffer.data(), static_cast<std::streamsize>(bytes_read));
                if (std::ferror(tile_file.get()))
                    std::cerr << "Unable to read temporary tile data." << std::endl;
                else {
                    output.close();
                    written = !output.fail();
                }
            }
        }

        if (written)
            fs::rename(temporary_path, tileset_);
        else
            fs::remove(temporary_path);
    } catch (const fs::filesystem_error &error) {
        std::cerr << error.what() << std::endl;
        if (fs::exists(temporary_path))
            fs::remove(temporary_path);
        return false;
    }

    return written;
}
