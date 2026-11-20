import { z } from "zod";

const required = z.string().min(1);
const nodeEnv = z.enum(["development", "test", "production"]).default("development");
const logLevel = z.enum(["fatal", "error", "warn", "info", "debug", "trace"]).default("info");

function withProtocol(protocols: readonly string[], label: string) {
  return required.refine((value) => {
    try {
      return protocols.includes(new URL(value).protocol);
    } catch {
      return false;
    }
  }, `${label} 格式不正确`);
}

export const apiEnvSchema = z.object({
  NODE_ENV: nodeEnv,
  LOG_LEVEL: logLevel,
  DATABASE_URL: withProtocol(["postgresql:", "postgres:"], "DATABASE_URL"),
  REDIS_URL: withProtocol(["redis:", "rediss:"], "REDIS_URL"),
  S3_ENDPOINT: withProtocol(["http:", "https:"], "S3_ENDPOINT"),
  S3_REGION: required,
  S3_BUCKET_ASSETS: required,
  S3_BUCKET_RENDERS: required,
  S3_ACCESS_KEY_ID: required,
  S3_SECRET_ACCESS_KEY: required,
  S3_FORCE_PATH_STYLE: z
    .enum(["true", "false"])
    .default("true")
    .transform((value) => value === "true"),
  WEB_ORIGIN: withProtocol(["http:", "https:"], "WEB_ORIGIN"),
  API_BASE_URL: withProtocol(["http:", "https:"], "API_BASE_URL"),
  JWT_ACCESS_SECRET: z.string().min(32),
  JWT_REFRESH_SECRET: z.string().min(32),
  SMTP_HOST: required,
  SMTP_PORT: z.coerce.number().int().positive(),
  UE_ENGINE_VERSION: required,
});

export const workerEnvSchema = z.object({
  NODE_ENV: nodeEnv,
  LOG_LEVEL: logLevel,
  REDIS_URL: withProtocol(["redis:", "rediss:"], "REDIS_URL"),
  API_BASE_URL: withProtocol(["http:", "https:"], "API_BASE_URL"),
});

export type ApiEnv = z.infer<typeof apiEnvSchema>;
export type WorkerEnv = z.infer<typeof workerEnvSchema>;

export function formatEnvError(error: z.ZodError): string {
  return error.issues
    .map((issue) => {
      const path = issue.path.map(String).join(".") || "(root)";
      return `${path}: ${issue.message}`;
    })
    .join("\n");
}

function parseEnv<T>(schema: z.ZodType<T>, source: Record<string, unknown>): T {
  const parsed = schema.safeParse(source);
  if (!parsed.success) {
    throw new Error(`环境变量无效:\n${formatEnvError(parsed.error)}`);
  }
  return parsed.data;
}

export function loadApiEnv(source: Record<string, unknown>): ApiEnv {
  return parseEnv(apiEnvSchema, source);
}

export function loadWorkerEnv(source: Record<string, unknown>): WorkerEnv {
  return parseEnv(workerEnvSchema, source);
}

export function advertisedPort(value: string): number {
  const url = new URL(value);
  if (url.port) return Number(url.port);
  return url.protocol === "https:" ? 443 : 80;
}
