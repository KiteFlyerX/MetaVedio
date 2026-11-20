import { spawnSync } from "node:child_process";
import { copyFileSync, existsSync } from "node:fs";
import { dirname, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const root = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const composeRelative = "infrastructure/docker/compose.dev.yml";
const envPath = resolve(root, ".env");
const examplePath = resolve(root, ".env.example");

export function ensureLocalEnv() {
  if (!existsSync(envPath)) {
    copyFileSync(examplePath, envPath);
    console.log("已根据 .env.example 创建 .env。这些值只用于本地开发。");
  }
}

function commandWorks(command, args) {
  const result = spawnSync(command, args, { stdio: "ignore", windowsHide: true });
  return result.status === 0;
}

function toWslPath(windowsPath) {
  const result = spawnSync("wsl", ["-e", "wslpath", "-a", windowsPath], {
    encoding: "utf8",
    windowsHide: true,
  });
  if (result.status !== 0) {
    throw new Error(result.stderr || "无法把仓库路径转换到 WSL");
  }
  return result.stdout.trim();
}

export function compose(args, options = {}) {
  ensureLocalEnv();
  const stdio = options.stdio ?? "inherit";
  const encoding = options.encoding;

  if (commandWorks("docker", ["version"])) {
    return spawnSync(
      "docker",
      ["compose", "--env-file", envPath, "-f", resolve(root, composeRelative), ...args],
      { stdio, encoding, cwd: root, windowsHide: true },
    );
  }

  if (commandWorks("wsl", ["-e", "docker", "version"])) {
    const wslRoot = toWslPath(root);
    return spawnSync(
      "wsl",
      [
        "-e",
        "docker",
        "compose",
        "--env-file",
        `${wslRoot}/.env`,
        "-f",
        `${wslRoot}/${composeRelative}`,
        ...args,
      ],
      { stdio, encoding, windowsHide: true },
    );
  }

  return {
    status: 1,
    stdout: "",
    stderr: "未找到 Docker。请安装 Docker，或在 WSL 中提供 docker 命令。",
    error: new Error("docker not found"),
  };
}
