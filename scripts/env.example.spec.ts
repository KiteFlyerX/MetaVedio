import { readFileSync } from "node:fs";
import { resolve } from "node:path";
import { describe, expect, it } from "vitest";
import { loadApiEnv, loadWorkerEnv } from "../packages/shared-types/src/index.ts";
import { parseEnvText } from "./parse-env.mjs";

describe(".env.example", () => {
  const parsed = parseEnvText(readFileSync(resolve(process.cwd(), ".env.example"), "utf8"));

  it("满足 API 启动所需的环境变量", () => {
    expect(loadApiEnv(parsed).DATABASE_URL).toContain("electronic_hollywood");
  });

  it("满足 Worker 启动所需的环境变量", () => {
    expect(loadWorkerEnv(parsed).REDIS_URL.startsWith("redis:")).toBe(true);
  });
});
