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
