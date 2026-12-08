#include "PythonCodegen.h"
#include <fstream>
#include <iomanip>
#include <limits>
#include <stdexcept>
#include <sstream>
#include <string_view>

namespace {
// HorizonLang identifiers are ASCII. Python accepts the lambda in these private names.
std::string testFunctionName(std::size_t ordinal) {
    return "_horizon_λ_test_" + std::to_string(ordinal);
}

void writePythonString(std::ostream& output, std::string_view value, bool preserveEscapes = false) {
    constexpr std::string_view hex = "0123456789abcdefABCDEF";
    constexpr std::string_view simpleEscapes = "\\'\"abfnrtv01234567";

    output << '"';
    for (std::size_t i = 0; i < value.size(); ++i) {
        const auto byte = static_cast<unsigned char>(value[i]);
        if (byte == '\\' && preserveEscapes && i + 1 < value.size()) {
            const char escape = value[i + 1];
            if (simpleEscapes.find(escape) != std::string_view::npos) {
                output << '\\' << escape;
                ++i;
                continue;
            }

            std::size_t digits = 0;
            switch (escape) {
                case 'x': digits = 2; break;
                case 'u': digits = 4; break;
                case 'U': digits = 8; break;
                default: break;
            }
            const auto code = value.substr(i + 2, digits);
            if (digits != 0 && code.size() == digits && code.find_first_not_of(hex) == std::string_view::npos &&
                (escape != 'U' || code.substr(0, 4) <= "0010")) {
                output << '\\' << escape << code;
                i += 1 + digits;
                continue;
            }
        }

        if (byte == '\\' || byte == '"') {
            output << '\\' << static_cast<char>(byte);
        } else if (byte < 0x20 || byte == 0x7f) {
            output << "\\x" << hex[byte >> 4] << hex[byte & 0xf];
        } else {
            output << static_cast<char>(byte);
        }
    }
    output << '"';
}
}

// built-in functions mapping
const std::unordered_map<std::string, std::string> PythonCodeGen::builtinFunctions = {
    {"length", "len"},
    {"append", "append"},
    {"prepend", "insert"},
    {"remove", "pop"},
    {"empty", "clear"},
    {"STR", "str"},
    {"input", "input"},
    {"INT", "int"},
    {"FLOAT", "float"},
    {"toUpper", "upper"},
    {"toLower", "lower"},
    {"sub", "replace"},
};

// Helper methods for indentation
void PythonCodeGen::indent() {
    ++indentLevel;
    updateIndent();
}

void PythonCodeGen::dedent() {
    if (indentLevel > 0) {
        --indentLevel;
    }
    updateIndent();
}

void PythonCodeGen::updateIndent() {
    currentIndent = std::string(indentLevel * 4, ' ');
}

std::string PythonCodeGen::generate(const std::shared_ptr<Program>& program, Mode generationMode) {
    mode = generationMode;
    output.str("");
    output.clear();
    output << std::setprecision(mode == Mode::Tests ? std::numeric_limits<double>::max_digits10 : 6);
    if (mode == Mode::Tests) output << std::showpoint;
    else output << std::noshowpoint;
    indentLevel = 0;
    updateIndent();
    inFunction = false;
    globalVariables.clear();
    variableTypes.clear();

    // Python imports
    output << "# Generated Python code\n";
    output << "from typing import List as _horizon_λ_List, Any as _horizon_λ_Any\n";
    output << "import builtins as _horizon_λ_builtins\n";
    output << "import copy as _horizon_λ_copy\n";
    output << "import math as _horizon_λ_math\n\n";
    output << "def _horizon_λ_range(start, end, step=1):\n"
              "    return _horizon_λ_builtins.range(start, end, step if start < end else -step)\n\n";

    if (mode == Mode::Tests) {
        generateTests(program);
    } else {
        for (const auto& stmt : program->statements) {
            generateStatement(stmt);
            output << "\n";
        }
    }

    return output.str();
}

