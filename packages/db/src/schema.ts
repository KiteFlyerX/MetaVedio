import { pgTable, text, timestamp } from "drizzle-orm/pg-core";

export const SCHEMA_VERSION_KEY = "schema_version";
export const INITIAL_SCHEMA_VERSION = "1";
export const EXPECTED_SCHEMA_VERSION = "2";
export const PRODUCT_META_KEY = "product";
export const PRODUCT_META_VALUE = "electronic-hollywood";

export const platformMeta = pgTable("platform_meta", {
  key: text("key").primaryKey(),
  value: text("value").notNull(),
  updatedAt: timestamp("updated_at", { withTimezone: true, mode: "date" }).notNull().defaultNow(),
});
