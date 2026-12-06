#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <spawn.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#include "codegen/CPP/CppCodeGen.h"
#include "codegen/Python/PythonCodegen.h"
#include "lexer/Lexer.h"
#include "parser/Parser.h"
#include "semantic/SemanticAnalyzer.h"

extern char** environ;

namespace {
namespace fs = std::filesystem;

enum class Target { Python, Cpp };

struct Options {
    std::optional<std::string> source;
    std::optional<Target> target;
    bool test = false;
    bool help = false;
};

void printUsage(std::ostream& output) {
    output << "Usage: HorizonLang [--target python|cpp] [--test] [--] [file.hl]\n"
           << "       HorizonLang --help\n\n"
           << "Options can go before or after the source filename.\n"
           << "With no source file, enter ordinary program code followed by END.\n"
           << "With no target, ordinary execution prompts for a backend.\n"
           << "--test requires a source file and --target.\n"
           << "Test exit statuses: 0 all passed, 1 tests failed, 2 invocation or execution error (including no tests).\n";
}

Options parseOptions(int argc, char* argv[]) {
    Options options;
    bool optionsEnded = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (!optionsEnded && arg == "--") {
            optionsEnded = true;
        } else if (!optionsEnded && arg == "--test") {
            if (options.test) throw std::runtime_error("Duplicate --test option.");
            options.test = true;
        } else if (!optionsEnded && arg == "--help") {
            if (options.help) throw std::runtime_error("Duplicate --help option.");
            options.help = true;
        } else if (!optionsEnded && arg == "--target") {
            if (options.target) throw std::runtime_error("Duplicate --target option.");
            if (i + 1 == argc || std::string_view(argv[i + 1]).starts_with("-")) {
                throw std::runtime_error("--target requires python or cpp.");
            }
            const std::string_view target = argv[++i];
            if (target == "python") {
                options.target = Target::Python;
            } else if (target == "cpp") {
                options.target = Target::Cpp;
            } else {
                throw std::runtime_error("Invalid target '" + std::string(target) + "'. Expected python or cpp.");
            }
        } else if (!optionsEnded && arg.starts_with("-")) {
            throw std::runtime_error("Unknown option '" + std::string(arg) + "'.");
        } else {
            if (options.source) throw std::runtime_error("Unexpected positional argument '" + std::string(arg) + "'.");
            options.source = arg;
        }
    }
    if (!options.help && options.test && (!options.source || !options.target)) {
        throw std::runtime_error("--test requires a source file and an explicit --target.");
    }
    return options;
}

// Leave unread input in the descriptor so the generated program can consume it.
std::optional<std::string> readInputLine() {
    std::string line;
    for (;;) {
        char character;
        const auto count = read(STDIN_FILENO, &character, 1);
        if (count == 0) return line.empty() ? std::nullopt : std::optional(line);
        if (count < 0) {
            if (errno == EINTR) continue;
            throw std::system_error(errno, std::generic_category(), "Reading standard input");
        }
        if (character == '\n') return line;
        line += character;
    }
}

Target getTarget() {
    while (true) {
        std::cout << "\nPlease choose your target compiler:\n"
                  << "1. Python\n2. C++\nEnter choice (1 or 2): " << std::flush;
        const auto line = readInputLine();
        if (!line) throw std::runtime_error("End of input while selecting a target.");
        std::istringstream input(*line);
        std::string choice;
        std::string extra;
        if ((input >> choice) && !(input >> extra)) {
            if (choice == "1") return Target::Python;
            if (choice == "2") return Target::Cpp;
        }
        std::cout << "Invalid input. Please enter 1 or 2.\n";
    }
}

std::string readSource(const Options& options) {
    if (options.source) {
        if (!std::string_view(*options.source).ends_with(".hl")) {
            throw std::runtime_error("Only '.hl' files are allowed as input.");
        }
        std::ifstream file(*options.source, std::ios::binary);
        if (!file) throw std::runtime_error("Could not open file: " + *options.source);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    std::cout << "No input file provided. Enter your code line by line (type END to finish):\n" << std::flush;
    std::string source;
    while (auto line = readInputLine()) {
        if (*line == "END") {
            std::cout << "Input collection complete.\n";
            return source;
        }
        source += *line + '\n';
    }
    throw std::runtime_error("End of input before END.");
}

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        auto pattern = (fs::absolute(fs::temp_directory_path()) / "horizonlang-XXXXXX").string();
        if (!mkdtemp(pattern.data())) {
            throw std::system_error(errno, std::generic_category(), "Creating temporary directory");
        }
        directory = std::move(pattern);
    }

    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;

    ~TemporaryDirectory() {
        std::error_code error;
        fs::remove_all(directory, error);
        if (error) std::cerr << "Could not remove " << directory << ": " << error.message() << '\n';
    }

    const fs::path& path() const { return directory; }

private:
    fs::path directory;
};

