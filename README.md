# Electronic Hollywood

开源 3D 虚拟世界创作、资产共享和漫剧拍摄平台。本地版支持账户注册、登录、个人资料、私有资产草稿和 UE 个人访问令牌。

产品需求见 `docs/Electronic_Hollywood_V1.0_PRD.md`。阶段说明见 `docs/DEVELOPMENT_PLAN.md`。

## 环境

- Node.js 24.7 或更高的 24.x 版本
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

## 账户和权限

已有本地数据库升级时，先执行 `pnpm db:migrate`，再重启 API。打开 `http://localhost:3000/account` 注册和登录。浏览器访问地址应与 `WEB_ORIGIN` 一致，默认 Web 和 API 都使用 `localhost`，便于发送会话 Cookie。

新注册账户默认为普通用户。运维人员有数据库连接权限时，可用以下 PowerShell 命令授予管理员角色。将 `admin` 改为 `user` 可撤销管理员权限。

```powershell
$env:EH_ACCOUNT_EMAIL = "admin@example.com"
$env:EH_ACCOUNT_ROLE = "admin"
pnpm db:user-role
```

管理员可在账户页读取最近 100 条审计记录。私有草稿的读取权限仍归资源所有者。Web 登录凭证包含 15 分钟访问 JWT 和 7 天有效期的可轮换 HttpOnly 刷新 Cookie。UE 令牌有效期为 24 小时，可在账户页撤销。

UE 接入步骤见 [插件说明](unreal/ElectronicHollywoodAuth/README.md)。阶段 2 的私有草稿保存名称和所有者，用于验证权限。正式资产及文件入库在后续阶段实现。

数据库卷一旦用旧密码初始化，只改 `.env` 不会更新密码。需要清空本地数据时执行：

```bash
node scripts/compose.mjs down -v
```
