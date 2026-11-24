# 数据库

PostgreSQL 只保存元数据。3D 文件、贴图和视频放在对象存储。主键从阶段 2 开始使用 UUID。时间存 UTC。

## platform_meta

| 列 | 类型 | 说明 |
|---|---|---|
| key | text，主键 | 元数据名 |
| value | text | 元数据值 |
| updated_at | timestamptz | 更新时间，默认 `now()` |

迁移 `0001_platform_meta.sql` 写入 `schema_version=1`。种子命令再写入 `product=electronic-hollywood`。已应用的迁移记录在 `schema_migrations`。

阶段 2 的迁移 `0002_accounts.sql` 将 `schema_version` 更新为 `2`。API 的就绪检查要求数据库为这个版本。

## 账户数据

- `users` 保存邮箱、显示名称、密码哈希和角色。
- `account_sessions` 保存 Web 刷新令牌和 UE 个人访问令牌的摘要、种类及有效期。
- `private_asset_drafts` 保存草稿名称和所有者。
- `audit_logs` 保存操作者、操作、相关记录 ID 和 UTC 时间。通过数据库命令调整角色的记录不含账户操作者。

资产版本一旦发布就不可覆盖。这个约束会在阶段 3 的 `asset_versions` 上实现。