void PythonCodeGen::generateTests(const std::shared_ptr<Program>& program) {
    std::vector<std::shared_ptr<TestDecl>> tests;
    for (const auto& stmt : program->statements) {
        if (auto test = std::dynamic_pointer_cast<TestDecl>(stmt)) {
            tests.push_back(test);
        } else if (!std::dynamic_pointer_cast<Function>(stmt)) {
            throw std::runtime_error("Python test mode requires only top-level helper functions and test declarations.");
        }
    }

    output << R"PY(import sys as _horizon_λ_sys

class _horizon_λ_AssertionFailure(_horizon_λ_builtins.BaseException):
    pass

def _horizon_λ_checked_int(value):
    if _horizon_λ_builtins.type(value) is not _horizon_λ_builtins.int or not -2147483648 <= value <= 2147483647:
        raise _horizon_λ_builtins.OverflowError("Result is not representable as a HorizonLang int")
    return value

def _horizon_λ_factorial(value):
    if not 0 <= value <= 12:
        raise _horizon_λ_builtins.ValueError("Integer factorial requires an operand between 0 and 12")
    return _horizon_λ_math.factorial(value)

def _horizon_λ_sub(text, old, new):
    if not old:
        raise _horizon_λ_builtins.ValueError("Empty replacement pattern in test mode")
    return text.replace(old, new)

def _horizon_λ_divmod(left, right, remainder):
    _horizon_λ_checked_int(left)
    _horizon_λ_checked_int(right)
    if right == 0:
        raise _horizon_λ_builtins.ZeroDivisionError("Integer division or remainder by zero")
    if left == -2147483648 and right == -1:
        raise _horizon_λ_builtins.OverflowError("Integer division or remainder overflow")
    quotient, rest = _horizon_λ_builtins.divmod(left, right)
    if rest and (left < 0) != (right < 0):
        raise _horizon_λ_builtins.ValueError("Integer division or remainder with mixed signs and a nonzero remainder")
    return rest if remainder else quotient

def _horizon_λ_value(value):
    if value is True:
        return "true"
    if value is False:
        return "false"
    return _horizon_λ_builtins.repr(value)

def _horizon_λ_check(assertion, actual, expected, operand_type):
    if _horizon_λ_builtins.type(actual) is not operand_type or _horizon_λ_builtins.type(expected) is not operand_type:
        raise _horizon_λ_AssertionFailure(f"{assertion}: operand does not match its HorizonLang type")
    if actual != expected:
        raise _horizon_λ_AssertionFailure(
            f"{assertion}: expected {_horizon_λ_value(expected)}, actual {_horizon_λ_value(actual)}"
        )

def _horizon_λ_run(tests):
    total = _horizon_λ_builtins.len(tests)
    failed = 0
    for ordinal, name, line, column, test in tests:
        label = f"#{ordinal} {_horizon_λ_builtins.repr(name)} (line {line}, column {column})"
        try:
            test()
        except _horizon_λ_AssertionFailure as error:
            failed += 1
            _horizon_λ_builtins.print(f"FAIL {label}: {error}")
        except _horizon_λ_builtins.Exception as error:
            failed += 1
            message = _horizon_λ_builtins.repr(_horizon_λ_builtins.str(error))
            _horizon_λ_builtins.print(f"FAIL {label}: {_horizon_λ_builtins.type(error).__name__}: {message}")
        else:
            _horizon_λ_builtins.print(f"PASS {label}")
    _horizon_λ_builtins.print(f"Total: {total}, Passed: {total - failed}, Failed: {failed}")
    _horizon_λ_sys.stdout.flush()
    # Private completion codes. The HorizonLang CLI translates them to 0, 1 and 2.
    if total == 0:
        return 102
    return 101 if failed else 100

)PY";

    for (const auto& stmt : program->statements) {
        if (auto helper = std::dynamic_pointer_cast<Function>(stmt)) {
            generateFunction(helper);
        }
    }
    inFunction = true;
    for (const auto& test : tests) {
        output << "def " << testFunctionName(test->ordinal) << "():\n";
        generateBlock(test->body);
        output << "\n";
    }
    inFunction = false;

    output << "raise _horizon_λ_builtins.SystemExit(_horizon_λ_run([\n";
    for (const auto& test : tests) {
        output << "    (" << test->ordinal << ", ";
        writePythonString(output, test->displayName);
        output << ", " << test->line << ", " << test->column << ", "
               << testFunctionName(test->ordinal) << "),\n";
    }
    output << "]))\n";
}

