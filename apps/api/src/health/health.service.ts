import { Inject, Injectable } from "@nestjs/common";
import { EXPECTED_SCHEMA_VERSION, platformMeta, SCHEMA_VERSION_KEY, type Database } from "@eh/db";
import { summarizeHealth, type DependencyCheck, type HealthReport } from "@eh/shared-types";
import { eq } from "drizzle-orm";
import type Redis from "ioredis";
import { DB, REDIS } from "../tokens";
import { ObjectStorageService } from "../storage/object-storage.service";

function elapsed(started: number): number {
  return Math.max(0, Math.round(performance.now() - started));
}

async function timed(action: () => Promise<string | undefined>): Promise<DependencyCheck> {
  const started = performance.now();
  try {
    const detail = await action();
    return detail
      ? { status: "ok", latencyMs: elapsed(started), detail }
      : { status: "ok", latencyMs: elapsed(started) };
  } catch (error) {
    return {
      status: "error",
      latencyMs: elapsed(started),
      detail: error instanceof Error ? error.message : String(error),
    };
  }
}

@Injectable()
export class HealthService {
  constructor(
    @Inject(DB) private readonly db: Database,
    @Inject(REDIS) private readonly redis: Redis,
    @Inject(ObjectStorageService) private readonly storage: ObjectStorageService,
  ) {}

  async check(): Promise<HealthReport> {
    const [postgres, valkey, objectStorage] = await Promise.all([
      timed(() => this.checkPostgres()),
      timed(() => this.checkValkey()),
      timed(() => this.checkObjectStorage()),
    ]);
    return summarizeHealth("api", { postgres, valkey, objectStorage });
  }

  private async checkPostgres(): Promise<string> {
    const rows = await this.db
      .select()
      .from(platformMeta)
      .where(eq(platformMeta.key, SCHEMA_VERSION_KEY));
    const value = rows[0]?.value;
    if (value !== EXPECTED_SCHEMA_VERSION) {
      throw new Error(`schema_version 为 ${value ?? "空"}，期望 ${EXPECTED_SCHEMA_VERSION}`);
    }
    return `schema_version=${value}`;
  }

  private async checkValkey(): Promise<undefined> {
    const value = new Date().toISOString();
    await this.redis.set("eh:health:api", value, "EX", 30);
    const read = await this.redis.get("eh:health:api");
    if (read !== value) {
      throw new Error("写入后读取不一致");
    }
    return undefined;
  }

  private async checkObjectStorage(): Promise<string> {
    await this.storage.headBuckets();
    return "buckets ready";
  }
}
