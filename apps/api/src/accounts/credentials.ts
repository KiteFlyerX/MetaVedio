import { argon2, createHmac, randomBytes, timingSafeEqual } from "node:crypto";
import { z } from "zod";

export const ACCESS_SECONDS = 15 * 60;
export const REFRESH_SECONDS = 7 * 24 * 60 * 60;
export const UE_SECONDS = 24 * 60 * 60;

function derive(password: string, salt: Buffer): Promise<Buffer> {
  return new Promise((resolve, reject) => {
    argon2("argon2id", {
      message: Buffer.from(password), nonce: salt, memory: 19456, passes: 2,
      parallelism: 1, tagLength: 32,
    }, (error, key) => error ? reject(error) : resolve(key));
  });
}

export async function hashPassword(password: string): Promise<string> {
  const salt = randomBytes(16);
  const key = await derive(password, salt);
  return `${salt.toString("hex")}:${key.toString("hex")}`;
}

const dummyHash = "0".repeat(32) + ":" + "0".repeat(64);

export async function verifyPassword(password: string, hash = dummyHash): Promise<boolean> {
  const [salt, key] = hash.split(":");
  if (!salt || !key) return false;
  return safeEqual(await derive(password, Buffer.from(salt, "hex")), Buffer.from(key, "hex"));
}

function safeEqual(left: Buffer, right: Buffer): boolean {
  return left.length === right.length && timingSafeEqual(left, right);
}

export function opaqueToken(prefix: "ehr_" | "ehu_"): string {
  return prefix + randomBytes(32).toString("base64url");
}

export function tokenDigest(token: string, secret: string): string {
  return createHmac("sha256", secret).update(token).digest("hex");
}

const header = Buffer.from('{"alg":"HS256","typ":"JWT"}').toString("base64url");
const claims = z.object({ sub: z.uuid(), sid: z.uuid(), exp: z.number().int(), aud: z.literal("eh-web") });
const epochSeconds = () => Math.floor(Date.now() / 1000);

export function accessToken(userId: string, sessionId: string, secret: string): string {
  const payload = { sub: userId, sid: sessionId, exp: epochSeconds() + ACCESS_SECONDS, aud: "eh-web" };
  const body = `${header}.${Buffer.from(JSON.stringify(payload)).toString("base64url")}`;
  return `${body}.${createHmac("sha256", secret).update(body).digest("base64url")}`;
}

export function readAccessToken(token: string, secret: string): z.infer<typeof claims> | undefined {
  if (token.length > 1024) return;
  const [actualHeader, body, signature, extra] = token.split(".");
  if (actualHeader !== header || !body || !signature || extra !== undefined) return;
  if (!/^[A-Za-z0-9_-]{43}$/.test(signature)) return;
  const expected = createHmac("sha256", secret).update(`${header}.${body}`).digest();
  if (!safeEqual(expected, Buffer.from(signature, "base64url"))) return;
  try {
    const result = claims.safeParse(JSON.parse(Buffer.from(body, "base64url").toString("utf8")));
    if (result.success && result.data.exp > epochSeconds()) return result.data;
  } catch {
    return;
  }
}
