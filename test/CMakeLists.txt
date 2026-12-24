ADD_EXECUTABLE(test_parser
	test_parser.cpp
	${CMAKE_SOURCE_DIR}/src/parser/tokenizer.cpp
	${CMAKE_SOURCE_DIR}/src/util/variant.cpp
	${CMAKE_SOURCE_DIR}/src/util/dictionary.cpp
	${CMAKE_SOURCE_DIR}/src/util/json_reader.cpp
	${CMAKE_SOURCE_DIR}/src/util/json_tokenizer.cpp
	${CMAKE_SOURCE_DIR}/src/util/config.cpp
    ${CMAKE_SOURCE_DIR}/src/parser/parser.cpp
    ${CMAKE_SOURCE_DIR}/src/parser/expression.cpp
    
)

TARGET_INCLUDE_DIRECTORIES(test_parser PRIVATE
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/src/parser
	${CMAKE_SOURCE_DIR}/src/util
)

TARGET_COMPILE_FEATURES(test_parser PRIVATE cxx_std_17)

ADD_TEST(NAME test_parser COMMAND test_parser)

ADD_EXECUTABLE(test_map_config
	test_map_config.cpp
	${CMAKE_SOURCE_DIR}/src/tool/map_config.cpp
	${CMAKE_SOURCE_DIR}/src/parser/functions.cpp
	${CMAKE_SOURCE_DIR}/src/parser/tokenizer.cpp
	${CMAKE_SOURCE_DIR}/src/parser/parser.cpp
	${CMAKE_SOURCE_DIR}/src/parser/expression.cpp
	${CMAKE_SOURCE_DIR}/src/util/variant.cpp
	${CMAKE_SOURCE_DIR}/src/util/dictionary.cpp
	${CMAKE_SOURCE_DIR}/src/util/json_reader.cpp
	${CMAKE_SOURCE_DIR}/src/util/json_tokenizer.cpp
	${CMAKE_SOURCE_DIR}/src/util/config.cpp
)

TARGET_INCLUDE_DIRECTORIES(test_map_config PRIVATE
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/src/parser
	${CMAKE_SOURCE_DIR}/src/tool
	${CMAKE_SOURCE_DIR}/src/util
)

TARGET_COMPILE_FEATURES(test_map_config PRIVATE cxx_std_17)
TARGET_COMPILE_DEFINITIONS(test_map_config PRIVATE
	TEST_CONFIG_PATH="${CMAKE_SOURCE_DIR}/data/test.config"
)

ADD_TEST(NAME test_map_config COMMAND test_map_config)

protobuf_generate_cpp(TEST_VECTOR_TILE_PROTO_SOURCES
	TEST_VECTOR_TILE_PROTO_HEADERS
	${CMAKE_SOURCE_DIR}/src/protobuf/vector_tile.proto
)

ADD_EXECUTABLE(test_tile_compression
	test_tile_compression.cpp
	${CMAKE_SOURCE_DIR}/src/tool/vector_tile_writer.cpp
	${CMAKE_SOURCE_DIR}/src/tool/geom_helpers.cpp
	${CMAKE_SOURCE_DIR}/src/util/dictionary.cpp
	${TEST_VECTOR_TILE_PROTO_SOURCES}
	${TEST_VECTOR_TILE_PROTO_HEADERS}
)

TARGET_INCLUDE_DIRECTORIES(test_tile_compression PRIVATE
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/src/tool
	${CMAKE_SOURCE_DIR}/src/util
	${CMAKE_BINARY_DIR}/src
	${CMAKE_CURRENT_BINARY_DIR}
	${SPATIALITE_INCLUDE_DIR}
	${SQLITE3_INCLUDE_DIR}
)

TARGET_LINK_LIBRARIES(test_tile_compression
	${PROTOBUF_TARGET}
	${ZLIB_LIBRARIES}
	${SQLITE3_LIBRARY}
	${SPATIALITE_LIBRARY}
)
TARGET_COMPILE_FEATURES(test_tile_compression PRIVATE cxx_std_17)

ADD_TEST(NAME test_tile_compression COMMAND test_tile_compression)