void PythonCodeGen::generateAssertion(const FunctionCall& call) {
    using Kind = FunctionCall::AssertionKind;
    const auto kind = call.assertionKind;
    const char* name = kind == Kind::Equal ? "assertEqual" : kind == Kind::True ? "assertTrue" : "assertFalse";

    // Python evaluates call arguments once, from left to right.
    output << currentIndent << "_horizon_λ_check(\"" << name << "\", ";
    generateExpression(call.arguments[0]);
    output << ", ";
    if (kind == Kind::Equal) {
        generateExpression(call.arguments[1]);
    } else {
        output << (kind == Kind::True ? "True" : "False");
    }
    output << ", " << convertType(call.arguments[0]->type) << ")\n";
}

void PythonCodeGen::generateBlock(const std::vector<StmtPtr>& body) {
    indent();
    const auto start = output.tellp();
    for (const auto& stmt : body) {
        generateStatement(stmt);
    }
    if (mode == Mode::Tests && output.tellp() == start) {
        output << currentIndent << "pass\n";
    }
    dedent();
}

// single statement
void PythonCodeGen::generateStatement(const StmtPtr& stmt) {
    if (auto varDecl = std::dynamic_pointer_cast<VarDecl>(stmt)) {
        generateVarDecl(varDecl);
    }
    else if (auto func = std::dynamic_pointer_cast<Function>(stmt)) {
        generateFunction(func);
    }
    else if (auto printStmt = std::dynamic_pointer_cast<Print>(stmt)) {
        generatePrint(printStmt);
    }
    else if (auto tryCatch = std::dynamic_pointer_cast<TryCatch>(stmt)) {
        generateTryCatch(tryCatch);
    }
    else if (auto assign = std::dynamic_pointer_cast<Assignment>(stmt)) {
        generateAssignment(assign);
    }
    else if (auto ifStmt = std::dynamic_pointer_cast<If>(stmt)) {
        generateIfStatement(ifStmt);
    }
    else if (auto whileStmt = std::dynamic_pointer_cast<While>(stmt)) {
        generateWhileLoop(whileStmt);
    }
    else if (auto forLoop = std::dynamic_pointer_cast<For>(stmt)) {
        generateForLoop(forLoop);
    }
    else if (auto returnStmt = std::dynamic_pointer_cast<Return>(stmt)) {
        generateReturnStatement(returnStmt);
    }
    else if (auto exprStmt = std::dynamic_pointer_cast<ExpressionStatement>(stmt)) {
        generateExpressionStatement(exprStmt);
    }
    else if (auto endLoop = std::dynamic_pointer_cast<ENDLOOP>(stmt)) {
        output << currentIndent << "break\n";
    }
    else if (auto nextStmt = std::dynamic_pointer_cast<NEXT>(stmt)) {
        output << currentIndent << "continue\n";
    }
    else {
        // other statement
    }
}

// variable declaration
void PythonCodeGen::generateVarDecl(const std::shared_ptr<VarDecl>& varDecl) {
    output << currentIndent << varDecl->name << " = ";
    if (varDecl->initializer) {
        const bool copyCollection = varDecl->isConst && varDecl->type->kind == Type::Kind::LIST;
        if (copyCollection) output << "_horizon_λ_copy.deepcopy(";
        generateExpression(varDecl->initializer);
        if (copyCollection) output << ")";
    } else {
        output << "None";
    }
    output << "\n";

    // type information
    variableTypes[varDecl->name] = varDecl->type;

    // If we're not inside a function, it's a global variable
    if (!inFunction) {
        globalVariables.insert(varDecl->name);
    }
}

