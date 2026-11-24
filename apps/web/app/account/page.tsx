"use client";

import Link from "next/link";
import { useEffect, useState, type FormEvent } from "react";
import { accountRequest, AccountError, changeSession, refreshSession,
  type Account, type AuditLog, type Draft, type UeToken } from "./account-api";
import "./account.css";

function value(data: FormData, name: string) {
  return String(data.get(name) ?? "");
}

export default function AccountPage() {
  const [profile, setProfile] = useState<Account>();
  const [access, setAccess] = useState("");
  const [registering, setRegistering] = useState(false);
  const [busy, setBusy] = useState(true);
  const [feedback, setFeedback] = useState("");
  const [error, setError] = useState("");
  const [drafts, setDrafts] = useState<Draft[]>([]);
  const [tokens, setTokens] = useState<UeToken[]>([]);
  const [newToken, setNewToken] = useState<(UeToken & { token: string })>();
  const [audit, setAudit] = useState<AuditLog[]>();

  async function loadAccount(token: string) {
    const [user, ownedDrafts, ownedTokens] = await Promise.all([
      accountRequest<Account>("/users/me", "GET", undefined, token),
      accountRequest<Draft[]>("/private-asset-drafts", "GET", undefined, token),
      accountRequest<UeToken[]>("/auth/ue-tokens", "GET", undefined, token),
    ]);
    setAccess(token);
    setProfile(user);
    setDrafts(ownedDrafts);
    setTokens(ownedTokens);
  }

  function clearAccount() {
    setProfile(undefined);
    setAccess("");
    setDrafts([]);
    setTokens([]);
    setNewToken(undefined);
    setAudit(undefined);
  }

  useEffect(() => {
    let active = true;
    refreshSession().then(async ({ accessToken }) => {
      if (active) await loadAccount(accessToken);
    }).catch((failure: unknown) => {
      if (active && !(failure instanceof AccountError && failure.status === 401)) {
        setError("无法恢复会话，请检查 API 是否运行。");
      }
    }).finally(() => { if (active) setBusy(false); });
    return () => { active = false; };
  }, []);

  async function authorized<T>(path: string, method?: string, body?: object): Promise<T> {
    try {
      return await accountRequest<T>(path, method, body, access);
    } catch (failure) {
      if (!(failure instanceof AccountError) || failure.status !== 401) throw failure;
    }
    const { accessToken } = await refreshSession();
    const refreshed = await accountRequest<Account>("/users/me", "GET", undefined, accessToken);
    if (refreshed.id !== profile?.id) throw new AccountError(401, "账户已切换");
    setProfile(refreshed);
    setAccess(accessToken);
    return accountRequest<T>(path, method, body, accessToken);
  }

  async function run(action: () => Promise<void>, success = "") {
    setBusy(true);
    setFeedback("");
    setError("");
    try {
      await action();
      setFeedback(success);
    } catch (failure) {
      if (profile && failure instanceof AccountError && failure.status === 401) {
        clearAccount();
        setError("会话已过期，请重新登录。");
      } else {
        setError(failure instanceof AccountError ? failure.message : "请求失败，请检查 API 是否运行。");
      }
    } finally {
      setBusy(false);
    }
  }

  function signIn(event: FormEvent<HTMLFormElement>) {
    event.preventDefault();
    const data = new FormData(event.currentTarget);
    const credentials = { email: value(data, "email"), password: value(data, "password") };
    void run(async () => {
      if (registering) {
        await accountRequest("/auth/register", "POST", { ...credentials, displayName: value(data, "displayName") });
        setRegistering(false);
      }
      const { accessToken } = await changeSession("/auth/login", credentials);
      await loadAccount(accessToken);
    }, registering ? "注册成功。" : "已登录。");
  }

  function saveProfile(event: FormEvent<HTMLFormElement>) {
    event.preventDefault();
    const displayName = value(new FormData(event.currentTarget), "displayName");
    void run(async () => setProfile(await authorized<Account>("/users/me", "PATCH", { displayName })), "资料已保存。");
  }

  function createDraft(event: FormEvent<HTMLFormElement>) {
    event.preventDefault();
    const form = event.currentTarget;
    const name = value(new FormData(form), "name");
    void run(async () => {
      const draft = await authorized<Draft>("/private-asset-drafts", "POST", { name });
      setDrafts((current) => [...current, draft]);
      form.reset();
    }, "已创建私有资产草稿。");
  }

  return (
    <main className="account-page" aria-busy={busy}>
      <Link href="/">返回首页</Link>
      <h1>{profile ? "我的账户" : registering ? "创建账户" : "登录"}</h1>
      {error && <p role="alert" className="account-error">{error}</p>}
      <p role="status">{busy ? "正在处理…" : feedback}</p>
      {!profile ? (
        <section className="account-panel">
          <form onSubmit={signIn}>
            {registering && <label>显示名称<input name="displayName" autoComplete="nickname" required maxLength={80} /></label>}
            <label>邮箱<input name="email" type="email" autoComplete="username" required maxLength={254} /></label>
            <label>密码<input key={String(registering)} name="password" type="password"
              autoComplete={registering ? "new-password" : "current-password"}
              required minLength={registering ? 12 : undefined} maxLength={128} />
            </label>
            {registering && <small>至少输入 12 个字符。</small>}
            <button disabled={busy}>{registering ? "注册并登录" : "登录"}</button>
          </form>
          <button type="button" disabled={busy} onClick={() => { setRegistering(!registering); setError(""); }}>
            {registering ? "使用已有账户登录" : "创建账户"}
          </button>
        </section>
      ) : (
        <>
          <section className="account-panel">
            <h2>个人资料</h2>
            <p>{profile.email} · {profile.role === "admin" ? "管理员" : "普通用户"}</p>
            <form onSubmit={saveProfile}>
              <label>显示名称<input name="displayName" autoComplete="nickname" required maxLength={80} defaultValue={profile.displayName} /></label>
              <button disabled={busy}>保存资料</button>
            </form>
            <button disabled={busy} onClick={() => void run(async () => {
              await changeSession("/auth/logout");
              clearAccount();
            }, "已退出。")}>退出登录</button>
          </section>
          <section className="account-panel">
            <h2>私有资产草稿</h2>
            <form onSubmit={createDraft}>
              <label>草稿名称<input name="name" required maxLength={160} /></label>
              <button disabled={busy}>创建草稿</button>
            </form>
            {drafts.length > 0 && <ul>{drafts.map((draft) => <li key={draft.id}>{draft.name}</li>)}</ul>}
          </section>
          <section className="account-panel">
            <h2>UE 插件令牌</h2>
            <button disabled={busy} onClick={() => void run(async () => {
              const next = await authorized<UeToken & { token: string }>("/auth/ue-tokens", "POST");
              setTokens((current) => [next, ...current]);
              setNewToken(next);
            }, "已生成 UE 令牌。")}>生成 24 小时令牌</button>
            {newToken && <label>复制令牌到 UE 插件<input readOnly value={newToken.token} onFocus={(e) => e.target.select()} /></label>}
            {tokens.length > 0 && <ul>{tokens.map((token) => <li key={token.id}>
              <code>{token.id.slice(0, 8)}</code> · {new Date(token.expiresAt).toLocaleString()} 到期
              <button disabled={busy} onClick={() => void run(async () => {
                await authorized(`/auth/ue-tokens/${token.id}`, "DELETE");
                setTokens((current) => current.filter((item) => item.id !== token.id));
                if (newToken?.id === token.id) setNewToken(undefined);
              }, "令牌已撤销。")}>撤销令牌</button>
            </li>)}</ul>}
          </section>
          {profile.role === "admin" && <section className="account-panel">
            <h2>审计日志</h2>
            <button disabled={busy} onClick={() => void run(async () => {
              setAudit(await authorized<AuditLog[]>("/admin/audit-logs"));
            })}>加载最近记录</button>
            {audit && (audit.length ? <ul>{audit.map((item) => <li key={item.id}>
              <time dateTime={item.createdAt}>{new Date(item.createdAt).toLocaleString()}</time>
              {" · "}{item.action}{" · "}{item.actorId ?? "本机运维"}{item.resourceId && ` · ${item.resourceId}`}
            </li>)}</ul> : <p>暂无记录。</p>)}
          </section>}
        </>
      )}
    </main>
  );
}
