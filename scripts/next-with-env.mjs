import { spawn } from "node:child_process";

const mode = process.argv[2];
if (mode !== "dev" && mode !== "start") {
  console.error("用法: node scripts/next-with-env.mjs dev|start");
  process.exit(1);
}

const origin = process.env.WEB_ORIGIN;
if (!origin) {
  console.error("缺少环境变量 WEB_ORIGIN");
  process.exit(1);
}

const url = new URL(origin);
const port = url.port || (url.protocol === "https:" ? "443" : "80");
const nextCommand = process.platform === "win32" ? `next ${mode} --port ${port}` : "next";
const child =
  process.platform === "win32"
    ? spawn(nextCommand, { stdio: "inherit", shell: true, env: process.env, windowsHide: true })
    : spawn(nextCommand, [mode, "--port", port], {
        stdio: "inherit",
        env: process.env,
        windowsHide: true,
      });

child.on("exit", (code) => process.exit(code ?? 1));
child.on("error", (error) => {
  console.error(error.message);
  process.exit(1);
});
