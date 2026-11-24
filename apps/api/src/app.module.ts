import { type DynamicModule, Module } from "@nestjs/common";
import type { ApiEnv } from "@eh/shared-types";
import { LoggerModule } from "nestjs-pino";
import pino from "pino";
import { AccountsModule } from "./accounts/accounts.module";
import { DatabaseModule } from "./database/database.module";
import { HealthModule } from "./health/health.module";
import { RedisModule } from "./redis/redis.module";
import { StorageModule } from "./storage/storage.module";
import { ENV } from "./tokens";

@Module({})
export class AppModule {
  static register(env: ApiEnv): DynamicModule {
    return {
      module: AppModule,
      global: true,
      providers: [{ provide: ENV, useValue: env }],
      exports: [ENV],
      imports: [
        LoggerModule.forRoot({
          pinoHttp: {
            level: env.LOG_LEVEL,
            base: { service: "api" },
            timestamp: pino.stdTimeFunctions.isoTime,
            redact: ["req.headers.authorization", "req.headers.cookie", 'res.headers["set-cookie"]'],
          },
        }),
        DatabaseModule,
        RedisModule,
        StorageModule,
        HealthModule,
        AccountsModule,
      ],
    };
  }
}