// function definition
void PythonCodeGen::generateFunction(const std::shared_ptr<Function>& func) {
    output << currentIndent << "def " << func->name << "(";

    // parameters
    bool first = true;
    for (const auto& param : func->parameters) {
        if (!first) output << ", ";
        output << param.second << ": " << convertType(param.first);
        first = false;
    }
    output << ")";

    if (func->returnType && func->returnType->kind != Type::Kind::VOID) {
        output << " -> " << convertType(func->returnType);
    }

    output << ":\n";

    // Analyzing function body to collect assigned global variables
    std::set<std::string> assignedGlobals;
    inFunction = true;
    for (const auto& stmt : func->body) {
        collectAssignedVariables(stmt, assignedGlobals);
    }
    for (const auto& param : func->parameters) assignedGlobals.erase(param.second);
    inFunction = false;

    // function body
    indent();

    // global variables
    if (!assignedGlobals.empty()) {
        output << currentIndent << "global ";
        bool first = true;
        for (const auto& var : assignedGlobals) {
            if (!first) output << ", ";
            output << var;
            first = false;
        }
        output << "\n";
    }

    if (func->body.empty()) {
        output << currentIndent << "pass\n";
    } else {
        inFunction = true;
        for (const auto& stmt : func->body) {
            generateStatement(stmt);
        }
        inFunction = false;
    }
    dedent();
    output << "\n";
}

void PythonCodeGen::collectAssignedVariables(const StmtPtr& stmt, std::set<std::string>& assignedVars) {
    if (auto assign = std::dynamic_pointer_cast<Assignment>(stmt)) {
        if (auto id = std::dynamic_pointer_cast<Identifier>(assign->target)) {
            if (globalVariables.count(id->name) > 0) {
                assignedVars.insert(id->name);
            }
        }
        // Recursively collect from value expression
        collectAssignedVariables(assign->value, assignedVars);
    }
    else if (auto exprStmt = std::dynamic_pointer_cast<ExpressionStatement>(stmt)) {
        collectAssignedVariables(exprStmt->expression, assignedVars);
    }
    else if (auto ifStmt = std::dynamic_pointer_cast<If>(stmt)) {
        collectAssignedVariables(ifStmt->condition, assignedVars);
        for (const auto& s : ifStmt->thenBlock) {
            collectAssignedVariables(s, assignedVars);
        }
        for (const auto& elifPair : ifStmt->elifBlocks) {
            collectAssignedVariables(elifPair.first, assignedVars); // Condition
            for (const auto& s : elifPair.second) {
                collectAssignedVariables(s, assignedVars);
            }
        }
        for (const auto& s : ifStmt->elseBlock) {
            collectAssignedVariables(s, assignedVars);
        }
    }
    else if (auto whileStmt = std::dynamic_pointer_cast<While>(stmt)) {
        collectAssignedVariables(whileStmt->condition, assignedVars);
        for (const auto& s : whileStmt->body) {
            collectAssignedVariables(s, assignedVars);
        }
    }
    else if (auto forStmt = std::dynamic_pointer_cast<For>(stmt)) {
        collectAssignedVariables(forStmt->start, assignedVars);
        collectAssignedVariables(forStmt->end, assignedVars);
        if (forStmt->step) {
            collectAssignedVariables(forStmt->step, assignedVars);
        }
        for (const auto& s : forStmt->body) {
            collectAssignedVariables(s, assignedVars);
        }
    }
    else if (auto tryCatch = std::dynamic_pointer_cast<TryCatch>(stmt)) {
        for (const auto& s : tryCatch->tryBlock) {
            collectAssignedVariables(s, assignedVars);
        }
        for (const auto& s : tryCatch->catchBlock) {
            collectAssignedVariables(s, assignedVars);
        }
    }
    // other statement
}

