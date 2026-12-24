SET ( OSM2MBTILES_SOURCES
	mb_tile_writer.cpp
	pm_tile_writer.cpp
	pmtiles_directory.cpp
	vector_tile_writer.cpp

	osm2mbtiles.cpp
	
	map_config.cpp
	
	osm_polygon.cpp
	osm_pbf_reader.cpp
	osm_document.cpp
	shp_reader.cpp
	geojson_reader.cpp

	map_file.cpp
	geom_helpers.cpp

	${SRC_ROOT}/util/dictionary.cpp
	${SRC_ROOT}/util/xml_reader.cpp
	${SRC_ROOT}/util/database.cpp
	${SRC_ROOT}/util/zfstream.cpp
	${SRC_ROOT}/util/base64.cpp
	${SRC_ROOT}/util/json_reader.cpp
	${SRC_ROOT}/util/json_tokenizer.cpp
	${SRC_ROOT}/util/variant.cpp
	${SRC_ROOT}/util/config.cpp

	${SRC_ROOT}/parser/tokenizer.cpp
	${SRC_ROOT}/parser/parser.cpp
	${SRC_ROOT}/parser/expression.cpp
	${SRC_ROOT}/parser/functions.cpp

	vector_tile_writer.hpp
	mb_tile_writer.hpp
	pm_tile_writer.hpp
	pmtiles_directory.hpp

	map_config.hpp
	osm_document.hpp
	feature_collection.hpp
	shp_reader.hpp
	geojson_reader.hpp

#	config.hpp
	map_file.hpp
	geom_helpers.hpp

	${SRC_ROOT}/util/dictionary.hpp
	${SRC_ROOT}/util/xml_reader.hpp
	${SRC_ROOT}/util/database.hpp
	${SRC_ROOT}/util/zfstream.hpp
	${SRC_ROOT}/util/base64.hpp
	${SRC_ROOT}/util/variant.hpp

	${SRC_ROOT}/parser/tokenizer.hpp
	${SRC_ROOT}/parser/parser.hpp
	${SRC_ROOT}/parser/expression.hpp
	${SRC_ROOT}/parser/functions.hpp
)

PROTOBUF_GENERATE_CPP(OSM_PROTO_SOURCES OSM_PROTO_HEADERS ${SRC_ROOT}/protobuf/osmformat.proto ${SRC_ROOT}/protobuf/fileformat.proto)
PROTOBUF_GENERATE_CPP(VT_PROTO_SOURCES VT_PROTO_HEADERS ${SRC_ROOT}/protobuf/vector_tile.proto)

LIST(APPEND OSM2MBTILES_SOURCES 
	${OSM_PROTO_SOURCES} ${OSM_PROTO_HEADERS}
	${VT_PROTO_SOURCES} ${VT_PROTO_HEADERS}
)

ADD_EXECUTABLE(osm2mbtiles ${OSM2MBTILES_SOURCES})

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
	target_compile_options(osm2mbtiles PRIVATE "$<$<CONFIG:Debug>:-fstandalone-debug>")
endif()


TARGET_LINK_LIBRARIES(osm2mbtiles ${PROTOBUF_TARGET}  ${ZLIB_LIBRARIES} ${SQLITE3_LIBRARY} ${SPATIALITE_LIBRARY} )
TARGET_INCLUDE_DIRECTORIES(osm2mbtiles PRIVATE ${SHAPELIB_INCLUDE_DIR})
TARGET_LINK_LIBRARIES(osm2mbtiles ${SHAPELIB_LIBRARY} Iconv::Iconv)

INSTALL(TARGETS osm2mbtiles DESTINATION bin)