int runProcess(std::vector<std::string> arguments) {
    std::vector<char*> argv;
    for (auto& argument : arguments) argv.push_back(argument.data());
    argv.push_back(nullptr);

    std::cout.flush();
    std::cerr.flush();
    pid_t child;
    const auto error = posix_spawnp(&child, argv.front(), nullptr, nullptr, argv.data(), environ);
    if (error != 0) {
        throw std::system_error(error, std::generic_category(), "Launching " + arguments.front());
    }

    int status;
    while (waitpid(child, &status, 0) == -1) {
        if (errno == EINTR) continue;
        throw std::system_error(errno, std::generic_category(), "Waiting for " + arguments.front());
    }
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) {
        throw std::runtime_error(arguments.front() + " terminated by signal " + std::to_string(WTERMSIG(status)) + ".");
    }
    throw std::runtime_error("Unexpected process status for " + arguments.front() + ".");
}

void writeGeneratedSource(const fs::path& path, const std::string& code) {
    std::ofstream file;
    file.exceptions(std::ios::failbit | std::ios::badbit);
    try {
        file.open(path, std::ios::binary);
        file << code;
        file.close();
    } catch (const std::ios_base::failure& error) {
        throw std::runtime_error("Could not write generated source " + path.string() + ": " + error.what());
    }
}

int execute(const std::shared_ptr<Program>& program, Target target, bool test, const fs::path& directory) {
    if (target == Target::Python) {
        const auto source = (directory / "output.py").string();
        PythonCodeGen generator;
        writeGeneratedSource(source, generator.generate(program, test ? PythonCodeGen::Mode::Tests
                                                                        : PythonCodeGen::Mode::Program));
        if (test) {
            if (runProcess({"python3", "-I", "-X", "utf8", "-m", "py_compile", source}) != 0) {
                throw std::runtime_error("Generated Python compilation failed.");
            }
            return runProcess({"python3", "-I", "-X", "utf8", source});
        }
        std::cout << "\nCompiling and running Python code...\n\n";
        return runProcess({"python3", source});
    }

    const auto source = (directory / "output.cpp").string();
    const auto executable = (directory / "output_executable").string();
    CppCodeGen generator;
    writeGeneratedSource(source, generator.generate(program, test ? CppCodeGen::Mode::Tests
                                                                  : CppCodeGen::Mode::Program));
    if (!test) std::cout << "\nCompiling C++ code...\n";
    if (runProcess({HORIZON_CXX_COMPILER, "-std=c++20", source, "-o", executable}) != 0) {
        throw std::runtime_error("Generated C++ compilation failed.");
    }
    if (!test) std::cout << "Running C++ executable...\n";
    return runProcess({executable});
}

void validateMode(const Program& program, bool testMode) {
    for (const auto& statement : program.statements) {
        auto test = std::dynamic_pointer_cast<TestDecl>(statement);
        if (test && !testMode) {
            throw std::runtime_error("Test declaration at line " + std::to_string(test->line) + ", column " +
                                     std::to_string(test->column) + " requires --test --target python|cpp.");
        }
        if (testMode && !test && !std::dynamic_pointer_cast<Function>(statement)) {
            throw std::runtime_error("--test accepts only top-level helper functions and test declarations.");
        }
    }
}
}

int main(int argc, char* argv[]) {
    Options options;
    try {
        options = parseOptions(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        printUsage(std::cerr);
        return 2;
    }
    if (options.help) {
        printUsage(std::cout);
        return 0;
    }

    const int errorStatus = options.test ? 2 : 1;
    try {
        Lexer lexer(readSource(options));
        auto tokens = lexer.tokenize();
        if (lexer.hadError()) {
            std::cerr << "Lexical analysis failed.\n";
            return errorStatus;
        }

        Parser parser(std::move(tokens));
        auto program = parser.parse();
        if (!program || parser.hadError) {
            std::cerr << "Parsing failed due to errors.\n";
            for (const auto& message : parser.errorMessages) std::cerr << message << '\n';
            return errorStatus;
        }

        validateMode(*program, options.test);
        SemanticAnalyzer analyzer;
        if (!analyzer.analyze(program, options.test)) {
            std::cerr << "Semantic analysis failed due to errors.\n";
            for (const auto& error : analyzer.getErrors()) std::cerr << error << '\n';
            return errorStatus;
        }
        if (!options.test) std::cout << "\nParsing and Semantic analysis successful!\n";

        const auto target = options.target ? *options.target : getTarget();
        if (options.target) {
            TemporaryDirectory artifacts;
            const auto status = execute(program, target, options.test, artifacts.path());
            if (!options.test) return status == 0 ? 0 : 1;
            // The backends emit a completion code only after flushing the test report.
            switch (status) {
                case 100: return 0;
                case 101: return 1;
                case 102: return 2;
                default:
                    throw std::runtime_error("Generated test runner did not complete (exit status " +
                                             std::to_string(status) + ").");
            }
        }
        return execute(program, target, false, fs::current_path()) == 0 ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return errorStatus;
    }
}