void PythonCodeGen::collectAssignedVariables(const ExprPtr& expr, std::set<std::string>& assignedVars) {
    if (auto assign = std::dynamic_pointer_cast<Assignment>(expr)) {
        if (auto id = std::dynamic_pointer_cast<Identifier>(assign->target)) {
            if (globalVariables.count(id->name) > 0) {
                assignedVars.insert(id->name);
            }
        }
        collectAssignedVariables(assign->value, assignedVars);
    }
    else if (auto binaryOp = std::dynamic_pointer_cast<BinaryOp>(expr)) {
        collectAssignedVariables(binaryOp->left, assignedVars);
        collectAssignedVariables(binaryOp->right, assignedVars);
    }
    else if (auto unaryOp = std::dynamic_pointer_cast<UnaryOp>(expr)) {
        collectAssignedVariables(unaryOp->operand, assignedVars);
    }
    else if (auto funcCall = std::dynamic_pointer_cast<FunctionCall>(expr)) {
        collectAssignedVariables(funcCall->callee, assignedVars);
        for (const auto& arg : funcCall->arguments) {
            collectAssignedVariables(arg, assignedVars);
        }
    }
    else if (auto listAccess = std::dynamic_pointer_cast<ListAccess>(expr)) {
        collectAssignedVariables(listAccess->list, assignedVars);
        collectAssignedVariables(listAccess->index, assignedVars);
    }
    else if (auto memberAccess = std::dynamic_pointer_cast<MemberAccess>(expr)) {
        collectAssignedVariables(memberAccess->object, assignedVars);
    }
    // other expression
}

// assignment statement
void PythonCodeGen::generateAssignment(const std::shared_ptr<Assignment>& assign) {
    output << currentIndent;
    generateExpression(assign->target);
    output << " = ";
    generateExpression(assign->value);
    output << "\n";
}

// expression
void PythonCodeGen::generateExpression(const ExprPtr& expr) {
    if (auto literal = std::dynamic_pointer_cast<Literal>(expr)) {
        if (std::holds_alternative<int>(literal->value)) {
            output << std::get<int>(literal->value);
        }
        else if (std::holds_alternative<float>(literal->value)) {
            output << std::get<float>(literal->value);
        }
        else if (std::holds_alternative<std::string>(literal->value)) {
            const auto& value = std::get<std::string>(literal->value);
            if (mode == Mode::Tests) {
                writePythonString(output, std::string_view(value).substr(1, value.size() - 2), true);
            } else {
                output << value;
            }
        }
        else if (std::holds_alternative<bool>(literal->value)) {
            output << (std::get<bool>(literal->value) ? "True" : "False");
        }
        // list literals
        else if (std::holds_alternative<std::vector<ExprPtr>>(literal->value)) {
            output << "[";
            const auto& elements = std::get<std::vector<ExprPtr>>(literal->value);
            for (size_t i = 0; i < elements.size(); ++i) {
                generateExpression(elements[i]);
                if (i < elements.size() - 1) {
                    output << ", ";
                }
            }
            output << "]";
        }
    }
    else if (auto identifier = std::dynamic_pointer_cast<Identifier>(expr)) {
            if (identifier->name == "Math") {
                output << "_horizon_λ_math";
            }
            else if (identifier->isConstantCollection) {
                output << "_horizon_λ_copy.deepcopy(" << identifier->name << ")";
            }
            else {
                output << identifier->name;
            }
    }
    else if (auto binaryOp = std::dynamic_pointer_cast<BinaryOp>(expr)) {
        generateBinaryOp(binaryOp);
    }
    else if (auto unaryOp = std::dynamic_pointer_cast<UnaryOp>(expr)) {
        generateUnaryOp(unaryOp);
    }
    else if (auto funcCall = std::dynamic_pointer_cast<FunctionCall>(expr)) {
        generateFunctionCall(funcCall);
    }
    else if (auto listAccess = std::dynamic_pointer_cast<ListAccess>(expr)) {
        generateListAccess(listAccess);
    }
    else if (auto memberAccess = std::dynamic_pointer_cast<MemberAccess>(expr)) {
        generateMemberAccess(memberAccess);
    }
    else if (auto assign = std::dynamic_pointer_cast<Assignment>(expr)) {
        generateAssignment(assign);
    }
    else {
        // other expression
    }
}

