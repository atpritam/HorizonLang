#include "CppCodeGen.h"
#include <charconv>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string_view>

namespace {
void appendUtf8(std::string& value, unsigned codePoint) {
    if (codePoint < 0x80) {
        value += static_cast<char>(codePoint);
        return;
    }
    const int continuationBytes = codePoint < 0x800 ? 1 : codePoint < 0x10000 ? 2 : 3;
    const unsigned prefix = (0xffu << (7 - continuationBytes)) & 0xffu;
    value += static_cast<char>(prefix | (codePoint >> (6 * continuationBytes)));
    for (int shift = 6 * (continuationBytes - 1); shift >= 0; shift -= 6) {
        value += static_cast<char>(0x80 | ((codePoint >> shift) & 0x3f));
    }
}

// Match the Python test emitter's interpretation of common and numeric escapes.
std::string decodeTestString(std::string_view source) {
    constexpr std::string_view simpleEscapes = "\\'\"abfnrtv";
    constexpr std::string_view simpleValues = "\\'\"\a\b\f\n\r\t\v";
    std::string value;
    for (std::size_t i = 0; i < source.size(); ++i) {
        if (source[i] == '\\' && i + 1 < source.size()) {
            const char escape = source[i + 1];
            if (const auto simple = simpleEscapes.find(escape); simple != std::string_view::npos) {
                value += simpleValues[simple];
                ++i;
                continue;
            }

            const bool octal = escape >= '0' && escape <= '7';
            const std::size_t digits = octal ? 3 : escape == 'x' ? 2 : escape == 'u' ? 4 : escape == 'U' ? 8 : 0;
            const auto number = source.substr(i + (octal ? 1 : 2), digits);
            unsigned codePoint = 0;
            const auto end = number.data() + number.size();
            const auto parsed = std::from_chars(number.data(), end, codePoint, octal ? 8 : 16);
            if (parsed.ec == std::errc{} && codePoint <= 0x10ffff &&
                (octal || (number.size() == digits && parsed.ptr == end))) {
                appendUtf8(value, codePoint);
                i += (octal ? 0 : 1) + (parsed.ptr - number.data());
                continue;
            }
        }
        value += source[i];
    }
    return value;
}

void writeCppString(std::ostream& output, std::string_view value) {
    output << "::std::string(\"";
    for (const unsigned char byte : value) {
        if (byte == '\\' || byte == '"') {
            output << '\\' << static_cast<char>(byte);
        } else if (byte < 0x20 || byte >= 0x7f) {
            // A fixed-width octal escape cannot consume following characters.
            output << '\\' << (byte >> 6) << ((byte >> 3) & 7) << (byte & 7);
        } else {
            output << static_cast<char>(byte);
        }
    }
    output << "\", " << value.size() << ")";
}
}

std::string CppCodeGen::generate(std::shared_ptr<Program> program, Mode generationMode) {
    mode = generationMode;
    codeStream.str("");
    codeStream.clear();
    codeStream << std::setprecision(mode == Mode::Tests ? std::numeric_limits<double>::max_digits10 : 6);
    if (mode == Mode::Tests) codeStream << std::showpoint;
    else codeStream << std::noshowpoint;
    indentLevel = 1;

    // Include necessary headers
    codeStream << "#include <iostream>\n";
    codeStream << "#include <string>\n";
    codeStream << "#include <cctype>\n";
    codeStream << "#include <vector>\n";
    codeStream << "#include <cmath>\n";
    codeStream << "#include <stdexcept>\n";
    codeStream << "#include <algorithm>\n";
    codeStream << "#include <tuple>\n";
    codeStream << "#include <limits>\n";
    codeStream << "\n";

    codeStream << R"CPP(namespace horizonλ {
double divideFloat(double numerator, double denominator) {
    if (denominator == 0.0) throw std::domain_error("Floating-point division by zero");
    return numerator / denominator;
}

int divideInt(int numerator, int denominator) {
    if (denominator == 0) throw std::domain_error("Division by zero");
    if (numerator == std::numeric_limits<int>::min() && denominator == -1) {
        throw std::overflow_error("Integer division overflow");
    }
    return numerator / denominator;
}
}
)CPP";
    if (mode == Mode::Tests) {
        generateTests(program);
        return codeStream.str();
    }

    // Collect global variable declarations
    std::vector<std::shared_ptr<VarDecl>> globalVars;
    std::vector<StmtPtr> topLevelStatements;

    // First pass: Collect information
    for (const auto& stmt : program->statements) {
        if (auto varDecl = std::dynamic_pointer_cast<VarDecl>(stmt)) {
            globalVars.push_back(varDecl);
        } else if (!std::dynamic_pointer_cast<Function>(stmt)) {
            topLevelStatements.push_back(stmt);
        }
    }

    // Declare global variables
    for (const auto& varDecl : globalVars) {
        codeStream << "\n";
        if (varDecl->isConst) {
            codeStream << "const ";
        }
        generateType(varDecl->type);
        codeStream << " " << emittedName(varDecl->name);

        // Initialize const variables at declaration
        if (varDecl->isConst && varDecl->initializer) {
            codeStream << " = ";
            generateExpression(varDecl->initializer);
        }

        codeStream << ";\n";
    }

    // Function definitions
    for (const auto& stmt : program->statements) {
        if (auto funcDef = std::dynamic_pointer_cast<Function>(stmt)) {
            generateFunctionDefinition(funcDef);
        }
    }

    // Main function
    codeStream << "\nint main() {\n";
    indentLevel++;

    // Initialize non-const global variables within main
    for (const auto& varDecl : globalVars) {
        if (!varDecl->isConst && varDecl->initializer) {
            indent();
            codeStream << emittedName(varDecl->name) << " = ";
            generateExpression(varDecl->initializer);
            codeStream << ";\n";
        }
    }

    // Generate top-level statements
    for (const auto& stmt : topLevelStatements) {
        generateStatement(stmt);
    }

    indent();
    codeStream << "return 0;\n";
    indentLevel--;
    codeStream << "}\n";

    return codeStream.str();
}

