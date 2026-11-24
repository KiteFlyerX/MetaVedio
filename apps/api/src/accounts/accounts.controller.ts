import {
  BadRequestException, Body, Controller, Delete, ForbiddenException, Get, HttpCode, HttpException,
  Inject, Param, Patch, Post, Req, Res, UnauthorizedException,
} from "@nestjs/common";
import { ApiBearerAuth, ApiBody, ApiTags } from "@nestjs/swagger";
import type { ApiEnv } from "@eh/shared-types";
import type Redis from "ioredis";
import { z } from "zod";
import { ENV, REDIS } from "../tokens";
import { AccountsService } from "./accounts.service";

interface Request {
  ip: string;
  headers: { origin?: string; cookie?: string; authorization?: string };
}

interface Response {
  setHeader(name: string, value: string): void;
}

const email = z.string().trim().toLowerCase().max(254).pipe(z.email());
const displayName = z.string().trim().min(1).max(80);
const credentials = z.strictObject({ email, password: z.string().min(1).max(128) });
const registration = credentials.extend({ displayName, password: z.string().min(12).max(128) });
const profile = z.strictObject({ displayName });
const draft = z.strictObject({ name: z.string().trim().min(1).max(160) });
const idSchema = z.uuid();
const cookieName = "eh_refresh";
const loginFields = { email: { type: "string", format: "email" }, password: { type: "string", format: "password" } };

function parse<T>(schema: z.ZodType<T>, value: unknown): T {
  const result = schema.safeParse(value);
  if (!result.success) throw new BadRequestException("参数格式无效");
  return result.data;
}

function bearer(req: Request): string {
  const value = req.headers.authorization?.match(/^Bearer (\S+)$/i)?.[1];
  if (!value) throw new UnauthorizedException("请重新登录");
  return value;
}

function refreshCookie(req: Request): string {
  return req.headers.cookie?.match(/(?:^|;\s*)eh_refresh=([^;]*)/)?.[1] ?? "";
}

@ApiTags("accounts")
@Controller()
export class AccountsController {
  constructor(
    @Inject(AccountsService) private readonly accounts: AccountsService,
    @Inject(ENV) private readonly env: ApiEnv,
    @Inject(REDIS) private readonly redis: Redis,
  ) {}

  @Post("auth/register")
  @ApiBody({ schema: { type: "object", required: ["email", "password", "displayName"],
    properties: { ...loginFields, displayName: { type: "string" } } } })
  async register(@Req() req: Request, @Body() body: unknown) {
    const input = parse(registration, body);
    await this.throttle(req, "register", 10);
    return this.accounts.register(input.email, input.displayName, input.password);
  }

  @Post("auth/login")
  @HttpCode(200)
  @ApiBody({ schema: { type: "object", required: ["email", "password"], properties: loginFields } })
  async login(@Req() req: Request, @Res({ passthrough: true }) res: Response, @Body() body: unknown) {
    this.checkOrigin(req);
    const input = parse(credentials, body);
    await this.throttle(req, "login", 20);
    return this.sendSession(res, await this.accounts.login(input.email, input.password));
  }

  @Post("auth/refresh")
  @HttpCode(200)
  async refresh(@Req() req: Request, @Res({ passthrough: true }) res: Response) {
    this.checkOrigin(req);
    return this.sendSession(res, await this.accounts.refresh(refreshCookie(req)));
  }

  @Post("auth/logout")
  @HttpCode(204)
  async logout(@Req() req: Request, @Res({ passthrough: true }) res: Response) {
    this.checkOrigin(req);
    await this.accounts.logout(refreshCookie(req));
    this.setCookie(res, "", 0);
  }

  @Get("users/me")
  @ApiBearerAuth()
  me(@Req() req: Request) {
    return this.accounts.authenticate(bearer(req), "web");
  }

