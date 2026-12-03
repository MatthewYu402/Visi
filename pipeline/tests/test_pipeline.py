"""The pipeline end to end: python3 -m pipeline, and run() behind it.

These need a compiler and the built rewriter, and are skipped without them.
Run with:  python3 -m unittest discover -s pipeline/tests -t .
"""

import io
import json
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path

from driver.tests.support import check_trace, needs_compiler
from driver.tests.test_fixtures import CASES, FIXTURES
from pipeline import EXIT_INPUT, EXIT_RUN, REWRITER, PipelineError, run
from pipeline.__main__ import main

needs_rewriter = unittest.skipUnless(REWRITER.exists(), f"rewriter not built ({REWRITER}); run make -C adapters/cpp/rewriter")


def solution(body, signature="int f(int n)"):
    return f"class Solution {{\npublic:\n    {signature} {{\n{body}\n    }}\n}};\n"


@needs_rewriter
@needs_compiler
class Fixtures(unittest.TestCase):
    def test_every_fixture_gives_its_golden_trace(self):
        for golden, (stem, example, prefix) in CASES.items():
            with self.subTest(fixture=golden):
                source = prefix + (FIXTURES / f"{stem}_trace.cpp").read_text(encoding="utf-8")
                trace = run(source, example).trace
                expected = json.loads((FIXTURES / f"{golden}.trace.json").read_text(encoding="utf-8"))
                if prefix:
                    # The pasted Node comment moves every line down; the steps are otherwise the same.
                    self.assertEqual(len(trace["steps"]), len(expected["steps"]))
                    self.assertEqual(trace["result"], expected["result"])
                    continue
                with tempfile.TemporaryDirectory() as work:
                    path = Path(work) / "trace.json"
                    path.write_text(json.dumps(trace), encoding="utf-8")
                    status, output = check_trace("--equals", FIXTURES / f"{golden}.trace.json", path)
                self.assertEqual(status, 0, output)

    def test_command_line_writes_the_trace(self):
        with tempfile.TemporaryDirectory() as work:
            out = Path(work) / "trace.json"
            err = io.StringIO()
            with redirect_stderr(err):
                status = main([str(FIXTURES / "two_sum_trace.cpp"), "--example", "nums = [2,7,11,15], target = 9", "-o", str(out)])
            self.assertEqual(status, 0, err.getvalue())
            self.assertIn("steps, result", err.getvalue())
            code, output = check_trace("--equals", FIXTURES / "two-sum.trace.json", out)
            self.assertEqual(code, 0, output)

    def test_command_line_prints_to_stdout(self):
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            status = main([str(FIXTURES / "subsets_trace.cpp"), "--example", "nums = [1,2,3]"])
        self.assertEqual(status, 0, err.getvalue())
        self.assertEqual(json.loads(out.getvalue())["result"]["kind"], "array")

    def test_runs_as_a_module(self):
        r = subprocess.run([sys.executable, "-m", "pipeline", str(FIXTURES / "subsets_trace.cpp"), "--example", "nums = [1]"],
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn('"steps"', r.stdout)


@needs_rewriter
@needs_compiler
class Failures(unittest.TestCase):
    def fails(self, source, example="n = 3", **options):
        with self.assertRaises(PipelineError) as caught:
            run(source, example, **options)
        return caught.exception

    def test_bad_example(self):
        error = self.fails(solution("        return n;"), "n = [1,2]")
        self.assertEqual((error.stage, error.exit_code), ("driver", EXIT_INPUT))

    def test_compile_error_names_the_users_file_and_line(self):
        error = self.fails(solution("        int x = n\n        return x;"), source_name="mine.cpp")
        self.assertEqual((error.stage, error.exit_code), ("rewriter", EXIT_INPUT))
        self.assertIn("mine.cpp:4:", str(error))
        self.assertNotIn("trace-run-", str(error))

    def test_endless_loop_is_cut_at_the_step_limit(self):
        trace = run(solution("        int x = 0;\n        while (true) {\n            x += n;\n        }\n        return x;"), "n = 3").trace
        self.assertTrue(trace["truncated"])
        self.assertNotIn("result", trace)

    def test_a_crash_keeps_the_trace(self):
        # trace-format.md, Errors: the steps up to the line that crashed, with the error.
        trace = run(solution("        int* p = nullptr;\n        if (n > 0) p = nullptr;\n        return *p + n;"), "n = 3").trace
        self.assertEqual(trace["error"]["type"], "Segmentation fault")
        self.assertNotIn("result", trace)
        self.assertEqual(trace["steps"][-1]["frames"][-1]["line"], 6)

    def test_an_index_past_the_end_is_an_error(self):
        # operator[] is checked (prelude_common.hpp), so an off-by-one aborts instead of reading on.
        result = run(solution("        int total = 0;\n        for (int i = 0; i <= (int) nums.size(); i++) {\n"
                              "            total += nums[i];\n        }\n        return total;", "int f(vector<int>& nums)"),
                     "nums = [3,1,4]")
        # libstdc++ aborts with the failed check in the output; libc++ (macOS) stops at a trap
        # instruction (SIGTRAP on arm64, SIGILL on x86-64) and prints nothing.
        self.assertIn(result.trace["error"]["type"], ("Aborted", "Trap", "Illegal instruction"))
        self.assertEqual(result.trace["steps"][-1]["frames"][-1]["line"], 6)
        self.assertEqual(result.trace["steps"][-1]["frames"][-1]["locals"]["i"], 3)
        if result.trace["error"]["type"] == "Aborted":
            self.assertIn("__n < this->size()", result.output)

    def test_an_exception_keeps_the_trace(self):
        trace = run(solution("        vector<int> v(2);\n        return v.at(n);"), "n = 3").trace
        self.assertEqual(trace["error"]["type"], "std::out_of_range")
        self.assertTrue(trace["error"]["message"])  # libstdc++ names the index and size; libc++ says only "vector"

    def test_a_crash_before_the_first_step_is_still_an_error(self):
        # A crash in main, before the method runs, leaves no step to keep.
        error = self.fails(solution("        return n;", "int f(vector<int>& nums, int n)"), "nums = [1], n = 1, extra = 2")
        self.assertEqual(error.exit_code, EXIT_INPUT)

    def test_a_node_argument_is_an_input_until_it_is_deleted(self):
        # `old` goes out of scope with the delete, so no local is left pointing at the freed node
        # (a local that does is a known limit: docs/native-tracing.md §8).
        source = ("/**\n * struct ListNode { int val; ListNode *next; ListNode(int x) : val(x), next(nullptr) {} };\n */\n"
                  "class Solution {\npublic:\n    ListNode* f(ListNode* head) {\n        ListNode* rest = head->next;\n"
                  "        {\n            ListNode* old = head;\n            head = rest;\n            delete old;\n        }\n"
                  "        return rest;\n    }\n};\n")
        trace = run(source, "head = [1,2]").trace
        inputs = [s.get("inputs") for s in trace["steps"]]
        self.assertEqual(inputs[0], {"head": {"kind": "ref", "id": "n1"}})
        self.assertIsNone(inputs[-1])  # deleted: the caller's pointer points at nothing
        self.assertEqual(trace["result"], {"kind": "ref", "id": "n2"})

    def test_time_limit(self):
        # A loop inside a lambda is not instrumented, so it records no step and the step cap
        # never stops it: only the time limit does. (A loop in the Solution itself records a
        # step each time its header is checked, so it reaches the cap and gives a truncated trace.)
        error = self.fails(solution("        [&] { while (n > 0) {} }();\n        return n;"), timeout=2)
        self.assertEqual((error.stage, error.exit_code), ("run", EXIT_RUN), str(error))
        self.assertIn("did not finish within 2 seconds", str(error))

    def test_an_empty_infinite_loop_reaches_the_step_cap(self):
        result = run(solution("        while (n > 0) {}\n        return n;"), "n = 3", timeout=10)
        self.assertTrue(result.trace.get("truncated"))
        self.assertEqual(len(result.trace["steps"]), 2000)

    def test_what_the_program_prints_is_kept(self):
        source = "#include <iostream>\n" + solution('        std::cout << "hello " << n << std::endl;\n        return n;')
        result = run(source, "n = 3")
        self.assertEqual(result.output.strip(), "hello 3")

    def test_command_line_exit_status(self):
        with tempfile.TemporaryDirectory() as work:
            path = Path(work) / "s.cpp"
            path.write_text(solution("        return n;"), encoding="utf-8")
            with redirect_stderr(io.StringIO()):
                self.assertEqual(main([str(path), "--example", "n = [1,2]"]), EXIT_INPUT)
                self.assertEqual(main([str(Path(work) / "missing.cpp"), "--example", "n = 3"]), EXIT_INPUT)


if __name__ == "__main__":
    unittest.main()
