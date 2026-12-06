cmake_minimum_required(VERSION 3.28.3)
project(HorizonLang)

set(CMAKE_CXX_STANDARD 20)

add_executable(HorizonLang main.cpp
        lexer/Token.h
        lexer/Lexer.h
        lexer/Lexer.cpp
        lexer/Token_Utils.h
        ast/AST.h
        parser/Parser.h
        parser/Parser.cpp
        ast/ASTprint.cpp
        ast/ASTprint.h
        semantic/SemanticAnalyzer.h
        semantic/SemanticAnalyzer.cpp
        codegen/Python/PythonCodegen.h
        codegen/Python/PythonCodegen.cpp
        codegen/CPP/CppCodeGen.h
        codegen/CPP/CppCodeGen.cpp
)
target_compile_definitions(HorizonLang PRIVATE HORIZON_CXX_COMPILER="${CMAKE_CXX_COMPILER}")

include(CTest)
if(BUILD_TESTING)
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME HorizonTest.CLI
                 COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/horizontest_cli.py"
                         "$<TARGET_FILE:HorizonLang>")
        set_tests_properties(HorizonTest.CLI PROPERTIES TIMEOUT 300)
    else()
        message(STATUS "Python 3 was not found. The HorizonTest CLI regression suite will not be registered.")
    endif()
endif()
