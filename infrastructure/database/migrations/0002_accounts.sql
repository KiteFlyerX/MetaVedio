create table users (
  id uuid primary key default gen_random_uuid(),
  email text not null unique,
  display_name text not null,
  password_hash text not null,
  role text not null default 'user' check (role in ('user', 'admin')),
  created_at timestamptz not null default now()
);
create table account_sessions (
  id uuid primary key default gen_random_uuid(),
  user_id uuid not null references users(id) on delete cascade,
  token_hash text not null unique,
  kind text not null check (kind in ('web', 'ue')),
  expires_at timestamptz not null
);
create index account_sessions_user_kind_idx on account_sessions (user_id, kind);
create table private_asset_drafts (
  id uuid primary key default gen_random_uuid(),
  owner_id uuid not null references users(id) on delete cascade,
  name text not null
);
create index private_asset_drafts_owner_idx on private_asset_drafts (owner_id, id);
create table audit_logs (
  id uuid primary key default gen_random_uuid(),
  actor_id uuid references users(id) on delete set null,
  action text not null,
  resource_id uuid,
  created_at timestamptz not null default now()
);
create index audit_logs_order_idx on audit_logs (created_at desc, id desc);
update platform_meta set value = '2', updated_at = now() where key = 'schema_version';
