export type ServiceStatus = "ok" | "degraded";
export type CheckStatus = "ok" | "error";

export interface DependencyCheck {
  status: CheckStatus;
  latencyMs: number;
  detail?: string;
}

export interface HealthReport {
  status: ServiceStatus;
  service: string;
  time: string;
  checks: Record<string, DependencyCheck>;
}

export function isHealthReport(value: unknown): value is HealthReport {
  if (typeof value !== "object" || value === null) return false;
  const report = value as Record<string, unknown>;
  if (report.status !== "ok" && report.status !== "degraded") return false;
  if (typeof report.service !== "string" || typeof report.time !== "string") return false;
  if (typeof report.checks !== "object" || report.checks === null) return false;
  return true;
}

export function summarizeHealth(
  service: string,
  checks: Record<string, DependencyCheck>,
  now = new Date(),
): HealthReport {
  const status = Object.values(checks).every((check) => check.status === "ok") ? "ok" : "degraded";
  return {
    status,
    service,
    time: now.toISOString(),
    checks,
  };
}

export function healthHttpStatus(report: HealthReport): number {
  return report.status === "ok" ? 200 : 503;
}
