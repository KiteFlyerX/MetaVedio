import { readFileSync } from "node:fs";
import { connect } from "node:net";
import { resolve, dirname } from "node:path";
import { fileURLToPath } from "node:url";
import { compose, ensureLocalEnv } from "./docker-runner.mjs";
import { applyEnvText } from "./parse-env.mjs";

const root = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const requiredServices = ["postgres", "valkey", "seaweedfs", "mailpit"];
let failed = false;

function markFailed(message) {
  console.error(message);
  failed = true;
}

function serviceHealth() {
  const result = compose(["ps", "--format", "{{.Service}}\t{{.Health}}\t{{.State}}"], {
    stdio: ["ignore", "pipe", "pipe"],
    encoding: "utf8",
  });
  if ((result.status ?? 1) !== 0) {
    throw new Error(result.stderr || "无法读取 compose 服务状态");
  }
  const rows = new Map();
  for (const line of String(result.stdout ?? "").split(/\r?\n/)) {
    if (!line.trim()) continue;
    const [service, health, state] = line.split("\t");
    if (!service) continue;
    rows.set(service, { health: health ?? "", state: state ?? "" });
  }
  return rows;
}

function probeTcp(port) {
  return new Promise((resolvePromise) => {
    const socket = connect({ host: "127.0.0.1", port, timeout: 3000 });
    const done = (ok) => {
      socket.destroy();
      resolvePromise(ok);
    };
    socket.once("connect", () => done(true));
    socket.once("timeout", () => done(false));
    socket.once("error", () => done(false));
  });
}

async function probeHttp(url) {
  try {
    const response = await fetch(url, { signal: AbortSignal.timeout(5000) });
    return response.status;
  } catch {
    return 0;
  }
}

ensureLocalEnv();
applyEnvText(readFileSync(resolve(root, ".env"), "utf8"));

console.log("启动本地基础服务（不拉取镜像）...");
const up = compose(["up", "-d", "--pull", "never", "--wait", "--wait-timeout", "180"], {
  stdio: "inherit",
});

let rows = new Map();
try {
  rows = serviceHealth();
} catch (error) {
  markFailed(error instanceof Error ? error.message : String(error));
}

console.log("\n服务健康检查:");
for (const service of requiredServices) {
  const row = rows.get(service);
  const health = row?.health || "missing";
  const state = row?.state || "missing";
  const ok = health === "healthy";
  console.log(`  ${ok ? "ok" : "fail"}  ${service}  health=${health}  state=${state}`);
  if (!ok) markFailed(`${service} 未通过健康检查`);
}
if ((up.status ?? 1) !== 0) markFailed("docker compose up 未成功");

const postgresPort = Number(process.env.POSTGRES_PORT || 5432);
const postgresOk = await probeTcp(postgresPort);
const valkeyOk = await probeTcp(6379);
const seaweedStatus = await probeHttp("http://127.0.0.1:9333/cluster/status");
const s3Status = await probeHttp("http://127.0.0.1:8333");
const mailStatus = await probeHttp("http://127.0.0.1:8025/readyz");

console.log("\n宿主机端口:");
console.log(`  ${postgresOk ? "ok" : "fail"}  PostgreSQL ${postgresPort}`);
console.log(`  ${valkeyOk ? "ok" : "fail"}  Valkey 6379`);
console.log(`  ${seaweedStatus > 0 ? "ok" : "fail"}  SeaweedFS master HTTP ${seaweedStatus}`);
console.log(`  ${s3Status > 0 ? "ok" : "fail"}  SeaweedFS S3 HTTP ${s3Status}`);
console.log(`  ${mailStatus === 200 ? "ok" : "fail"}  Mailpit HTTP ${mailStatus}`);
if (!postgresOk) markFailed("PostgreSQL 无法从宿主机连接");
if (!valkeyOk) markFailed("Valkey 无法从宿主机连接");
if (seaweedStatus === 0) markFailed("SeaweedFS master 无法从宿主机访问");
if (s3Status === 0) markFailed("SeaweedFS S3 无法从宿主机访问");
if (mailStatus !== 200) markFailed("Mailpit 健康检查未返回 200");

const apiBaseUrl = process.env.API_BASE_URL;
if (apiBaseUrl) {
  const healthUrl = new URL("/health", apiBaseUrl);
  const status = await probeHttp(healthUrl);
  if (status === 200) {
    console.log(`\nAPI ${healthUrl} 返回 200`);
  } else if (status === 0) {
    console.log(`\nAPI 未启动。基础设施已通过。运行 pnpm dev 后可访问 ${healthUrl}`);
  } else {
    console.log(`\nAPI ${healthUrl} 返回 HTTP ${status}`);
    markFailed("API 已启动但健康检查未返回 200");
  }
}

if (failed) {
  console.error("\n断网启动检查未通过。");
  process.exit(1);
}

console.log("\n断网启动检查通过：基础服务健康检查均为 ok。");
