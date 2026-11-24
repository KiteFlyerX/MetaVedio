import "reflect-metadata";
import { NestFactory } from "@nestjs/core";
import { Logger } from "nestjs-pino";
import { advertisedPort, loadApiEnv } from "@eh/shared-types";
import { AppModule } from "./app.module";
import { ObjectStorageService } from "./storage/object-storage.service";
import { setupSwagger } from "./swagger";

async function bootstrap(): Promise<void> {
  const env = loadApiEnv(process.env);
  const app = await NestFactory.create(AppModule.register(env), { bufferLogs: true });
  app.useLogger(app.get(Logger));
  app.enableCors({ origin: new URL(env.WEB_ORIGIN).origin, credentials: true });
  setupSwagger(app);
  app.enableShutdownHooks();
  await app.get(ObjectStorageService).ensureBuckets();
  const port = advertisedPort(env.API_BASE_URL);
  await app.listen(port, "0.0.0.0");
  app.get(Logger).log(`API 正在监听 ${port}`);
}

bootstrap().catch((error: unknown) => {
  const message = error instanceof Error ? error.message : String(error);
  console.error(JSON.stringify({ level: "fatal", service: "api", msg: message }));
  process.exit(1);
});
