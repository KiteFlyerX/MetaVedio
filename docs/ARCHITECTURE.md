# 架构

阶段 1 锁定本地离线版的运行边界。业务模块按 `docs/DEVELOPMENT_PLAN.md` 后续加入。

## 进程

| 进程 | 运行位置 | 职责 |
|---|---|---|
| Web | 宿主机，`pnpm dev` | Next.js 门户。阶段 1 只展示 API 健康检查 |
| API | 宿主机，`pnpm dev` | NestJS。阶段 1 提供 `/health`、`/health/live` 和 `/api/docs` |
| Worker | 宿主机，`pnpm dev` | 连接 Valkey 并写心跳。业务队列从阶段 3′ 开始 |
| PostgreSQL、Valkey、SeaweedFS、Mailpit | Docker Compose | 元数据、缓存与队列、对象存储、开发邮件 |

UE5 Editor 和节点代理不在这个阶段里，也不放进 Compose。它们以后只调用 API 和 S3，不直接连接数据库。

## 约束

- 文件访问走 S3 API。API 用 AWS SDK 连接 `S3_ENDPOINT`，本地是 SeaweedFS，上云时换成云厂商端点。
- 地址来自环境变量：`API_BASE_URL`、`WEB_ORIGIN`、`DATABASE_URL`、`REDIS_URL`、`S3_ENDPOINT`。
- API 启动前用 Zod 校验环境变量，缺项时直接退出并打印变量名。
- 日志使用 pino 的 JSON 行，时间是 UTC。健康检查的 `time` 也是 UTC。
- 页面不使用 `next/font/google`，不引用 CDN。界面字体使用操作系统已安装的字体。
- Next.js 遥测通过 `NEXT_TELEMETRY_DISABLED=1` 关闭。Mailpit 关闭了版本更新检查。

## 版本锁定

具体 npm 版本以 `pnpm-lock.yaml` 为准。基础设施镜像在 `infrastructure/docker/compose.dev.yml` 里同时锁定标签和摘要。

| 组件 | 阶段 1 选择 |
|---|---|
| Node.js | 24 |
| pnpm | 10.20.0 |
| Next.js / React | 16.4.6 / 19.3.1 |
| NestJS | 11.2.11，Swagger 11.4.8。不在本阶段升级到已发布的 12 |
| PostgreSQL | 17.6 |
| Valkey | 8.1 镜像，容器内版本 8.1.12 |
| SeaweedFS | 3.97 |
| Mailpit | v1.27 |
| 对象存储客户端 | AWS SDK for JavaScript v3 |
| ORM | Drizzle |

选择 Valkey 而不是 Redis，是为了让缓存和队列组件使用 BSD 许可证。平台代码许可证是 Apache-2.0。