void CppCodeGen::generateTests(const std::shared_ptr<Program>& program) {
    std::vector<std::shared_ptr<TestDecl>> tests;
    for (const auto& stmt : program->statements) {
        if (auto test = std::dynamic_pointer_cast<TestDecl>(stmt)) {
            tests.push_back(test);
        } else if (!std::dynamic_pointer_cast<Function>(stmt)) {
            throw std::runtime_error("C++ test mode requires only top-level helper functions and test declarations.");
        }
    }

    // HorizonLang identifiers are ASCII. C++20 accepts lambda in identifiers.
    codeStream << R"CPP(#include <initializer_list>
#include <cstdint>
#include <string_view>
#include <type_traits>

namespace horizonλ {
struct AssertionFailure {
    std::string message;
};

static_assert(std::numeric_limits<int>::digits == 31, "HorizonTest requires a 32-bit int");

int divideOrRemainder(int numerator, int denominator, bool remainder) {
    if (denominator == 0) {
        throw std::domain_error("Integer division or remainder by zero");
    }
    if (numerator == std::numeric_limits<int>::min() && denominator == -1) {
        throw std::overflow_error("Integer division or remainder overflow");
    }
    const int rest = numerator % denominator;
    if (rest != 0 && (numerator < 0) != (denominator < 0)) {
        throw std::domain_error("Integer division or remainder with mixed signs and a nonzero remainder");
    }
    return remainder ? rest : numerator / denominator;
}

std::size_t checkedIndex(std::size_t size, int index) {
    if (index < 0) {
        const auto distance = static_cast<std::size_t>(-static_cast<std::int64_t>(index));
        if (distance <= size) return size - distance;
    } else if (static_cast<std::size_t>(index) < size) {
        return static_cast<std::size_t>(index);
    }
    throw std::out_of_range("List index out of range");
}

template <class List>
decltype(auto) indexed(List&& list, int index) {
    return list.at(checkedIndex(list.size(), index));
}

template <class List>
void remove(List&& list, int index) {
    list.erase(list.begin() + checkedIndex(list.size(), index));
}

template <class List, class Value>
void prepend(List&& list, Value&& value) {
    list.insert(list.begin(), value);
}

int checkedInt(double value) {
    if (!(value >= std::numeric_limits<int>::min() && value <= std::numeric_limits<int>::max()) ||
        std::trunc(value) != value) {
        throw std::range_error("Result is not representable as a HorizonLang int");
    }
    return static_cast<int>(value);
}

int factorial(int value) {
    if (value < 0 || value > 12) {
        throw std::domain_error("Integer factorial requires an operand between 0 and 12");
    }
    int result = 1;
    for (int factor = 2; factor <= value; ++factor) result *= factor;
    return result;
}

int integerPower(int base, int exponent) {
    if (exponent < 0) {
        throw std::domain_error("Integer power requires a nonnegative exponent");
    }
    return checkedInt(std::round(std::pow(base, exponent)));
}

std::string value(int number) {
    return std::to_string(number);
}

std::string value(bool condition) {
    return condition ? "true" : "false";
}

bool needsEscape(unsigned codePoint) {
    // Keep control and format characters, non-ASCII spaces, and private-use
    // characters out of diagnostic lines without consulting the process locale.
    constexpr unsigned ranges[][2] = {
        {0x00, 0x1f}, {0x7f, 0xa0}, {0xad, 0xad}, {0x600, 0x605},
        {0x61c, 0x61c}, {0x6dd, 0x6dd}, {0x70f, 0x70f}, {0x890, 0x891},
        {0x8e2, 0x8e2}, {0x1680, 0x1680}, {0x180e, 0x180e}, {0x2000, 0x200f},
        {0x2028, 0x202f}, {0x205f, 0x206f}, {0x3000, 0x3000}, {0xd800, 0xf8ff},
        {0xfdd0, 0xfdef}, {0xfeff, 0xfeff}, {0xfff9, 0xfffb}, {0x110bd, 0x110bd},
        {0x110cd, 0x110cd}, {0x13430, 0x1343f}, {0x1bca0, 0x1bca3},
        {0x1d173, 0x1d17a}, {0xe0001, 0xe0001}, {0xe0020, 0xe007f},
        {0xf0000, 0xffffd}, {0x100000, 0x10fffd},
    };
    if ((codePoint & 0xfffe) == 0xfffe) return true;
    for (const auto& [first, last] : ranges) {
        if (first <= codePoint && codePoint <= last) return true;
    }
    return false;
}

std::string value(std::string_view text) {
    const char quote = text.find('\'') != text.npos && text.find('"') == text.npos ? '"' : '\'';
    std::string result(1, quote);
    constexpr char hex[] = "0123456789abcdef";

    for (std::size_t i = 0; i < text.size();) {
        const auto byte = static_cast<unsigned char>(text[i]);
        unsigned codePoint = byte;
        std::size_t width = 1;
        if (byte >= 0xc2 && byte <= 0xf4) {
            const std::size_t length = byte < 0xe0 ? 2 : byte < 0xf0 ? 3 : 4;
            if (length <= text.size() - i) {
                codePoint = byte & (0x7f >> length);
                while (width < length) {
                    const auto next = static_cast<unsigned char>(text[i + width]);
                    if ((next & 0xc0) != 0x80) break;
                    codePoint = (codePoint << 6) | (next & 0x3f);
                    ++width;
                }
                if (width != length || codePoint > 0x10ffff ||
                    (length == 3 && codePoint < 0x800) || (length == 4 && codePoint < 0x10000)) {
                    width = 1;
                    codePoint = byte;
                }
            }
        }

        if (byte == static_cast<unsigned char>(quote) || byte == '\\') {
            result += '\\';
            result += static_cast<char>(byte);
        } else if (byte == '\n' || byte == '\r' || byte == '\t') {
            result += byte == '\n' ? "\\n" : byte == '\r' ? "\\r" : "\\t";
        } else if (needsEscape(codePoint) || (width == 1 && byte >= 0x80)) {
            result += codePoint <= 0xff ? "\\x" : codePoint <= 0xffff ? "\\u" : "\\U";
            for (int shift = codePoint <= 0xff ? 4 : codePoint <= 0xffff ? 12 : 28; shift >= 0; shift -= 4) {
                result += hex[(codePoint >> shift) & 0xf];
            }
        } else {
            result.append(text.substr(i, width));
        }
        i += width;
    }
    return result + quote;
}

template <typename T>
T snapshot(T value) {
    return value;
}

// A vector<bool> element is a reference proxy, not a copy of the Boolean value.
bool snapshot(std::vector<bool>::reference value) {
    return value;
}

template <typename Operand, typename Actual, typename Expected>
void check(const char* assertion, const Actual& actual, const Expected& expected) {
    if constexpr (!std::is_same_v<Operand, Actual> || !std::is_same_v<Operand, Expected>) {
        throw AssertionFailure{std::string(assertion) + ": operand does not match its HorizonLang type"};
    } else if (actual != expected) {
        throw AssertionFailure{std::string(assertion) + ": expected " + value(expected) + ", actual " + value(actual)};
    }
}

struct Test {
    std::size_t ordinal;
    std::string name;
    int line;
    int column;
    void (*body)();
};

int run(std::initializer_list<Test> tests) {
    std::size_t failed = 0;
    for (const auto& test : tests) {
        const auto label = "#" + std::to_string(test.ordinal) + " " + value(test.name) +
                           " (line " + std::to_string(test.line) + ", column " + std::to_string(test.column) + ")";
        try {
            test.body();
            std::cout << "PASS " << label << '\n';
        } catch (const AssertionFailure& error) {
            ++failed;
            std::cout << "FAIL " << label << ": " << error.message << '\n';
        } catch (const std::exception& error) {
            ++failed;
            std::cout << "FAIL " << label << ": std::exception: " << value(std::string_view(error.what())) << '\n';
        }
    }
    const auto total = tests.size();
    std::cout << "Total: " << total << ", Passed: " << total - failed << ", Failed: " << failed << '\n';
    std::cout.flush();
    if (!std::cout) return 2;
    // Private completion codes. The HorizonLang CLI translates them to 0, 1 and 2.
    if (total == 0) return 102;
    return failed == 0 ? 100 : 101;
}
}
)CPP";

    indentLevel = 0;
    for (const auto& stmt : program->statements) {
        if (auto helper = std::dynamic_pointer_cast<Function>(stmt)) {
            generateFunctionDefinition(helper);
        }
    }
    for (const auto& test : tests) {
        codeStream << "\nstatic void horizonλTest" << test->ordinal << "() {\n";
        ++indentLevel;
        for (const auto& stmt : test->body) {
            generateStatement(stmt);
        }
        --indentLevel;
        codeStream << "}\n";
    }

    codeStream << "\nint main() {\n    return ::horizonλ::run({\n";
    for (const auto& test : tests) {
        codeStream << "        {" << test->ordinal << ", ";
        writeCppString(codeStream, test->displayName);
        codeStream << ", " << test->line << ", " << test->column << ", horizonλTest" << test->ordinal << "},\n";
    }
    codeStream << "    });\n}\n";
}

