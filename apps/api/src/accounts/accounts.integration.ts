import "reflect-metadata";
import { NestFactory } from "@nestjs/core";
import { accountSessions, auditLogs, createDb, createPool, migrate, setUserRole, users } from "@eh/db";
import { loadApiEnv } from "@eh/shared-types";
import { and, eq, inArray } from "drizzle-orm";
import { randomUUID } from "node:crypto";
import type { AddressInfo } from "node:net";
import { afterAll, beforeAll, expect, it } from "vitest";
import { AppModule } from "../app.module";

const env = loadApiEnv(process.env);
let app: Awaited<ReturnType<typeof NestFactory.create>> | undefined;
let baseUrl: string;
const pool = createPool(env.DATABASE_URL);
const db = createDb(pool);
const fixtures = [`phase2-${randomUUID()}@example.com`, `phase2-${randomUUID()}@example.com`] as const;
const password = "integration-only-passphrase";

beforeAll(async () => {
  await migrate(env.DATABASE_URL);
  app = await NestFactory.create(AppModule.register({ ...env, LOG_LEVEL: "fatal" }), { logger: false });
  await app.listen(0, "127.0.0.1");
  baseUrl = `http://127.0.0.1:${(app.getHttpServer().address() as AddressInfo).port}`;
});

afterAll(async () => {
  try {
    const ids = (await db.select({ id: users.id }).from(users).where(inArray(users.email, [...fixtures]))).map(({ id }) => id);
    if (ids.length) {
      await db.delete(auditLogs).where(inArray(auditLogs.resourceId, ids));
      await db.delete(auditLogs).where(inArray(auditLogs.actorId, ids));
      await db.delete(users).where(inArray(users.id, ids));
    }
  } finally {
    await app?.close();
    await pool.end();
  }
});

function request(path: string, options: { method?: string; token?: string; cookie?: string; body?: object; origin?: string } = {}) {
  const headers = new Headers({ Origin: options.origin ?? new URL(env.WEB_ORIGIN).origin });
  if (options.token) headers.set("Authorization", `Bearer ${options.token}`);
  if (options.cookie) headers.set("Cookie", options.cookie);
  if (options.body) headers.set("Content-Type", "application/json");
  return fetch(baseUrl + path, { method: options.method, headers, body: options.body && JSON.stringify(options.body) });
}

async function session(response: Response) {
  expect(response.status).toBe(200);
  const cookie = response.headers.get("set-cookie");
  expect(cookie).toMatch(/HttpOnly; SameSite=Strict/);
  const { accessToken } = await response.json() as { accessToken: string };
  return { token: accessToken, cookie: cookie!.split(";")[0]! };
}

it("enforces session rotation, account roles, and private draft ownership for Web and UE", async () => {
  const register = (email: string) => request("/auth/register", {
    method: "POST", body: { email, displayName: "本地测试", password },
  });
  const ownerRegistration = await register(fixtures[0].toUpperCase());
  expect(ownerRegistration.status).toBe(201);
  const owner = await ownerRegistration.json() as { id: string; email: string; role: string };
  expect(owner).toMatchObject({ email: fixtures[0], role: "user" });
  expect(owner).not.toHaveProperty("passwordHash");
  expect((await register(fixtures[0])).status).toBe(409);
  expect((await register(fixtures[1])).status).toBe(201);

  const login = (email: string) => request("/auth/login", { method: "POST", body: { email, password } });
  const initial = await session(await login(fixtures[0]));
  const visitor = await session(await login(fixtures[1]));
  expect((await request("/users/me")).status).toBe(401);
  const changed = await request("/users/me", { method: "PATCH", token: initial.token, body: { displayName: "更新后" } });
  expect(changed.status).toBe(200);
  expect(await changed.json()).toMatchObject({ displayName: "更新后" });
  expect((await request("/auth/refresh", { method: "POST", cookie: initial.cookie, origin: "https://example.org" })).status).toBe(403);

  const rotations = await Promise.all([1, 2].map(() => request("/auth/refresh", { method: "POST", cookie: initial.cookie })));
  expect(rotations.map(({ status }) => status).sort()).toEqual([200, 401]);
  const current = await session(rotations.find(({ status }) => status === 200)!);
  const created = await request("/private-asset-drafts", { method: "POST", token: current.token, body: { name: "私有场景" } });
  expect(created.status).toBe(201);
  const item = await created.json() as { id: string; name: string };
  const path = `/private-asset-drafts/${item.id}`;
  expect((await request(path, { token: current.token })).status).toBe(200);
  expect((await request(path, { token: visitor.token })).status).toBe(404);
  expect(await (await request("/private-asset-drafts", { token: visitor.token })).json()).toEqual([]);

  expect((await request("/admin/audit-logs", { token: visitor.token })).status).toBe(403);
  await setUserRole(env.DATABASE_URL, fixtures[1], "admin");
  const audit = await request("/admin/audit-logs", { token: visitor.token });
  expect(audit.status).toBe(200);
  expect(await audit.json()).toContainEqual(expect.objectContaining({
    action: "private_asset_draft.create", actorId: owner.id, resourceId: item.id,
  }));
  expect((await request(path, { token: visitor.token })).status).toBe(404);

  const issue = () => request("/auth/ue-tokens", { method: "POST", token: current.token });
  const issued = await issue();
  expect(issued.status).toBe(201);
  const ue = await issued.json() as { id: string; token: string };
  expect((await request("/ue" + path)).status).toBe(401);
  expect((await request("/ue" + path, { token: current.token })).status).toBe(401);
  expect((await request("/users/me", { token: ue.token })).status).toBe(401);
  expect(await (await request("/ue/private-asset-drafts", { token: ue.token })).json()).toEqual([item]);

  const revoke = `/auth/ue-tokens/${ue.id}`;
  expect((await request(revoke, { method: "DELETE", token: visitor.token })).status).toBe(404);
  expect((await request(revoke, { method: "DELETE", token: current.token })).status).toBe(204);
  expect((await request("/ue" + path, { token: ue.token })).status).toBe(401);

  const expired = await (await issue()).json() as { id: string; token: string };
  await db.update(accountSessions).set({ expiresAt: new Date(0) })
    .where(and(eq(accountSessions.id, expired.id), eq(accountSessions.userId, owner.id)));
  expect((await request("/ue" + path, { token: expired.token })).status).toBe(401);

  expect((await request("/auth/logout", { method: "POST", cookie: current.cookie })).status).toBe(204);
  expect((await request("/users/me", { token: current.token })).status).toBe(401);
  expect((await request("/auth/refresh", { method: "POST", cookie: current.cookie })).status).toBe(401);
});
