import { readFileSync } from "node:fs";
import { join } from "node:path";
import { getTableName } from "drizzle-orm";
import { describe, expect, it } from "vitest";
import { repositoryRoot, statements } from "./migrate";
import { EXPECTED_SCHEMA_VERSION, platformMeta, SCHEMA_VERSION_KEY } from "./schema";

describe("platform metadata migration", () => {
  it("表名和迁移文件一致", () => {
    const sql = readFileSync(
      join(repositoryRoot(), "infrastructure", "database", "migrations", "0001_platform_meta.sql"),
      "utf8",
    );
    expect(getTableName(platformMeta)).toBe("platform_meta");
    expect(sql).toContain(SCHEMA_VERSION_KEY);
    expect(sql).toContain(`'${EXPECTED_SCHEMA_VERSION}'`);
    expect(statements(sql)).toHaveLength(2);
  });
});
