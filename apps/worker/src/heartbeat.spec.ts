import { describe, expect, it } from "vitest";
import { heartbeatValue } from "./heartbeat";

describe("heartbeatValue", () => {
  it("写入可解析的 UTC 时间", () => {
    const value = JSON.parse(heartbeatValue(new Date("2026-11-20T03:00:00.000Z"))) as {
      service: string;
      time: string;
    };
    expect(value.service).toBe("worker");
    expect(value.time).toBe("2026-11-20T03:00:00.000Z");
  });
});
