
# Horizon Lang

Horizon Lang is a custom programming language designed as a learning project to understand the fundamentals of compiler design, including lexing, parsing, semantic analysis, and code generation. The language supports high-level constructs, static typing, and a simplified syntax that allows for expressive programming. It is Turing complete, meaning it can theoretically solve any computational problem or build large-scale applications, demonstrating the power and versatility of its design. It can compile to both Python and C++.

This repository provides all the necessary components to build, extend, and experiment with a custom programming language.

---

## Features

- **Static typing**: Supports `int`, `float`, `string`, `bool`, `list`, and `void` types.
- **Control structures**: Includes `if`, `else`, `elseif`, `while`, and `for` statements.
- **Functions**: Define reusable functions with `fx` keyword.
- **Error handling**: Supports `try`-`catch` blocks for exception management.
- **Built-in I/O**: Use `print` and `input` for standard input/output operations.
- **Custom operators**: Logical (`and`, `or`, `not`), comparison (`==`, `!=`, `<`, `>`), and arithmetic (`+`, `-`, `*`, `/`, `%`) operators.
- **List operations**: Allows access, modification, and built-in methods for lists.
- **Multiple backends**: Compile to Python or C++ for flexibility and platform independence.

---

## Grammar

The full grammar for Horizon Lang can be found in the [GRAMMARS.md](./GRAMMARS.md) file. It includes detailed syntax definitions and simple basic example codes for statements, expressions, and type systems.

---

## Examples

Examples of Horizon Lang programs are available in the [examples](./examples) folder. These examples demonstrate:

- Variable declarations
- Control flow statements
- Function definitions and calls
- List and String manipulations
- Built-in functions and methods
- Error handling with `try`-`catch`

**Example `hello.hl`:**

```horizon
fx hello ( string name ) {
    print("Hello, " + name + " !");
}

string name = input("Enter your name: ");
hello(name);
```

---

## Getting Started

### Prerequisites

#### Common Requirements

- **C++ compiler**: Use a compiler with C++20 support, such as GCC or Clang.
- **Python 3**: Required for Python code compilation and execution.
- **CMake 3.28.3 or later**: Required to build HorizonLang.
- **Git**: To clone the repository.

#### If you are using Windows