// binary operation
void PythonCodeGen::generateBinaryOp(const std::shared_ptr<BinaryOp>& binOp) {
    using Operator = BinaryOp::Operator;
    const bool integerOperands = binOp->left->type && binOp->right->type &&
                                 binOp->left->type->kind == Type::Kind::INT &&
                                 binOp->right->type->kind == Type::Kind::INT;
    if (mode == Mode::Tests && integerOperands && (binOp->op == Operator::DIV || binOp->op == Operator::MOD)) {
        output << "_horizon_λ_divmod(";
        generateExpression(binOp->left);
        output << ", ";
        generateExpression(binOp->right);
        output << (binOp->op == Operator::MOD ? ", True)" : ", False)");
        return;
    }
    const bool checkRange = mode == Mode::Tests && integerOperands &&
                            (binOp->op == Operator::ADD || binOp->op == Operator::SUB || binOp->op == Operator::MUL);
    if (checkRange) output << "_horizon_λ_checked_int";
    output << "(";
    generateExpression(binOp->left);
    const auto opStr = binOp->op == Operator::DIV && integerOperands ? "//" : binaryOperatorToString(binOp->op);
    output << " " << opStr << " ";
    generateExpression(binOp->right);
    output << ")";
}


std::string PythonCodeGen::binaryOperatorToString(BinaryOp::Operator op) {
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
        case BinaryOp::Operator::AND: return "and";
        case BinaryOp::Operator::OR:  return "or";
        default: return "?";
    }
}

// unary operation
void PythonCodeGen::generateUnaryOp(const std::shared_ptr<UnaryOp>& unaryOp) {
    const bool checkRange = mode == Mode::Tests && unaryOp->op == UnaryOp::Operator::MINUS &&
                            unaryOp->type->kind == Type::Kind::INT;
    if (checkRange) output << "_horizon_λ_checked_int(";
    output << unaryOperatorToString(unaryOp->op);
    generateExpression(unaryOp->operand);
    if (checkRange) output << ")";
}

std::string PythonCodeGen::unaryOperatorToString(UnaryOp::Operator op) {
    switch (op) {
        case UnaryOp::Operator::NOT: return "not ";
        case UnaryOp::Operator::MINUS: return "-";
        default: return "?";
    }
}