  @Patch("users/me")
  @ApiBearerAuth()
  @ApiBody({ schema: { type: "object", required: ["displayName"], properties: { displayName: { type: "string" } } } })
  async update(@Req() req: Request, @Body() body: unknown) {
    const actor = await this.me(req);
    return this.accounts.updateProfile(actor.id, parse(profile, body).displayName);
  }

  @Get("admin/audit-logs")
  @ApiBearerAuth()
  async audit(@Req() req: Request) {
    if ((await this.me(req)).role !== "admin") throw new ForbiddenException();
    return this.accounts.recentAudit();
  }

  @Post("auth/ue-tokens")
  @ApiBearerAuth()
  async issueUeToken(@Req() req: Request, @Res({ passthrough: true }) res: Response) {
    const actor = await this.me(req);
    await this.throttle(req, "ue-token", 20);
    res.setHeader("Cache-Control", "no-store");
    return this.accounts.issueUeToken(actor.id);
  }

  @Get("auth/ue-tokens")
  @ApiBearerAuth()
  async listUeTokens(@Req() req: Request) {
    return this.accounts.listUeTokens((await this.me(req)).id);
  }

  @Delete("auth/ue-tokens/:id")
  @HttpCode(204)
  @ApiBearerAuth()
  async revokeUeToken(@Req() req: Request, @Param("id") id: string) {
    await this.accounts.revokeUeToken((await this.me(req)).id, parse(idSchema, id));
  }

  @Post("private-asset-drafts")
  @ApiBearerAuth()
  @ApiBody({ schema: { type: "object", required: ["name"], properties: { name: { type: "string" } } } })
  async createDraft(@Req() req: Request, @Body() body: unknown) {
    return this.accounts.createDraft((await this.me(req)).id, parse(draft, body).name);
  }

  @Get("private-asset-drafts")
  @ApiBearerAuth()
  async listDrafts(@Req() req: Request) {
    return this.accounts.listDrafts((await this.me(req)).id);
  }

  @Get("private-asset-drafts/:id")
  @ApiBearerAuth()
  async getDraft(@Req() req: Request, @Param("id") id: string) {
    return this.accounts.getDraft((await this.me(req)).id, parse(idSchema, id));
  }

  @Get("ue/private-asset-drafts")
  @ApiBearerAuth("ue")
  async listUeDrafts(@Req() req: Request) {
    const actor = await this.accounts.authenticate(bearer(req), "ue");
    return this.accounts.listDrafts(actor.id);
  }

  @Get("ue/private-asset-drafts/:id")
  @ApiBearerAuth("ue")
  async getUeDraft(@Req() req: Request, @Param("id") id: string) {
    const actor = await this.accounts.authenticate(bearer(req), "ue");
    return this.accounts.getDraft(actor.id, parse(idSchema, id));
  }

  private checkOrigin(req: Request) {
    if (req.headers.origin !== new URL(this.env.WEB_ORIGIN).origin) throw new ForbiddenException();
  }

  private sendSession(res: Response, session: { access: string; expiresIn: number; refresh: string; expiresAt: Date }) {
    this.setCookie(res, session.refresh, Math.max(0, Math.floor((session.expiresAt.getTime() - Date.now()) / 1000)));
    return { accessToken: session.access, expiresIn: session.expiresIn };
  }

  private setCookie(res: Response, value: string, maxAge: number) {
    const secure = this.env.NODE_ENV === "production" || new URL(this.env.API_BASE_URL).protocol === "https:";
    res.setHeader("Cache-Control", "no-store");
    res.setHeader("Set-Cookie", `${cookieName}=${value}; Path=/auth; HttpOnly; SameSite=Strict; Max-Age=${maxAge}${secure ? "; Secure" : ""}`);
  }

  private async throttle(req: Request, action: string, limit: number) {
    const count = await this.redis.eval(
      "local n = redis.call('INCR', KEYS[1]); if n == 1 then redis.call('EXPIRE', KEYS[1], 60) end; return n",
      1, `eh:accounts:rate:${action}:${req.ip}`,
    );
    if (Number(count) > limit) throw new HttpException("请求过于频繁", 429);
  }
}
