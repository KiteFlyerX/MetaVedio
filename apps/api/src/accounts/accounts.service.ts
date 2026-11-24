import { ConflictException, Inject, Injectable, NotFoundException, UnauthorizedException } from "@nestjs/common";
import { accountSessions, auditLogs, privateAssetDrafts, publicUser, users, type Database } from "@eh/db";
import type { ApiEnv } from "@eh/shared-types";
import { and, desc, eq, gt } from "drizzle-orm";
import { DB, ENV } from "../tokens";
import {
  ACCESS_SECONDS, REFRESH_SECONDS, UE_SECONDS, accessToken, hashPassword, opaqueToken,
  readAccessToken, tokenDigest, verifyPassword,
} from "./credentials";

const validRefresh = /^ehr_[A-Za-z0-9_-]{43}$/;
const validUe = /^ehu_[A-Za-z0-9_-]{43}$/;
const draftFields = { id: privateAssetDrafts.id, name: privateAssetDrafts.name };
type Transaction = Parameters<Parameters<Database["transaction"]>[0]>[0];

@Injectable()
export class AccountsService {
  constructor(@Inject(DB) private readonly db: Database, @Inject(ENV) private readonly env: ApiEnv) {}

  async register(email: string, displayName: string, password: string) {
    const passwordHash = await hashPassword(password);
    return this.db.transaction(async (tx) => {
      const [user] = await tx.insert(users).values({ email, displayName, passwordHash })
        .onConflictDoNothing({ target: users.email }).returning(publicUser);
      if (!user) throw new ConflictException("邮箱已注册");
      await this.audit(tx, user.id, "account.register");
      return user;
    });
  }

  async login(email: string, password: string) {
    const [user] = await this.db.select({ id: users.id, passwordHash: users.passwordHash })
      .from(users).where(eq(users.email, email));
    if (!await verifyPassword(password, user?.passwordHash) || !user) {
      throw new UnauthorizedException("邮箱或密码错误");
    }
    return this.db.transaction(async (tx) => {
      const refresh = opaqueToken("ehr_");
      const expiresAt = this.expiresIn(REFRESH_SECONDS);
      const [session] = await tx.insert(accountSessions).values({
        userId: user.id, kind: "web", tokenHash: this.digest(refresh), expiresAt,
      }).returning({ id: accountSessions.id });
      if (!session) throw new Error("会话创建失败");
      await this.audit(tx, user.id, "session.login", session.id);
      return this.webTokens(user.id, session.id, refresh, expiresAt);
    });
  }

  async refresh(current: string) {
    if (!validRefresh.test(current)) throw new UnauthorizedException("请重新登录");
    const refresh = opaqueToken("ehr_");
    const [session] = await this.db.update(accountSessions).set({ tokenHash: this.digest(refresh) })
      .where(and(eq(accountSessions.kind, "web"), eq(accountSessions.tokenHash, this.digest(current)),
        gt(accountSessions.expiresAt, new Date())))
      .returning({ id: accountSessions.id, userId: accountSessions.userId, expiresAt: accountSessions.expiresAt });
    if (!session) throw new UnauthorizedException("请重新登录");
    return this.webTokens(session.userId, session.id, refresh, session.expiresAt);
  }

  async logout(refresh: string) {
    if (!validRefresh.test(refresh)) return;
    await this.db.transaction(async (tx) => {
      const [session] = await tx.delete(accountSessions).where(and(
        eq(accountSessions.kind, "web"), eq(accountSessions.tokenHash, this.digest(refresh)),
      )).returning({ id: accountSessions.id, userId: accountSessions.userId });
      if (session) await this.audit(tx, session.userId, "session.logout", session.id);
    });
  }

