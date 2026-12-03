import { renderToStaticMarkup } from "react-dom/server";
import { describe, expect, it } from "vitest";
import { pointersOf } from "../trace/heap";
import type { ObjectValue, Step, Trace } from "../trace/types";
import { chainText, StatePanel } from "./StatePanel";
import { VisualPanel } from "./VisualPanel";

const ref = (id: string) => ({ kind: "ref" as const, id });
const node = (val: number, next: string | null): ObjectValue => ({ kind: "object", type: "ListNode", fields: { val, next: next ? ref(next) : null } });

/**
 * A void method that moves its parameter off the first node, as Reorder List does (v0.16):
 * step 0 has head on n1, step 1 has head on n2, and only the caller's input still holds n1.
 */
function moved(): Trace {
  const heap = { n1: node(1, "n2"), n2: node(2, null) };
  const step = (i: number, head: string, returning = false): Step => ({
    step: i,
    frames: [{ id: "f1", function: "f", line: 3 + i, locals: { head: ref(head) }, ...(returning ? { return_value: null } : {}) }],
    inputs: { head: ref("n1") },
    heap,
  });
  return {
    version: "0.16",
    language: "cpp",
    problem: { method: "f", params: [{ name: "head", type: "ListNode" }], returns: { type: "void" }, input: { head: [1, 2] } },
    steps: [step(0, "n1"), step(1, "n2", true)],
    result: null,
  } as Trace;
}

/** Two steps of an off-by-one that stopped with an error on the second step's line. */
function failed(): Trace {
  const step = (i: number): Step => ({
    step: i,
    frames: [{ id: "f1", function: "sumAll", line: 4 + i, locals: { nums: { kind: "array", items: [3, 1, 4] }, i: 3 } }],
    heap: {},
  });
  return {
    version: "0.16",
    language: "python",
    problem: { method: "sumAll", params: [{ name: "nums", type: "array<int>" }], returns: { type: "int" }, input: { nums: [3, 1, 4] } },
    steps: [step(0), step(1)],
    error: { type: "IndexError", message: "list index out of range" },
  } as Trace;
}

describe("inputs (v0.16)", () => {
  it("an input is a tag only where no call holds its node", () => {
    const t = moved();
    expect(pointersOf(t.steps[0]).filter((p) => p.input)).toEqual([]);
    expect(pointersOf(t.steps[1]).filter((p) => p.input)).toEqual([{ name: "head (input)", id: "n1", running: true, fn: "", input: true }]);
  });

  it("keeps the node the method moved off on the canvas, tagged as the caller's", () => {
    const t = moved();
    const html = renderToStaticMarkup(<VisualPanel trace={t} step={t.steps[1]} diff={null} />);
    expect(html).toContain("n1: ListNode = 1");
    expect(html).toContain('class="is-input"');
    expect(html).toContain(">head (input)<");
    // The card is named for the call's own pointer, not the input.
    expect(html).toContain('aria-label="head: linked list with 2 nodes"');
  });

  it("draws a void method's input as its answer on the last step, with no result tag", () => {
    const t = moved();
    const html = renderToStaticMarkup(<VisualPanel trace={t} step={t.steps[1]} diff={null} />);
    expect(html).toMatch(/node-result/);
    expect(html).not.toContain(">result<");
  });

  it("lists the input as a list in the state panel once the method has moved off it", () => {
    const t = moved();
    const first = renderToStaticMarkup(<StatePanel trace={t} step={t.steps[0]} index={0} diff={null} />);
    expect(first).not.toContain("Inputs, as the caller holds them");
    const last = renderToStaticMarkup(<StatePanel trace={t} step={t.steps[1]} index={1} diff={null} />);
    expect(last).toContain("Inputs, as the caller holds them");
    expect(last).toContain("1 → 2");
  });

  it("chainText follows next, and ends a cycle with an ellipsis", () => {
    expect(chainText("n1", { n1: node(1, "n2"), n2: node(2, null) })).toBe("1 → 2");
    expect(chainText("n1", { n1: node(1, "n2"), n2: node(2, "n1") })).toBe("1 → 2 → …");
    expect(chainText("t1", { t1: { kind: "object", type: "TreeNode", fields: { val: 1, left: null, right: null } } })).toBeUndefined();
  });
});

describe("errors (v0.16)", () => {
  it("badges every step, and shows the error on the step that failed", () => {
    const t = failed();
    const first = renderToStaticMarkup(<StatePanel trace={t} step={t.steps[0]} index={0} diff={null} />);
    expect(first).toContain("badge-danger");
    expect(first).not.toContain("state-error-type");
    const last = renderToStaticMarkup(<StatePanel trace={t} step={t.steps[1]} index={1} diff={null} />);
    expect(last).toContain('<span class="state-error-type">IndexError</span>');
    expect(last).toContain("list index out of range");
    expect(last).toContain("did not return: stopped with an error");
  });

  it("still draws the step that failed on the canvas", () => {
    const t = failed();
    const html = renderToStaticMarkup(<VisualPanel trace={t} step={t.steps[1]} diff={null} />);
    expect(html).toContain('aria-label="nums: array"');
  });
});