void CppCodeGen::generateAssertion(const FunctionCall& call) {
    using Kind = FunctionCall::AssertionKind;
    const auto kind = call.assertionKind;
    const char* name = kind == Kind::Equal ? "assertEqual" : kind == Kind::True ? "assertTrue" : "assertFalse";
    const auto& type = call.arguments[0]->type;

    indent();
    codeStream << "{\n";
    ++indentLevel;
    indent();
    codeStream << "const auto horizonλActual = ::horizonλ::snapshot(";
    generateExpression(call.arguments[0]);
    codeStream << ");\n";
    indent();
    codeStream << "const auto horizonλExpected = ::horizonλ::snapshot(";
    if (kind == Kind::Equal) {
        generateExpression(call.arguments[1]);
    } else {
        codeStream << (kind == Kind::True ? "true" : "false");
    }
    codeStream << ");\n";
    indent();
    codeStream << "::horizonλ::check<";
    generateType(type);
    codeStream << ">(\"" << name << "\", horizonλActual, horizonλExpected);\n";
    --indentLevel;
    indent();
    codeStream << "}\n";
}

std::string CppCodeGen::emittedName(const std::string& name) const {
    if (name == "main") return "horizonλMain";
    if (name == "std") return "horizonλStd";
    return name;
}

void CppCodeGen::generateFunctionDefinition(const std::shared_ptr<Function>& funcDef) {
    codeStream << "\n";
    generateType(funcDef->returnType);
    codeStream << " " << emittedName(funcDef->name) << "(";
    for (size_t i = 0; i < funcDef->parameters.size(); ++i) {
        generateType(funcDef->parameters[i].first);
        codeStream << " " << emittedName(funcDef->parameters[i].second);
        if (i < funcDef->parameters.size() - 1) {
            codeStream << ", ";
        }
    }
    codeStream << ") {\n";
    indentLevel++;
    for (const auto& s : funcDef->body) {
        generateStatement(s);
    }
    indentLevel--;
    codeStream << "}\n";
}

