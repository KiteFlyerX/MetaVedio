import { describe, expect, it } from "vitest";
import { healthHttpStatus, isHealthReport, summarizeHealth } from "./health";

describe("summarizeHealth", () => {
  const now = new Date("2026-11-20T03:00:00.000Z");

  it("全部依赖正常时状态为 ok", () => {
    const report = summarizeHealth(
      "api",
      { postgres: { status: "ok", latencyMs: 2 } },
      now,
    );
    expect(report.status).toBe("ok");
    expect(report.time).toBe("2026-11-20T03:00:00.000Z");
    expect(healthHttpStatus(report)).toBe(200);
  });

  it("任一依赖失败时状态为 degraded", () => {
    const report = summarizeHealth(
      "api",
      {
        postgres: { status: "ok", latencyMs: 2 },
        valkey: { status: "error", latencyMs: 4, detail: "连接被拒绝" },
      },
      now,
    );
    expect(report.status).toBe("degraded");
    expect(healthHttpStatus(report)).toBe(503);
  });
});

describe("isHealthReport", () => {
  it("识别健康检查响应", () => {
    expect(
      isHealthReport({
        status: "ok",
        service: "api",
        time: "2026-11-20T03:00:00.000Z",
        checks: {},
      }),
    ).toBe(true);
    expect(isHealthReport({ status: "ok" })).toBe(false);
  });
});
