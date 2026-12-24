#include "tool/vector_tile_writer.hpp"

#include <zlib.h>

#include <array>
#include <string>

int main() {
    for (uint32_t zoom = 0; zoom <= 14; ++zoom) {
        VectorTileWriter writer(0, 0, zoom);
        writer.beginLayer("test");
        writer.endLayer();

        const std::string compressed = writer.toString(true);
        if (compressed.size() < 18 ||
            static_cast<unsigned char>(compressed[0]) != 0x1f ||
            static_cast<unsigned char>(compressed[1]) != 0x8b) {
            return 1;
        }

        z_stream stream{};
        stream.next_in = reinterpret_cast<Bytef *>(
            const_cast<char *>(compressed.data()));
        stream.avail_in = static_cast<uInt>(compressed.size());
        if (inflateInit2(&stream, 16 + MAX_WBITS) != Z_OK) {
            return 1;
        }

        std::array<unsigned char, 256> decompressed{};
        stream.next_out = decompressed.data();
        stream.avail_out = static_cast<uInt>(decompressed.size());
        const int inflate_result = inflate(&stream, Z_FINISH);
        const size_t decompressed_size = stream.total_out;
        inflateEnd(&stream);
        if (inflate_result != Z_STREAM_END) {
            return 1;
        }

        vector_tile::Tile tile;
        if (!tile.ParseFromArray(decompressed.data(),
                                 static_cast<int>(decompressed_size)) ||
            tile.layers_size() != 1 || tile.layers(0).name() != "test") {
            return 1;
        }
    }

    return 0;
}
