import { loadWorkerEnv } from "@eh/shared-types";
import Redis from "ioredis";
import pino from "pino";
import { heartbeatValue } from "./heartbeat";

const HEARTBEAT_KEY = "eh:worker:heartbeat";

async function main(): Promise<void> {
  const env = loadWorkerEnv(process.env);
  const logger = pino({
    level: env.LOG_LEVEL,
    base: { service: "worker" },
    timestamp: pino.stdTimeFunctions.isoTime,
  });
  const redis = new Redis(env.REDIS_URL, {
    connectTimeout: 5000,
    maxRetriesPerRequest: 2,
    lazyConnect: true,
  });
  let timer: NodeJS.Timeout | undefined;
  let stopping = false;

  const shutdown = async (signal: string): Promise<void> => {
    if (stopping) return;
    stopping = true;
    logger.info({ signal }, "worker 正在停止");
    if (timer) clearInterval(timer);
    await redis.quit();
    process.exit(0);
  };

  process.on("SIGINT", () => void shutdown("SIGINT"));
  process.on("SIGTERM", () => void shutdown("SIGTERM"));

  await redis.connect();

  const beat = async (): Promise<void> => {
    const value = heartbeatValue(new Date());
    await redis.set(HEARTBEAT_KEY, value, "EX", 30);
    const read = await redis.get(HEARTBEAT_KEY);
    if (read !== value) {
      throw new Error("Valkey 写入后读取不一致");
    }
    logger.info({ apiBaseUrl: env.API_BASE_URL }, "heartbeat");
  };

  await beat();
  timer = setInterval(() => {
    beat().catch((error: unknown) => {
      logger.error({ err: error instanceof Error ? error.message : String(error) }, "heartbeat failed");
      process.exit(1);
    });
  }, 10_000);
  logger.info("worker 已启动。阶段 1 只发送心跳，不处理业务任务。");
}

main().catch((error: unknown) => {
  const message = error instanceof Error ? error.message : String(error);
  console.error(JSON.stringify({ level: "fatal", service: "worker", msg: message }));
  process.exit(1);
});
