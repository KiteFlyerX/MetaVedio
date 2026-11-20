import { Global, Inject, Module, type OnApplicationShutdown } from "@nestjs/common";
import type { ApiEnv } from "@eh/shared-types";
import Redis from "ioredis";
import { ENV, REDIS } from "../tokens";

@Global()
@Module({
  providers: [
    {
      provide: REDIS,
      inject: [ENV],
      useFactory: (env: ApiEnv) => {
        const redis = new Redis(env.REDIS_URL, {
          connectTimeout: 5000,
          maxRetriesPerRequest: 2,
        });
        redis.on("error", (error: Error) => {
          console.error(JSON.stringify({ level: "error", service: "api", msg: error.message }));
        });
        return redis;
      },
    },
  ],
  exports: [REDIS],
})
export class RedisModule implements OnApplicationShutdown {
  constructor(@Inject(REDIS) private readonly redis: Redis) {}

  async onApplicationShutdown(): Promise<void> {
    await this.redis.quit();
  }
}
