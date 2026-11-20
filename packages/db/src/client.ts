import { drizzle, type NodePgDatabase } from "drizzle-orm/node-postgres";
import { Pool } from "pg";
import * as schema from "./schema";

export function createPool(databaseUrl: string): Pool {
  const pool = new Pool({
    connectionString: databaseUrl,
    options: "-c timezone=UTC",
    max: 10,
  });
  pool.on("error", (error: Error) => {
    console.error(JSON.stringify({ level: "error", service: "db", msg: error.message }));
  });
  return pool;
}

export function createDb(pool: Pool): NodePgDatabase<typeof schema> {
  return drizzle(pool, { schema });
}

export type Database = NodePgDatabase<typeof schema>;