  async authenticate(token: string, kind: "web" | "ue") {
    const jwt = kind === "web" ? readAccessToken(token, this.env.JWT_ACCESS_SECRET) : undefined;
    const match = jwt
      ? and(eq(accountSessions.id, jwt.sid), eq(users.id, jwt.sub))
      : kind === "ue" && validUe.test(token) ? eq(accountSessions.tokenHash, this.digest(token)) : undefined;
    if (!match) throw new UnauthorizedException("请重新登录");
    const [user] = await this.db.select(publicUser).from(accountSessions)
      .innerJoin(users, eq(accountSessions.userId, users.id))
      .where(and(match, eq(accountSessions.kind, kind), gt(accountSessions.expiresAt, new Date())));
    if (!user) throw new UnauthorizedException("请重新登录");
    return user;
  }

  async updateProfile(userId: string, displayName: string) {
    return this.db.transaction(async (tx) => {
      const [user] = await tx.update(users).set({ displayName }).where(eq(users.id, userId)).returning(publicUser);
      if (!user) throw new UnauthorizedException("请重新登录");
      await this.audit(tx, userId, "profile.update");
      return user;
    });
  }

  async issueUeToken(userId: string) {
    return this.db.transaction(async (tx) => {
      const token = opaqueToken("ehu_");
      const expiresAt = this.expiresIn(UE_SECONDS);
      const [session] = await tx.insert(accountSessions).values({
        userId, kind: "ue", tokenHash: this.digest(token), expiresAt,
      }).returning({ id: accountSessions.id });
      if (!session) throw new Error("UE 令牌创建失败");
      await this.audit(tx, userId, "ue_token.issue", session.id);
      return { id: session.id, token, expiresAt };
    });
  }

  listUeTokens(userId: string) {
    return this.db.select({ id: accountSessions.id, expiresAt: accountSessions.expiresAt }).from(accountSessions)
      .where(and(eq(accountSessions.userId, userId), eq(accountSessions.kind, "ue"),
        gt(accountSessions.expiresAt, new Date())))
      .orderBy(desc(accountSessions.expiresAt), desc(accountSessions.id)).limit(100);
  }

  async revokeUeToken(userId: string, id: string) {
    await this.db.transaction(async (tx) => {
      const [removed] = await tx.delete(accountSessions).where(and(
        eq(accountSessions.id, id), eq(accountSessions.userId, userId), eq(accountSessions.kind, "ue"),
      )).returning({ id: accountSessions.id });
      if (!removed) throw new NotFoundException();
      await this.audit(tx, userId, "ue_token.revoke", id);
    });
  }

  async createDraft(userId: string, name: string) {
    return this.db.transaction(async (tx) => {
      const [draft] = await tx.insert(privateAssetDrafts).values({ ownerId: userId, name }).returning(draftFields);
      if (!draft) throw new Error("草稿创建失败");
      await this.audit(tx, userId, "private_asset_draft.create", draft.id);
      return draft;
    });
  }

  listDrafts(userId: string) {
    return this.db.select(draftFields).from(privateAssetDrafts).where(eq(privateAssetDrafts.ownerId, userId))
      .orderBy(privateAssetDrafts.id).limit(100);
  }

  async getDraft(userId: string, id: string) {
    const [draft] = await this.db.select(draftFields).from(privateAssetDrafts)
      .where(and(eq(privateAssetDrafts.id, id), eq(privateAssetDrafts.ownerId, userId)));
    if (!draft) throw new NotFoundException();
    return draft;
  }

  recentAudit() {
    return this.db.select().from(auditLogs).orderBy(desc(auditLogs.createdAt), desc(auditLogs.id)).limit(100);
  }

  private audit(tx: Transaction, actorId: string, action: string, resourceId?: string) {
    return tx.insert(auditLogs).values({ actorId, action, resourceId });
  }

  private digest(token: string) {
    return tokenDigest(token, this.env.JWT_REFRESH_SECRET);
  }

  private expiresIn(seconds: number) {
    return new Date(Date.now() + seconds * 1000);
  }

  private webTokens(userId: string, sessionId: string, refresh: string, expiresAt: Date) {
    return { access: accessToken(userId, sessionId, this.env.JWT_ACCESS_SECRET), expiresIn: ACCESS_SECONDS,
      refresh, expiresAt };
  }
}
