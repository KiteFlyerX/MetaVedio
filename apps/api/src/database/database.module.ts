import { Global, Inject, Module, type OnApplicationShutdown } from "@nestjs/common";
import { createDb, createPool } from "@eh/db";
import type { ApiEnv } from "@eh/shared-types";
import { DB, ENV, PG_POOL } from "../tokens";

type Pool = ReturnType<typeof createPool>;

@Global()
@Module({
  providers: [
    {
      provide: PG_POOL,
      inject: [ENV],
      useFactory: (env: ApiEnv) => createPool(env.DATABASE_URL),
    },
    {
      provide: DB,
      inject: [PG_POOL],
      useFactory: (pool: Pool): ReturnType<typeof createDb> => createDb(pool),
    },
  ],
  exports: [PG_POOL, DB],
})
export class DatabaseModule implements OnApplicationShutdown {
  constructor(@Inject(PG_POOL) private readonly pool: Pool) {}

  async onApplicationShutdown(): Promise<void> {
    await this.pool.end();
  }
}