void CppCodeGen::generateStatement(const StmtPtr& stmt) {
    if (auto exprStmt = std::dynamic_pointer_cast<ExpressionStatement>(stmt)) {
        if (mode == Mode::Tests) {
            if (auto call = std::dynamic_pointer_cast<FunctionCall>(exprStmt->expression);
                call && call->assertionKind != FunctionCall::AssertionKind::None) {
                generateAssertion(*call);
                return;
            }
        }
        indent();
        generateExpression(exprStmt->expression);
        codeStream << ";\n";
    } else if (auto varDecl = std::dynamic_pointer_cast<VarDecl>(stmt)) {
        indent();
        if (varDecl->isConst) {
            codeStream << "const ";
        }
        generateType(varDecl->type);
        codeStream << " " << emittedName(varDecl->name);
        if (varDecl->initializer) {
            codeStream << " = ";
            generateExpression(varDecl->initializer);
        }
        codeStream << ";\n";
    } else if (auto endLoop = std::dynamic_pointer_cast<ENDLOOP>(stmt)) {
        indent();
        codeStream << "break;\n";
    } else if (auto nextStmt = std::dynamic_pointer_cast<NEXT>(stmt)) {
        indent();
        codeStream << "continue;\n";
    } else if (auto assign = std::dynamic_pointer_cast<Assignment>(stmt)) {
        indent();
        generateExpression(assign);
        codeStream << ";\n";
    } else if (auto ifStmt = std::dynamic_pointer_cast<If>(stmt)) {
        indent();
        codeStream << "if (";
        generateExpression(ifStmt->condition);
        codeStream << ") {\n";
        indentLevel++;
        for (const auto& s : ifStmt->thenBlock) {
            generateStatement(s);
        }
        indentLevel--;

        // Generate each "else if" block
        for (const auto& elifPair : ifStmt->elifBlocks) {
            indent();
            codeStream << "} else if (";
            generateExpression(elifPair.first);  // Condition for the elif
            codeStream << ") {\n";
            indentLevel++;
            for (const auto& s : elifPair.second) {  // Body of the elif
                generateStatement(s);
            }
            indentLevel--;
        }

        // Generate the else block if it exists
        if (!ifStmt->elseBlock.empty()) {
            indent();
            codeStream << "} else {\n";
            indentLevel++;
            for (const auto& s : ifStmt->elseBlock) {
                generateStatement(s);
            }
            indentLevel--;
        }
        indent();
        codeStream << "}\n";
    } else if (auto whileStmt = std::dynamic_pointer_cast<While>(stmt)) {
        indent();
        codeStream << "while (";
        generateExpression(whileStmt->condition);
        codeStream << ") {\n";
        indentLevel++;
        for (const auto& s : whileStmt->body) {
            generateStatement(s);
        }
        indentLevel--;
        indent();
        codeStream << "}\n";
    } else if (auto forStmt = std::dynamic_pointer_cast<For>(stmt)) {
        const char* start = mode == Mode::Tests ? "horizonλStart" : "__start";
        const char* end = mode == Mode::Tests ? "horizonλEnd" : "__end";
        const char* step = mode == Mode::Tests ? "horizonλStep" : "__step";
        indent();
        codeStream << "{\n";
        indentLevel++;

        // Initialize start, end, and step
        indent();
        codeStream << "int " << start << " = ";
        generateExpression(forStmt->start);
        codeStream << ";\n";

        indent();
        codeStream << "int " << end << " = ";
        generateExpression(forStmt->end);
        codeStream << ";\n";

        indent();
        codeStream << "int " << step << " = ";
        if (forStmt->step) {
            codeStream << "(" << start << " > " << end << " ? -(";
            generateExpression(forStmt->step);
            codeStream << ") : (";
            generateExpression(forStmt->step);
            codeStream << "));\n";
            indent();
            codeStream << "if (" << step << " == 0) throw std::runtime_error(\"For loop step cannot be zero.\");\n";
        } else {
            codeStream << "(" << start << " < " << end << " ? 1 : -1);\n";
        }

        indent();
        const auto iterator = emittedName(forStmt->iterator);
        const auto position = mode == Mode::Tests ? "horizonλPosition" : iterator;
        codeStream << (mode == Mode::Tests ? "for (std::int64_t " : "for (int ") << position << " = " << start << "; "
                   << "(" << step << " > 0 ? " << position << " < " << end << " : "
                   << position << " > " << end << "); " << position << " += " << step << ") {\n";
        indentLevel++;
        if (mode == Mode::Tests) {
            indent();
            codeStream << "int " << iterator << " = static_cast<int>(" << position << ");\n";
        }
        for (const auto& s : forStmt->body) {
            generateStatement(s);
        }
        indentLevel--;
        indent();
        codeStream << "}\n";

        indentLevel--;
        indent();
        codeStream << "}\n"; // Close the scope
    } else if (auto returnStmt = std::dynamic_pointer_cast<Return>(stmt)) {
        indent();
        codeStream << "return";
        if (returnStmt->value) {
            codeStream << " ";
            generateExpression(returnStmt->value);
        }
        codeStream << ";\n";
    } else if (auto tryCatch = std::dynamic_pointer_cast<TryCatch>(stmt)) {
        indent();
        codeStream << "try {\n";
        indentLevel++;
        for (const auto& s : tryCatch->tryBlock) {
            generateStatement(s);
        }
        indentLevel--;
        indent();
        codeStream << "} catch (std::exception& " << emittedName(tryCatch->exceptionName) << ") {\n";
        indentLevel++;
        for (const auto& s : tryCatch->catchBlock) {
            generateStatement(s);
        }
        indentLevel--;
        indent();
        codeStream << "}\n";
    } else if (auto printStmt = std::dynamic_pointer_cast<Print>(stmt)) {
        indent();
        codeStream << "std::cout << ";
        generateExpression(printStmt->expression);
        codeStream << " << std::endl;\n";
    } else {
        // other statement types
    }
}

