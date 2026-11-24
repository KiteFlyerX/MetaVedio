"use client";

import { getHealth } from "@eh/api-client";
import type { HealthReport } from "@eh/shared-types";
import { statusText } from "@eh/ui";
import Link from "next/link";
import { useEffect, useState } from "react";

const apiBaseUrl = process.env.NEXT_PUBLIC_API_BASE_URL;

export default function HomePage() {
  const [report, setReport] = useState<HealthReport | null>(null);
  const [error, setError] = useState<string | null>(null);

  useEffect(() => {
    if (!apiBaseUrl) {
      setError("缺少 NEXT_PUBLIC_API_BASE_URL。");
      return;
    }
    let cancelled = false;
    getHealth(apiBaseUrl)
      .then((next) => {
        if (!cancelled) {
          setReport(next);
          setError(null);
        }
      })
      .catch((caught: unknown) => {
        if (!cancelled) {
          setReport(null);
          setError(caught instanceof Error ? caught.message : String(caught));
        }
      });
    return () => {
      cancelled = true;
    };
  }, []);

  return (
    <main style={{ maxWidth: 880, margin: "0 auto", padding: "48px 20px 80px" }}>
      <p style={{ margin: 0, color: "var(--accent)", letterSpacing: "0.08em" }}>ELECTRONIC HOLLYWOOD</p>
      <h1 style={{ fontSize: 48, lineHeight: 1.1, margin: "12px 0" }}>电子好莱坞</h1>
      <p style={{ color: "var(--muted)", fontSize: 18, maxWidth: 640 }}>
        查看本地服务状态，或登录账户管理资料和私有资产草稿。
      </p>
      <Link href="/account">账户管理</Link>
      <section
        style={{
          marginTop: 32,
          background: "var(--card)",
          border: "1px solid var(--line)",
          borderRadius: 16,
          padding: 24,
        }}
      >
        <div style={{ display: "flex", justifyContent: "space-between", gap: 16 }}>
          <h2 style={{ margin: 0, fontSize: 20 }}>服务状态</h2>
          {report ? (
            <strong style={{ color: report.status === "ok" ? "var(--ok)" : "var(--bad)" }}>
              {statusText(report.status)}
            </strong>
          ) : null}
        </div>
        {error ? <p style={{ color: "var(--bad)" }}>{error}</p> : null}
        {!error && !report ? <p style={{ color: "var(--muted)" }}>正在读取健康检查…</p> : null}
        {report ? (
          <ul style={{ listStyle: "none", padding: 0, margin: "20px 0 0" }}>
            {Object.entries(report.checks).map(([name, check]) => (
              <li
                key={name}
                style={{
                  display: "grid",
                  gridTemplateColumns: "160px 80px 1fr",
                  gap: 12,
                  padding: "12px 0",
                  borderTop: "1px solid var(--line)",
                }}
              >
                <span>{name}</span>
                <span style={{ color: check.status === "ok" ? "var(--ok)" : "var(--bad)" }}>
                  {statusText(check.status)}
                </span>
                <span style={{ color: "var(--muted)" }}>
                  {check.latencyMs} ms{check.detail ? ` · ${check.detail}` : ""}
                </span>
              </li>
            ))}
          </ul>
        ) : null}
        {apiBaseUrl ? (
          <p style={{ marginBottom: 0 }}>
            <a href={`${apiBaseUrl}/api/docs`}>打开 API 文档</a>
          </p>
        ) : null}
      </section>
    </main>
  );
}
