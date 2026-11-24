import { and, eq, ne } from "drizzle-orm";
import { auditLogs, users } from "./accounts";
import { createDb, createPool } from "./client";

export async function setUserRole(databaseUrl: string, email: string | undefined, role: string | undefined) {
  if (!email?.trim() || (role !== "admin" && role !== "user")) {
    throw new Error("请设置 EH_ACCOUNT_EMAIL 和 EH_ACCOUNT_ROLE（admin 或 user）");
  }
  const accountEmail = email.trim().toLowerCase();
  const pool = createPool(databaseUrl);
  try {
    return await createDb(pool).transaction(async (tx) => {
      const [updated] = await tx.update(users).set({ role })
        .where(and(eq(users.email, accountEmail), ne(users.role, role))).returning({ id: users.id });
      if (updated) {
        // 空 actorId 表示通过数据库运维命令执行。
        await tx.insert(auditLogs).values({ action: `account.role.${role}`, resourceId: updated.id });
        return "updated";
      }
      const [user] = await tx.select({ id: users.id }).from(users).where(eq(users.email, accountEmail));
      if (!user) throw new Error("账户不存在");
      return "unchanged";
    });
  } finally {
    await pool.end();
  }
}
