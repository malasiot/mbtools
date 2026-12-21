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