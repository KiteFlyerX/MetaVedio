const baseUrl = process.env.NEXT_PUBLIC_API_BASE_URL;

export interface Account {
  id: string;
  email: string;
  displayName: string;
  role: "user" | "admin";
}
export interface Draft { id: string; name: string }
export interface UeToken { id: string; expiresAt: string }
export interface AuditLog { id: string; actorId: string | null; action: string; resourceId: string | null; createdAt: string }
interface Session { accessToken: string }

export class AccountError extends Error {
  constructor(readonly status: number, message: string) { super(message); }
}

export async function accountRequest<T>(path: string, method = "GET", body?: object, accessToken?: string): Promise<T> {
  const headers = new Headers();
  if (body) headers.set("Content-Type", "application/json");
  if (accessToken) headers.set("Authorization", `Bearer ${accessToken}`);
  const response = await fetch(new URL(path, baseUrl), {
    method, headers, body: body && JSON.stringify(body), credentials: "include",
  });
  if (response.status === 204) return undefined as T;
  const data = await response.json();
  if (!response.ok) throw new AccountError(response.status, data.message ?? "请求失败");
  return data as T;
}

export async function changeSession(
  path: "/auth/refresh" | "/auth/login" | "/auth/logout", body?: object,
): Promise<Session> {
  const request = () => accountRequest<Session>(path, "POST", body);
  return navigator.locks ? navigator.locks.request("eh-web-session", request) : request();
}

let pendingRefresh: Promise<Session> | undefined;
export function refreshSession(): Promise<Session> {
  pendingRefresh ??= changeSession("/auth/refresh").finally(() => { pendingRefresh = undefined; });
  return pendingRefresh;
}
