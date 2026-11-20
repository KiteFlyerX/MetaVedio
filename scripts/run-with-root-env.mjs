import { copyFileSync, existsSync, readFileSync } from "node:fs";
import { spawn } from "node:child_process";
import { dirname, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { applyEnvText } from "./parse-env.mjs";

const root = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const envPath = resolve(root, ".env");
const examplePath = resolve(root, ".env.example");

if (!existsSync(envPath)) {
  copyFileSync(examplePath, envPath);
  console.log("已根据 .env.example 创建 .env。这些值只用于本地开发。");
}

applyEnvText(readFileSync(envPath, "utf8"));
process.env.NEXT_TELEMETRY_DISABLED ??= "1";

const [command, ...args] = process.argv.slice(2);
if (!command) {
  console.error("用法: node scripts/run-with-root-env.mjs <command> [args...]");
  process.exit(1);
}

function quoteArg(value) {
  if (!/[\s"]/.test(value)) return value;
  return `"${value.replaceAll('"', '\\"')}"`;
}

const child =
  process.platform === "win32"
    ? spawn([command, ...args].map(quoteArg).join(" "), {
        stdio: "inherit",
        shell: true,
        env: process.env,
        cwd: process.cwd(),
        windowsHide: true,
      })
    : spawn(command, args, {
        stdio: "inherit",
        env: process.env,
        cwd: process.cwd(),
        windowsHide: true,
      });

child.on("exit", (code) => process.exit(code ?? 1));
child.on("error", (error) => {
  console.error(error.message);
  process.exit(1);
});