// function call
void PythonCodeGen::generateFunctionCall(const std::shared_ptr<FunctionCall>& call) {
    if (auto memberAccess = std::dynamic_pointer_cast<MemberAccess>(call->callee)) {
        // Handle method calls on objects
        std::string methodName = memberAccess->memberName;

        if (methodName == "length") {
            // len(obj)
            output << "_horizon_λ_builtins.len(";
            generateExpression(memberAccess->object);
            output << ")";
        }
        else if (methodName == "substring") {
            // obj[start:end]
            generateExpression(memberAccess->object);
            output << "[";
            generateExpression(call->arguments[0]); // start
            output << ":";
            generateExpression(call->arguments[1]); // end
            output << "]";
        }
        else if (methodName == "sub" && mode == Mode::Tests) {
            output << "_horizon_λ_sub(";
            generateExpression(memberAccess->object);
            for (const auto& argument : call->arguments) {
                output << ", ";
                generateExpression(argument);
            }
            output << ")";
        }
        else if (methodName == "concat") {
            // obj + arg0
            generateExpression(memberAccess->object);
            output << " + ";
            generateExpression(call->arguments[0]);
        } else if (methodName == "power" && call->arguments.size() == 1) {
            // obj.power(n) -> obj ** n
                output << "(";
                generateExpression(memberAccess->object);  // Base value
                output << " ** ";
                generateExpression(call->arguments[0]);  // Exponent
                output << ")";
        } // New method implementations
        else if (methodName == "fact" && call->arguments.empty()) {
            // a.fact() -> math.factorial(a)
            output << (mode == Mode::Tests ? "_horizon_λ_factorial(" : "_horizon_λ_math.factorial(");
            generateExpression(memberAccess->object);
            output << ")";
        }
        else if (methodName == "isEven" && call->arguments.empty()) {
            // a.isEven() -> (a % 2 == 0)
            output << "(";
            generateExpression(memberAccess->object);
            output << " % 2 == 0)";
        }
        else if (methodName == "toBinary" && call->arguments.empty()) {
            output << "_horizon_λ_builtins.bin(";
            generateExpression(memberAccess->object);
            output << ")[2:]";
        } else if (methodName == "sqrt" || methodName == "power") {
            // math.sqrt(x) or math.pow(x, y)
            output << "_horizon_λ_math.";
            if (methodName == "sqrt") {
                output << "sqrt(";
            } else {
                output << "pow(";
            }
            for (size_t i = 0; i < call->arguments.size(); ++i) {
                generateExpression(call->arguments[i]);
                if (i < call->arguments.size() - 1) {
                    output << ", ";
                }
            }
            output << ")";
        }
        else if (methodName == "round") {
            // round(x)
            output << "_horizon_λ_builtins.round(";
            generateExpression(call->arguments[0]);
            output << ")";
        }
        else if (methodName == "abs") {
            // abs(x)
            const bool checkRange = mode == Mode::Tests && call->type->kind == Type::Kind::INT;
            if (checkRange) output << "_horizon_λ_checked_int(";
            output << "_horizon_λ_builtins.abs(";
            generateExpression(call->arguments[0]);
            output << ")";
            if (checkRange) output << ")";
        }
        else {

            auto it = builtinFunctions.find(methodName);
            if (it != builtinFunctions.end()) {
                if (methodName == "append") {
                    // obj.append(arg0)
                    generateExpression(memberAccess->object);
                    output << ".append(";
                    generateExpression(call->arguments[0]);
                    output << ")";
                }
                else if (methodName == "prepend") {
                    // obj.insert(0, arg0)
                    generateExpression(memberAccess->object);
                    output << ".insert(0, ";
                    generateExpression(call->arguments[0]);
                    output << ")";
                }
                else if (methodName == "remove") {
                    // obj.pop(arg0)
                    generateExpression(memberAccess->object);
                    output << ".pop(";
                    generateExpression(call->arguments[0]);
                    output << ")";
                }
                else if (methodName == "empty") {
                    // obj.clear()
                    generateExpression(memberAccess->object);
                    output << ".clear()";
                }
                else {
                    // Other built-in methods
                    generateExpression(memberAccess->object);
                    output << ".";
                    output << it->second << "(";
                    for (size_t i = 0; i < call->arguments.size(); ++i) {
                        generateExpression(call->arguments[i]);
                        if (i < call->arguments.size() - 1) {
                            output << ", ";
                        }
                    }
                    output << ")";
                }
            }
            else {
                // Unknown method
                generateExpression(memberAccess->object);
                output << ".";
                output << methodName << "(";
                for (size_t i = 0; i < call->arguments.size(); ++i) {
                    generateExpression(call->arguments[i]);
                    if (i < call->arguments.size() - 1) {
                        output << ", ";
                    }
                }
                output << ")";
            }
        }
    }
    else if (auto identifier = std::dynamic_pointer_cast<Identifier>(call->callee)) {
        std::string functionName = identifier->name;

        auto it = builtinFunctions.find(functionName);
        if (functionName == "INT" || functionName == "FLOAT" || functionName == "STR" || functionName == "input") {
            const bool checkRange = mode == Mode::Tests && functionName == "INT";
            if (checkRange) output << "_horizon_λ_checked_int(";
            output << "_horizon_λ_builtins." << it->second << "(";
            for (size_t i = 0; i < call->arguments.size(); ++i) {
                generateExpression(call->arguments[i]);
                if (i < call->arguments.size() - 1) {
                    output << ", ";
                }
            }
            output << ")";
            if (checkRange) output << ")";
        }
        else {
            // Regular function call
            output << functionName << "(";
            for (size_t i = 0; i < call->arguments.size(); ++i) {
                generateExpression(call->arguments[i]);
                if (i < call->arguments.size() - 1) {
                    output << ", ";
                }
            }
            output << ")";
        }
    }
    else {
        // Other cases
        generateExpression(call->callee);
        output << "(";
        for (size_t i = 0; i < call->arguments.size(); ++i) {
            generateExpression(call->arguments[i]);
            if (i < call->arguments.size() - 1) {
                output << ", ";
            }
        }
        output << ")";
    }
}

// list access
void PythonCodeGen::generateListAccess(const std::shared_ptr<ListAccess>& listAccess) {
    generateExpression(listAccess->list);
    output << "[";
    generateExpression(listAccess->index);
    output << "]";
}

// member access
void PythonCodeGen::generateMemberAccess(const std::shared_ptr<MemberAccess>& memberAccess) {
    generateExpression(memberAccess->object);
    output << "." << memberAccess->memberName;
}