- **Windows Subsystem for Linux (WSL)**: Recommended for running Unix-like commands and environments on Windows.
   - **Installation Guide**: [Install WSL](https://docs.microsoft.com/en-us/windows/wsl/install)

> **⚠️ Important:**  
> Commands such as `cmake ..` and `make` **do not work** in native Windows Command Prompt or PowerShell. To execute these commands on Windows, you must use a Unix-like terminal provided by **WSL**.

---

### Additional Instructions for Windows Users

To ensure a smooth setup and build process on Windows, follow the detailed steps below:

#### 1. Install Windows Subsystem for Linux (WSL)

WSL allows you to run a Linux environment directly on Windows, which is essential for executing Unix-like commands such as `cmake` and `make`. Follow these steps to install WSL:

1. **Open PowerShell as Administrator**:
   - Press `Win + X` and select **Windows PowerShell (Admin)**.

2. **Enable WSL**:
    ```powershell
    wsl --install
    ```
   - This command installs the latest WSL version along with the default Linux distribution (usually Ubuntu).

3. **Restart Your Computer**:
   - After installation, you may be prompted to restart your machine.

4. **Set Up Your Linux Distribution**:
   - Upon restarting, launch the installed Linux distribution from the Start menu.
   - Follow the on-screen instructions to create a Unix username and password.

> **Alternative Installation Guide**: If you encounter issues, refer to the [official WSL installation guide](https://docs.microsoft.com/en-us/windows/wsl/install).

#### 2. Install Required Tools Within WSL (or in your Linux System if they are not already installed.)

Once WSL is set up, you'll need to install the necessary development tools inside the Linux environment:

1. **Update Package Lists**:
    ```bash
    sudo apt update
    ```

2. **Install Git, CMake, and a C++ Compiler**:
    ```bash
    sudo apt install git cmake build-essential
    ```

3. **Install Python 3**:
    ```bash
    sudo apt install python3
    ```

4.  **Verify Installations**:
       ```bash
       git --version
       cmake --version
       g++ --version
       python3 --version
       ```

---

### Building the HorizonLang Compiler

> **Note for Windows Users:**  
> If you are on Windows, ensure you are executing the following commands within the **WSL** terminal.

1. **Clone the repository and navigate to its directory:**

    ```bash
    git clone https://github.com/itssodope01/HorizonLang.git
    cd HorizonLang
    ```

2. **Build the project using `cmake`:**

    ```bash
    cmake -S . -B build
    cmake --build build
    ```

---

## Running Horizon Lang Programs

### Steps to Compile and Run

> **Note:**  
> Ensure you are in the **WSL** terminal if you are on Windows.

1. **Create a `.hl` File**

   Create a `.hl` file with your HorizonLang code, or use examples from the `examples` folder.
   
   From the repository root, enter the build directory and list the examples:
    ```bash
    cd build
    ls ../examples
    ```

3. **Run the Compiler**

   Run the compiler with your file as an argument (ensure you are in the `build` directory):

    ```bash
    ./HorizonLang ../examples/Hello.hl
    ```

4. **Choose Your Target Compiler**

   When prompted, select your target compiler:
   - `1` for Python
   - `2` for C++

   Pass `--target python` or `--target cpp` to select a backend without a prompt. Omit
   the filename to enter ordinary source interactively, ending with a line containing `END`.

5. **Execute the Generated Code**

   - **Python**: The compiler will transpile and run `output.py`.
   - **C++**: The compiler will transpile `output.cpp`, build it, and execute the resulting binary.

6. **Optional: View the Transpiled Files**

   With interactive target selection, generated files stay in your working directory.
   With an explicit `--target`, HorizonLang cleans up the generated files after execution.

   - **Using the Terminal**:

     While in the `build` directory, use the `cat` command to display the contents of the generated file:

     ```bash
     cat output.py   # For Python
     ```

     ```bash
     cat output.cpp  # For C++
     ```

   - **Using a Code Editor**:

     Navigate to the `build` directory of the project in your code editor (e.g., VS Code, Sublime Text) to browse and inspect the generated `output.py` or `output.cpp` files visually.
     ```bash
     cd .. # Navigate to project root from build directory
     code . # opens the project in VS Code
     ```


---

## Example Workflow

Here’s an example of compiling and running a Horizon Lang program:

1. **Create a program  `Program.hl` in the examples directory:**

    ```bash
    # Assuming you are still in the build directory
    nano ../examples/Program.hl
    ```

2. **Write your program in the `nano` editor or paste the following example code:**

    ```horizon
    fx multiply(int a, int b) {
        int mul = a * b;
        return mul;
    }

    int num1 = INT(input("Enter First number: "));
    int num2 = INT(input("Enter Second number: "));
    int result = multiply(num1,num2);
    
    print("Multiplication result: " + STR(result));
    ```
3. **Save the file**
    To save the file in the `nano` editor:
    1. Press `Ctrl + X`.
    2. Press `Y` to confirm.
    3. Press `Enter` to finalize.

4. **Run the Compiler (make sure you are in the build directory):**

    ```bash
    ./HorizonLang ../examples/Program.hl
    ```

5. **Choose `1` to generate and run Python code. The output for `Program.hl` will be:**

    ```plaintext
    Enter First number: 3
    Enter Second number: 2
    Multiplication result: 6
    ```

---

## HorizonTest

HorizonTest is HorizonLang's built-in test runner for Python and C++. A test file contains
only top-level helper functions and native test declarations. The runner discovers tests
in that single file and runs them in source order.

```horizon
test "Addition works" {
    assertEqual(add(2, 3), 5);
    assertTrue(5 > 2);
    assertFalse(5 < 2);
}

fx add(int left, int right) {
    return left + right;
}
```

| Assertion | Accepted operands |
| --- | --- |
| `assertEqual(actual, expected)` | Two values of the same type, either `int`, `string`, or `bool`. |
| `assertTrue(condition)` | One `bool`, expected to be `true`. |
| `assertFalse(condition)` | One `bool`, expected to be `false`. |

Each operand is evaluated once. In `assertEqual`, the actual operand is evaluated before
the expected operand. Assertions are statements inside tests, including within nested
control-flow blocks. Tests have independent local scopes and can call helpers declared
later in the file. Duplicate test names appear with distinct ordinals.

From the repository root, after the [clean build](#building-the-horizonlang-compiler):

```bash
./build/HorizonLang examples/HorizonTest.hl --test --target python
./build/HorizonLang --test --target cpp examples/HorizonTest.hl
./build/HorizonLang examples/HorizonTestFailure.hl --test --target cpp
```

The intentionally failing example exits with status `1` and prints:

```text
FAIL #1 'Wrong sum' (line 2, column 1): assertEqual: expected 6, actual 5
PASS #2 'Still runs' (line 7, column 1)
Total: 2, Passed: 1, Failed: 1
```

| Exit status | Meaning in test mode |
| --- | --- |
| `0` | A nonempty suite passed. |
| `1` | The suite completed with at least one failed test. |
| `2` | The suite was empty, or there was a usage, source, frontend, generation, compilation, or runner error, including failure to write the report or termination by a signal. |

A failed assertion ends its test immediately, even inside HorizonLang `try`/`catch`.
Later tests still run after failed assertions and catchable runtime exceptions. Diagnostics
use the test declaration's line and column. C++ and Python quote and escape report values,
but some Unicode characters can render differently because C++ does not use Python's
complete Unicode printability data. Runtime exception descriptions can also differ.

Test mode checks integer arithmetic against a signed 32-bit range and traps division
or remainder by zero. An integer division or remainder with mixed signs and a
nonzero remainder raises a catchable error in test mode. Python and C++ round
such quotients differently in ordinary programs, and those conventions are
preserved. Test-mode list access and removal check bounds. Negative indices
count from the end of the list. String replacement with an empty search pattern
raises a catchable error in test mode.

HorizonLang currently targets Linux/POSIX execution, including WSL. Python test
execution requires Python 3.7 or later as `python3` on `PATH` and writes reports as
UTF-8. The C++ runner uses the compiler configured by CMake.
Tests share a single process. HorizonTest has no process isolation, mocking, fixtures,
coverage, or per-test timeouts. Fatal signals, hangs, and process termination cannot
be recovered by the runner.

### Run the CLI regression suite

CMake registers the suite when it finds Python 3 and `BUILD_TESTING` is enabled (the
default). The suite uses Python's standard library and needs both `python3` on `PATH`
and the configured C++20 compiler to exercise the two backends. The ordinary compiler
build can proceed without Python.

```bash
ctest --test-dir build --output-on-failure
python3 tests/horizontest_cli.py ./build/HorizonLang -v
```

---

## Directory Structure

- **`lexer/`**: Handles lexical analysis, breaking the input into tokens.
- **`parser/`**: Parses tokens into an Abstract Syntax Tree (AST).
- **`ast/`**: AST structure and printing.
- **`semantic/`**: Performs semantic analysis, ensuring type and scope correctness.
- **`codegen/`**: Generates code for target backends (Python and C++).
- **`examples/`**: Sample Horizon Lang programs and HorizonTest suites.
- **`tests/`**: CLI integration tests for HorizonTest.
- **`GRAMMARS.md`**: Language grammar documentation.
- **`main.cpp`**: Entry point for the compiler.

---

## Contributing

Contributions are welcome! If you’d like to add features, fix bugs, or improve documentation, please:

1. Fork the repository.
2. Create a feature branch.
3. Submit a pull request.

---

## Acknowledgments

This project was inspired by the desire to explore compiler design and the intricacies of building a custom language. It serves as a stepping stone for anyone interested in programming language theory or implementation.

---

## License

This project is licensed under the MIT License. See the [LICENSE](./LICENSE.md) file for details.