void CppCodeGen::generateExpression(const ExprPtr& expr) {
    if (auto literal = std::dynamic_pointer_cast<Literal>(expr)) {
        if (std::holds_alternative<int>(literal->value)) {
            codeStream << std::get<int>(literal->value);
        } else if (std::holds_alternative<float>(literal->value)) {
            codeStream << std::get<float>(literal->value);
        } else if (std::holds_alternative<std::string>(literal->value)) {
            std::string strValue = std::get<std::string>(literal->value);
            if (strValue.size() >= 2 && strValue.front() == '"' && strValue.back() == '"') {
                strValue = strValue.substr(1, strValue.size() - 2);
            }
            if (mode == Mode::Tests) {
                writeCppString(codeStream, decodeTestString(strValue));
            } else {
                codeStream << "\"" << strValue << "\"";
            }
        } else if (std::holds_alternative<bool>(literal->value)) {
            codeStream << (std::get<bool>(literal->value) ? "true" : "false");
        } else if (std::holds_alternative<std::vector<ExprPtr>>(literal->value)) {
            codeStream << "{";
            const auto& elements = std::get<std::vector<ExprPtr>>(literal->value);
            for (size_t i = 0; i < elements.size(); ++i) {
                generateExpression(elements[i]);
                if (i < elements.size() - 1) {
                    codeStream << ", ";
                }
            }
            codeStream << "}";
        }
    } else if (auto ident = std::dynamic_pointer_cast<Identifier>(expr)) {
        codeStream << emittedName(ident->name);
    } else if (auto binaryOp = std::dynamic_pointer_cast<BinaryOp>(expr)) {
        using Operator = BinaryOp::Operator;
        const bool remainder = binaryOp->op == Operator::MOD;
        if (binaryOp->op == Operator::DIV || (mode == Mode::Tests && remainder)) {
            const bool fractional = binaryOp->type && binaryOp->type->kind == Type::Kind::FLOAT;
            codeStream << (fractional ? "::horizonλ::divideFloat("
                           : mode == Mode::Tests ? "::horizonλ::divideOrRemainder(" : "::horizonλ::divideInt(");
            generateExpression(binaryOp->left);
            codeStream << ", ";
            generateExpression(binaryOp->right);
            if (mode == Mode::Tests && !fractional) codeStream << (remainder ? ", true" : ", false");
            codeStream << ")";
        } else {
            const bool checkRange = mode == Mode::Tests && binaryOp->type->kind == Type::Kind::INT &&
                                    (binaryOp->op == Operator::ADD || binaryOp->op == Operator::SUB ||
                                     binaryOp->op == Operator::MUL);
            if (checkRange) codeStream << "::horizonλ::checkedInt(static_cast<std::int64_t>(";
            codeStream << "(";
            generateExpression(binaryOp->left);
            if (checkRange) codeStream << "))";
            codeStream << " " << getOperatorString(binaryOp->op) << " ";
            generateExpression(binaryOp->right);
            codeStream << ")";
        }
    } else if (auto funcCall = std::dynamic_pointer_cast<FunctionCall>(expr)) {
        if (auto memberAccess = std::dynamic_pointer_cast<MemberAccess>(funcCall->callee)) {
            // Member functions
            if (memberAccess->memberName == "length") {
                if (mode == Mode::Tests) codeStream << "::horizonλ::checkedInt(";
                generateExpression(memberAccess->object);
                codeStream << ".size()";
                if (mode == Mode::Tests) codeStream << ")";
            } else if (memberAccess->memberName == "substring") {
                // Brace initialization evaluates the receiver and both bounds in order.
                codeStream << "([](const auto& horizonλArgs) { "
                              "const auto& [horizonλText, horizonλStart, horizonλEnd] = horizonλArgs; "
                              "using horizonλSize = ::std::string::size_type; "
                              "return horizonλText.substr(horizonλStart, "
                              "static_cast<horizonλSize>(horizonλEnd) - static_cast<horizonλSize>(horizonλStart)); "
                              "})(::std::tuple{::std::string(";
                generateExpression(memberAccess->object);
                codeStream << "), ";
                generateExpression(funcCall->arguments[0]);
                codeStream << ", ";
                generateExpression(funcCall->arguments[1]);
                codeStream << "})";
            } else if (memberAccess->memberName == "concat") {
                generateExpression(memberAccess->object);
                codeStream << " + ";
                generateExpression(funcCall->arguments[0]);
            } else if (memberAccess->memberName == "toUpper" || memberAccess->memberName == "toLower") {
                codeStream << "([&]() { std::string horizonλText = ";
                generateExpression(memberAccess->object);
                const char* conversion = memberAccess->memberName == "toUpper" ? "toupper" : "tolower";
                codeStream << "; std::transform(horizonλText.begin(), horizonλText.end(), horizonλText.begin(), "
                              "[](unsigned char c) { return std::" << conversion
                           << "(c); }); return horizonλText; })()";
            } else if (memberAccess->memberName == "sub") {
                codeStream << "([&]() {\n";
                codeStream << "    std::string horizonλText = ";
                generateExpression(memberAccess->object);
                codeStream << ";\n";
                codeStream << "    const std::string horizonλOld = ";
                generateExpression(funcCall->arguments[0]);
                codeStream << ";\n";
                codeStream << "    const std::string horizonλNew = ";
                generateExpression(funcCall->arguments[1]);
                codeStream << ";\n";
                if (mode == Mode::Tests) {
                    codeStream << "    if (horizonλOld.empty()) throw std::invalid_argument(\"Empty replacement pattern in test mode\");\n";
                }
                codeStream << "    std::string::size_type horizonλPos = 0;\n"
                              "    while ((horizonλPos = horizonλText.find(horizonλOld, horizonλPos)) != std::string::npos) {\n"
                              "        horizonλText.replace(horizonλPos, horizonλOld.length(), horizonλNew);\n"
                              "        horizonλPos += horizonλNew.length();\n"
                              "    }\n"
                              "    return horizonλText;\n"
                              "})()";
            } else if (memberAccess->memberName == "append") {
                generateExpression(memberAccess->object);
                codeStream << ".push_back(";
                generateExpression(funcCall->arguments[0]);
                codeStream << ")";
            } else if (memberAccess->memberName == "prepend") {
                if (mode == Mode::Tests) {
                    codeStream << "::horizonλ::prepend(";
                    generateExpression(memberAccess->object);
                    codeStream << ", ";
                } else {
                    generateExpression(memberAccess->object);
                    codeStream << ".insert(";
                    generateExpression(memberAccess->object);
                    codeStream << ".begin(), ";
                }
                generateExpression(funcCall->arguments[0]);
                codeStream << ")";
            } else if (memberAccess->memberName == "remove") {
                if (mode == Mode::Tests) {
                    codeStream << "::horizonλ::remove(";
                    generateExpression(memberAccess->object);
                    codeStream << ", ";
                } else {
                    generateExpression(memberAccess->object);
                    codeStream << ".erase(";
                    generateExpression(memberAccess->object);
                    codeStream << ".begin() + ";
                }
                generateExpression(funcCall->arguments[0]);
                codeStream << ")";
            } else if (memberAccess->memberName == "empty") {
                generateExpression(memberAccess->object);
                codeStream << ".clear()";
            } else if (memberAccess->memberName == "power") {
                // Generate code for power function
                if (funcCall->arguments.size() == 1 && mode == Mode::Tests) {
                    codeStream << "([&]() { const auto horizonλBase = ";
                    generateExpression(memberAccess->object);
                    codeStream << "; const auto horizonλExponent = ";
                    generateExpression(funcCall->arguments[0]);
                    codeStream << "; return ::horizonλ::integerPower(horizonλBase, horizonλExponent); })()";
                } else if (funcCall->arguments.size() == 1) {
                    codeStream << "std::pow(";
                    generateExpression(memberAccess->object); // base
                    codeStream << ", ";
                    generateExpression(funcCall->arguments[0]); // exponent
                    codeStream << ")";
                } else {
                    codeStream << "std::pow(";
                    generateExpression(funcCall->arguments[0]); // base
                    codeStream << ", ";
                    generateExpression(funcCall->arguments[1]); // exponent
                    codeStream << ")";
                }

            } else if (memberAccess->memberName == "sqrt") {
                // std::sqrt(x)
                codeStream << "std::sqrt(";
                generateExpression(funcCall->arguments[0]);
                codeStream << ")";
            } else if (memberAccess->memberName == "round") {
                // std::round(x)
                if (mode == Mode::Tests) codeStream << "::horizonλ::checkedInt(";
                codeStream << "std::round(";
                generateExpression(funcCall->arguments[0]);
                codeStream << ")";
                if (mode == Mode::Tests) codeStream << ")";
            } else if (memberAccess->memberName == "abs") {
                // std::abs(x)
                const bool checkRange = mode == Mode::Tests && funcCall->type->kind == Type::Kind::INT;
                if (checkRange) codeStream << "::horizonλ::checkedInt(std::abs(static_cast<std::int64_t>(";
                else codeStream << "std::abs(";
                generateExpression(funcCall->arguments[0]);
                codeStream << (checkRange ? ")))" : ")");
            } else if (memberAccess->memberName == "fact") {
                if (mode == Mode::Tests) {
                    codeStream << "::horizonλ::factorial(";
                    generateExpression(memberAccess->object);
                    codeStream << ")";
                } else {
                    codeStream << "([&]() { return static_cast<int>(std::tgamma(";
                    generateExpression(memberAccess->object);
                    codeStream << "+ 1)); })()";
                }
            } else if (memberAccess->memberName == "isEven") {
                // Check if even
                codeStream << "([&]() { return (";
                generateExpression(memberAccess->object); // `a`
                codeStream << " % 2 == 0); })()";
            } else if (memberAccess->memberName == "toBinary") {
                // Convert to binary and return as int
                codeStream << "([&]() { std::string horizonλBits; int horizonλNumber = ";
                generateExpression(memberAccess->object);
                codeStream << "; do { horizonλBits = std::to_string(horizonλNumber % 2) + horizonλBits; "
                              "horizonλNumber /= 2; } while (horizonλNumber > 0); "
                           << (mode == Mode::Tests ? "return std::stoi(horizonλBits);"
                                                   : "return static_cast<int>(std::stol(horizonλBits));")
                           << " })()";
            } else {
                // Other member functions
            }
        } else if (auto ident = std::dynamic_pointer_cast<Identifier>(funcCall->callee)) {
            const auto name = emittedName(ident->name);

            if (name == "input") {
                // Generate standard C++ code for input
                codeStream << "([&]() -> std::string { std::cout << ";
                generateExpression(funcCall->arguments[0]);
                codeStream << "; std::string horizonλInput; std::getline(std::cin, horizonλInput); return horizonλInput; })()";
            } else if (name == "INT") {
                TypePtr argType = funcCall->arguments[0]->type;
                if (argType->kind == Type::Kind::STRING) {
                    codeStream << "std::stoi(";
                    generateExpression(funcCall->arguments[0]);
                    codeStream << ")";
                }
                else if (argType->kind == Type::Kind::FLOAT) {
                    codeStream << (mode == Mode::Tests ? "::horizonλ::checkedInt(std::trunc(" : "static_cast<int>(");
                    generateExpression(funcCall->arguments[0]);
                    codeStream << (mode == Mode::Tests ? "))" : ")");
                }
                else if (argType->kind == Type::Kind::BOOL) {
                    codeStream << "(";
                    generateExpression(funcCall->arguments[0]);
                    codeStream << " ? 1 : 0)";
                }
            } else if (name == "FLOAT") {
                TypePtr argType = funcCall->arguments[0]->type;
                if (argType->kind == Type::Kind::STRING) {
                    // Convert from string to float using std::stof
                    codeStream << "std::stof(";
                    generateExpression(funcCall->arguments[0]);
                    codeStream << ")";
                }
                else if (argType->kind == Type::Kind::INT) {
                    // Convert from int to float using static_cast
                    codeStream << "static_cast<float>(";
                    generateExpression(funcCall->arguments[0]);
                    codeStream << ")";
                }
                else if (argType->kind == Type::Kind::BOOL) {
                    // Convert from bool to float (true -> 1.0, false -> 0.0)
                    codeStream << "(";
                    generateExpression(funcCall->arguments[0]);
                    codeStream << " ? 1.0f : 0.0f)";
                }
            }
            else if (name == "STR") {
                codeStream << "std::to_string(";
                generateExpression(funcCall->arguments[0]);
                codeStream << ")";
            } else {
                // Regular function call
                codeStream << name << "(";
                for (size_t i = 0; i < funcCall->arguments.size(); ++i) {
                    generateExpression(funcCall->arguments[i]);
                    if (i < funcCall->arguments.size() - 1) {
                        codeStream << ", ";
                    }
                }
                codeStream << ")";
            }
        } else {
            // Other callee types
            generateExpression(funcCall->callee);
            codeStream << "(";
            for (size_t i = 0; i < funcCall->arguments.size(); ++i) {
                generateExpression(funcCall->arguments[i]);
                if (i < funcCall->arguments.size() - 1) {
                    codeStream << ", ";
                }
            }
            codeStream << ")";
        }
    } else if (auto memberAccess = std::dynamic_pointer_cast<MemberAccess>(expr)) {
        generateExpression(memberAccess->object);
        codeStream << "." << memberAccess->memberName;
    } else if (auto assignment = std::dynamic_pointer_cast<Assignment>(expr)) {
        generateExpression(assignment->target);
        codeStream << " = ";
        generateExpression(assignment->value);
    } else if (auto listAccess = std::dynamic_pointer_cast<ListAccess>(expr)) {
        if (mode == Mode::Tests) codeStream << "::horizonλ::indexed(";
        generateExpression(listAccess->list);
        codeStream << (mode == Mode::Tests ? ", " : "[");
        generateExpression(listAccess->index);
        codeStream << (mode == Mode::Tests ? ")" : "]");
    } else if (auto unaryOp = std::dynamic_pointer_cast<UnaryOp>(expr)) {
        const bool checkRange = mode == Mode::Tests && unaryOp->op == UnaryOp::Operator::MINUS &&
                                unaryOp->type->kind == Type::Kind::INT;
        if (checkRange) {
            codeStream << "::horizonλ::checkedInt(-static_cast<std::int64_t>(";
        } else {
            codeStream << (unaryOp->op == UnaryOp::Operator::NOT ? "!" : "-");
        }
        generateExpression(unaryOp->operand);
        if (checkRange) codeStream << "))";
    } else {
        // Other expressions
    }
}

