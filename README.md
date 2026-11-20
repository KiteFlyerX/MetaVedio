# Electronic Hollywood

开源 3D 虚拟世界创作、资产共享和漫剧拍摄平台。当前仓库是本地离线版的阶段 1：Web、API、Worker、PostgreSQL、Valkey、SeaweedFS 和 Mailpit 可以在一台机器上启动。

产品需求见 `docs/Electronic_Hollywood_V1.0_PRD.md`。阶段说明见 `docs/DEVELOPMENT_PLAN.md`。

## 环境

- Node.js 24
- pnpm 10.20.0（`corepack enable` 后由 `packageManager` 字段启用）
- Docker Compose v2

Windows 上如果 `docker` 不在 PATH 里，但 WSL 里有 Docker Engine，根目录脚本会自动改用 `wsl docker`。

## 第一次启动

```bash
pnpm install
pnpm infra:up
pnpm db:migrate
pnpm db:seed
pnpm dev
```

`pnpm infra:up` 在缺少 `.env` 时会用 `.env.example` 创建它。示例里的密码和对象存储密钥只用于本机 Compose，不能用于共享环境。

| 服务 | 地址 |
|---|---|
| Web | http://localhost:3000 |
| API | http://localhost:4000/health |
| Swagger | http://localhost:4000/api/docs |
| PostgreSQL | localhost:5432（`POSTGRES_PORT` 可改；本机若 5432 已被占用，把 `.env` 里的端口和 `DATABASE_URL` 一起改掉） |
| Valkey | localhost:6379 |
| SeaweedFS S3 | http://localhost:8333 |
| Mailpit | http://localhost:8025 |

## 常用命令

```bash
pnpm test
pnpm test:integration
pnpm typecheck
pnpm build
pnpm check:offline
pnpm infra:down
```

`pnpm test` 不连接数据库。`pnpm test:integration` 会迁移数据库，并对 PostgreSQL、Valkey 和 SeaweedFS 做真实读写。

`pnpm check:offline` 使用已经存在的镜像执行 `docker compose up --pull never`，并确认四个基础服务的健康检查都是 ok。它不会主动断开网络。断网验收时，先拉取镜像，再断开网络，然后运行这个命令。

## 阶段 1 的边界

- Worker 只向 Valkey 写心跳，不消费业务任务。
- API 只有健康检查和 Swagger。注册登录从阶段 2 开始。
- 资产 Manifest 的 JSON Schema 从阶段 3 开始。
- UE5 工程、资产挂载和命令行渲染属于阶段 1′，本阶段没有创建虚幻工程，也没有在真实引擎上验证。

数据库卷一旦用旧密码初始化，只改 `.env` 不会更新密码。需要清空本地数据时执行：

```bash
node scripts/compose.mjs down -v
```
