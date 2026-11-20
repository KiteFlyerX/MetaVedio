import "reflect-metadata";
import { NestFactory } from "@nestjs/core";
import type { AddressInfo } from "node:net";
import { migrate } from "@eh/db";
import { isHealthReport, loadApiEnv } from "@eh/shared-types";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { AppModule } from "../app.module";
import { ObjectStorageService } from "../storage/object-storage.service";
import { SWAGGER_PATH, setupSwagger } from "../swagger";

describe("health integration", () => {
  let baseUrl = "";
  let app: Awaited<ReturnType<typeof NestFactory.create>> | undefined;

  beforeAll(async () => {
    const env = loadApiEnv(process.env);
    try {
      await migrate(env.DATABASE_URL);
      app = await NestFactory.create(AppModule.register(env), { logger: ["error"] });
      setupSwagger(app);
      app.enableShutdownHooks();
      const storage = app.get(ObjectStorageService);
      await storage.ensureBuckets();
      await storage.probeRoundTrip();
      await app.listen(0, "127.0.0.1");
      const address = app.getHttpServer().address() as AddressInfo;
      baseUrl = `http://127.0.0.1:${address.port}`;
    } catch (error) {
      const message = error instanceof Error ? error.stack ?? error.message : String(error);
      throw new Error(`${message}\n请先运行 pnpm infra:up，并确认 .env 指向本地服务。`);
    }
  }, 30000);

  afterAll(async () => {
    await app?.close();
  });

  it("健康检查读取真实的数据库、Valkey 和对象存储", async () => {
    const response = await fetch(`${baseUrl}/health`);
    expect(response.status).toBe(200);
    const body: unknown = await response.json();
    expect(isHealthReport(body)).toBe(true);
    if (!isHealthReport(body)) return;
    expect(body.status).toBe("ok");
    expect(body.checks.postgres?.status).toBe("ok");
    expect(body.checks.valkey?.status).toBe("ok");
    expect(body.checks.objectStorage?.status).toBe("ok");
  });

  it("Swagger 由本地依赖提供，不引用外部脚本", async () => {
    const spec = await fetch(`${baseUrl}/${SWAGGER_PATH}-json`);
    expect(spec.ok).toBe(true);
    const json = (await spec.json()) as { info?: { title?: string }; paths?: Record<string, unknown> };
    expect(json.info?.title).toBe("Electronic Hollywood API");
    expect(json.paths?.["/health"]).toBeTruthy();

    const page = await fetch(`${baseUrl}/${SWAGGER_PATH}`);
    expect(page.ok).toBe(true);
    const html = await page.text();
    expect(html.toLowerCase()).toContain("swagger");
    expect(html).not.toMatch(/cdn\.|googleapis|unpkg|jsdelivr/i);
  });
});
