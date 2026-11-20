-- 阶段 1 只建立平台元数据。用户、资产和项目表从阶段 2 开始加入。
create table if not exists platform_meta (
  key text primary key,
  value text not null,
  updated_at timestamptz not null default now()
);

insert into platform_meta (key, value)
values ('schema_version', '1')
on conflict (key) do nothing;