void CppCodeGen::generateType(const TypePtr& type) {
    if (!type) throw std::runtime_error("Cannot generate C++ for a type that could not be inferred.");
    switch (type->kind) {
        case Type::Kind::INT:
            codeStream << "int";
            break;
        case Type::Kind::FLOAT:
            codeStream << "float";
            break;
        case Type::Kind::STRING:
            codeStream << "std::string";
            break;
        case Type::Kind::BOOL:
            codeStream << "bool";
            break;
        case Type::Kind::LIST:
            codeStream << "std::vector<";
            generateType(type->elementType);
            codeStream << ">";
            break;
        case Type::Kind::VOID:
            codeStream << "void";
            break;
        default:
            codeStream << "auto";
            break;
    }
}

std::string CppCodeGen::getOperatorString(BinaryOp::Operator op) {
    switch (op) {
        case BinaryOp::Operator::ADD: return "+";
        case BinaryOp::Operator::SUB: return "-";
        case BinaryOp::Operator::MUL: return "*";
        case BinaryOp::Operator::DIV: return "/";
        case BinaryOp::Operator::MOD: return "%";
        case BinaryOp::Operator::EQ:  return "==";
        case BinaryOp::Operator::NE:  return "!=";
        case BinaryOp::Operator::LT:  return "<";
        case BinaryOp::Operator::GT:  return ">";
        case BinaryOp::Operator::LE:  return "<=";
        case BinaryOp::Operator::GE:  return ">=";
        case BinaryOp::Operator::AND: return "&&";
        case BinaryOp::Operator::OR:  return "||";
        default: return "";
    }
}

void CppCodeGen::indent() {
    for (int i = 0; i < indentLevel; ++i) {
        codeStream << "    ";
    }
}

void CppCodeGen::writeToFile(const std::string& filename, const std::string& code) {
    std::ofstream file(filename);
    if (file.is_open()) {
        file << code;
        file.close();
    } else {
        throw std::runtime_error("Could not open file for writing: " + filename);
    }
}
