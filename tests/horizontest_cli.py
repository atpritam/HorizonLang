"""Exercise the built HorizonLang compiler through its Linux/POSIX CLI."""

import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from textwrap import dedent
import unittest


EXAMPLES = Path(__file__).resolve().parents[1] / "examples"
TARGETS = ("python", "cpp")


class HorizonTestCLI(unittest.TestCase):
    compiler: Path

    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="horizontest-regression-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()
        self.cwd = self.root / "caller with spaces"
        self.cwd.mkdir()
        self.artifacts = self.root / "artifacts with spaces"
        self.artifacts.mkdir()
        self.env = {**os.environ, "TMPDIR": str(self.artifacts)}
        # Run consistently even if the calling terminal uses a legacy encoding.
        self.env["PYTHONIOENCODING"] = "utf-8"

    def source(self, content, filename="suite.hl"):
        path = self.cwd / filename
        path.write_text(dedent(content).lstrip("\n"), encoding="utf-8")
        return path

    def cli(self, *args, status, stdin="", cwd=None, env=None):
        result = subprocess.run(
            [str(self.compiler), *map(str, args)],
            cwd=cwd or self.cwd,
            env=env or self.env,
            input=stdin,
            capture_output=True,
            encoding="utf-8",
            errors="replace",
            timeout=30,
        )
        diagnostic = f"{result.args!r}\nstdout:\n{result.stdout}\nstderr:\n{result.stderr}"
        self.assertEqual(result.returncode, status, diagnostic)
        self.assertEqual(list(self.artifacts.iterdir()), [], diagnostic)
        return result

    def run_suite(self, path, target, status):
        return self.cli("--test", path, "--target", target, status=status)

    def compare_reports(self, path, status, expected):
        for target in TARGETS:
            with self.subTest(target=target):
                result = self.run_suite(path, target, status)
                self.assertEqual(result.stderr, "")
                self.assertEqual(result.stdout.splitlines(), expected)

    def test_checked_in_passing_example(self):
        self.compare_reports(EXAMPLES / "HorizonTest.hl", 0, [
            "PASS #1 'Addition works' (line 5, column 1)",
            "PASS #2 'Boolean checks' (line 9, column 1)",
            "PASS #3 'Strings compare by value' (line 15, column 1)",
            "Total: 3, Passed: 3, Failed: 0",
        ])

    def test_checked_in_failing_example(self):
        self.compare_reports(EXAMPLES / "HorizonTestFailure.hl", 1, [
            "FAIL #1 'Wrong sum' (line 2, column 1): assertEqual: expected 6, actual 5",
            "PASS #2 'Still runs' (line 7, column 1)",
            "Total: 2, Passed: 1, Failed: 1",
        ])

    def test_later_helper_scopes_duplicate_names_and_empty_body(self):
        path = self.source("""
            test "same name" { const int value = 7; assertEqual(value, helper()); }
            test "same name" { int value = 1; value = 2; assertEqual(value, 2); }
            test "empty" {}
            fx helper() { return 7; }
        """)
        self.compare_reports(path, 0, [
            "PASS #1 'same name' (line 1, column 1)",
            "PASS #2 'same name' (line 2, column 1)",
            "PASS #3 'empty' (line 3, column 1)",
            "Total: 3, Passed: 3, Failed: 0",
        ])

    def test_failure_continuation_and_runtime_exception(self):
        path = self.source("""
            test "equality" { assertEqual("left", "right"); print("must not execute"); }
            test "cannot catch" {
                try { assertTrue(false); } catch (error) { print("must not swallow"); }
            }
            test "runtime exception" { assertEqual(1 / 0, 0); }
            test "false check" { assertFalse(true); }
            test "still runs" { assertTrue(true); }
        """)
        for target in TARGETS:
            with self.subTest(target=target):
                result = self.run_suite(path, target, 1)
                self.assertEqual(result.stderr, "")
                lines = result.stdout.splitlines()
                self.assertEqual(len(lines), 6, result.stdout)
                self.assertEqual(lines[:2], [
                    "FAIL #1 'equality' (line 1, column 1): assertEqual: expected 'right', actual 'left'",
                    "FAIL #2 'cannot catch' (line 2, column 1): assertTrue: expected true, actual false",
                ])
                self.assertRegex(lines[2], r"^FAIL #3 'runtime exception' \(line 5, column 1\): .+")
                self.assertEqual(lines[3:], [
                    "FAIL #4 'false check' (line 6, column 1): assertFalse: expected false, actual true",
                    "PASS #5 'still runs' (line 7, column 1)",
                    "Total: 5, Passed: 1, Failed: 4",
                ])

    def test_strings_compare_by_value_and_escape_in_reports(self):
        name = "quote's \\ tab\t — λ"
        path = self.source(
            'test "string value" {\n'
            '    string word = "same";\n'
            '    assertEqual("same", "same");\n'
            '    assertEqual(word, "same");\n'
            '    assertEqual(word, wordFromHelper());\n'
            '}\n'
            f'test "{name}" {{ assertEqual("line\\n\\x00", "quoted\\x22\\\\"); }}\n'
            'fx wordFromHelper() { return "same"; }\n'
        )
        expected, actual = 'quoted"\\', "line\n\x00"
        self.compare_reports(path, 1, [
            "PASS #1 'string value' (line 1, column 1)",
            f"FAIL #2 {name!r} (line 7, column 1): assertEqual: expected {expected!r}, actual {actual!r}",
            "Total: 2, Passed: 1, Failed: 1",
        ])

    def test_evaluation_order_and_generated_name_collisions(self):
        path = self.source("""
            fx main() { return 3; }
            fx hl_main() { return 4; }
            fx safe_divide(int a, int b) { return a + b; }
            fx _horizon_check() { return 3; }
            fx horizonTest1() { return 7; }
            fx Exception() {}
            fx repr() {}
            fx actual() { print("actual"); return _horizon_check(); }
            fx expected() { print("expected"); return main(); }
            fx condition() { print("condition"); return true; }
            test "sequenced" {
                int horizonActual = 4;
                assertEqual(actual(), expected());
                assertTrue(condition());
                assertEqual(horizonActual, hl_main());
                assertEqual(4 / 2, 2);
                assertEqual(safe_divide(4, 2), 6);
                assertEqual(horizonTest1(), 7);
            }
        """)
        self.compare_reports(path, 0, [
            "actual", "expected", "condition", "PASS #1 'sequenced' (line 11, column 1)",
            "Total: 1, Passed: 1, Failed: 0",
        ])

    def test_empty_suite(self):
        self.compare_reports(self.source("fx helper() {}\n"), 2, [
            "Total: 0, Passed: 0, Failed: 0",
        ])

    def test_math_power_cannot_be_used_as_integer_assertion_operand(self):
        for expression in ("Math.power(2, -1), 0", "Math.power(2, 3), 8",
                           "Math.power(2, -1), Math.power(3, -1)"):
            path = self.source(f'test "Power calculation" {{ assertEqual({expression}); }}')
            for target in TARGETS:
                with self.subTest(expression=expression, target=target):
                    result = self.run_suite(path, target, 2)
                    self.assertIn("Semantic analysis failed", result.stderr)
                    self.assertIn("requires two operands of the same type (int, string or bool)", result.stderr)
                    self.assertEqual(result.stdout, "")

    def test_bare_function_identifiers_are_rejected_in_value_expressions(self):
        for helpers in (
            "fx first() { return later + 1; } fx later() { return 1; }",
            "fx later() { return 1; } fx first() { return later + 1; }",
        ):
            path = self.source(helpers + '\ntest "never launched" {}')
            for target in TARGETS:
                with self.subTest(helpers=helpers, target=target):
                    result = self.run_suite(path, target, 2)
                    self.assertIn("Function 'later' cannot be used as a value", result.stderr)
                    self.assertEqual(result.stdout, "")

    def test_expression_temporaries_do_not_shadow_source_bindings(self):
        path = self.source("""
            test "Uppercase conversion" {
                string temp = "hello";
                assertEqual(temp.toUpper(), "HELLO");
            }
            test "String replacement" {
                string oldVal = "l";
                string newVal = "x";
                string temp = "HELLO";
                assertEqual(temp.toLower().sub(oldVal, newVal), "hexxo");
            }
            test "Numeric conversion and input" {
                int n = 3;
                string tempInput = "Prompt ";
                assertEqual(STR(n.toBinary()), "11");
                assertEqual(input(tempInput), "reply");
            }
        """)
        for target in TARGETS:
            with self.subTest(target=target):
                result = self.cli("--test", path, "--target", target, stdin="reply\n", status=0)
                self.assertEqual(result.stderr, "")
                self.assertEqual(result.stdout.splitlines(), [
                    "PASS #1 'Uppercase conversion' (line 1, column 1)",
                    "PASS #2 'String replacement' (line 5, column 1)",
                    "Prompt PASS #3 'Numeric conversion and input' (line 11, column 1)",
                    "Total: 3, Passed: 3, Failed: 0",
                ])

    def test_integer_and_boolean_builtin_assertion_values(self):
        path = self.source("""
            test "builtins" {
                string text = "four";
                list<bool> flags = [true, false];
                int base = 2;
                assertEqual(text.length(), 4);
                assertEqual(flags.length(), 2);
                assertTrue(flags[0]);
                assertEqual(flags[1], false);
                assertEqual(Math.round(3.7), 4);
                assertEqual(base.power(3), 8);
                assertTrue(Math.power(2, -1) > 0.0);
            }
            test "fractional member power" {
                int base = 2;
                assertEqual(base.power(-1), 0);
            }
            test "two fractional values" {
                int base = 2;
                assertEqual(base.power(-1), base.power(-1));
            }
            test "still runs" {}
        """)
        for target in TARGETS:
            with self.subTest(target=target):
                result = self.run_suite(path, target, 1)
                self.assertEqual(result.stderr, "")
                lines = result.stdout.splitlines()
                self.assertEqual(len(lines), 5, result.stdout)
                self.assertEqual(lines[0], "PASS #1 'builtins' (line 1, column 1)")
                self.assertTrue(lines[1].startswith("FAIL #2 'fractional member power' (line 13, column 1): "))
                self.assertTrue(lines[2].startswith("FAIL #3 'two fractional values' (line 17, column 1): "))
                self.assertEqual(lines[3:], [
                    "PASS #4 'still runs' (line 21, column 1)",
                    "Total: 4, Passed: 2, Failed: 2",
                ])

    def test_substring_receiver_and_bounds_are_evaluated_once_in_order(self):
        path = self.source("""
            fx text() { print("text"); return "abc"; }
            fx start() { print("start"); return 0; }
            fx finish() { print("finish"); return 2; }
            test "substring" { assertEqual(text().substring(start(), finish()), "ab"); }
        """)
        self.compare_reports(path, 0, [
            "text", "start", "finish",
            "PASS #1 'substring' (line 4, column 1)",
            "Total: 1, Passed: 1, Failed: 0",
        ])

    def test_ordinary_math_power_float_and_explicit_conversion(self):
        path = self.source("""
            float result = Math.power(2, -1);
            int converted = INT(Math.power(2, 3));
            if (result == 0.5 and converted == 8) { print("power OK"); }
        """)
        int_assignment = self.source("int result = Math.power(2, 3);", "integer-power.hl")
        for target in TARGETS:
            with self.subTest(target=target):
                self.assertIn("power OK", self.cli(path, "--target", target, status=0).stdout)
                result = self.cli(int_assignment, "--target", target, status=1)
                self.assertIn("Type mismatch in variable initialization: result", result.stderr)

    def test_frontend_errors(self):
        cases = [
            ('test "bad" { assertEqual(1); }', "expects exactly two arguments"),
            ('test "bad" { assertTrue(); }', "expects exactly one argument"),
            ('test "bad" { assertFalse(true, false); }', "expects exactly one argument"),
            ('test "bad" { assertEqual(1.5, 1.5); }', "same type"),
            ('test "bad" { assertEqual(1, true); }', "same type"),
            ('test "bad" { assertTrue(1); }', "requires a bool argument"),
            ('test "bad" { assertFalse("false"); }', "requires a bool argument"),
            ('test "bad" { bool result = assertTrue(true); }', "can only be used as a statement"),
            ('test "bad" { if (true) { test "nested" {} } }', "only allowed at the top level"),
            ('test "bad" { if (true) { return; } }', "Return statements are not allowed"),
            ('int global = 1; test "bad" {}', "only top-level helper functions"),
            ('print("bad"); test "bad" {}', "only top-level helper functions"),
            ('test "bad" {} #', "Unexpected character"),
            ('test "bad" {} /@ unclosed', "Unterminated multiline comment"),
            ('test "unclosed', "Unterminated string"),
            ('test "bad" { assertTrue(true);', "Expect '}'"),
            ('test "bad" { assertEqual(input(), ""); }', "Input function expects exactly one argument"),
        ]
        for source, message in cases:
            for target in TARGETS:
                with self.subTest(source=source, target=target):
                    result = self.run_suite(self.source(source), target, 2)
                    self.assertIn(message, result.stderr)
                    self.assertEqual(result.stdout, "")

    def test_initialization_and_constant_mutations_are_rejected(self):
        cases = [
            ("int n = n; assertEqual(n, n);", "used before initialization"),
            ("int n; assertEqual(n, 0);", "used before initialization"),
            ("int n; n = n + 1;", "used before initialization"),
            ("int n; if (false) { n = 1; } assertEqual(n, 1);", "used before initialization"),
            ("const list<int> items = [1]; items[0] = 2;", "Cannot mutate constant collection: items"),
            ("const list<list<int>> items = [[1]]; items[0][0] = 2;", "Cannot mutate constant collection: items"),
            ("const list<list<int>> items = [[1]]; items[0].append(2);", "Cannot mutate constant collection: items"),
        ]
        for member in ("append(2)", "prepend(2)", "remove(0)", "empty()"):
            cases.append((f"const list<int> items = [1]; items.{member};", "Cannot mutate constant collection: items"))
        for body, diagnostic in cases:
            path = self.source(f'test "invalid" {{ {body} }}')
            for target in TARGETS:
                with self.subTest(body=body, target=target):
                    result = self.run_suite(path, target, 2)
                    self.assertIn(diagnostic, result.stderr)
                    self.assertEqual(result.stdout, "")

    def test_constant_collections_do_not_leak_mutable_aliases(self):
        path = self.source("""
            fx mutate(list<int> values) { values[0] = 9; }
            test "constant snapshot" {
                list<list<int>> source = [[1]];
                const list<list<int>> items = source;
                source[0][0] = 2;
                list<int> copy = items[0];
                copy[0] = 3;
                mutate(items[0]);
                assertEqual(items[0][0], 1);
            }
        """)
        self.compare_reports(path, 0, [
            "PASS #1 'constant snapshot' (line 2, column 1)",
            "Total: 1, Passed: 1, Failed: 0",
        ])

    def test_loop_and_catch_cannot_shadow_outer_bindings(self):
        for body, diagnostic in (
            ("const int i = 7; for (i, 0, 1) { i = 2; } assertEqual(i, 7);",
             "Loop iterator 'i' shadows an existing binding"),
            ("const int e = 7; try { assertEqual(1 / 0, 0); } catch (e) {} assertEqual(e, 7);",
             "Catch variable 'e' shadows an existing binding"),
            ("for (i, i, 1) {}", "Undefined variable: i"),
        ):
            path = self.source(f'test "scope" {{ {body} }}')
            for target in TARGETS:
                with self.subTest(body=body, target=target):
                    result = self.run_suite(path, target, 2)
                    self.assertIn(diagnostic, result.stderr)
                    self.assertEqual(result.stdout, "")

    def test_helpers_return_from_conditional_branches(self):
        path = self.source("""
            fx value(int n) {
                if (n > 0) { return 1; }
                elseif (n == 0) { return 0; }
                else { return -1; }
            }
            test "branches" {
                assertEqual(value(2), 1);
                assertEqual(value(0), 0);
                assertEqual(value(-2), -1);
            }
        """)
        self.compare_reports(path, 0, [
            "PASS #1 'branches' (line 6, column 1)",
            "Total: 1, Passed: 1, Failed: 0",
        ])

    def test_value_helpers_must_return_on_every_path(self):
        cases = [
            ("if (condition) { return 1; }", "can reach its end without returning a value"),
            ("while (condition) { return 1; }", "can reach its end without returning a value"),
            ("if (condition) { return 1; } else { return; }", "Return type mismatch"),
        ]
        for body, diagnostic in cases:
            path = self.source(f'fx partial(bool condition) {{ {body} }} test "partial" {{ assertEqual(partial(false), 1); }}')
            for target in TARGETS:
                with self.subTest(body=body, target=target):
                    result = self.run_suite(path, target, 2)
                    self.assertIn(diagnostic, result.stderr)
                    self.assertEqual(result.stdout, "")

    def test_helper_results_have_concrete_value_types(self):
        cases = [
            ('fx noValue() {} test "void" { assertTrue(noValue() == noValue()); }',
             "Comparison operators require values"),
            ('fx unknown() { return []; } test "list" { assertEqual(unknown().length(), 0); }',
             "returns a list with an unknown element type"),
            ('fx mixed() { list<int> items = [1, "text", 1 + 1]; } test "mixed" { mixed(); }',
             "List literals in test mode must have compatible element types"),
        ]
        for source, diagnostic in cases:
            path = self.source(source)
            for target in TARGETS:
                with self.subTest(source=source, target=target):
                    result = self.run_suite(path, target, 2)
                    self.assertIn(diagnostic, result.stderr)
                    self.assertEqual(result.stdout, "")

    def test_arithmetic_and_index_errors_are_recoverable(self):
        path = self.source("""
            test "modulo by zero" { assertEqual(1 % 0, 0); }
            test "integer division by zero" { assertEqual(1 / 0, 0); }
            test "division overflow" { assertEqual((-2147483647 - 1) / -1, 0); }
            test "floating division by zero" { assertTrue(1.0 / 0.0 > 0.0); }
            test "index read" { list<int> items = []; assertEqual(items[0], 0); }
            test "index write" { list<int> items = [1]; items[4] = 2; }
            test "remove index" { list<int> items = [1]; items.remove(4); }
            test "can catch arithmetic" { try { assertEqual(1 % 0, 0); } catch (e) { assertTrue(true); } }
            test "still runs" { assertTrue(true); }
        """)
        for target in TARGETS:
            with self.subTest(target=target):
                result = self.run_suite(path, target, 1)
                self.assertEqual(result.stderr, "")
                lines = result.stdout.splitlines()
                self.assertEqual(len(lines), 10, result.stdout)
                for ordinal in range(1, 8):
                    self.assertTrue(lines[ordinal - 1].startswith(f"FAIL #{ordinal} "), result.stdout)
                self.assertEqual(lines[7:], [
                    "PASS #8 'can catch arithmetic' (line 8, column 1)",
                    "PASS #9 'still runs' (line 9, column 1)",
                    "Total: 9, Passed: 2, Failed: 7",
                ])

    def test_empty_replacement_pattern_is_recoverable(self):
        path = self.source("""
            test "empty pattern" { string text = "ab"; assertEqual(text.sub("", ""), "ab"); }
            test "later" {}
        """)
        for target in TARGETS:
            with self.subTest(target=target):
                result = self.run_suite(path, target, 1)
                self.assertEqual(result.stderr, "")
                lines = result.stdout.splitlines()
                self.assertEqual(len(lines), 3, result.stdout)
                self.assertTrue(lines[0].startswith("FAIL #1 'empty pattern' (line 1, column 1): "))
                self.assertIn("Empty replacement pattern in test mode", lines[0])
                self.assertEqual(lines[1:], [
                    "PASS #2 'later' (line 2, column 1)",
                    "Total: 2, Passed: 1, Failed: 1",
                ])

    def test_portable_division_and_indexing_in_test_mode(self):
        path = self.source("""
            test "portable operations" {
                list<int> items = [1, 2];
                items[-1] = 3;
                assertEqual(items[-1], 3);
                assertTrue(5.0 / 2.0 > 2.0);
                assertEqual(-4 / 2, -2);
                assertEqual(-4 % 2, 0);
                assertEqual(-3 / -2, 1);
                assertEqual(-3 % -2, -1);
            }
            test "ambiguous division" { assertEqual(-3 / 2, -1); }
            test "ambiguous remainder" { assertEqual(-3 % 2, -1); }
            test "later" {}
        """)
        for target in TARGETS:
            with self.subTest(target=target):
                result = self.run_suite(path, target, 1)
                lines = result.stdout.splitlines()
                self.assertEqual(result.stderr, "")
                self.assertEqual(len(lines), 5, result.stdout)
                self.assertEqual(lines[0], "PASS #1 'portable operations' (line 1, column 1)")
                for ordinal in (2, 3):
                    self.assertTrue(lines[ordinal - 1].startswith(f"FAIL #{ordinal} "), result.stdout)
                    self.assertIn("mixed signs and a nonzero remainder", lines[ordinal - 1])
                self.assertEqual(lines[3:], [
                    "PASS #4 'later' (line 13, column 1)",
                    "Total: 4, Passed: 2, Failed: 2",
                ])

    def test_integer_overflow_does_not_turn_into_a_pass(self):
        expressions = (
            "2147483647 + 1", "(-2147483647 - 1) - 1", "2147483647 * 2",
            "-(-2147483647 - 1)", "Math.abs(-2147483647 - 1)", "INT(2147483648.0)", "n.fact()",
        )
        cases = [f'test "overflow" {{ int n = 13; int value = {expression}; assertEqual(value, value); }}'
                 for expression in expressions]
        path = self.source("\n".join([*cases, 'test "later" {}']))
        for target in TARGETS:
            with self.subTest(target=target):
                result = self.run_suite(path, target, 1)
                self.assertEqual(result.stderr, "")
                lines = result.stdout.splitlines()
                self.assertEqual(len(lines), 9, result.stdout)
                for ordinal in range(1, 8):
                    self.assertTrue(lines[ordinal - 1].startswith(f"FAIL #{ordinal} "), result.stdout)
                self.assertEqual(lines[7:], [
                    "PASS #8 'later' (line 8, column 1)",
                    "Total: 8, Passed: 1, Failed: 7",
                ])

    def test_loop_bounds_evaluate_once_and_iteration_does_not_overflow(self):
        path = self.source("""
            fx start() { print("start"); return 2147483646; }
            fx finish() { print("finish"); return 2147483647; }
            test "range" {
                int visits = 0;
                for (i, start(), finish(), 2) {
                    visits = visits + 1;
                    assertEqual(visits, 1);
                    assertEqual(i, 2147483646);
                }
                assertEqual(visits, 1);
            }
        """)
        self.compare_reports(path, 0, [
            "start", "finish", "PASS #1 'range' (line 3, column 1)",
            "Total: 1, Passed: 1, Failed: 0",
        ])

    def test_target_intrinsics_survive_source_names(self):
        path = self.source("""
            fx len(string text) { return 99; }
            fx std() { return 7; }
            fx math() { return 5; }
            fx range() { return 6; }
            test "private intrinsics" {
                string text = "abc";
                assertEqual(text.length(), 3);
                assertEqual(len(text), 99);
                assertEqual(std(), 7);
                assertEqual(math(), 5);
                assertEqual(range(), 6);
                assertTrue(Math.sqrt(4) == 2.0);
                for (i, 0, 1) { assertEqual(i, 0); }
            }
        """)
        self.compare_reports(path, 0, [
            "PASS #1 'private intrinsics' (line 5, column 1)",
            "Total: 1, Passed: 1, Failed: 0",
        ])

    def test_unicode_reports_ignore_incompatible_python_encoding(self):
        for body, status in (("assertTrue(true);", 0), ("assertTrue(false);", 1)):
            path = self.source(f'test "λ" {{ {body} }}')
            for target in TARGETS:
                with self.subTest(target=target, status=status):
                    result = self.cli("--test", path, "--target", target, status=status,
                                      env={**self.env, "PYTHONIOENCODING": "ascii"})
                    self.assertEqual(result.stderr, "")
                    self.assertIn("'λ' (line 1, column 1)", result.stdout)
                    self.assertIn(f"Total: 1, Passed: {1 - status}, Failed: {status}", result.stdout)

    @unittest.skipUnless(Path("/dev/full").exists(), "requires /dev/full")
    def test_report_output_failure_is_an_infrastructure_error(self):
        path = self.source('test "failed" { assertTrue(false); }')
        for target in TARGETS:
            with self.subTest(target=target), open("/dev/full", "wb") as output:
                result = subprocess.run([self.compiler, "--test", path, "--target", target],
                                        cwd=self.cwd, env=self.env, stdout=output, stderr=subprocess.PIPE,
                                        text=True, timeout=30)
                self.assertEqual(result.returncode, 2, result.stderr)
                self.assertEqual(list(self.artifacts.iterdir()), [])

    def test_unexpected_python_exit_one_is_an_infrastructure_error(self):
        path = self.source('test "never completed" {}')
        binaries = self.root / "bin"
        binaries.mkdir()
        python = binaries / "python3"
        python.write_text('#!/bin/sh\nfor arg do\n  if [ "$arg" = py_compile ]; then exit 0; fi\ndone\nexit 1\n',
                          encoding="utf-8")
        python.chmod(0o700)
        result = self.cli("--test", path, "--target", "python", status=2,
                          env={**self.env, "PATH": str(binaries)})
        self.assertIn("did not complete (exit status 1)", result.stderr)
        self.assertEqual(result.stdout, "")

    def test_cli_usage_and_ordinary_mode_rejection(self):
        source = self.source('test "never ignored" {}')
        help_result = self.cli("--help", status=0)
        self.assertIn("Usage: HorizonLang", help_result.stdout)
        for args, message in [
            (["--test", "--target", "python"], "requires a source file"),
            ([source, "--test"], "explicit --target"),
            ([source, "--test", "--target"], "--target requires"),
            ([source, "--test", "--target", "java"], "Invalid target"),
            ([source, "--unknown"], "Unknown option"),
            ([source, "--test", "--test", "--target", "cpp"], "Duplicate --test"),
            ([source, "--target", "cpp", "--target", "python"], "Duplicate --target"),
            ([source, "second.hl"], "Unexpected positional argument"),
            (["missing.hl", "--test", "--target", "python"], "Could not open file"),
        ]:
            with self.subTest(args=args):
                self.assertIn(message, self.cli(*args, status=2).stderr)
        for options in ((), ("--target", "python"), ("--target", "cpp")):
            with self.subTest(options=options):
                result = self.cli(source, *options, status=1)
                self.assertIn("requires --test", result.stderr)
                self.assertEqual(result.stdout, "")

    def test_paths_option_order_and_cleanup(self):
        source = self.source('test "path" {}', "suite ; $(touch marker) & 'quoted'.hl")
        ordinary = self.source('print("ordinary path");', "ordinary with spaces.hl")
        artifact_names = ("output.cpp", "output.py", "output_executable")
        for name in artifact_names:
            (self.cwd / name).write_text(name, encoding="utf-8")
        alternate_cwd = self.root / "different working directory"
        alternate_cwd.mkdir()
        for target in TARGETS:
            for before in (True, False):
                with self.subTest(target=target, options_first=before):
                    options = ("--test", "--target", target)
                    cwd = alternate_cwd if before else self.cwd
                    args = (*options, source) if before else (source.name, *options)
                    result = self.cli(*args, cwd=cwd, status=0)
                    self.assertIn("Total: 1, Passed: 1, Failed: 0", result.stdout)
                    self.assertEqual(list(alternate_cwd.iterdir()), [])
            with self.subTest(target=target, mode="ordinary"):
                self.assertIn("ordinary path", self.cli(ordinary, "--target", target, status=0).stdout)
                self.assertFalse((self.cwd / "marker").exists())
                for name in artifact_names:
                    self.assertEqual((self.cwd / name).read_text(encoding="utf-8"), name)

    def test_backend_compilation_and_launch_errors(self):
        # The frontend accepts this identifier. Python and C++ treat it as a keyword.
        source = self.source('fx class() {} test "never launched" {}')
        for target in TARGETS:
            with self.subTest(target=target):
                result = self.run_suite(source, target, 2)
                self.assertIn("compilation failed", result.stderr)
                self.assertEqual(result.stdout, "")
        launch_env = {**self.env, "PATH": str(self.root / "missing-bin")}
        result = self.cli(self.source('test "never launched" {}'), "--test", "--target",
                          "python", env=launch_env, status=2)
        self.assertIn("Launching python3", result.stderr)

    def test_ordinary_examples(self):
        cases = [
            ("Hello.hl", "Ada\n", "Hello, Ada !"),
            ("Factorial.hl", "1\n5\n", "Factorial of 5 using recursion is 120"),
            ("MatrixMultiplication.hl", "", "58 64 \n139 154"),
        ]
        for target in TARGETS:
            for filename, stdin, output in cases:
                with self.subTest(target=target, filename=filename):
                    result = self.cli(EXAMPLES / filename, "--target", target, stdin=stdin, status=0)
                    self.assertIn(output, result.stdout)

    def test_ordinary_initialization_helpers_and_intrinsics(self):
        path = self.source("""
            fx len(string text) { return 99; }
            fx safe_divide(int left, int right) { return left + right; }
            fx useMainNames(int main, int hl_main) { return main + hl_main; }
            fx choose(bool condition) {
                if (condition) { return 7; } else { return 8; }
            }
            int value;
            value = choose(true);
            string text = "abc";
            if (value == 7 and text.length() == 3 and len(text) == 99 and 5.0 / 2.0 == 2.5
                and safe_divide(4, 2) == 6 and 4 / 2 == 2 and useMainNames(2, 3) == 5) {
                print("ordinary helpers and intrinsics OK");
            }
        """)
        for target in TARGETS:
            with self.subTest(target=target):
                result = self.cli(path, "--target", target, status=0)
                self.assertIn("ordinary helpers and intrinsics OK", result.stdout)

    def test_ordinary_identifiers(self):
        path = self.source("""
            int test = 5;
            fx assertEqual(int a, int b) { return a == b; }
            fx assertTrue(bool a) { return a; }
            fx assertFalse(bool a) { return not a; }
            if (assertTrue(assertEqual(test, 5)) and assertFalse(false)) { print("names OK"); }
        """)
        for target in TARGETS:
            with self.subTest(target=target):
                self.assertIn("names OK", self.cli(path, "--target", target, status=0).stdout)

    def test_interactive_workflow(self):
        for target, choice in zip(TARGETS, ("1", "2")):
            with self.subTest(target=target):
                result = self.cli(stdin=f'print("interactive OK");\nEND\n{choice}\n', status=0)
                self.assertIn("Please choose your target compiler", result.stdout)
                self.assertIn("interactive OK", result.stdout)
                result = self.cli(EXAMPLES / "Hello.hl", stdin=f"{choice}\nAda\n", status=0)
                self.assertIn("Hello, Ada !", result.stdout)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("compiler", type=Path, help="path to the built HorizonLang executable")
    arguments, unittest_args = parser.parse_known_args()
    HorizonTestCLI.compiler = arguments.compiler.resolve()
    if not HorizonTestCLI.compiler.is_file():
        parser.error(f"HorizonLang executable not found: {HorizonTestCLI.compiler}")
    unittest.main(argv=[sys.argv[0], *unittest_args])
