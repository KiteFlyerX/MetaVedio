import { existsSync } from "node:fs";
import { readdir, readFile } from "node:fs/promises";
import { dirname, join } from "node:path";
import { createPool } from "./client";

export function repositoryRoot(): string {
  const starts = [process.cwd()];
  const entry = process.argv[1];
  if (entry) starts.push(dirname(entry));
  for (const start of starts) {
    let current = start;
    while (true) {
      if (existsSync(join(current, "pnpm-workspace.yaml"))) return current;
      const parent = dirname(current);
      if (parent === current) break;
      current = parent;
    }
  }
  throw new Error("找不到仓库根目录");
}

export function statements(sql: string): string[] {
  return sql
    .split(/;\s*(?:\r?\n|$)/)
    .map((part) => part.trim())
    .filter((part) => part.length > 0 && !part.split(/\r?\n/).every((line) => {
      const trimmed = line.trim();
      return trimmed === "" || trimmed.startsWith("--");
    }));
}

export async function migrate(databaseUrl: string): Promise<string[]> {
  const pool = createPool(databaseUrl);
  const applied: string[] = [];
  const migrationsDir = join(repositoryRoot(), "infrastructure", "database", "migrations");
  try {
    await pool.query(`
      create table if not exists schema_migrations (
        id text primary key,
        applied_at timestamptz not null default now()
      )
    `);
    const files = (await readdir(migrationsDir)).filter((file) => file.endsWith(".sql")).sort();
    for (const file of files) {
      const existing = await pool.query("select 1 from schema_migrations where id = $1", [file]);
      if (existing.rowCount) continue;
      const sql = await readFile(join(migrationsDir, file), "utf8");
      const client = await pool.connect();
      try {
        await client.query("begin");
        for (const statement of statements(sql)) {
          await client.query(statement);
        }
        await client.query("insert into schema_migrations (id) values ($1)", [file]);
        await client.query("commit");
        applied.push(file);
      } catch (error) {
        await client.query("rollback");
        throw error;
      } finally {
        client.release();
      }
    }
    return applied;
  } finally {
    await pool.end();
  }
}