// try-catch block
void PythonCodeGen::generateTryCatch(const std::shared_ptr<TryCatch>& tryCatch) {
    output << currentIndent << "try:\n";
    generateBlock(tryCatch->tryBlock);
    output << currentIndent << "except _horizon_λ_builtins.Exception as " << tryCatch->exceptionName << ":\n";
    generateBlock(tryCatch->catchBlock);
}

void PythonCodeGen::generateForLoop(const std::shared_ptr<For>& forLoop) {
    output << currentIndent << "for " << forLoop->iterator << " in _horizon_λ_range(";
    generateExpression(forLoop->start);
    output << ", ";
    generateExpression(forLoop->end);
    if (forLoop->step) {
        output << ", ";
        generateExpression(forLoop->step);
    }

    output << "):\n";
    generateBlock(forLoop->body);
}

// Generate while loop
void PythonCodeGen::generateWhileLoop(const std::shared_ptr<While>& whileLoop) {
    output << currentIndent << "while ";
    generateExpression(whileLoop->condition);
    output << ":\n";
    generateBlock(whileLoop->body);
}

void PythonCodeGen::generateIfStatement(const std::shared_ptr<If>& ifStmt) {
    output << currentIndent << "if ";
    generateExpression(ifStmt->condition);
    output << ":\n";
    generateBlock(ifStmt->thenBlock);

    // Handle elif blocks
    for (const auto& elifPair : ifStmt->elifBlocks) {
        output << currentIndent << "elif ";
        generateExpression(elifPair.first);  // elif condition
        output << ":\n";
        generateBlock(elifPair.second);
    }

    // Handle else block
    if (!ifStmt->elseBlock.empty()) {
        output << currentIndent << "else:\n";
        generateBlock(ifStmt->elseBlock);
    }
}

void PythonCodeGen::generateReturnStatement(const std::shared_ptr<Return>& returnStmt) {
    output << currentIndent << "return";
    if (returnStmt->value) {
        output << " ";
        if (returnStmt->returnsFloat) output << "_horizon_λ_builtins.float(";
        generateExpression(returnStmt->value);
        if (returnStmt->returnsFloat) output << ")";
    }
    output << "\n";
}

void PythonCodeGen::generatePrint(const std::shared_ptr<Print>& printStmt) {
    output << currentIndent << "_horizon_λ_builtins.print(";
    generateExpression(printStmt->expression);
    output << ")\n";
}

void PythonCodeGen::generateExpressionStatement(const std::shared_ptr<ExpressionStatement>& exprStmt) {
    if (mode == Mode::Tests) {
        if (auto call = std::dynamic_pointer_cast<FunctionCall>(exprStmt->expression);
            call && call->assertionKind != FunctionCall::AssertionKind::None) {
            generateAssertion(*call);
            return;
        }
    }

    if (auto assign = std::dynamic_pointer_cast<Assignment>(exprStmt->expression)) {
        generateAssignment(assign);
    }
    else {
        output << currentIndent;
        generateExpression(exprStmt->expression);
        output << "\n";
    }
}

std::string PythonCodeGen::convertType(const TypePtr& type) {
    if (!type) return "_horizon_λ_Any";

    switch (type->kind) {
        case Type::Kind::INT:
            return "_horizon_λ_builtins.int";
        case Type::Kind::FLOAT:
            return "_horizon_λ_builtins.float";
        case Type::Kind::STRING:
            return "_horizon_λ_builtins.str";
        case Type::Kind::BOOL:
            return "_horizon_λ_builtins.bool";
        case Type::Kind::LIST:
            if (type->elementType) {
                return "_horizon_λ_List[" + convertType(type->elementType) + "]";
            }
            else {
                return "_horizon_λ_List[_horizon_λ_Any]";
            }
        case Type::Kind::VOID:
            return "None";
        default:
            return "_horizon_λ_Any";
    }
}

void PythonCodeGen::writeToFile(const std::string& filename, const std::string& code) {
    std::ofstream file(filename);
    if (file.is_open()) {
        file << code;
        file.close();
    }
    else {
        throw std::runtime_error("Unable to open file: " + filename);
    }
}
