import { describe, expect, it } from "vitest";
import { advertisedPort, loadApiEnv, loadWorkerEnv } from "./env";

const validApiEnv = {
  DATABASE_URL: "postgresql://eh:eh_local_password@localhost:5432/electronic_hollywood",
  REDIS_URL: "redis://localhost:6379",
  S3_ENDPOINT: "http://localhost:8333",
  S3_REGION: "us-east-1",
  S3_BUCKET_ASSETS: "eh-assets",
  S3_BUCKET_RENDERS: "eh-renders",
  S3_ACCESS_KEY_ID: "ehlocalaccess",
  S3_SECRET_ACCESS_KEY: "eh-local-secret-change-me",
  WEB_ORIGIN: "http://localhost:3000",
  API_BASE_URL: "http://localhost:4000",
  JWT_ACCESS_SECRET: "local-dev-only-jwt-access-secret-value-01",
  JWT_REFRESH_SECRET: "local-dev-only-jwt-refresh-secret-value-01",
  SMTP_HOST: "localhost",
  SMTP_PORT: "1025",
  UE_ENGINE_VERSION: "5.8.4",
};

describe("loadApiEnv", () => {
  it("接受完整的本地配置", () => {
    const env = loadApiEnv(validApiEnv);
    expect(env.S3_FORCE_PATH_STYLE).toBe(true);
    expect(env.SMTP_PORT).toBe(1025);
    expect(env.NODE_ENV).toBe("development");
  });

  it("缺少 DATABASE_URL 时指出变量名", () => {
    const { DATABASE_URL, ...rest } = validApiEnv;
    expect(() => loadApiEnv(rest)).toThrow(/DATABASE_URL/);
  });
});

describe("loadWorkerEnv", () => {
  it("不要求数据库配置", () => {
    const env = loadWorkerEnv({
      REDIS_URL: "redis://localhost:6379",
      API_BASE_URL: "http://localhost:4000",
    });
    expect(env.API_BASE_URL).toBe("http://localhost:4000");
  });
});

describe("advertisedPort", () => {
  it("从服务地址读取端口", () => {
    expect(advertisedPort("http://localhost:4000")).toBe(4000);
    expect(advertisedPort("https://example.com")).toBe(443);
  });
});
