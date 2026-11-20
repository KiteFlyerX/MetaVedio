# 数据库

PostgreSQL 只保存元数据。3D 文件、贴图和视频放在对象存储。主键从阶段 2 开始使用 UUID。时间存 UTC。

阶段 1 只有一张业务表，用来证明迁移和连接是通的。PRD 第 14 章列出的用户、资产、项目和镜头表从阶段 2 起按阶段加入，不在这里预建空表。

## platform_meta

| 列 | 类型 | 说明 |
|---|---|---|
| key | text，主键 | 元数据名 |
| value | text | 元数据值 |
| updated_at | timestamptz | 更新时间，默认 `now()` |

迁移 `0001_platform_meta.sql` 写入 `schema_version=1`。种子命令再写入 `product=electronic-hollywood`。已应用的迁移记录在 `schema_migrations`。

健康检查读取 `schema_version`。值不是 `1` 时，`/health` 返回 503。

资产版本一旦发布就不可覆盖。这个约束会在阶段 3 的 `asset_versions` 上实现。
