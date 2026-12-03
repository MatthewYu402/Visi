// Tests for inputs and errors (trace-format.md, Inputs and Errors):
// trace::inputs, trace::note_delete, and the "error" field of the document.
//
// Run from the repository root:
//   make -C adapters/cpp test T=inputs
//
// Each section starts with reset(). The functions are instrumented by hand,
// the way the rewriter does it. write_error and the crash handlers end the
// program, so they are run by the pipeline's tests instead; here the document
// is built with tracer.error set.

#include "leetcode_types.hpp"

#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace {

  int passed = 0;
  int failed = 0;

  void check_true(const std::string &name, bool condition) {
    if (condition) {
      ++passed;
      std::cout << "  PASS  " << name << "\n";
    } else {
      ++failed;
      std::cout << "  FAIL  " << name << "\n";
    }
  }

  void reset() {
    trace::tracer = trace::Tracer{};
    trace::tracer.exit_at_cap = false;
  }

  const std::vector<trace::Json> &steps() { return trace::tracer.steps; }

  bool has(const std::string &text, const std::string &part) { return text.find(part) != std::string::npos; }

  // Moves its parameter past the first node, as Reorder List does: only the
  // caller still holds node 1.
  void skip_first(ListNode *head) {
    ::trace::Frame trace_frame_("skip_first");
    ::trace::record(1, ::trace::var("head", head));
    head = head->next;
    ::trace::record(2, ::trace::var("head", head));
  }

  // Frees its first node inside a block, so no local is left pointing at it.
  ListNode *drop_first(ListNode *head) {
    ::trace::Frame trace_frame_("drop_first");
    ::trace::record(1, ::trace::var("head", head));
    ListNode *rest = head->next;
    {
      ::trace::Scope trace_scope_(3);
      ListNode *old = head;
      ::trace::record(4, ::trace::var("head", head), ::trace::var("rest", rest), ::trace::var("old", old));
      head = rest;
      trace::note_delete(old);  // what the replaced operator delete in prelude_common.hpp does
      ::operator delete(old);
    }
    ::trace::record(7, ::trace::var("head", head), ::trace::var("rest", rest));
    return rest;
  }

} // namespace

int main() {
  // ------------------------------------------------------------------
  std::cout << "an input keeps what the caller holds in the heap\n";
  reset();
  {
    ListNode *head = new ListNode(1, new ListNode(2));
    trace::inputs(trace::var("head", head));
    skip_first(head);
    check_true("every step has the input", has(steps().at(0), R"J("inputs": {"head": {"kind": "ref", "id": "n1"}})J") &&
                                              has(steps().at(1), R"J("inputs": {"head": {"kind": "ref", "id": "n1"}})J"));
    check_true("inputs come after the frames, before the heap", has(steps().at(0), R"J(}], "inputs": {)J") && has(steps().at(0), R"J(}}, "heap": {)J"));
    check_true("the local moved on", has(steps().at(1), R"J("locals": {"head": {"kind": "ref", "id": "n2"}})J"));
    check_true("node 1 stays in the heap through the input", has(steps().at(1), R"J("n1": {"kind": "object", "type": "ListNode", "fields": {"val": 1)J"));
  }

  // ------------------------------------------------------------------
  std::cout << "an object reached only through an input gets its id after the frames'\n";
  reset();
  {
    ListNode *head = new ListNode(1, new ListNode(2));
    trace::inputs(trace::var("head", head));
    ListNode *second = head->next;
    skip_first(second);  // the frame sees node 2 only
    check_true("the frame's node is n1", has(steps().at(0), R"J("locals": {"head": {"kind": "ref", "id": "n1"}})J"));
    check_true("the input's node is n2", has(steps().at(0), R"J("inputs": {"head": {"kind": "ref", "id": "n2"}})J"));
  }

  // ------------------------------------------------------------------
  std::cout << "a null input is left out, and so is the field\n";
  reset();
  {
    ListNode *head = nullptr;
    ListNode *other = new ListNode(5);
    trace::inputs(trace::var("head", head));
    skip_first(other);
    check_true("no inputs field when every input is null", !has(steps().at(0), "\"inputs\""));
  }

  // ------------------------------------------------------------------
  std::cout << "an input whose node was deleted is left out from then on\n";
  reset();
  {
    ListNode *head = new ListNode(1, new ListNode(2));
    trace::inputs(trace::var("head", head));
    ListNode *rest = drop_first(head);
    check_true("before the delete the input is written", has(steps().at(1), R"J("inputs": {"head": {"kind": "ref", "id": "n1"}})J"));
    check_true("after it, there is no inputs field", !has(steps().at(2), "\"inputs\""));
    check_true("the method still returns the rest", rest != nullptr && rest->val == 2);
    trace::note_delete(rest);  // not an input: changes nothing
    check_true("only inputs are tracked", !trace::tracer.input_freed[0] || trace::tracer.input_target[0] == static_cast<const void *>(head));
  }

  // ------------------------------------------------------------------
  std::cout << "a non-pointer argument is never an input\n";
  reset();
  {
    int n = 3;
    ListNode *head = new ListNode(1);
    trace::inputs(trace::var("n", n), trace::var("head", head));
    skip_first(new ListNode(7, new ListNode(8)));
    check_true("only the pointer is written", has(steps().at(0), R"J("inputs": {"head": )J") && !has(steps().at(0), R"J("n": 3)J"));
  }

  // ------------------------------------------------------------------
  std::cout << "the error goes last in the document, with no result\n";
  reset();
  {
    trace::tracer.begin(R"({"method": "f", "params": [], "input": {}})");
    trace::tracer.steps.push_back(R"({"step": 0, "frames": [{"id": "f1", "function": "f", "line": 1, "locals": {}}], "heap": {}})");
    trace::tracer.error = R"({"type": "Segmentation fault", "message": "m"})";
    const std::string doc = trace::build_document(std::nullopt);
    check_true("ends with the error", doc.ends_with(R"J(}], "error": {"type": "Segmentation fault", "message": "m"}})J"));
    check_true("has no result", !has(doc, "\"result\""));
  }

  std::cout << "\n" << passed << " passed, " << failed << " failed\n";
  return failed == 0 ? 0 : 1;
}
