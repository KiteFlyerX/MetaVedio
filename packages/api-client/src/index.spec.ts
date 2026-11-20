import { describe, expect, it } from "vitest";
import { getHealth } from "./index";

describe("getHealth", () => {
  it("拒绝无法识别的响应", async () => {
    const original = globalThis.fetch;
    globalThis.fetch = (async () =>
      new Response(JSON.stringify({ status: "ok" }), {
        status: 200,
        headers: { "content-type": "application/json" },
      })) as typeof fetch;
    try {
      await expect(getHealth("http://localhost:4000")).rejects.toThrow(/无法识别/);
    } finally {
      globalThis.fetch = original;
    }
  });
});
