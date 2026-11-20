import { createDb, createPool } from "./client";
import { migrate } from "./migrate";
import { platformMeta, PRODUCT_META_KEY, PRODUCT_META_VALUE } from "./schema";

export async function seed(databaseUrl: string): Promise<void> {
  await migrate(databaseUrl);
  const pool = createPool(databaseUrl);
  try {
    const db = createDb(pool);
    await db
      .insert(platformMeta)
      .values({ key: PRODUCT_META_KEY, value: PRODUCT_META_VALUE })
      .onConflictDoUpdate({
        target: platformMeta.key,
        set: { value: PRODUCT_META_VALUE, updatedAt: new Date() },
      });
  } finally {
    await pool.end();
  }
}
